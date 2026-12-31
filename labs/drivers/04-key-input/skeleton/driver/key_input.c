// SPDX-License-Identifier: GPL-2.0
/* A button on a GPIO as an input device */
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/input.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/property.h>

/* The name of the input device and of the interrupt */
#define KEY_NAME "mini-key"

struct mini_key {
	struct gpio_desc *gpio;
	struct input_dev *input;
	int irq;
	u32 code;
	u32 debounce_ms;
};

/*
 * TODO(lab): the interrupt thread, which waits for the contacts to settle and
 * reports the level, and the open() and close() of the input device, which turn
 * the interrupt on and off.
 */

static int mini_key_probe(struct platform_device *pdev)
{
	/*
	 * TODO(lab): get the GPIO and the properties, allocate the input
	 * device, request the interrupt and register the device. Name both
	 * KEY_NAME: the test looks for that.
	 */
	return 0;
}

static const struct of_device_id mini_key_of_match[] = {
	{ .compatible = "alientek,mini-key" }, {}
};
MODULE_DEVICE_TABLE(of, mini_key_of_match);

static struct platform_driver mini_key_driver = {
	.probe = mini_key_probe,
	.driver = {
		.name = "mini-key",
		.of_match_table = mini_key_of_match,
	},
};
module_platform_driver(mini_key_driver);

MODULE_DESCRIPTION("A button on a GPIO as an input device");
MODULE_LICENSE("GPL");
