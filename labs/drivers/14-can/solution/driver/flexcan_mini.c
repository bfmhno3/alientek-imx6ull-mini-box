// SPDX-License-Identifier: GPL-2.0
/*
 * A SocketCAN driver for the FlexCAN controller of the i.MX6UL: received frames
 * come through the hardware Rx FIFO, frames are sent one at a time from mailbox
 * 63, and everything but the masking of interrupts happens in NAPI.
 */
#include <linux/atomic.h>
#include <linux/bitfield.h>
#include <linux/can.h>
#include <linux/can/dev.h>
#include <linux/can/error.h>
#include <linux/clk.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/unaligned.h>

#include "flexcan_mini.h"

/* Freezing and leaving freeze mode wait for the bus, 11 bits at least. */
#define FLEXCAN_TIMEOUT_US 10000

struct flexcan_mini {
	struct can_priv can; /* must be first: the CAN core uses it */
	struct net_device *ndev;
	struct napi_struct napi;
	void __iomem *regs;
	struct clk *clk_ipg;
	struct clk *clk_per;
	int irq;
	u32 ctrl;	     /* CTRL with all interrupt enables off */
	atomic_t bus_errors; /* ESR error bits, not yet reported */
};

static const struct can_bittiming_const flexcan_mini_bittiming_const = {
	.name = "flexcan_mini",
	.tseg1_min = 4, /* PROPSEG + PSEG1 */
	.tseg1_max = 16,
	.tseg2_min = 2, /* PSEG2 */
	.tseg2_max = 8,
	.sjw_max = 4,
	.brp_min = 1,
	.brp_max = 256,
	.brp_inc = 1,
};

static int flexcan_mini_wait(struct flexcan_mini *priv, u32 bit, bool set)
{
	u32 mcr;

	return readl_poll_timeout(priv->regs + FLEXCAN_MCR, mcr,
				  !!(mcr & bit) == set, 10, FLEXCAN_TIMEOUT_US);
}

static void flexcan_mini_update_mcr(struct flexcan_mini *priv, u32 clear,
				    u32 set)
{
	u32 mcr = readl(priv->regs + FLEXCAN_MCR);

	writel((mcr & ~clear) | set, priv->regs + FLEXCAN_MCR);
}

static int flexcan_mini_enable(struct flexcan_mini *priv)
{
	flexcan_mini_update_mcr(priv, FLEXCAN_MCR_MDIS, 0);
	return flexcan_mini_wait(priv, FLEXCAN_MCR_LPM_ACK, false);
}

static int flexcan_mini_disable(struct flexcan_mini *priv)
{
	flexcan_mini_update_mcr(priv, 0, FLEXCAN_MCR_MDIS);
	return flexcan_mini_wait(priv, FLEXCAN_MCR_LPM_ACK, true);
}

static int flexcan_mini_freeze(struct flexcan_mini *priv)
{
	flexcan_mini_update_mcr(priv, 0, FLEXCAN_MCR_FRZ | FLEXCAN_MCR_HALT);
	return flexcan_mini_wait(priv, FLEXCAN_MCR_FRZ_ACK, true);
}

static int flexcan_mini_unfreeze(struct flexcan_mini *priv)
{
	flexcan_mini_update_mcr(priv, FLEXCAN_MCR_HALT, 0);
	return flexcan_mini_wait(priv, FLEXCAN_MCR_FRZ_ACK, false);
}

static int flexcan_mini_softreset(struct flexcan_mini *priv)
{
	writel(FLEXCAN_MCR_SOFTRST, priv->regs + FLEXCAN_MCR);
	return flexcan_mini_wait(priv, FLEXCAN_MCR_SOFTRST, false);
}

static int flexcan_mini_clocks_on(struct flexcan_mini *priv)
{
	int ret;

	ret = clk_prepare_enable(priv->clk_ipg);
	if (ret)
		return ret;
	ret = clk_prepare_enable(priv->clk_per);
	if (ret)
		clk_disable_unprepare(priv->clk_ipg);
	return ret;
}

static void flexcan_mini_clocks_off(struct flexcan_mini *priv)
{
	clk_disable_unprepare(priv->clk_per);
	clk_disable_unprepare(priv->clk_ipg);
}

