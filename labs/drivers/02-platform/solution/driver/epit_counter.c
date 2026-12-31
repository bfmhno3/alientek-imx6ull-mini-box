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

static const struct regmap_config epit_counter_regmap_config = {
	.reg_bits = 32,
	.val_bits = 32,
	.reg_stride = 4,
	.max_register = EPIT_CNR,
};

static ssize_t count_show(struct device *dev, struct device_attribute *attr,
			  char *buf)
{
	struct epit_counter *counter = dev_get_drvdata(dev);
	unsigned int count;
	int ret;

	ret = regmap_read(counter->map, EPIT_CNR, &count);
	if (ret)
		return ret;
	return sysfs_emit(buf, "%u\n", count);
}
static DEVICE_ATTR_RO(count);

static ssize_t rate_hz_show(struct device *dev, struct device_attribute *attr,
			    char *buf)
{
	struct epit_counter *counter = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%lu\n", clk_get_rate(counter->clk));
}
static DEVICE_ATTR_RO(rate_hz);

static struct attribute *epit_counter_attrs[] = {
	&dev_attr_count.attr,
	&dev_attr_rate_hz.attr,
	NULL,
};
ATTRIBUTE_GROUPS(epit_counter);

/* Free-running from the high frequency clock, no prescaler, no interrupt */
static int epit_counter_start(struct epit_counter *counter)
{
	u32 cr = FIELD_PREP(EPIT_CR_CLKSRC, EPIT_CR_CLKSRC_HIGHFREQ) |
		 EPIT_CR_WAITEN | EPIT_CR_ENMOD;
	int ret;

	/* Whatever ran before us may have left it enabled. */
	ret = regmap_write(counter->map, EPIT_CR, 0);
	if (ret)
		return ret;
	ret = regmap_write(counter->map, EPIT_CR, cr);
	if (ret)
		return ret;
	ret = regmap_write(counter->map, EPIT_SR, EPIT_SR_OCIF);
	if (ret)
		return ret;
	/* Enable last, once the clock source and the mode are set. */
	return regmap_write(counter->map, EPIT_CR, cr | EPIT_CR_EN);
}

static int epit_counter_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct epit_counter *counter;
	void __iomem *base;
	int ret;

	counter = devm_kzalloc(dev, sizeof(*counter), GFP_KERNEL);
	if (!counter)
		return -ENOMEM;

	base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(base))
		return PTR_ERR(base);

	counter->clk = devm_clk_get_enabled(dev, "per");
	if (IS_ERR(counter->clk))
		return dev_err_probe(dev, PTR_ERR(counter->clk), "no clock\n");

	counter->map =
		devm_regmap_init_mmio(dev, base, &epit_counter_regmap_config);
	if (IS_ERR(counter->map))
		return PTR_ERR(counter->map);

	ret = epit_counter_start(counter);
	if (ret)
		return ret;

	platform_set_drvdata(pdev, counter);
	return 0;
}

static void epit_counter_remove(struct platform_device *pdev)
{
	struct epit_counter *counter = platform_get_drvdata(pdev);

	/* Stop the counter before devres turns its clock off. */
	regmap_write(counter->map, EPIT_CR, 0);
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
		.dev_groups = epit_counter_groups,
	},
};
module_platform_driver(epit_counter_driver);

MODULE_DESCRIPTION("i.MX6ULL EPIT as a free-running counter");
MODULE_LICENSE("GPL");
