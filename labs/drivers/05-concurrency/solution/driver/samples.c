// SPDX-License-Identifier: GPL-2.0
/* A timer produces records, any number of processes read them */
#include <linux/atomic.h>
#include <linux/fs.h>
#include <linux/jiffies.h>
#include <linux/kfifo.h>
#include <linux/kstrtox.h>
#include <linux/minmax.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/poll.h>
#include <linux/rcupdate.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/sysfs.h>
#include <linux/timer.h>
#include <linux/uaccess.h>
#include <linux/wait.h>

#include "samples.h"

#define SAMPLES_BATCH 64

static unsigned int period_ms = 10;
module_param(period_ms, uint, 0444);
MODULE_PARM_DESC(period_ms, "Time between two bursts of records");

/* Replaced as a whole, so that a reader never sees half of an update */
struct samples_config {
	struct rcu_head rcu;
	u32 gain;
	u32 offset;
};

struct samples {
	struct timer_list timer; /* runs while users is not zero */
	atomic_t users;
	struct mutex open_lock; /* starting and stopping the timer */

	spinlock_t lock; /* protects fifo, seq and dropped */
	DECLARE_KFIFO(fifo, struct sample, SAMPLES_FIFO);
	u32 seq;
	u32 dropped;

	wait_queue_head_t wait; /* readers waiting for records */
	struct mutex read_lock; /* one reader at a time uses batch */
	struct sample batch[SAMPLES_BATCH];

	struct mutex config_lock; /* writers of config */
	struct samples_config __rcu *config;
};

static struct samples samples;

/* Runs in softirq context: it must not sleep. */
static void samples_tick(struct timer_list *t)
{
	struct samples *s = timer_container_of(s, t, timer);
	const struct samples_config *config;
	struct sample sample;
	int i;

	/* Process context takes this lock with _bh, so no _bh here. */
	spin_lock(&s->lock);
	rcu_read_lock();
	for (i = 0; i < SAMPLES_BURST; i++) {
		config = rcu_dereference(s->config);
		sample.seq = s->seq++;
		sample.gain = config->gain;
		sample.offset = config->offset;
		sample.value = sample.seq * sample.gain + sample.offset;
		if (!kfifo_put(&s->fifo, sample))
			s->dropped++;
	}
	rcu_read_unlock();
	spin_unlock(&s->lock);

	wake_up_interruptible(&s->wait);
	mod_timer(&s->timer, jiffies + msecs_to_jiffies(period_ms));
}

static int samples_open(struct inode *inode, struct file *file)
{
	mutex_lock(&samples.open_lock);
	if (atomic_inc_return(&samples.users) == 1) {
		/* What is left from the last time is stale. */
		spin_lock_bh(&samples.lock);
		kfifo_reset(&samples.fifo);
		spin_unlock_bh(&samples.lock);
		mod_timer(&samples.timer,
			  jiffies + msecs_to_jiffies(period_ms));
	}
	mutex_unlock(&samples.open_lock);
	return stream_open(inode, file);
}

static int samples_release(struct inode *inode, struct file *file)
{
	/*
	 * Without the lock, an open() between the last decrement and the
	 * deletion would be left without a timer.
	 */
	if (atomic_dec_and_mutex_lock(&samples.users, &samples.open_lock)) {
		timer_delete_sync(&samples.timer);
		mutex_unlock(&samples.open_lock);
	}
	return 0;
}

static ssize_t samples_read(struct file *file, char __user *buf, size_t count,
			    loff_t *ppos)
{
	unsigned int n;
	ssize_t ret;

	if (count < sizeof(struct sample))
		return -EINVAL;
	count = min_t(size_t, count / sizeof(struct sample), SAMPLES_BATCH);

	for (;;) {
		if (mutex_lock_interruptible(&samples.read_lock))
			return -ERESTARTSYS;
		spin_lock_bh(&samples.lock);
		n = kfifo_out(&samples.fifo, samples.batch, count);
		spin_unlock_bh(&samples.lock);
		if (n)
			break;
		/* Never sleep for data with the mutex held. */
		mutex_unlock(&samples.read_lock);

		if (file->f_flags & O_NONBLOCK)
			return -EAGAIN;
		ret = wait_event_interruptible(samples.wait,
					       !kfifo_is_empty(&samples.fifo));
		if (ret)
			return ret;
		/* Another reader may be quicker: look again. */
	}

	/* copy_to_user() may sleep: the spinlock is not held here. */
	ret = n * sizeof(struct sample);
	if (copy_to_user(buf, samples.batch, ret))
		ret = -EFAULT;
	mutex_unlock(&samples.read_lock);
	return ret;
}

