// SPDX-License-Identifier: GPL-2.0
/*
 * /dev/recorder keeps the last thing that was written to it, in pages of its
 * own.
 */
#include <linux/fs.h>
#include <linux/gfp.h>
#include <linux/minmax.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/uaccess.h>

#include "recorder.h"

struct record {
	void *data;
	size_t length;
};

static DEFINE_MUTEX(lock); /* protects the record */
static struct record last;

static ssize_t recorder_write(struct file *file, const char __user *buf,
			      size_t count, loff_t *ppos)
{
	struct record record;
	ssize_t length;

	if (!count)
		return -EINVAL;
	/* One length for allocating, for keeping and for freeing */
	record.length = min_t(size_t, count, RECORDER_MAX);
	record.data = alloc_pages_exact(record.length, GFP_KERNEL);
	if (!record.data)
		return -ENOMEM;
	if (copy_from_user(record.data, buf, record.length)) {
		free_pages_exact(record.data, record.length);
		return -EFAULT;
	}

	mutex_lock(&lock);
	swap(last, record);
	length = last.length;
	mutex_unlock(&lock);
	if (record.data)
		free_pages_exact(record.data, record.length);
	return length;
}

static ssize_t recorder_read(struct file *file, char __user *buf, size_t count,
			     loff_t *ppos)
{
	ssize_t ret;

	mutex_lock(&lock);
	ret = simple_read_from_buffer(buf, count, ppos, last.data, last.length);
	mutex_unlock(&lock);
	return ret;
}

static const struct file_operations recorder_fops = {
	.owner = THIS_MODULE,
	.write = recorder_write,
	.read = recorder_read,
};

static struct miscdevice recorder_device = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "recorder",
	.fops = &recorder_fops,
};

static int __init recorder_init(void)
{
	return misc_register(&recorder_device);
}
module_init(recorder_init);

static void __exit recorder_exit(void)
{
	misc_deregister(&recorder_device);
	if (last.data)
		free_pages_exact(last.data, last.length);
}
module_exit(recorder_exit);

MODULE_DESCRIPTION("Debug lab: a recorder");
MODULE_LICENSE("GPL");
