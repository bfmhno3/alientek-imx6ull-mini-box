// SPDX-License-Identifier: GPL-2.0
/* The watchdog of the i.MX6UL (WDOG1) */
#include <linux/bitfield.h>
#include <linux/bits.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/minmax.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/watchdog.h>

/* All registers are 16 bits wide. */
#define WCR 0x00	      /* control */
#define WCR_WT GENMASK(15, 8) /* time-out, in 0.5 s, minus 1 */
#define WCR_WDA BIT(5)	      /* 0 asserts WDOG_B */
#define WCR_SRS BIT(4)	      /* 0 resets the chip by software */
#define WCR_WDT BIT(3)	      /* a time-out asserts WDOG_B */
#define WCR_WDE BIT(2)	      /* enabled; cannot be cleared */
#define WCR_WDZST BIT(0)      /* stand still in low-power modes */
#define WSR 0x02	      /* service: write SEQ1, then SEQ2 */
#define WSR_SEQ1 0x5555
#define WSR_SEQ2 0xaaaa
#define WRSR 0x04		/* why the last reset happened */
#define WRSR_TOUT BIT(1)	/* the watchdog timed out */
#define WICR 0x06		/* interrupt before the time-out */
#define WICR_WIE BIT(15)	/* enable; written only once */
#define WICR_WTIS BIT(14)	/* it happened; write 1 to clear */
#define WICR_WICT GENMASK(7, 0) /* how early, in 0.5 s; written once */
#define WMCR 0x08		/* clear to stop the power-down counter */

#define HW_TIMEOUT_MAX 128 /* seconds */
#define TIMEOUT_DEFAULT 60
/*
 * Above PSCI's restart handler (129): WDOG_B makes the power supply of this
 * board start over, which resets more than the firmware can.
 */
#define RESTART_PRIORITY 192

struct wdt_mini {
	struct watchdog_device wdd;
	void __iomem *base;
	bool ext_reset; /* reset through WDOG_B, which the board wires up */
};

static struct wdt_mini *to_wdt_mini(struct watchdog_device *wdd)
{
	return container_of(wdd, struct wdt_mini, wdd);
}

static u16 wdt_mini_timeout_field(unsigned int timeout)
{
	return FIELD_PREP(WCR_WT,
			  min_t(unsigned int, timeout, HW_TIMEOUT_MAX) * 2 - 1);
}

static int wdt_mini_ping(struct watchdog_device *wdd)
{
	struct wdt_mini *wdt = to_wdt_mini(wdd);

	writew(WSR_SEQ1, wdt->base + WSR);
	writew(WSR_SEQ2, wdt->base + WSR);
	return 0;
}

static int wdt_mini_set_timeout(struct watchdog_device *wdd,
				unsigned int timeout)
{
	struct wdt_mini *wdt = to_wdt_mini(wdd);
	u16 wcr = readw(wdt->base + WCR);

	wcr &= ~WCR_WT;
	writew(wcr | wdt_mini_timeout_field(timeout), wdt->base + WCR);
	/* Above HW_TIMEOUT_MAX the watchdog core pings in between. */
	wdd->timeout = timeout;
	return 0;
}

static int wdt_mini_start(struct watchdog_device *wdd)
{
	struct wdt_mini *wdt = to_wdt_mini(wdd);
	u16 wcr = readw(wdt->base + WCR);

	if (!(wcr & WCR_WDE)) {
		wcr &= ~(WCR_WT | WCR_WDT);
		wcr |= wdt_mini_timeout_field(wdd->timeout) | WCR_WDA |
		       WCR_SRS | WCR_WDZST | WCR_WDE;
		if (wdt->ext_reset)
			wcr |= WCR_WDT;
		writew(wcr, wdt->base + WCR);
	}
	/* There is no way back: from now on somebody has to ping. */
	set_bit(WDOG_HW_RUNNING, &wdd->status);
	return wdt_mini_ping(wdd);
}

static int wdt_mini_set_pretimeout(struct watchdog_device *wdd,
				   unsigned int pretimeout)
{
	struct wdt_mini *wdt = to_wdt_mini(wdd);

	if (pretimeout * 2 > WICR_WICT)
		return -EINVAL;

	wdd->pretimeout = pretimeout;
	/* The hardware takes the first write only, so do not waste it on 0. */
	if (pretimeout)
		writew(WICR_WIE | FIELD_PREP(WICR_WICT, pretimeout * 2),
		       wdt->base + WICR);
	return 0;
}