static __poll_t samples_poll(struct file *file, poll_table *wait)
{
	poll_wait(file, &samples.wait, wait);
	return kfifo_is_empty(&samples.fifo) ? 0 : EPOLLIN | EPOLLRDNORM;
}

static const struct file_operations samples_fops = {
	.owner = THIS_MODULE,
	.open = samples_open,
	.release = samples_release,
	.read = samples_read,
	.poll = samples_poll,
};

static ssize_t config_show(struct device *dev, struct device_attribute *attr,
			   char *buf)
{
	const struct samples_config *config;
	ssize_t ret;

	rcu_read_lock();
	config = rcu_dereference(samples.config);
	ret = sysfs_emit(buf, "%u %u\n", config->gain, config->offset);
	rcu_read_unlock();
	return ret;
}

static ssize_t config_store(struct device *dev, struct device_attribute *attr,
			    const char *buf, size_t count)
{
	struct samples_config *config, *old;
	u32 gain, offset;
	char rest;

	if (sscanf(buf, "%u %u %c", &gain, &offset, &rest) != 2)
		return -EINVAL;
	config = kmalloc(sizeof(*config), GFP_KERNEL);
	if (!config)
		return -ENOMEM;
	config->gain = gain;
	config->offset = offset;

	mutex_lock(&samples.config_lock);
	old = rcu_replace_pointer(samples.config, config,
				  lockdep_is_held(&samples.config_lock));
	mutex_unlock(&samples.config_lock);
	/* The timer may still be looking at the old one. */
	kfree_rcu(old, rcu);
	return count;
}
static DEVICE_ATTR_RW(config);

static ssize_t dropped_show(struct device *dev, struct device_attribute *attr,
			    char *buf)
{
	u32 dropped;

	spin_lock_bh(&samples.lock);
	dropped = samples.dropped;
	spin_unlock_bh(&samples.lock);
	return sysfs_emit(buf, "%u\n", dropped);
}
static DEVICE_ATTR_RO(dropped);

static struct attribute *samples_attrs[] = {
	&dev_attr_config.attr,
	&dev_attr_dropped.attr,
	NULL,
};
ATTRIBUTE_GROUPS(samples);

static struct miscdevice samples_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "samples",
	.fops = &samples_fops,
	.groups = samples_groups,
};

static int __init samples_init(void)
{
	struct samples_config *config;
	int ret;

	spin_lock_init(&samples.lock);
	mutex_init(&samples.open_lock);
	mutex_init(&samples.read_lock);
	mutex_init(&samples.config_lock);
	init_waitqueue_head(&samples.wait);
	INIT_KFIFO(samples.fifo);
	timer_setup(&samples.timer, samples_tick, 0);

	config = kzalloc(sizeof(*config), GFP_KERNEL);
	if (!config)
		return -ENOMEM;
	config->gain = 1;
	RCU_INIT_POINTER(samples.config, config);

	/* From here on the device can be opened: all of the above is ready. */
	ret = misc_register(&samples_misc);
	if (ret)
		kfree(config);
	return ret;
}
module_init(samples_init);

static void __exit samples_exit(void)
{
	/*
	 * An open file holds a reference to the module, so there is none left
	 * and the timer is stopped. This removes the sysfs files too.
	 */
	misc_deregister(&samples_misc);
	kfree(rcu_dereference_protected(samples.config, 1));
}
module_exit(samples_exit);

MODULE_DESCRIPTION("Records from a timer, read concurrently");
MODULE_LICENSE("GPL");
