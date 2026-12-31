// SPDX-License-Identifier: GPL-2.0
/* A TMP105 temperature sensor on I2C, read through hwmon */
#include <linux/bits.h>
#include <linux/hwmon.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/regmap.h>

#include "tmp105_conv.h"

#define TMP105_TEMP 0x00  /* 16 bits, read only */
#define TMP105_CONF 0x01  /* 8 bits */
#define TMP105_TLOW 0x02  /* 16 bits */
#define TMP105_THIGH 0x03 /* 16 bits */

#define TMP105_CONF_SD BIT(0)		 /* shut down */
#define TMP105_CONF_RES_12 GENMASK(6, 5) /* 12-bit conversions */

static bool tmp105_is_word(struct device *dev, unsigned int reg)
{
	return reg != TMP105_CONF;
}

/* The chip changes this one by itself: never answer from the cache */
static bool tmp105_is_volatile(struct device *dev, unsigned int reg)
{
	return reg == TMP105_TEMP;
}

/* A regmap has one width of values, so the chip needs two. */
static const struct regmap_config tmp105_words = {
	.name = "words",
	.reg_bits = 8,
	.val_bits = 16,
	.max_register = TMP105_THIGH,
	.readable_reg = tmp105_is_word,
	.volatile_reg = tmp105_is_volatile,
	.cache_type = REGCACHE_MAPLE,
};

static const struct regmap_config tmp105_bytes = {
	.name = "bytes",
	.reg_bits = 8,
	.val_bits = 8,
	.max_register = TMP105_CONF,
	.cache_type = REGCACHE_MAPLE,
};

static unsigned int tmp105_attr_reg(u32 attr)
{
	switch (attr) {
	case hwmon_temp_max:
		return TMP105_THIGH;
	case hwmon_temp_max_hyst:
		return TMP105_TLOW;
	default:
		return TMP105_TEMP;
	}
}

static umode_t tmp105_is_visible(const void *data, enum hwmon_sensor_types type,
				 u32 attr, int channel)
{
	return attr == hwmon_temp_input ? 0444 : 0644;
}

static int tmp105_read(struct device *dev, enum hwmon_sensor_types type,
		       u32 attr, int channel, long *val)
{
	struct regmap *words = dev_get_drvdata(dev);
	unsigned int raw;
	int ret;

	ret = regmap_read(words, tmp105_attr_reg(attr), &raw);
	if (ret)
		return ret;
	*val = tmp105_reg_to_mc(raw);
	return 0;
}

static int tmp105_write(struct device *dev, enum hwmon_sensor_types type,
			u32 attr, int channel, long val)
{
	struct regmap *words = dev_get_drvdata(dev);

	return regmap_write(words, tmp105_attr_reg(attr),
			    tmp105_mc_to_reg(val));
}

static const struct hwmon_ops tmp105_hwmon_ops = {
	.is_visible = tmp105_is_visible,
	.read = tmp105_read,
	.write = tmp105_write,
};

static const struct hwmon_channel_info *const tmp105_channels[] = {
	HWMON_CHANNEL_INFO(temp,
			   HWMON_T_INPUT | HWMON_T_MAX | HWMON_T_MAX_HYST),
	NULL
};

static const struct hwmon_chip_info tmp105_chip = {
	.ops = &tmp105_hwmon_ops,
	.info = tmp105_channels,
};

static int tmp105_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct regmap *words, *bytes;
	struct device *hwmon;
	int ret;

	words = devm_regmap_init_i2c(client, &tmp105_words);
	if (IS_ERR(words))
		return PTR_ERR(words);
	bytes = devm_regmap_init_i2c(client, &tmp105_bytes);
	if (IS_ERR(bytes))
		return PTR_ERR(bytes);

	/*
	 * The first transfer to the chip: it fails if nothing answers, and
	 * then no hwmon device must appear.
	 */
	ret = regmap_update_bits(bytes, TMP105_CONF,
				 TMP105_CONF_SD | TMP105_CONF_RES_12,
				 TMP105_CONF_RES_12);
	if (ret)
		return dev_err_probe(dev, ret, "cannot configure the chip\n");

	hwmon = devm_hwmon_device_register_with_info(dev, "tmp105", words,
						     &tmp105_chip, NULL);
	return PTR_ERR_OR_ZERO(hwmon);
}

static const struct of_device_id tmp105_of_match[] = {
	{ .compatible = "ti,tmp105" }, {}
};
MODULE_DEVICE_TABLE(of, tmp105_of_match);

/* For devices created by hand, through new_device in sysfs */
static const struct i2c_device_id tmp105_id[] = { { "tmp105" }, {} };
MODULE_DEVICE_TABLE(i2c, tmp105_id);

static struct i2c_driver tmp105_driver = {
	.driver = {
		.name = "tmp105_mini",
		.of_match_table = tmp105_of_match,
	},
	.probe = tmp105_probe,
	.id_table = tmp105_id,
};
module_i2c_driver(tmp105_driver);

MODULE_DESCRIPTION("TMP105 temperature sensor");
MODULE_LICENSE("GPL");
