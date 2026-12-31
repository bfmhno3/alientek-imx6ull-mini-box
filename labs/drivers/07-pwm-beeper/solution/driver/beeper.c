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

static void mini_beeper_work(struct work_struct *work)
{
	struct mini_beeper *beeper =
		container_of(work, struct mini_beeper, work);

	gpiod_set_value_cansleep(beeper->gpio, READ_ONCE(beeper->on));
}

/* Called with a spinlock held: the GPIO is set from the work item. */
static int mini_beeper_event(struct input_dev *input, unsigned int type,
			     unsigned int code, int value)
{
	struct mini_beeper *beeper = input_get_drvdata(input);

	if (type != EV_SND || (code != SND_BELL && code != SND_TONE) ||
	    value < 0)
		return -EINVAL;

	/* The value of SND_TONE is a frequency, which a GPIO cannot make. */
	WRITE_ONCE(beeper->on, value);
	schedule_work(&beeper->work);
	return 0;
}

/* The last user is gone, or the device is being removed. */
static void mini_beeper_close(struct input_dev *input)
{
	struct mini_beeper *beeper = input_get_drvdata(input);

	cancel_work_sync(&beeper->work);
	gpiod_set_value_cansleep(beeper->gpio, 0);
}

static int mini_beeper_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mini_beeper *beeper;
	struct input_dev *input;

	beeper = devm_kzalloc(dev, sizeof(*beeper), GFP_KERNEL);
	if (!beeper)
		return -ENOMEM;
	INIT_WORK(&beeper->work, mini_beeper_work);

	/* "Low" is the logical value: the buzzer starts silent. */
	beeper->gpio = devm_gpiod_get(dev, "beeper", GPIOD_OUT_LOW);
	if (IS_ERR(beeper->gpio))
		return dev_err_probe(dev, PTR_ERR(beeper->gpio), "no GPIO\n");

	input = devm_input_allocate_device(dev);
	if (!input)
		return -ENOMEM;
	input->name = "mini-beeper";
	input->id.bustype = BUS_HOST;
	input->event = mini_beeper_event;
	input->close = mini_beeper_close;
	input_set_capability(input, EV_SND, SND_BELL);
	input_set_capability(input, EV_SND, SND_TONE);
	input_set_drvdata(input, beeper);

	return input_register_device(input);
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
