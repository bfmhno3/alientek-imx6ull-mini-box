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

/*
 * Triggers call this from timers and interrupts, so it must not sleep. The
 * SoC's GPIOs do not; an LED on an I2C expander would need
 * brightness_set_blocking.
 */
static void led_class_set(struct led_classdev *cdev,
			  enum led_brightness brightness)
{
	struct led_class_mini *led =
		container_of(cdev, struct led_class_mini, cdev);

	gpiod_set_value(led->gpio, brightness != LED_OFF);
}

static int led_class_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct led_init_data init_data = { .fwnode = dev_fwnode(dev) };
	struct led_class_mini *led;

	led = devm_kzalloc(dev, sizeof(*led), GFP_KERNEL);
	if (!led)
		return -ENOMEM;

	led->gpio = devm_gpiod_get(dev, "led", GPIOD_OUT_LOW);
	if (IS_ERR(led->gpio))
		return dev_err_probe(dev, PTR_ERR(led->gpio), "no LED GPIO\n");

	led->cdev.max_brightness = 1;
	led->cdev.brightness_set = led_class_set;
	/* The class switches the LED off for suspend and back on afterwards. */
	led->cdev.flags = LED_CORE_SUSPENDRESUME;

	/*
	 * The name comes from the node's color and function. Unregistering,
	 * which devres does before it frees the GPIO, switches the LED off.
	 */
	return devm_led_classdev_register_ext(dev, &led->cdev, &init_data);
}

/* The LED is a child of this device: it is suspended first and resumed last. */
static int led_class_suspend(struct device *dev)
{
	return pinctrl_pm_select_sleep_state(dev);
}

static int led_class_resume(struct device *dev)
{
	return pinctrl_pm_select_default_state(dev);
}

static DEFINE_SIMPLE_DEV_PM_OPS(led_class_pm_ops, led_class_suspend,
				led_class_resume);

static const struct of_device_id led_class_of_match[] = {
	{ .compatible = "alientek,mini-led" }, {}
};
MODULE_DEVICE_TABLE(of, led_class_of_match);

static struct platform_driver led_class_driver = {
	.probe = led_class_probe,
	.driver = {
		.name = "led_class",
		.of_match_table = led_class_of_match,
		.pm = pm_sleep_ptr(&led_class_pm_ops),
	},
};
module_platform_driver(led_class_driver);

MODULE_DESCRIPTION("An LED of the LED class");
MODULE_LICENSE("GPL");
