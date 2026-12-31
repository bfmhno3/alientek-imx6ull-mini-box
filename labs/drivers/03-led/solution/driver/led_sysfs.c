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

static ssize_t on_show(struct device *dev, struct device_attribute *attr,
		       char *buf)
{
	struct led_sysfs *led = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%d\n", led->on);
}

static ssize_t on_store(struct device *dev, struct device_attribute *attr,
			const char *buf, size_t count)
{
	struct led_sysfs *led = dev_get_drvdata(dev);
	bool on;
	int ret;

	ret = kstrtobool(buf, &on);
	if (ret)
		return ret;

	mutex_lock(&led->lock);
	led->on = on;
	/* The logical level: the GPIO library knows that 1 is low here. */
	gpiod_set_value_cansleep(led->gpio, on);
	mutex_unlock(&led->lock);
	return count;
}
static DEVICE_ATTR_RW(on);

static struct attribute *led_sysfs_attrs[] = {
	&dev_attr_on.attr,
	NULL,
};
ATTRIBUTE_GROUPS(led_sysfs);

static int led_sysfs_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct led_sysfs *led;
	int ret;

	led = devm_kzalloc(dev, sizeof(*led), GFP_KERNEL);
	if (!led)
		return -ENOMEM;

	ret = devm_mutex_init(dev, &led->lock);
	if (ret)
		return ret;

	led->gpio = devm_gpiod_get(dev, "led", GPIOD_OUT_LOW);
	if (IS_ERR(led->gpio))
		return dev_err_probe(dev, PTR_ERR(led->gpio), "no LED GPIO\n");

	platform_set_drvdata(pdev, led);
	return 0;
}

static void led_sysfs_remove(struct platform_device *pdev)
{
	struct led_sysfs *led = platform_get_drvdata(pdev);

	gpiod_set_value_cansleep(led->gpio, 0);
}

static int led_sysfs_suspend(struct device *dev)
{
	struct led_sysfs *led = dev_get_drvdata(dev);

	gpiod_set_value_cansleep(led->gpio, 0);
	return pinctrl_pm_select_sleep_state(dev);
}

static int led_sysfs_resume(struct device *dev)
{
	struct led_sysfs *led = dev_get_drvdata(dev);
	int ret;

	ret = pinctrl_pm_select_default_state(dev);
	if (ret)
		return ret;
	gpiod_set_value_cansleep(led->gpio, led->on);
	return 0;
}

static DEFINE_SIMPLE_DEV_PM_OPS(led_sysfs_pm_ops, led_sysfs_suspend,
				led_sysfs_resume);

static const struct of_device_id led_sysfs_of_match[] = {
	{ .compatible = "alientek,mini-led" }, {}
};
MODULE_DEVICE_TABLE(of, led_sysfs_of_match);

static struct platform_driver led_sysfs_driver = {
	.probe = led_sysfs_probe,
	.remove = led_sysfs_remove,
	.driver = {
		.name = "led_sysfs",
		.of_match_table = led_sysfs_of_match,
		.dev_groups = led_sysfs_groups,
		.pm = pm_sleep_ptr(&led_sysfs_pm_ops),
	},
};
module_platform_driver(led_sysfs_driver);

MODULE_DESCRIPTION("An LED behind a sysfs attribute");
MODULE_LICENSE("GPL");
