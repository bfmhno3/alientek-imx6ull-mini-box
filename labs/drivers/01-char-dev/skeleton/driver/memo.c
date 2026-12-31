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

/*
 * TODO(lab): the file operations: open (O_TRUNC), read, write, llseek and
 * unlocked_ioctl. memo.h says what the ioctls are.
 */

static int __init memo_init(void)
{
	/* TODO(lab): refuse a size that makes no sense */

	mutex_init(&memo.lock);
	memo.data = kvzalloc(size, GFP_KERNEL);
	if (!memo.data)
		return -ENOMEM;

	/*
	 * TODO(lab): get a device number, add a cdev for it, and create a class
	 * and a device so that /dev/memo appears. Undo what was done if a step
	 * fails.
	 */
	return 0;
}
module_init(memo_init);

static void __exit memo_exit(void)
{
	/* TODO(lab): undo memo_init(), in reverse order */
	kvfree(memo.data);
}
module_exit(memo_exit);

MODULE_DESCRIPTION("A buffer behind a character device");
MODULE_LICENSE("GPL");
