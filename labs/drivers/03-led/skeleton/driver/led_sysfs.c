// SPDX-License-Identifier: GPL-2.0
/* An LED with a sysfs attribute of its own */
#include <linux/device.h>
#include <linux/gpio/consumer.h>
#include <linux/kstrtox.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/pinctrl/consumer.h>
#include <linux/platform_device.h>
#include <linux/pm.h>
#include <linux/sysfs.h>

struct led_sysfs {
	struct gpio_desc *gpio;
	struct mutex lock; /* keeps the pin and "on" in step */
	bool on;
};

/*
 * TODO(lab): the attribute "on": show and store (kstrtobool), DEVICE_ATTR_RW
 * and ATTRIBUTE_GROUPS. Give the groups to the driver below as dev_groups.
 */

static int led_sysfs_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct led_sysfs *led;

	led = devm_kzalloc(dev, sizeof(*led), GFP_KERNEL);
	if (!led)
		return -ENOMEM;

	/* TODO(lab): initialise the mutex and get the GPIO with the LED off */

	platform_set_drvdata(pdev, led);
	return 0;
}

/*
 * TODO(lab): remove() must leave the LED off. For suspend and resume, switch
 * the LED off and the pad to its sleep state, and back.
 */

static const struct of_device_id led_sysfs_of_match[] = {
	{ .compatible = "alientek,mini-led" }, {}
};
MODULE_DEVICE_TABLE(of, led_sysfs_of_match);

static struct platform_driver led_sysfs_driver = {
	.probe = led_sysfs_probe,
	.driver = {
		.name = "led_sysfs",
		.of_match_table = led_sysfs_of_match,
	},
};
module_platform_driver(led_sysfs_driver);

MODULE_DESCRIPTION("An LED behind a sysfs attribute");
MODULE_LICENSE("GPL");