static void flexcan_mini_irq_disable(struct flexcan_mini *priv)
{
	writel(0, priv->regs + FLEXCAN_IMASK1);
	writel(0, priv->regs + FLEXCAN_IMASK2);
	writel(priv->ctrl, priv->regs + FLEXCAN_CTRL);
}

static void flexcan_mini_irq_enable(struct flexcan_mini *priv)
{
	u32 ctrl = priv->ctrl | FLEXCAN_CTRL_BOFF_MSK | FLEXCAN_CTRL_TWRN_MSK |
		   FLEXCAN_CTRL_RWRN_MSK;

	/*
	 * The i.MX6 has no interrupt for "error passive", so bus errors have to
	 * announce it. Once passive they are turned off again: a controller
	 * alone on the bus would raise them without end.
	 */
	if ((priv->can.ctrlmode & CAN_CTRLMODE_BERR_REPORTING) ||
	    priv->can.state == CAN_STATE_ERROR_WARNING)
		ctrl |= FLEXCAN_CTRL_ERR_MSK;

	writel(ctrl, priv->regs + FLEXCAN_CTRL);
	writel(FLEXCAN_IFLAG2_TX, priv->regs + FLEXCAN_IMASK2);
	writel(FLEXCAN_IFLAG1_FIFO_AVAILABLE | FLEXCAN_IFLAG1_FIFO_OVERFLOW,
	       priv->regs + FLEXCAN_IMASK1);
}

/* Bit timing and modes. Only possible in freeze mode. */
static void flexcan_mini_set_ctrl(struct flexcan_mini *priv)
{
	const struct can_bittiming *bt = &priv->can.bittiming;
	u32 ctrl;

	ctrl = readl(priv->regs + FLEXCAN_CTRL) & FLEXCAN_CTRL_CLK_SRC;
	ctrl |= FIELD_PREP(FLEXCAN_CTRL_PRESDIV, bt->brp - 1) |
		FIELD_PREP(FLEXCAN_CTRL_RJW, bt->sjw - 1) |
		FIELD_PREP(FLEXCAN_CTRL_PROPSEG, bt->prop_seg - 1) |
		FIELD_PREP(FLEXCAN_CTRL_PSEG1, bt->phase_seg1 - 1) |
		FIELD_PREP(FLEXCAN_CTRL_PSEG2, bt->phase_seg2 - 1) |
		FLEXCAN_CTRL_BOFF_REC | FLEXCAN_CTRL_LBUF;
	if (priv->can.ctrlmode & CAN_CTRLMODE_LOOPBACK)
		ctrl |= FLEXCAN_CTRL_LPB;
	if (priv->can.ctrlmode & CAN_CTRLMODE_LISTENONLY)
		ctrl |= FLEXCAN_CTRL_LOM;

	priv->ctrl = ctrl;
	writel(ctrl, priv->regs + FLEXCAN_CTRL);
}

/* Filter table, masks and mailboxes: the RAM has no defined reset value. */
static void flexcan_mini_init_mailboxes(struct flexcan_mini *priv)
{
	unsigned int n, word;

	for (word = 0; word < 4; word++) {
		writel(0,
		       priv->regs + FLEXCAN_MB(FLEXCAN_MB_FILTER) + 4 * word);
		writel(0, priv->regs + FLEXCAN_MB(FLEXCAN_MB_FILTER + 1) +
				  4 * word);
	}
	/* Accept every frame. */
	writel(0, priv->regs + FLEXCAN_RXMGMASK);
	writel(0, priv->regs + FLEXCAN_RX14MASK);
	writel(0, priv->regs + FLEXCAN_RX15MASK);
	writel(0, priv->regs + FLEXCAN_RXFGMASK);

	for (n = FLEXCAN_MB_RESERVED; n < FLEXCAN_MB_COUNT; n++)
		writel(0, priv->regs + FLEXCAN_MB(n) + FLEXCAN_MB_CTRL);
	writel(FIELD_PREP(FLEXCAN_MB_CODE, FLEXCAN_MB_CODE_TX_INACTIVE),
	       priv->regs + FLEXCAN_MB(FLEXCAN_MB_RESERVED));
	writel(FIELD_PREP(FLEXCAN_MB_CODE, FLEXCAN_MB_CODE_TX_INACTIVE),
	       priv->regs + FLEXCAN_MB(FLEXCAN_MB_TX));
}

