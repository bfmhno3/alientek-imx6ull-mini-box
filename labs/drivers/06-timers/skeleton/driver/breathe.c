// SPDX-License-Identifier: GPL-2.0
/* PWM in software: an hrtimer toggles the LED, a thread makes it breathe */
#include <linux/device.h>
#include <linux/err.h>
#include <linux/gpio/consumer.h>
#include <linux/hrtimer.h>
#include <linux/jiffies.h>
#include <linux/kstrtox.h>
#include <linux/kthread.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/sched.h>
#include <linux/sysfs.h>
#include <linux/workqueue.h>

#define PERIOD_MIN_US 100
#define PERIOD_MAX_US 100000
#define DUTY_MAX 100
#define RAMP_STEP 2 /* percent */
#define RAMP_INTERVAL_MS 20

struct breathe {
	struct gpio_desc *gpio;

	/*
	 * Written by sysfs and by the thread, read by the timer in interrupt
	 * context.
	 */
	unsigned int period_us;
	unsigned int duty;
	unsigned long cycles; /* periods begun; only the timer writes it */

	struct hrtimer timer;
	bool on;    /* in the lit part of a period; the timer's own */
	u32 off_ns; /* rest of that period */

	struct mutex lock; /* protects task and timeout_ms, and start/stop */
	struct task_struct *task; /* the breathing thread, or NULL */
	struct delayed_work timeout;
	unsigned int timeout_ms;
};

static enum hrtimer_restart breathe_tick(struct hrtimer *timer)
{
	/*
	 * TODO(lab): one edge of the PWM. Set the pin, move the expiry time on
	 * and ask to be restarted. This runs in interrupt context.
	 */
	return HRTIMER_NORESTART;
}

/*
 * TODO(lab): the thread that ramps the duty cycle up and down until it is told
 * to stop, and functions that start and stop it, the timer and everything.
 */

static void breathe_timeout(struct work_struct *work)
{
	/* TODO(lab): the time is up: stop everything */
}

/*
 * TODO(lab): the attributes period_us, duty, breathe, timeout_ms and the
 * read-only cycles, and hand them to the driver with dev_groups.
 */

static int breathe_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct breathe *b;

	b = devm_kzalloc(dev, sizeof(*b), GFP_KERNEL);
	if (!b)
		return -ENOMEM;

	b->period_us = 1000;
	b->duty = 50;
	mutex_init(&b->lock);
	INIT_DELAYED_WORK(&b->timeout, breathe_timeout);
	hrtimer_setup(&b->timer, breathe_tick, CLOCK_MONOTONIC,
		      HRTIMER_MODE_REL);
	platform_set_drvdata(pdev, b);

	/* TODO(lab): get the GPIO with the LED off and start the PWM */
	return 0;
}

static void breathe_remove(struct platform_device *pdev)
{
	/*
	 * TODO(lab): make sure that nothing runs or will run that uses the
	 * device's data: the delayed work, the thread and the timer. Leave the
	 * LED off.
	 */
}

static const struct of_device_id breathe_of_match[] = {
	{ .compatible = "alientek,mini-breathe" }, {}
};
MODULE_DEVICE_TABLE(of, breathe_of_match);

static struct platform_driver breathe_driver = {
	.probe = breathe_probe,
	.remove = breathe_remove,
	.driver = {
		.name = "breathe",
		.of_match_table = breathe_of_match,
	},
};
module_platform_driver(breathe_driver);

MODULE_DESCRIPTION("A breathing LED on a software PWM");
MODULE_LICENSE("GPL");
