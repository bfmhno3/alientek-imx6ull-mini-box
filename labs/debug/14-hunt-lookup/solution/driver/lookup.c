// SPDX-License-Identifier: GPL-2.0
/*
 * /dev/lookup: a table that is read far more often than it is changed, so the
 * readers use RCU.
 */
#include <linux/atomic.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/rcupdate.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

#include "lookup.h"

struct entry {
	struct rcu_head rcu;
	u32 value;
};

static struct entry __rcu *table[LOOKUP_KEYS];
static DEFINE_MUTEX(lock); /* for those who change the table */
static atomic_t lookups, updates;

static u32 lookup_get(u32 key)
{
	u32 value;

	rcu_read_lock();
	value = rcu_dereference(table[key])->value;
	rcu_read_unlock();

	/* A reader takes no lock that a writer might hold for long. */
	atomic_inc(&lookups);
	return value;
}

static int lookup_update(u32 key, u32 value)
{
	struct entry *new, *old;

	new = kmalloc(sizeof(*new), GFP_KERNEL);
	if (!new)
		return -ENOMEM;
	new->value = value;

	mutex_lock(&lock);
	old = rcu_replace_pointer(table[key], new, lockdep_is_held(&lock));
	mutex_unlock(&lock);
	atomic_inc(&updates);
	/* Freed once no reader can see it any more, without waiting here. */
	kfree_rcu(old, rcu);
	return 0;
}

static void lookup_read_stats(struct lookup_stats *s)
{
	s->lookups = atomic_read(&lookups);
	s->updates = atomic_read(&updates);
}

static long lookup_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	void __user *user = (void __user *)arg;
	struct lookup_stats now;
	struct lookup_pair pair;

	if (cmd == LOOKUP_STATS) {
		lookup_read_stats(&now);
		return copy_to_user(user, &now, sizeof(now)) ? -EFAULT : 0;
	}
	if (cmd != LOOKUP_GET && cmd != LOOKUP_UPDATE)
		return -ENOTTY;
	if (copy_from_user(&pair, user, sizeof(pair)))
		return -EFAULT;
	if (pair.key >= LOOKUP_KEYS)
		return -EINVAL;
	if (cmd == LOOKUP_UPDATE)
		return lookup_update(pair.key, pair.value);
	pair.value = lookup_get(pair.key);
	return copy_to_user(user, &pair, sizeof(pair)) ? -EFAULT : 0;
}

static const struct file_operations lookup_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = lookup_ioctl,
};

static struct miscdevice lookup_device = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "lookup",
	.fops = &lookup_fops,
};

static void lookup_free(void)
{
	unsigned int i;

	for (i = 0; i < LOOKUP_KEYS; i++)
		kfree(rcu_dereference_protected(table[i], true));
}

static int __init lookup_init(void)
{
	unsigned int i;
	int err;

	for (i = 0; i < LOOKUP_KEYS; i++) {
		struct entry *entry = kzalloc(sizeof(*entry), GFP_KERNEL);

		if (!entry) {
			lookup_free();
			return -ENOMEM;
		}
		RCU_INIT_POINTER(table[i], entry);
	}
	err = misc_register(&lookup_device);
	if (err)
		lookup_free();
	return err;
}
module_init(lookup_init);

static void __exit lookup_exit(void)
{
	misc_deregister(&lookup_device);
	lookup_free();
}
module_exit(lookup_exit);

MODULE_DESCRIPTION("Debug lab: a table");
MODULE_LICENSE("GPL");