/* Clocks are on. Leaves the controller on the bus with its interrupts off. */
static int flexcan_mini_chip_start(struct flexcan_mini *priv)
{
	u32 mcr;
	int ret;

	ret = flexcan_mini_enable(priv);
	if (ret)
		return ret;
	ret = flexcan_mini_softreset(priv);
	if (ret)
		goto err_disable;
	ret = flexcan_mini_freeze(priv);
	if (ret)
		goto err_disable;

	mcr = readl(priv->regs + FLEXCAN_MCR);
	mcr &= ~(FLEXCAN_MCR_MAXMB | FLEXCAN_MCR_IRMQ | FLEXCAN_MCR_SRX_DIS);
	mcr |= FLEXCAN_MCR_FEN | FLEXCAN_MCR_SUPV | FLEXCAN_MCR_WRN_EN |
	       FIELD_PREP(FLEXCAN_MCR_MAXMB, FLEXCAN_MB_TX);
	/* Loop back needs self reception; otherwise it is off. */
	if (!(priv->can.ctrlmode & CAN_CTRLMODE_LOOPBACK))
		mcr |= FLEXCAN_MCR_SRX_DIS;
	writel(mcr, priv->regs + FLEXCAN_MCR);

	writel(readl(priv->regs + FLEXCAN_CTRL2) & ~FLEXCAN_CTRL2_RFFN,
	       priv->regs + FLEXCAN_CTRL2);
	flexcan_mini_set_ctrl(priv);
	flexcan_mini_init_mailboxes(priv);
	atomic_set(&priv->bus_errors, 0);

	ret = flexcan_mini_unfreeze(priv);
	if (ret)
		goto err_disable;

	priv->can.state = CAN_STATE_ERROR_ACTIVE;
	return 0;

err_disable:
	flexcan_mini_disable(priv);
	return ret;
}

static void flexcan_mini_chip_stop(struct flexcan_mini *priv)
{
	flexcan_mini_freeze(priv);
	flexcan_mini_disable(priv);
	priv->can.state = CAN_STATE_STOPPED;
}

static void flexcan_mini_read_berr(struct flexcan_mini *priv,
				   struct can_berr_counter *bec)
{
	u32 ecr = readl(priv->regs + FLEXCAN_ECR);

	bec->txerr = FIELD_GET(FLEXCAN_ECR_TXERR, ecr);
	bec->rxerr = FIELD_GET(FLEXCAN_ECR_RXERR, ecr);
}

/* Also called while the interface is down, with the clocks off. */
static int flexcan_mini_get_berr_counter(const struct net_device *ndev,
					 struct can_berr_counter *bec)
{
	struct flexcan_mini *priv = netdev_priv(ndev);
	int ret;

	ret = flexcan_mini_clocks_on(priv);
	if (ret)
		return ret;
	flexcan_mini_read_berr(priv, bec);
	flexcan_mini_clocks_off(priv);
	return 0;
}

static void flexcan_mini_bus_error(struct net_device *ndev, u32 esr)
{
	struct flexcan_mini *priv = netdev_priv(ndev);
	struct can_frame *cf;
	struct sk_buff *skb;

	priv->can.can_stats.bus_error++;
	if (esr &
	    (FLEXCAN_ESR_BIT1_ERR | FLEXCAN_ESR_BIT0_ERR | FLEXCAN_ESR_ACK_ERR))
		ndev->stats.tx_errors++;
	if (esr &
	    (FLEXCAN_ESR_CRC_ERR | FLEXCAN_ESR_FRM_ERR | FLEXCAN_ESR_STF_ERR))
		ndev->stats.rx_errors++;

	skb = alloc_can_err_skb(ndev, &cf);
	if (!skb)
		return;

	cf->can_id |= CAN_ERR_PROT | CAN_ERR_BUSERROR;
	if (esr & FLEXCAN_ESR_BIT1_ERR)
		cf->data[2] |= CAN_ERR_PROT_BIT1;
	if (esr & FLEXCAN_ESR_BIT0_ERR)
		cf->data[2] |= CAN_ERR_PROT_BIT0;
	if (esr & FLEXCAN_ESR_ACK_ERR) {
		cf->can_id |= CAN_ERR_ACK;
		cf->data[3] = CAN_ERR_PROT_LOC_ACK;
	}
	if (esr & FLEXCAN_ESR_CRC_ERR) {
		cf->data[2] |= CAN_ERR_PROT_BIT;
		cf->data[3] = CAN_ERR_PROT_LOC_CRC_SEQ;
	}
	if (esr & FLEXCAN_ESR_FRM_ERR)
		cf->data[2] |= CAN_ERR_PROT_FORM;
	if (esr & FLEXCAN_ESR_STF_ERR)
		cf->data[2] |= CAN_ERR_PROT_STUFF;

	netif_receive_skb(skb);
}

