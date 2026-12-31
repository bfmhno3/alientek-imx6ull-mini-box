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

/*
 * TODO(lab): the regmap configurations. Which registers does the chip change by
 * itself, and which may be answered from a cache? They are not all equally
 * wide.
 */

/*
 * TODO(lab): the hwmon side: temp1_input, temp1_max (T_HIGH) and temp1_max_hyst
 * (T_LOW), the last two writable.
 */

static int tmp105_probe(struct i2c_client *client)
{
	/*
	 * TODO(lab): set up the regmaps, select 12-bit conversions and register
	 * the hwmon device with the name "tmp105". Fail if no chip answers.
	 */
	return 0;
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
