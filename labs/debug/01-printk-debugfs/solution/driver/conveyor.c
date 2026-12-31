// SPDX-License-Identifier: GPL-2.0
/*
 * A conveyor belt: a delayed work takes an item off the head of a ring every
 * period_ms milliseconds and puts a new one at its tail. debugfs shows what
 * goes on.
 */
#include <linux/debugfs.h>
#include <linux/jiffies.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/seq_file.h>
#include <linux/workqueue.h>

#define SLOTS 16
#define ITEMS 12
#define PERIOD_MIN 10
#define PERIOD_MAX 10000

static unsigned int period_ms = 100;
module_param(period_ms, uint, 0444);
MODULE_PARM_DESC(period_ms, "Time between two moves, 10 to 10000 ms");

struct conveyor {
	struct mutex lock; /* protects the ring and the counter */
	struct delayed_work work;
	struct dentry *dir;
	unsigned int slot[SLOTS];
	unsigned int head, tail;
	unsigned int next_item;
	u64 moved;
};

static struct conveyor conveyor;

static void conveyor_load(void)
{
	conveyor.slot[conveyor.tail] = conveyor.next_item++;
	conveyor.tail = (conveyor.tail + 1) % SLOTS;
}

static void conveyor_move(struct work_struct *work)
{
	mutex_lock(&conveyor.lock);
	pr_debug("moved item %u from slot %u\n", conveyor.slot[conveyor.head],
		 conveyor.head);
	conveyor.head = (conveyor.head + 1) % SLOTS;
	conveyor.moved++;
	conveyor_load();
	mutex_unlock(&conveyor.lock);

	schedule_delayed_work(&conveyor.work,
			      msecs_to_jiffies(READ_ONCE(period_ms)));
}

static int state_show(struct seq_file *s, void *unused)
{
	mutex_lock(&conveyor.lock);
	seq_printf(s, "head=%u tail=%u moved=%llu\n", conveyor.head,
		   conveyor.tail, conveyor.moved);
	mutex_unlock(&conveyor.lock);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(state);

static int items_show(struct seq_file *s, void *unused)
{
	unsigned int i;

	mutex_lock(&conveyor.lock);
	for (i = conveyor.head; i != conveyor.tail; i = (i + 1) % SLOTS)
		seq_printf(s, "slot %u item %u\n", i, conveyor.slot[i]);
	mutex_unlock(&conveyor.lock);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(items);

static int period_get(void *data, u64 *val)
{
	*val = READ_ONCE(period_ms);
	return 0;
}

static int period_set(void *data, u64 val)
{
	if (val < PERIOD_MIN || val > PERIOD_MAX)
		return -EINVAL;
	WRITE_ONCE(period_ms, val);
	/* The next move is one new period from now, not after the old one. */
	mod_delayed_work(system_wq, &conveyor.work, msecs_to_jiffies(val));
	return 0;
}
DEFINE_DEBUGFS_ATTRIBUTE(period_fops, period_get, period_set, "%llu\n");

static int __init conveyor_init(void)
{
	unsigned int i;

	if (period_ms < PERIOD_MIN || period_ms > PERIOD_MAX)
		return -EINVAL;
	mutex_init(&conveyor.lock);
	INIT_DELAYED_WORK(&conveyor.work, conveyor_move);
	for (i = 0; i < ITEMS; i++)
		conveyor_load();

	/* A failure of debugfs is not the module's: it works without it. */
	conveyor.dir = debugfs_create_dir(KBUILD_MODNAME, NULL);
	debugfs_create_file("state", 0444, conveyor.dir, NULL, &state_fops);
	debugfs_create_file("items", 0444, conveyor.dir, NULL, &items_fops);
	debugfs_create_file_unsafe("period_ms", 0644, conveyor.dir, NULL,
				   &period_fops);

	schedule_delayed_work(&conveyor.work, msecs_to_jiffies(period_ms));
	return 0;
}
module_init(conveyor_init);

static void __exit conveyor_exit(void)
{
	/* First the files, so that nobody starts the work again. */
	debugfs_remove(conveyor.dir);
	cancel_delayed_work_sync(&conveyor.work);
}
module_exit(conveyor_exit);

MODULE_DESCRIPTION("Debug lab: printk and debugfs");
MODULE_LICENSE("GPL");