/* Tell the CAN core when the error state changes. */
static void flexcan_mini_state(struct net_device *ndev, u32 esr)
{
	struct flexcan_mini *priv = netdev_priv(ndev);
	enum can_state new_state, rx_state, tx_state;
	struct can_berr_counter bec;
	struct can_frame *cf;
	struct sk_buff *skb;
	u32 flt = FIELD_GET(FLEXCAN_ESR_FLT_CONF, esr);

	if (!flt) {
		tx_state = esr & FLEXCAN_ESR_TX_WRN ? CAN_STATE_ERROR_WARNING
						    : CAN_STATE_ERROR_ACTIVE;
		rx_state = esr & FLEXCAN_ESR_RX_WRN ? CAN_STATE_ERROR_WARNING
						    : CAN_STATE_ERROR_ACTIVE;
		new_state = max(tx_state, rx_state);
	} else {
		new_state =
			flt == 1 ? CAN_STATE_ERROR_PASSIVE : CAN_STATE_BUS_OFF;
		flexcan_mini_read_berr(priv, &bec);
		rx_state = bec.rxerr >= bec.txerr ? new_state
						  : CAN_STATE_ERROR_ACTIVE;
		tx_state = bec.rxerr <= bec.txerr ? new_state
						  : CAN_STATE_ERROR_ACTIVE;
	}

	if (new_state == priv->can.state)
		return;

	/* skb may be NULL; the state and the statistics change all the same. */
	skb = alloc_can_err_skb(ndev, &cf);
	can_change_state(ndev, skb ? cf : NULL, tx_state, rx_state);
	if (new_state == CAN_STATE_BUS_OFF)
		can_bus_off(ndev);
	if (skb)
		netif_receive_skb(skb);
}

static void flexcan_mini_tx_done(struct net_device *ndev)
{
	struct flexcan_mini *priv = netdev_priv(ndev);

	if (!(readl(priv->regs + FLEXCAN_IFLAG2) & FLEXCAN_IFLAG2_TX))
		return;

	ndev->stats.tx_bytes += can_get_echo_skb(ndev, 0, NULL);
	ndev->stats.tx_packets++;
	writel(FIELD_PREP(FLEXCAN_MB_CODE, FLEXCAN_MB_CODE_TX_INACTIVE),
	       priv->regs + FLEXCAN_MB(FLEXCAN_MB_TX));
	writel(FLEXCAN_IFLAG2_TX, priv->regs + FLEXCAN_IFLAG2);
	netif_wake_queue(ndev);
}

/* Take the frame at the output of the Rx FIFO. */
static void flexcan_mini_rx_one(struct net_device *ndev)
{
	struct flexcan_mini *priv = netdev_priv(ndev);
	void __iomem *mb = priv->regs + FLEXCAN_MB(FLEXCAN_MB_FIFO);
	struct can_frame *cf;
	struct sk_buff *skb;
	u32 ctrl, id;
	int i;

	skb = alloc_can_skb(ndev, &cf);
	if (!skb) {
		ndev->stats.rx_dropped++;
		return;
	}

	ctrl = readl(mb + FLEXCAN_MB_CTRL);
	id = readl(mb + FLEXCAN_MB_ID);
	if (ctrl & FLEXCAN_MB_IDE)
		cf->can_id = (id & CAN_EFF_MASK) | CAN_EFF_FLAG;
	else
		cf->can_id = FIELD_GET(FLEXCAN_MB_ID_STD, id);
	cf->len = can_cc_dlc2len(FIELD_GET(FLEXCAN_MB_DLC, ctrl));

	if (ctrl & FLEXCAN_MB_RTR) {
		cf->can_id |= CAN_RTR_FLAG;
	} else {
		for (i = 0; i < cf->len; i += 4)
			put_unaligned_be32(readl(mb + FLEXCAN_MB_DATA + i),
					   cf->data + i);
		ndev->stats.rx_bytes += cf->len;
	}
	ndev->stats.rx_packets++;

	netif_receive_skb(skb);
}