static int wdt_mini_restart(struct watchdog_device *wdd, unsigned long action,
			    void *data)
{
	struct wdt_mini *wdt = to_wdt_mini(wdd);
	/* Assert exactly one of the two reset signals: a 0 asserts. */
	u16 wcr = WCR_WDE | (wdt->ext_reset ? WCR_SRS : WCR_WDA);

	/* Erratum ERR004346 of the i.MX6: the write must be repeated. */
	writew(wcr, wdt->base + WCR);
	writew(wcr, wdt->base + WCR);
	writew(wcr, wdt->base + WCR);
	mdelay(500);
	return 0;
}

static const struct watchdog_info wdt_mini_info = {
	.identity = "wdt-mini",
	.options = WDIOF_SETTIMEOUT | WDIOF_KEEPALIVEPING | WDIOF_MAGICCLOSE |
		   WDIOF_PRETIMEOUT,
};

/* No .stop: the hardware cannot do it. */
static const struct watchdog_ops wdt_mini_ops = {
	.owner = THIS_MODULE,
	.start = wdt_mini_start,
	.ping = wdt_mini_ping,
	.set_timeout = wdt_mini_set_timeout,
	.set_pretimeout = wdt_mini_set_pretimeout,
	.restart = wdt_mini_restart,
};

static irqreturn_t wdt_mini_irq(int irq, void *data)
{
	struct wdt_mini *wdt = data;
	u16 wicr = readw(wdt->base + WICR);

	if (!(wicr & WICR_WTIS))
		return IRQ_NONE;

	writew(wicr, wdt->base + WICR);
	watchdog_notify_pretimeout(&wdt->wdd);
	return IRQ_HANDLED;
}

static int wdt_mini_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct wdt_mini *wdt;
	struct clk *clk;
	int irq, ret;

	wdt = devm_kzalloc(dev, sizeof(*wdt), GFP_KERNEL);
	if (!wdt)
		return -ENOMEM;

	wdt->base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(wdt->base))
		return PTR_ERR(wdt->base);
	clk = devm_clk_get_enabled(dev, NULL);
	if (IS_ERR(clk))
		return PTR_ERR(clk);
	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return irq;
	wdt->ext_reset =
		of_property_read_bool(dev->of_node, "fsl,ext-reset-output");

	/* Or WDOG_B is asserted 16 s after reset. */
	writew(0, wdt->base + WMCR);

	wdt->wdd.parent = dev;
	wdt->wdd.info = &wdt_mini_info;
	wdt->wdd.ops = &wdt_mini_ops;
	wdt->wdd.min_timeout = 1;
	wdt->wdd.timeout = TIMEOUT_DEFAULT;
	wdt->wdd.max_hw_heartbeat_ms = HW_TIMEOUT_MAX * 1000;
	if (readw(wdt->base + WRSR) & WRSR_TOUT)
		wdt->wdd.bootstatus = WDIOF_CARDRESET;
	/* "timeout-sec" in the node overrides the default. */
	watchdog_init_timeout(&wdt->wdd, 0, dev);
	watchdog_set_restart_priority(&wdt->wdd, RESTART_PRIORITY);

	/* The boot loader may have started it already. */
	if (readw(wdt->base + WCR) & WCR_WDE) {
		wdt_mini_set_timeout(&wdt->wdd, wdt->wdd.timeout);
		set_bit(WDOG_HW_RUNNING, &wdt->wdd.status);
	}

	ret = devm_request_irq(dev, irq, wdt_mini_irq, 0, dev_name(dev), wdt);
	if (ret)
		return ret;

	return devm_watchdog_register_device(dev, &wdt->wdd);
}

static const struct of_device_id wdt_mini_of_match[] = {
	{ .compatible = "fsl,imx21-wdt" }, {}
};
MODULE_DEVICE_TABLE(of, wdt_mini_of_match);

static struct platform_driver wdt_mini_driver = {
	.probe = wdt_mini_probe,
	.driver = {
		.name = "wdt-mini",
		.of_match_table = wdt_mini_of_match,
		/* Unbinding would turn off the clock of a running watchdog. */
		.suppress_bind_attrs = true,
	},
};
module_platform_driver(wdt_mini_driver);

MODULE_DESCRIPTION("i.MX6UL watchdog");
MODULE_LICENSE("GPL");
