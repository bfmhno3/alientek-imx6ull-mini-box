// SPDX-License-Identifier: GPL-2.0
/* A Goodix GT911 touch controller as a multitouch input device */
#include <linux/bitfield.h>
#include <linux/bits.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/input.h>
#include <linux/input/mt.h>
#include <linux/input/touchscreen.h>
#include <linux/interrupt.h>
#include <linux/iopoll.h>
#include <linux/irq.h>
#include <linux/module.h>
#include <linux/regmap.h>
#include <linux/unaligned.h>

/* The registers have 16-bit addresses; multi-byte values are little-endian. */
#define GT911_REG_CONFIG 0x8047 /* the configuration starts here */
#define GT911_REG_ID 0x8140	/* "911" and a NUL */
#define GT911_REG_STATUS 0x814e
#define GT911_REG_POINTS 0x814f

/* Offsets into the configuration */
#define GT911_CFG_X_MAX 1   /* 16 bits: width in pixels */
#define GT911_CFG_Y_MAX 3   /* 16 bits: height in pixels */
#define GT911_CFG_SWITCH1 6 /* bits 1:0: interrupt trigger */
#define GT911_CFG_LEN 7	    /* as far as this driver reads */
#define GT911_CFG_TRIGGER GENMASK(1, 0)

#define GT911_STATUS_READY BIT(7) /* the points are valid */
#define GT911_STATUS_COUNT GENMASK(3, 0)

#define GT911_MAX_CONTACTS 5
/* One point: track id, x, y, size (16 bits each), one reserved byte */
#define GT911_POINT_SIZE 8

/* The address that the interrupt line selects when it is high during reset */
#define GT911_ADDR_INT_HIGH 0x14

struct gt911 {
	struct regmap *regmap;
	struct input_dev *input;
	struct touchscreen_properties prop;
};

/*
 * TODO(lab): the regmap configuration.
 */

/*
 * TODO(lab): the reset sequence that selects the chip's I2C address, and the
 * interrupt thread, which reports one frame of touches with multitouch
 * protocol B and hands the buffer back to the chip.
 */

static int gt911_probe(struct i2c_client *client)
{
	/*
	 * TODO(lab): get the GPIOs, reset the chip, check its ID, read the
	 * resolution and the trigger type from its configuration, register an
	 * input device named "gt911-mini" (the test looks for that) and request
	 * the interrupt.
	 */
	return 0;
}

static const struct of_device_id gt911_of_match[] = {
	{ .compatible = "goodix,gt911" }, {}
};
MODULE_DEVICE_TABLE(of, gt911_of_match);

static struct i2c_driver gt911_driver = {
	.driver = {
		.name = "gt911_mini",
		.of_match_table = gt911_of_match,
	},
	.probe = gt911_probe,
};
module_i2c_driver(gt911_driver);

MODULE_DESCRIPTION("Goodix GT911 touch controller");
MODULE_LICENSE("GPL");