static int flexcan_mini_rx(struct net_device *ndev, int budget)
{
	struct flexcan_mini *priv = netdev_priv(ndev);
	struct can_frame *cf;
	struct sk_buff *skb;
	int done = 0;

	while (done < budget && (readl(priv->regs + FLEXCAN_IFLAG1) &
				 FLEXCAN_IFLAG1_FIFO_AVAILABLE)) {
		flexcan_mini_rx_one(ndev);
		/* Clearing the flag moves the next frame to the output. */
		writel(FLEXCAN_IFLAG1_FIFO_AVAILABLE,
		       priv->regs + FLEXCAN_IFLAG1);
		done++;
	}

	if (readl(priv->regs + FLEXCAN_IFLAG1) & FLEXCAN_IFLAG1_FIFO_OVERFLOW) {
		writel(FLEXCAN_IFLAG1_FIFO_OVERFLOW,
		       priv->regs + FLEXCAN_IFLAG1);
		ndev->stats.rx_over_errors++;
		ndev->stats.rx_errors++;
		skb = alloc_can_err_skb(ndev, &cf);
		if (skb) {
			cf->can_id |= CAN_ERR_CRTL;
			cf->data[1] = CAN_ERR_CRTL_RX_OVERFLOW;
			netif_receive_skb(skb);
		}
	}

	return done;
}

static int flexcan_mini_poll(struct napi_struct *napi, int budget)
{
	struct net_device *ndev = napi->dev;
	struct flexcan_mini *priv = netdev_priv(ndev);
	u32 esr, errors;
	int done;

	/* Reading clears the error bits, so collect them here as well. */
	esr = readl(priv->regs + FLEXCAN_ESR);
	errors = atomic_xchg(&priv->bus_errors, 0) |
		 (esr & FLEXCAN_ESR_BUS_ERRORS);
	if (errors && (priv->can.ctrlmode & CAN_CTRLMODE_BERR_REPORTING))
		flexcan_mini_bus_error(ndev, errors);
	flexcan_mini_state(ndev, esr);
	if (priv->can.state == CAN_STATE_BUS_OFF) {
		/* The interrupts stay off until the core restarts us. */
		napi_complete_done(napi, 0);
		return 0;
	}

	flexcan_mini_tx_done(ndev);
	done = flexcan_mini_rx(ndev, budget);

	if (done < budget && napi_complete_done(napi, done))
		flexcan_mini_irq_enable(priv);

	return done;
}

static irqreturn_t flexcan_mini_irq(int irq, void *dev_id)
{
	struct net_device *ndev = dev_id;
	struct flexcan_mini *priv = netdev_priv(ndev);
	u32 iflag1, iflag2, esr;

	iflag1 = readl(priv->regs + FLEXCAN_IFLAG1) &
		 (FLEXCAN_IFLAG1_FIFO_AVAILABLE | FLEXCAN_IFLAG1_FIFO_OVERFLOW);
	iflag2 = readl(priv->regs + FLEXCAN_IFLAG2) & FLEXCAN_IFLAG2_TX;
	esr = readl(priv->regs + FLEXCAN_ESR);
	if (!iflag1 && !iflag2 && !(esr & FLEXCAN_ESR_INTS))
		return IRQ_NONE;

	if (esr & FLEXCAN_ESR_INTS)
		writel(esr & FLEXCAN_ESR_INTS, priv->regs + FLEXCAN_ESR);
	atomic_or(esr & FLEXCAN_ESR_BUS_ERRORS, &priv->bus_errors);

	/* The flags stay set; the poll function handles them. */
	flexcan_mini_irq_disable(priv);
	napi_schedule(&priv->napi);

	return IRQ_HANDLED;
}

