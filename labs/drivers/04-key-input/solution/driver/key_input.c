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

static void mini_key_report(struct mini_key *key)
{
	input_report_key(key->input, key->code,
			 gpiod_get_value_cansleep(key->gpio));
	input_sync(key->input);
}

static irqreturn_t mini_key_thread(int irq, void *data)
{
	struct mini_key *key = data;

	/*
	 * IRQF_ONESHOT keeps the line masked while this sleeps. The GPIO bank
	 * still latches an edge, so one that comes after the level was read
	 * runs this again.
	 */
	fsleep(key->debounce_ms * USEC_PER_MSEC);
	mini_key_report(key);
	return IRQ_HANDLED;
}

static int mini_key_open(struct input_dev *input)
{
	struct mini_key *key = input_get_drvdata(input);

	/*
	 * The key may have moved while nobody was listening. Report it before
	 * the interrupt is on, so that the thread cannot report a newer level
	 * first and be overruled by this one. An edge from here on is latched
	 * and runs the thread once the interrupt is enabled.
	 */
	mini_key_report(key);
	enable_irq(key->irq);
	return 0;
}

static void mini_key_close(struct input_dev *input)
{
	struct mini_key *key = input_get_drvdata(input);

	/* Waits for a thread that is still running. */
	disable_irq(key->irq);
}

static int mini_key_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mini_key *key;
	int ret;

	key = devm_kzalloc(dev, sizeof(*key), GFP_KERNEL);
	if (!key)
		return -ENOMEM;

	/* GPIO_ACTIVE_LOW in the device tree makes "1" mean "pressed". */
	key->gpio = devm_gpiod_get(dev, "key", GPIOD_IN);
	if (IS_ERR(key->gpio))
		return dev_err_probe(dev, PTR_ERR(key->gpio), "no key-gpios\n");

	ret = device_property_read_u32(dev, "linux,code", &key->code);
	if (ret)
		return dev_err_probe(dev, ret, "no linux,code\n");
	/* Optional: without it the level is read at once. */
	device_property_read_u32(dev, "debounce-interval", &key->debounce_ms);

	key->irq = gpiod_to_irq(key->gpio);
	if (key->irq < 0)
		return key->irq;

	key->input = devm_input_allocate_device(dev);
	if (!key->input)
		return -ENOMEM;
	key->input->name = KEY_NAME;
	key->input->id.bustype = BUS_HOST;
	key->input->open = mini_key_open;
	key->input->close = mini_key_close;
	input_set_capability(key->input, EV_KEY, key->code);
	input_set_drvdata(key->input, key);

	/*
	 * Requested before the input device is registered, because open() may
	 * be called from there; devm then frees it after the unregistration.
	 */
	ret = devm_request_threaded_irq(dev, key->irq, NULL, mini_key_thread,
					IRQF_TRIGGER_RISING |
						IRQF_TRIGGER_FALLING |
						IRQF_ONESHOT | IRQF_NO_AUTOEN,
					KEY_NAME, key);
	if (ret)
		return ret;

	return input_register_device(key->input);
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
