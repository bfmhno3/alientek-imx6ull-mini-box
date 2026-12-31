// SPDX-License-Identifier: GPL-2.0
/* Measure how fast another driver's EPIT counts, through its regmap */
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/ktime.h>
#include <linux/math64.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/sysfs.h>

#include "epit.h"

struct epit_rate {
	struct regmap *map; /* the counter's; valid while we are bound */
};

/*
 * TODO(lab): the sysfs attribute ticks_per_ms: read the counter twice with some
 * time between, and divide by the time that really passed.
 */

static int epit_rate_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct epit_rate *rate;

	rate = devm_kzalloc(dev, sizeof(*rate), GFP_KERNEL);
	if (!rate)
		return -ENOMEM;

	/*
	 * TODO(lab): follow alientek,counter to the counter's device and get
	 * its regmap. If that is not possible yet, ask to be probed again
	 * later. Make sure this driver is unbound before the counter's.
	 */

	platform_set_drvdata(pdev, rate);
	return 0;
}

static const struct of_device_id epit_rate_of_match[] = {
	{ .compatible = "alientek,epit-rate" }, {}
};
MODULE_DEVICE_TABLE(of, epit_rate_of_match);

static struct platform_driver epit_rate_driver = {
	.probe = epit_rate_probe,
	.driver = {
		.name = "epit-rate",
		.of_match_table = epit_rate_of_match,
	},
};
module_platform_driver(epit_rate_driver);

MODULE_DESCRIPTION("Rate of an EPIT counter that another driver owns");
MODULE_LICENSE("GPL");
