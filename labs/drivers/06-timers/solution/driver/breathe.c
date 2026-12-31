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
	 * context. Each value is valid on its own, so no lock is needed.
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
	struct breathe *b = container_of(timer, struct breathe, timer);
	u32 period_ns, on_ns, duty;
	ktime_t now;

	if (b->on) {
		b->on = false;
		gpiod_set_value(b->gpio, 0);
		hrtimer_add_expires_ns(timer, b->off_ns);
		return HRTIMER_RESTART;
	}

	period_ns = READ_ONCE(b->period_us) * NSEC_PER_USEC;
	duty = READ_ONCE(b->duty);
	/* period_ns * duty / 100, without overflow or division */
	on_ns = period_ns / DUTY_MAX * duty;

	/*
	 * Expiry times are added to the previous ones, so that late interrupts
	 * do not stretch the period. More than a period behind, start over
	 * instead of firing back to back.
	 */
	now = hrtimer_cb_get_time(timer);
	if (ktime_to_ns(ktime_sub(now, hrtimer_get_expires(timer))) > period_ns)
		hrtimer_set_expires(timer, now);

	WRITE_ONCE(b->cycles, b->cycles + 1);
	gpiod_set_value(b->gpio, duty != 0);

	/* At 0 and at 100 percent there is no edge within the period. */
	if (duty == 0 || duty == DUTY_MAX) {
		hrtimer_add_expires_ns(timer, period_ns);
	} else {
		b->on = true;
		b->off_ns = period_ns - on_ns;
		hrtimer_add_expires_ns(timer, on_ns);
	}
	return HRTIMER_RESTART;
}

static int breathe_thread(void *data)
{
	struct breathe *b = data;
	int duty = READ_ONCE(b->duty);
	int step = RAMP_STEP;

	while (!kthread_should_stop()) {
		duty += step;
		if (duty >= DUTY_MAX || duty <= 0) {
			duty = clamp(duty, 0, DUTY_MAX);
			step = -step;
		}
		WRITE_ONCE(b->duty, duty);
		/* kthread_stop() wakes this sleep, msleep() would go on. */
		schedule_timeout_idle(msecs_to_jiffies(RAMP_INTERVAL_MS));
	}
	return 0;
}

/* The three below are called with b->lock held. */
static int breathe_set_breathing(struct breathe *b, bool breathe)
{
	struct task_struct *task;

	if (breathe && !b->task) {
		task = kthread_run(breathe_thread, b, "breathe");
		if (IS_ERR(task))
			return PTR_ERR(task);
		b->task = task;
	} else if (!breathe && b->task) {
		kthread_stop(b->task);
		b->task = NULL;
	}
	return 0;
}

static void breathe_start(struct breathe *b)
{
	if (hrtimer_active(&b->timer))
		return;
	b->on = false;
	hrtimer_start(&b->timer, 0, HRTIMER_MODE_REL);
}

static void breathe_stop(struct breathe *b)
{
	breathe_set_breathing(b, false);
	/* Returns when the callback is not running and will not run again. */
	hrtimer_cancel(&b->timer);
	gpiod_set_value(b->gpio, 0);
}

static void breathe_timeout(struct work_struct *work)
{
	struct breathe *b =
		container_of(to_delayed_work(work), struct breathe, timeout);

	mutex_lock(&b->lock);
	/*
	 * timeout_ms may have been written while this waited for the lock:
	 * then it is pending again, or the timeout is off.
	 */
	if (b->timeout_ms && !delayed_work_pending(&b->timeout))
		breathe_stop(b);
	mutex_unlock(&b->lock);
}

static ssize_t period_us_show(struct device *dev, struct device_attribute *attr,
			      char *buf)
{
	struct breathe *b = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%u\n", READ_ONCE(b->period_us));
}

static ssize_t period_us_store(struct device *dev,
			       struct device_attribute *attr, const char *buf,
			       size_t count)
{
	struct breathe *b = dev_get_drvdata(dev);
	unsigned int val;
	int ret;

	ret = kstrtouint(buf, 0, &val);
	if (ret)
		return ret;
	if (val < PERIOD_MIN_US || val > PERIOD_MAX_US)
		return -EINVAL;
	WRITE_ONCE(b->period_us, val);
	return count;
}
static DEVICE_ATTR_RW(period_us);

