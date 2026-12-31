// SPDX-License-Identifier: GPL-2.0
/*
 * Given by the lab: /dev/slowdev0 and /dev/slowdev1. A read is usually quick,
 * but some reads of one of the two take much longer.
 * /sys/kernel/debug/slowdev/stats has the true numbers.
 */
#include <linux/cdev.h>
#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/module.h>
#include <linux/seq_file.h>
#include <linux/uaccess.h>

#define MINORS 2

static atomic_t reads[MINORS], slow[MINORS];
static dev_t devices;
static struct cdev cdev;
static const struct class slowdev_class = { .name = "slowdev" };
static struct dentry *dir;

static noinline ssize_t slowdev_read(struct file *file, char __user *buf,
				     size_t count, loff_t *ppos)
{
	unsigned int minor = iminor(file_inode(file));
	unsigned int n = atomic_inc_return(&reads[minor]);
	char byte = '0' + minor;

	if (minor == 1 && n % 8 == 0) {
		atomic_inc(&slow[minor]);
		mdelay(100);
	} else {
		udelay(20);
	}
	if (!count)
		return 0;
	return put_user(byte, buf) ? -EFAULT : 1;
}

static const struct file_operations slowdev_fops = {
	.owner = THIS_MODULE,
	.read = slowdev_read,
};

static int stats_show(struct seq_file *m, void *unused)
{
	int i;

	for (i = 0; i < MINORS; i++)
		seq_printf(m, "minor=%d reads=%d slow=%d\n", i,
			   atomic_read(&reads[i]), atomic_read(&slow[i]));
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(stats);

static void slowdev_remove(int made)
{
	while (made--)
		device_destroy(&slowdev_class, MKDEV(MAJOR(devices), made));
}

static int __init slowdev_init(void)
{
	int err, i;

	err = alloc_chrdev_region(&devices, 0, MINORS, "slowdev");
	if (err)
		return err;
	cdev_init(&cdev, &slowdev_fops);
	cdev.owner = THIS_MODULE;
	err = cdev_add(&cdev, devices, MINORS);
	if (err)
		goto region;
	err = class_register(&slowdev_class);
	if (err)
		goto cdev;
	for (i = 0; i < MINORS; i++) {
		struct device *dev;

		dev = device_create(&slowdev_class, NULL,
				    MKDEV(MAJOR(devices), i), NULL, "slowdev%d",
				    i);
		if (IS_ERR(dev)) {
			err = PTR_ERR(dev);
			goto devices;
		}
	}
	dir = debugfs_create_dir(KBUILD_MODNAME, NULL);
	debugfs_create_file("stats", 0444, dir, NULL, &stats_fops);
	return 0;

devices:
	slowdev_remove(i);
	class_unregister(&slowdev_class);
cdev:
	cdev_del(&cdev);
region:
	unregister_chrdev_region(devices, MINORS);
	return err;
}
module_init(slowdev_init);

static void __exit slowdev_exit(void)
{
	debugfs_remove(dir);
	slowdev_remove(MINORS);
	class_unregister(&slowdev_class);
	cdev_del(&cdev);
	unregister_chrdev_region(devices, MINORS);
}
module_exit(slowdev_exit);

MODULE_DESCRIPTION("Debug lab: reads that are sometimes slow");
MODULE_LICENSE("GPL");
