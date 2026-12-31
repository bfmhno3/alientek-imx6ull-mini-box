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

static ssize_t ticks_per_ms_show(struct device *dev,
				 struct device_attribute *attr, char *buf)
{
	struct epit_rate *rate = dev_get_drvdata(dev);
	unsigned int first, last;
	ktime_t start;
	u64 ticks, ns;
	int ret;

	ret = regmap_read(rate->map, EPIT_CNR, &first);
	if (ret)
		return ret;
	start = ktime_get();
	msleep(100);
	ret = regmap_read(rate->map, EPIT_CNR, &last);
	if (ret)
		return ret;
	ns = ktime_to_ns(ktime_sub(ktime_get(), start));

	/* It counts down, and the 32-bit subtraction survives a wrap. */
	ticks = first - last;
	return sysfs_emit(buf, "%llu\n", div64_u64(ticks * NSEC_PER_MSEC, ns));
}
static DEVICE_ATTR_RO(ticks_per_ms);

static struct attribute *epit_rate_attrs[] = {
	&dev_attr_ticks_per_ms.attr,
	NULL,
};
ATTRIBUTE_GROUPS(epit_rate);

/*
 * Find the regmap of the counter that the node points to, and tie this device
 * to the counter's: the driver core then unbinds us before the counter's driver
 * goes, and the regmap with it.
 */
static struct regmap *epit_rate_get_regmap(struct device *dev)
{
	struct platform_device *supplier;
	struct device_link *link = NULL;
	struct regmap *map = NULL;
	struct device_node *np;

	np = of_parse_phandle(dev->of_node, "alientek,counter", 0);
	if (!np)
		return ERR_PTR(
			dev_err_probe(dev, -EINVAL, "no alientek,counter\n"));
	supplier = of_find_device_by_node(np);
	of_node_put(np);
	if (!supplier)
		return ERR_PTR(dev_err_probe(dev, -EPROBE_DEFER,
					     "no counter device yet\n"));

	/* The lock keeps its driver from coming or going until we are linked.
	 */
	device_lock(&supplier->dev);
	if (device_is_bound(&supplier->dev))
		map = dev_get_regmap(&supplier->dev, NULL);
	if (map)
		link = device_link_add(dev, &supplier->dev,
				       DL_FLAG_AUTOREMOVE_CONSUMER);
	device_unlock(&supplier->dev);
	/* The link holds its own reference. */
	platform_device_put(supplier);

	if (!map)
		return ERR_PTR(dev_err_probe(
			dev, -EPROBE_DEFER, "the counter has no driver yet\n"));
	if (!link)
		return ERR_PTR(dev_err_probe(dev, -EINVAL,
					     "cannot link to the counter\n"));
	return map;
}

static int epit_rate_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct epit_rate *rate;

	rate = devm_kzalloc(dev, sizeof(*rate), GFP_KERNEL);
	if (!rate)
		return -ENOMEM;

	rate->map = epit_rate_get_regmap(dev);
	if (IS_ERR(rate->map))
		return PTR_ERR(rate->map);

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
		.dev_groups = epit_rate_groups,
	},
};
module_platform_driver(epit_rate_driver);

MODULE_DESCRIPTION("Rate of an EPIT counter that another driver owns");
MODULE_LICENSE("GPL");
