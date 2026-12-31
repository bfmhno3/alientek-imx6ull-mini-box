// SPDX-License-Identifier: GPL-2.0
/* The same LED, handed to the LED class */
#include <linux/device.h>
#include <linux/gpio/consumer.h>
#include <linux/leds.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/pinctrl/consumer.h>
#include <linux/platform_device.h>
#include <linux/pm.h>
#include <linux/property.h>

struct led_class_mini {
	struct led_classdev cdev;
	struct gpio_desc *gpio;
};

/* TODO(lab): the brightness_set callback. It must not sleep. */

static int led_class_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct led_class_mini *led;

	led = devm_kzalloc(dev, sizeof(*led), GFP_KERNEL);
	if (!led)
		return -ENOMEM;

	/*
	 * TODO(lab): get the GPIO with the LED off, fill in led->cdev and
	 * register it with devm_led_classdev_register_ext(), so that its name
	 * comes from the device tree node.
	 */
	return 0;
}

/* TODO(lab): suspend and resume: the pad's sleep and default states */

static const struct of_device_id led_class_of_match[] = {
	{ .compatible = "alientek,mini-led" }, {}
};
MODULE_DEVICE_TABLE(of, led_class_of_match);

static struct platform_driver led_class_driver = {
	.probe = led_class_probe,
	.driver = {
		.name = "led_class",
		.of_match_table = led_class_of_match,
	},
};
module_platform_driver(led_class_driver);

MODULE_DESCRIPTION("An LED of the LED class");
MODULE_LICENSE("GPL");