static int flexcan_mini_open(struct net_device *ndev)
{
	struct flexcan_mini *priv = netdev_priv(ndev);
	int ret;

	/* Fails if no bit rate has been set. */
	ret = open_candev(ndev);
	if (ret)
		return ret;
	ret = flexcan_mini_clocks_on(priv);
	if (ret)
		goto err_close;
	ret = flexcan_mini_chip_start(priv);
	if (ret)
		goto err_clocks;
	ret = request_irq(priv->irq, flexcan_mini_irq, 0, ndev->name, ndev);
	if (ret)
		goto err_stop;

	napi_enable(&priv->napi);
	flexcan_mini_irq_enable(priv);
	netif_start_queue(ndev);
	return 0;

err_stop:
	flexcan_mini_chip_stop(priv);
err_clocks:
	flexcan_mini_clocks_off(priv);
err_close:
	close_candev(ndev);
	return ret;
}

static int flexcan_mini_close(struct net_device *ndev)
{
	struct flexcan_mini *priv = netdev_priv(ndev);

	netif_stop_queue(ndev);
	/* First the poll function, which would turn the interrupts on again. */
	napi_disable(&priv->napi);
	flexcan_mini_irq_disable(priv);
	free_irq(priv->irq, ndev);
	/*
	 * Cancels a pending restart, which must not bring the controller back
	 * up after it has been stopped, and frees the frame not yet sent.
	 */
	close_candev(ndev);
	flexcan_mini_chip_stop(priv);
	flexcan_mini_clocks_off(priv);
	return 0;
}

static netdev_tx_t flexcan_mini_start_xmit(struct sk_buff *skb,
					   struct net_device *ndev)
{
	struct flexcan_mini *priv = netdev_priv(ndev);
	void __iomem *mb = priv->regs + FLEXCAN_MB(FLEXCAN_MB_TX);
	struct can_frame *cf = (struct can_frame *)skb->data;
	u32 ctrl, id;
	int i;

	/* Invalid frames, and any frame in listen-only mode */
	if (can_dev_dropped_skb(ndev, skb))
		return NETDEV_TX_OK;

	/* There is one mailbox: nothing more until it has been sent. */
	netif_stop_queue(ndev);

	ctrl = FIELD_PREP(FLEXCAN_MB_CODE, FLEXCAN_MB_CODE_TX_DATA) |
	       FIELD_PREP(FLEXCAN_MB_DLC, cf->len);
	if (cf->can_id & CAN_EFF_FLAG) {
		id = cf->can_id & CAN_EFF_MASK;
		ctrl |= FLEXCAN_MB_IDE | FLEXCAN_MB_SRR;
	} else {
		id = FIELD_PREP(FLEXCAN_MB_ID_STD, cf->can_id & CAN_SFF_MASK);
	}
	if (cf->can_id & CAN_RTR_FLAG)
		ctrl |= FLEXCAN_MB_RTR;

	writel(id, mb + FLEXCAN_MB_ID);
	for (i = 0; i < cf->len; i += 4)
		writel(get_unaligned_be32(cf->data + i),
		       mb + FLEXCAN_MB_DATA + i);

	/* The core owns the skb from here on; cf must not be used any more. */
	can_put_echo_skb(skb, ndev, 0, 0);
	writel(ctrl, mb + FLEXCAN_MB_CTRL);

	/* ERR005829 */
	for (i = 0; i < 2; i++)
		writel(FIELD_PREP(FLEXCAN_MB_CODE, FLEXCAN_MB_CODE_TX_INACTIVE),
		       priv->regs + FLEXCAN_MB(FLEXCAN_MB_RESERVED));

	return NETDEV_TX_OK;
}

static const struct net_device_ops flexcan_mini_netdev_ops = {
	.ndo_open = flexcan_mini_open,
	.ndo_stop = flexcan_mini_close,
	.ndo_start_xmit = flexcan_mini_start_xmit,
};