static ssize_t duty_show(struct device *dev, struct device_attribute *attr,
			 char *buf)
{
	struct breathe *b = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%u\n", READ_ONCE(b->duty));
}

static ssize_t duty_store(struct device *dev, struct device_attribute *attr,
			  const char *buf, size_t count)
{
	struct breathe *b = dev_get_drvdata(dev);
	unsigned int val;
	int ret;

	ret = kstrtouint(buf, 0, &val);
	if (ret)
		return ret;
	if (val > DUTY_MAX)
		return -EINVAL;
	WRITE_ONCE(b->duty, val);
	return count;
}
static DEVICE_ATTR_RW(duty);

static ssize_t breathe_show(struct device *dev, struct device_attribute *attr,
			    char *buf)
{
	struct breathe *b = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%d\n", !!READ_ONCE(b->task));
}

static ssize_t breathe_store(struct device *dev, struct device_attribute *attr,
			     const char *buf, size_t count)
{
	struct breathe *b = dev_get_drvdata(dev);
	bool val;
	int ret;

	ret = kstrtobool(buf, &val);
	if (ret)
		return ret;
	mutex_lock(&b->lock);
	ret = breathe_set_breathing(b, val);
	mutex_unlock(&b->lock);
	return ret ? ret : count;
}
static DEVICE_ATTR_RW(breathe);

static ssize_t timeout_ms_show(struct device *dev,
			       struct device_attribute *attr, char *buf)
{
	struct breathe *b = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%u\n", READ_ONCE(b->timeout_ms));
}

/* Writing starts the PWM again if it had timed out, and the countdown anew. */
static ssize_t timeout_ms_store(struct device *dev,
				struct device_attribute *attr, const char *buf,
				size_t count)
{
	struct breathe *b = dev_get_drvdata(dev);
	unsigned int val;
	int ret;

	ret = kstrtouint(buf, 0, &val);
	if (ret)
		return ret;

	mutex_lock(&b->lock);
	WRITE_ONCE(b->timeout_ms, val);
	breathe_start(b);
	if (val)
		mod_delayed_work(system_percpu_wq, &b->timeout,
				 msecs_to_jiffies(val));
	else
		cancel_delayed_work(&b->timeout);
	mutex_unlock(&b->lock);
	return count;
}
static DEVICE_ATTR_RW(timeout_ms);

static ssize_t cycles_show(struct device *dev, struct device_attribute *attr,
			   char *buf)
{
	struct breathe *b = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%lu\n", READ_ONCE(b->cycles));
}
static DEVICE_ATTR_RO(cycles);

static struct attribute *breathe_attrs[] = {
	&dev_attr_period_us.attr, &dev_attr_duty.attr,
	&dev_attr_breathe.attr,	  &dev_attr_timeout_ms.attr,
	&dev_attr_cycles.attr,	  NULL
};
ATTRIBUTE_GROUPS(breathe);

static int breathe_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct breathe *b;

	b = devm_kzalloc(dev, sizeof(*b), GFP_KERNEL);
	if (!b)
		return -ENOMEM;

	b->gpio = devm_gpiod_get(dev, "led", GPIOD_OUT_LOW);
	if (IS_ERR(b->gpio))
		return dev_err_probe(dev, PTR_ERR(b->gpio), "no LED GPIO\n");

	b->period_us = 1000;
	b->duty = 50;
	mutex_init(&b->lock);
	INIT_DELAYED_WORK(&b->timeout, breathe_timeout);
	hrtimer_setup(&b->timer, breathe_tick, CLOCK_MONOTONIC,
		      HRTIMER_MODE_REL);
	platform_set_drvdata(pdev, b);

	/* Nothing can fail from here on, so there is nothing to undo. */
	breathe_start(b);
	return 0;
}

/*
 * The attributes are gone by now, so nothing starts anything again. devres
 * frees b and the GPIO after this returns: nothing may still use them then.
 */
static void breathe_remove(struct platform_device *pdev)
{
	struct breathe *b = platform_get_drvdata(pdev);

	/* Not under the lock, which the work function takes. */
	cancel_delayed_work_sync(&b->timeout);
	mutex_lock(&b->lock);
	breathe_stop(b);
	mutex_unlock(&b->lock);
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
		.dev_groups = breathe_groups,
	},
};
module_platform_driver(breathe_driver);

MODULE_DESCRIPTION("A breathing LED on a software PWM");
MODULE_LICENSE("GPL");
