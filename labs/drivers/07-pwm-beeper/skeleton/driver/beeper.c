// SPDX-License-Identifier: GPL-2.0
/* A buzzer on a GPIO, as an input device that takes sound events */
#include <linux/gpio/consumer.h>
#include <linux/input.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/workqueue.h>

struct mini_beeper {
	struct gpio_desc *gpio;
	struct work_struct work;
	bool on; /* what the last event asked for */
};

/*
 * TODO(lab): the input device's event and close callbacks. Think about the
 * context that event is called in.
 */

static int mini_beeper_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mini_beeper *beeper;

	beeper = devm_kzalloc(dev, sizeof(*beeper), GFP_KERNEL);
	if (!beeper)
		return -ENOMEM;

	/*
	 * TODO(lab): get the GPIO, leaving the buzzer silent, and register an
	 * input device named "mini-beeper" with SND_BELL and SND_TONE.
	 */
	return 0;
}

static const struct of_device_id mini_beeper_of_match[] = {
	{ .compatible = "alientek,mini-beeper" }, {}
};
MODULE_DEVICE_TABLE(of, mini_beeper_of_match);

static struct platform_driver mini_beeper_driver = {
	.probe = mini_beeper_probe,
	.driver = {
		.name = "mini-beeper",
		.of_match_table = mini_beeper_of_match,
	},
};
module_platform_driver(mini_beeper_driver);

MODULE_DESCRIPTION("Buzzer on a GPIO");
MODULE_LICENSE("GPL");
