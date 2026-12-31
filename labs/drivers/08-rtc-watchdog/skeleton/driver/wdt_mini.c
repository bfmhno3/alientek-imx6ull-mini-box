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

struct wdt_mini {
	struct watchdog_device wdd;
	void __iomem *base;
	bool ext_reset; /* reset through WDOG_B, which the board wires up */
};

/*
 * TODO(lab): the watchdog_info, the watchdog_ops (start, ping, set_timeout,
 * set_pretimeout, restart) and the pretimeout interrupt handler.
 */

static int wdt_mini_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct wdt_mini *wdt;
	struct clk *clk;
	int irq;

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

	/*
	 * TODO(lab): fill in wdt->wdd, take over a watchdog that is running
	 * already, request the interrupt and register the watchdog device.
	 */
	return 0;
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
