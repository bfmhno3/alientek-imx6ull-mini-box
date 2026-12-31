// SPDX-License-Identifier: GPL-2.0
/*
 * A SocketCAN driver for the FlexCAN controller of the i.MX6UL. The registers
 * are in flexcan_mini.h; what is to be done with them is marked TODO(lab).
 */
#include <linux/can.h>
#include <linux/can/dev.h>
#include <linux/clk.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/of.h>
#include <linux/platform_device.h>

#include "flexcan_mini.h"

struct flexcan_mini {
	struct can_priv can; /* must be first: the CAN core uses it */
	struct net_device *ndev;
	struct napi_struct napi;
	void __iomem *regs;
	struct clk *clk_ipg;
	struct clk *clk_per;
	int irq;
};

/*
 * TODO(lab): the limits of the bit timing fields (struct can_bittiming_const),
 * the helpers for enable, soft reset, freeze and unfreeze, the start and stop
 * of the controller, the interrupt handler and the NAPI poll function, error
 * state and bus off (priv->can.do_set_mode), and the error counters
 * (priv->can.do_get_berr_counter).
 */

static int flexcan_mini_open(struct net_device *ndev)
{
	/*
	 * TODO(lab): open_candev(), clocks, start the controller, request the
	 * interrupt, enable NAPI and the queue.
	 */
	return -EOPNOTSUPP;
}

static int flexcan_mini_close(struct net_device *ndev)
{
	/* TODO(lab): the reverse of open. */
	return 0;
}

static netdev_tx_t flexcan_mini_start_xmit(struct sk_buff *skb,
					   struct net_device *ndev)
{
	/* TODO(lab): write the frame to the Tx mailbox and keep the echo skb.
	 */
	dev_kfree_skb(skb);
	ndev->stats.tx_dropped++;
	return NETDEV_TX_OK;
}

static const struct net_device_ops flexcan_mini_netdev_ops = {
	.ndo_open = flexcan_mini_open,
	.ndo_stop = flexcan_mini_close,
	.ndo_start_xmit = flexcan_mini_start_xmit,
};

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

	priv = netdev_priv(ndev);
	priv->ndev = ndev;
	priv->regs = regs;
	priv->irq = irq;
	priv->clk_ipg = clk_ipg;
	priv->clk_per = clk_per;
	priv->can.clock.freq = clk_get_rate(clk_per);
	/*
	 * TODO(lab): IFF_ECHO, bit timing limits, the control modes the driver
	 * supports, the NAPI instance, and the choice of the CAN clock.
	 */

	ret = register_candev(ndev);
	if (ret)
		free_candev(ndev);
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
