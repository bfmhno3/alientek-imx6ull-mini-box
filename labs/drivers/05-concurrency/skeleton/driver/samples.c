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
	/*
	 * TODO(lab): put SAMPLES_BURST records into the FIFO, count those that
	 * do not fit, wake the readers and start the timer again.
	 */
}

static int samples_open(struct inode *inode, struct file *file)
{
	/* TODO(lab): the first user starts the timer */
	return stream_open(inode, file);
}

static ssize_t samples_read(struct file *file, char __user *buf, size_t count,
			    loff_t *ppos)
{
	/*
	 * TODO(lab): whole records only; wait for them unless O_NONBLOCK is
	 * set.
	 */
	return 0;
}

/*
 * TODO(lab): release (the last user stops the timer), poll, and the sysfs
 * attributes config and dropped.
 */

static const struct file_operations samples_fops = {
	.owner = THIS_MODULE,
	.open = samples_open,
	.read = samples_read,
};

static struct miscdevice samples_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "samples",
	.fops = &samples_fops,
};

static int __init samples_init(void)
{
	spin_lock_init(&samples.lock);
	mutex_init(&samples.open_lock);
	mutex_init(&samples.read_lock);
	mutex_init(&samples.config_lock);
	init_waitqueue_head(&samples.wait);
	INIT_KFIFO(samples.fifo);
	timer_setup(&samples.timer, samples_tick, 0);

	/* TODO(lab): the first config: gain 1, offset 0 */

	return misc_register(&samples_misc);
}
module_init(samples_init);

static void __exit samples_exit(void)
{
	misc_deregister(&samples_misc);
	/* TODO(lab): free the config */
}
module_exit(samples_exit);

MODULE_DESCRIPTION("Records from a timer, read concurrently");
MODULE_LICENSE("GPL");