/* Restart after bus off: "ip link set ... type can restart", or restart-ms. */
static int flexcan_mini_set_mode(struct net_device *ndev, enum can_mode mode)
{
	struct flexcan_mini *priv = netdev_priv(ndev);
	int ret;

	if (mode != CAN_MODE_START)
		return -EOPNOTSUPP;

	/*
	 * Bus off left the interrupts off, so there is no poll to wait for.
	 * napi_synchronize() here would never return if it ran while the
	 * interface is being closed, with NAPI already disabled.
	 */
	ret = flexcan_mini_chip_start(priv);
	if (ret)
		return ret;
	flexcan_mini_irq_enable(priv);
	netif_wake_queue(ndev);
	return 0;
}

/* Select the peripheral clock, which can only be done while disabled. */
static int flexcan_mini_select_clock(struct flexcan_mini *priv)
{
	u32 ctrl;
	int ret;

	ret = flexcan_mini_clocks_on(priv);
	if (ret)
		return ret;
	ret = flexcan_mini_disable(priv);
	if (!ret) {
		ctrl = readl(priv->regs + FLEXCAN_CTRL);
		writel(ctrl | FLEXCAN_CTRL_CLK_SRC, priv->regs + FLEXCAN_CTRL);
	}
	flexcan_mini_clocks_off(priv);
	return ret;
}

static int flexcan_mini_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct flexcan_mini *priv;
	struct net_device *ndev;
	struct clk *clk_ipg, *clk_per;
	void __iomem *regs;
	int irq, ret;

	regs = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(regs))
		return PTR_ERR(regs);
	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return irq;
	clk_ipg = devm_clk_get(dev, "ipg");
	if (IS_ERR(clk_ipg))
		return dev_err_probe(dev, PTR_ERR(clk_ipg), "no ipg clock\n");
	clk_per = devm_clk_get(dev, "per");
	if (IS_ERR(clk_per))
		return dev_err_probe(dev, PTR_ERR(clk_per), "no per clock\n");

	ndev = alloc_candev(sizeof(*priv), 1); /* one echo skb */
	if (!ndev)
		return -ENOMEM;
	SET_NETDEV_DEV(ndev, dev);
	platform_set_drvdata(pdev, ndev);
	ndev->netdev_ops = &flexcan_mini_netdev_ops;
	ndev->flags |= IFF_ECHO; /* the driver echoes sent frames */

	priv = netdev_priv(ndev);
	priv->ndev = ndev;
	priv->regs = regs;
	priv->irq = irq;
	priv->clk_ipg = clk_ipg;
	priv->clk_per = clk_per;
	priv->can.clock.freq = clk_get_rate(clk_per);
	priv->can.bittiming_const = &flexcan_mini_bittiming_const;
	priv->can.do_set_mode = flexcan_mini_set_mode;
	priv->can.do_get_berr_counter = flexcan_mini_get_berr_counter;
	priv->can.ctrlmode_supported = CAN_CTRLMODE_LOOPBACK |
				       CAN_CTRLMODE_LISTENONLY |
				       CAN_CTRLMODE_BERR_REPORTING;
	netif_napi_add(ndev, &priv->napi, flexcan_mini_poll);

	ret = flexcan_mini_select_clock(priv);
	if (ret)
		goto err_free;
	ret = register_candev(ndev);
	if (ret)
		goto err_free;

	return 0;

err_free:
	free_candev(ndev); /* also removes the NAPI instance */
	return ret;
}

static void flexcan_mini_remove(struct platform_device *pdev)
{
	struct net_device *ndev = platform_get_drvdata(pdev);

	/* Closes the interface if it is up. */
	unregister_candev(ndev);
	free_candev(ndev);
}

static const struct of_device_id flexcan_mini_of_match[] = {
	{ .compatible = "fsl,imx6q-flexcan" }, {}
};
MODULE_DEVICE_TABLE(of, flexcan_mini_of_match);

static struct platform_driver flexcan_mini_driver = {
	.probe = flexcan_mini_probe,
	.remove = flexcan_mini_remove,
	.driver = {
		.name = "flexcan_mini",
		.of_match_table = flexcan_mini_of_match,
	},
};
module_platform_driver(flexcan_mini_driver);

MODULE_DESCRIPTION("A small SocketCAN driver for the i.MX6UL FlexCAN");
MODULE_LICENSE("GPL");
