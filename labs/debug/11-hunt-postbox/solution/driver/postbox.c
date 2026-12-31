// SPDX-License-Identifier: GPL-2.0
/*
 * /dev/postbox: messages are written into a queue and a work delivers them one
 * after the other. POSTBOX_FLUSH waits until all of them have arrived.
 */
#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/list.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/wait.h>
#include <linux/workqueue.h>

#include "postbox.h"

struct message {
	struct list_head node;
	size_t length;
	char text[POSTBOX_MESSAGE_MAX];
};

struct postbox {
	struct mutex lock; /* protects queue and the two counters */
	struct list_head queue;
	struct work_struct delivery;
	wait_queue_head_t idle; /* woken when the queue has drained */
	u32 posted, delivered;
};

static struct postbox box;

static struct message *postbox_next(void)
{
	struct message *message;

	mutex_lock(&box.lock);
	message = list_first_entry_or_null(&box.queue, struct message, node);
	mutex_unlock(&box.lock);
	return message;
}

static void postbox_deliver(struct work_struct *work)
{
	struct message *message;

	while ((message = postbox_next())) {
		/* The postman walks. */
		usleep_range(2000, 2500);
		pr_debug("delivered %zu bytes\n", message->length);

		mutex_lock(&box.lock);
		list_del(&message->node);
		box.delivered++;
		if (list_empty(&box.queue))
			wake_up_all(&box.idle);
		mutex_unlock(&box.lock);
		kfree(message);
	}
}

static ssize_t postbox_write(struct file *file, const char __user *buf,
			     size_t count, loff_t *ppos)
{
	struct message *message;

	if (!count || count > POSTBOX_MESSAGE_MAX)
		return -EMSGSIZE;
	message = kmalloc(sizeof(*message), GFP_KERNEL);
	if (!message)
		return -ENOMEM;
	if (copy_from_user(message->text, buf, count)) {
		kfree(message);
		return -EFAULT;
	}
	message->length = count;

	mutex_lock(&box.lock);
	list_add_tail(&message->node, &box.queue);
	box.posted++;
	mutex_unlock(&box.lock);
	schedule_work(&box.delivery);
	return count;
}

/*
 * The delivery needs the lock to take a message off the queue, so wait without
 * it. Under the lock, make sure that nothing was posted in the meantime.
 */
static int postbox_flush_queue(void)
{
	for (;;) {
		wait_event(box.idle, list_empty(&box.queue));
		mutex_lock(&box.lock);
		if (list_empty(&box.queue))
			break;
		mutex_unlock(&box.lock);
	}
	mutex_unlock(&box.lock);
	return 0;
}

static long postbox_ioctl(struct file *file, unsigned int cmd,
			  unsigned long arg)
{
	struct postbox_stats stats;

	switch (cmd) {
	case POSTBOX_FLUSH:
		return postbox_flush_queue();
	case POSTBOX_STATS:
		mutex_lock(&box.lock);
		stats.posted = box.posted;
		stats.delivered = box.delivered;
		mutex_unlock(&box.lock);
		if (copy_to_user((void __user *)arg, &stats, sizeof(stats)))
			return -EFAULT;
		return 0;
	default:
		return -ENOTTY;
	}
}

static const struct file_operations postbox_fops = {
	.owner = THIS_MODULE,
	.write = postbox_write,
	.unlocked_ioctl = postbox_ioctl,
};

static struct miscdevice postbox_device = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "postbox",
	.fops = &postbox_fops,
};

static int __init postbox_init(void)
{
	mutex_init(&box.lock);
	INIT_LIST_HEAD(&box.queue);
	INIT_WORK(&box.delivery, postbox_deliver);
	init_waitqueue_head(&box.idle);
	return misc_register(&postbox_device);
}
module_init(postbox_init);

static void __exit postbox_exit(void)
{
	struct message *message, *next;

	misc_deregister(&postbox_device);
	cancel_work_sync(&box.delivery);
	list_for_each_entry_safe(message, next, &box.queue, node)
		kfree(message);
}
module_exit(postbox_exit);

MODULE_DESCRIPTION("Debug lab: a postbox");
MODULE_LICENSE("GPL");
