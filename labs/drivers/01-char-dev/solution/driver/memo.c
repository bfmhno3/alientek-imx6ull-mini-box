// SPDX-License-Identifier: GPL-2.0
/* A character device that keeps what is written to it */
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/minmax.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

#include "memo.h"

#define MEMO_MAX_SIZE 65536

static unsigned int size = 4096;
module_param(size, uint, 0444);
MODULE_PARM_DESC(size, "Bytes the buffer holds, up to 65536");

struct memo {
	struct mutex lock; /* protects data and used */
	char *data;
	size_t used;
	dev_t devt;
	struct cdev cdev;
	struct class *class;
};

static struct memo memo;

static void memo_clear(void)
{
	mutex_lock(&memo.lock);
	memo.used = 0;
	mutex_unlock(&memo.lock);
}

static int memo_open(struct inode *inode, struct file *file)
{
	if ((file->f_mode & FMODE_WRITE) && (file->f_flags & O_TRUNC))
		memo_clear();
	return 0;
}

static ssize_t memo_read(struct file *file, char __user *buf, size_t count,
			 loff_t *ppos)
{
	ssize_t ret;

	mutex_lock(&memo.lock);
	ret = simple_read_from_buffer(buf, count, ppos, memo.data, memo.used);
	mutex_unlock(&memo.lock);
	return ret;
}

static ssize_t memo_write(struct file *file, const char __user *buf,
			  size_t count, loff_t *ppos)
{
	ssize_t ret = -ENOSPC;
	size_t pos;

	mutex_lock(&memo.lock);
	if (*ppos >= size)
		goto out;
	pos = *ppos;
	count = min(count, size - pos);
	/* What a seek skipped must not show what was there before. */
	if (pos > memo.used)
		memset(memo.data + memo.used, 0, pos - memo.used);
	if (copy_from_user(memo.data + pos, buf, count)) {
		ret = -EFAULT;
		goto out;
	}
	*ppos = pos + count;
	memo.used = max(memo.used, pos + count);
	ret = count;
out:
	mutex_unlock(&memo.lock);
	return ret;
}

static loff_t memo_llseek(struct file *file, loff_t offset, int whence)
{
	loff_t ret;

	mutex_lock(&memo.lock);
	ret = generic_file_llseek_size(file, offset, whence, size, memo.used);
	mutex_unlock(&memo.lock);
	return ret;
}

static long memo_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct memo_info info = { .size = size };

	switch (cmd) {
	case MEMO_IOC_CLEAR:
		memo_clear();
		return 0;
	case MEMO_IOC_GET_INFO:
		mutex_lock(&memo.lock);
		info.used = memo.used;
		mutex_unlock(&memo.lock);
		if (copy_to_user((void __user *)arg, &info, sizeof(info)))
			return -EFAULT;
		return 0;
	default:
		return -ENOTTY;
	}
}

static const struct file_operations memo_fops = {
	.owner = THIS_MODULE,
	.open = memo_open,
	.read = memo_read,
	.write = memo_write,
	.llseek = memo_llseek,
	.unlocked_ioctl = memo_ioctl,
	.compat_ioctl = compat_ptr_ioctl,
};

static int __init memo_init(void)
{
	struct device *dev;
	int ret;

	if (!size || size > MEMO_MAX_SIZE)
		return -EINVAL;

	mutex_init(&memo.lock);
	memo.data = kvzalloc(size, GFP_KERNEL);
	if (!memo.data)
		return -ENOMEM;

	ret = alloc_chrdev_region(&memo.devt, 0, 1, "memo");
	if (ret)
		goto err_data;

	cdev_init(&memo.cdev, &memo_fops);
	memo.cdev.owner = THIS_MODULE;
	ret = cdev_add(&memo.cdev, memo.devt, 1);
	if (ret)
		goto err_region;

	memo.class = class_create("memo");
	if (IS_ERR(memo.class)) {
		ret = PTR_ERR(memo.class);
		goto err_cdev;
	}

	/* This is what makes devtmpfs create /dev/memo. */
	dev = device_create(memo.class, NULL, memo.devt, NULL, "memo");
	if (IS_ERR(dev)) {
		ret = PTR_ERR(dev);
		goto err_class;
	}
	return 0;

err_class:
	class_destroy(memo.class);
err_cdev:
	cdev_del(&memo.cdev);
err_region:
	unregister_chrdev_region(memo.devt, 1);
err_data:
	kvfree(memo.data);
	return ret;
}
module_init(memo_init);

static void __exit memo_exit(void)
{
	device_destroy(memo.class, memo.devt);
	class_destroy(memo.class);
	cdev_del(&memo.cdev);
	unregister_chrdev_region(memo.devt, 1);
	kvfree(memo.data);
}
module_exit(memo_exit);

MODULE_DESCRIPTION("A buffer behind a character device");
MODULE_LICENSE("GPL");
