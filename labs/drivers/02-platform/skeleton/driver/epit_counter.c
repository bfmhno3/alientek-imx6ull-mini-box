// SPDX-License-Identifier: GPL-2.0
/* EPIT as a free-running counter, shared with other drivers through a regmap */
#include <linux/bitfield.h>
#include <linux/clk.h>
#include <linux/device.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/sysfs.h>

#include "epit.h"

struct epit_counter {
	struct regmap *map;
	struct clk *clk;
};

/*
 * TODO(lab): the regmap configuration, and the sysfs attributes count (the
 * counter register) and rate_hz (the frequency it counts at), as a group that
 * the driver core creates for you.
 */

static int epit_counter_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct epit_counter *counter;

	counter = devm_kzalloc(dev, sizeof(*counter), GFP_KERNEL);
	if (!counter)
		return -ENOMEM;

	/*
	 * TODO(lab): map the registers, get and enable the clock "per", make a
	 * regmap, and start the counter: high frequency clock, free-running,
	 * no interrupt.
	 */

	platform_set_drvdata(pdev, counter);
	return 0;
}

static void epit_counter_remove(struct platform_device *pdev)
{
	/* TODO(lab): stop the counter before its clock goes off */
}

static const struct of_device_id epit_counter_of_match[] = {
	{ .compatible = "alientek,epit-counter" }, {}
};
MODULE_DEVICE_TABLE(of, epit_counter_of_match);

static struct platform_driver epit_counter_driver = {
	.probe = epit_counter_probe,
	.remove = epit_counter_remove,
	.driver = {
		.name = "epit-counter",
		.of_match_table = epit_counter_of_match,
	},
};
module_platform_driver(epit_counter_driver);

MODULE_DESCRIPTION("i.MX6ULL EPIT as a free-running counter");
MODULE_LICENSE("GPL");
