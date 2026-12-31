// SPDX-License-Identifier: GPL-2.0
/*
 * Given by the lab: a number written to /sys/kernel/debug/crash/trigger runs
 * into one of five bugs. The functions are kept from being inlined or turned
 * into tail calls so that the backtraces are complete.
 */
#include <linux/bug.h>
#include <linux/debugfs.h>
#include <linux/err.h>
#include <linux/list.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

#define CHANNELS 4

struct sensor {
	char name[12];
	u32 flags;
	u32 samples;
	u32 minimum;
	u32 maximum;
	u32 threshold;
};

struct job {
	struct list_head node;
	u32 id;
	u32 cost;
};

struct channel {
	u32 id;
	u32 gain;
};

struct station {
	struct sensor *spare;
	void (*notify)(u32 value);
	struct list_head jobs;
	struct job first, second;
	struct channel channels[CHANNELS];
	u32 used, size;
};

static struct station *station;
static struct dentry *dir;

static inline void sensor_set_threshold(struct sensor *sensor, u32 value)
{
	sensor->threshold = value;
}

static noinline void station_calibrate(u32 value)
{
	sensor_set_threshold(READ_ONCE(station->spare), value);
	barrier();
}

static noinline void queue_drop(void)
{
	struct job *job = &station->first;
	struct job *next;

	list_del(&job->node);
	next = list_next_entry(job, node);
	WRITE_ONCE(station->used, next->cost);
}

static noinline void station_notify(u32 value)
{
	void (*notify)(u32 value) = READ_ONCE(station->notify);

	notify(value);
	barrier();
}

static noinline struct channel *channel_find(u32 id)
{
	unsigned int i;

	for (i = 0; i < CHANNELS; i++)
		if (READ_ONCE(station->channels[i].id) == id)
			return &station->channels[i];
	return ERR_PTR(-ENODEV);
}

static inline u32 channel_gain(const struct channel *channel)
{
	return READ_ONCE(channel->gain);
}

static noinline void channel_report(u32 id)
{
	WRITE_ONCE(station->used, channel_gain(channel_find(id)));
	barrier();
}

static noinline void account_charge(u32 amount)
{
	WRITE_ONCE(station->used, READ_ONCE(station->used) + amount);
	BUG_ON(READ_ONCE(station->used) > READ_ONCE(station->size));
}

static noinline void station_dispatch(unsigned int which)
{
	/* Not a constant, or the compiler makes clones such as .constprop.0 */
	u32 value = READ_ONCE(station->size);

	switch (which) {
	case 1:
		station_calibrate(value);
		break;
	case 2:
		queue_drop();
		break;
	case 3:
		station_notify(value);
		break;
	case 4:
		channel_report(value);
		break;
	case 5:
		account_charge(value + 1);
		break;
	}
	barrier();
}

static ssize_t trigger_write(struct file *file, const char __user *buf,
			     size_t count, loff_t *ppos)
{
	unsigned int which;
	int err;

	err = kstrtouint_from_user(buf, count, 0, &which);
	if (err)
		return err;
	if (which < 1 || which > 5)
		return -EINVAL;
	station_dispatch(which);
	return count;
}

static const struct file_operations trigger_fops = {
    .owner = THIS_MODULE,
    .write = trigger_write,
};

static int __init crash_init(void)
{
	unsigned int i;

	station = kzalloc(sizeof(*station), GFP_KERNEL);
	if (!station)
		return -ENOMEM;
	INIT_LIST_HEAD(&station->jobs);
	list_add_tail(&station->first.node, &station->jobs);
	list_add_tail(&station->second.node, &station->jobs);
	for (i = 0; i < CHANNELS; i++)
		station->channels[i].id = i;
	station->size = 1024;

	dir = debugfs_create_dir(KBUILD_MODNAME, NULL);
	debugfs_create_file("trigger", 0200, dir, NULL, &trigger_fops);
	return 0;
}
module_init(crash_init);

static void __exit crash_exit(void)
{
	debugfs_remove(dir);
	kfree(station);
}
module_exit(crash_exit);

MODULE_DESCRIPTION("Debug lab: five ways to crash");
MODULE_LICENSE("GPL");
