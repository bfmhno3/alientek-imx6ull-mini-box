// SPDX-License-Identifier: GPL-2.0
/*
 * A conveyor belt: a delayed work takes an item off the head of a ring every
 * period_ms milliseconds and puts a new one at its tail. The belt runs, but
 * there is no way to see it.
 */
#include <linux/jiffies.h>
#include <linux/module.h>
#include <linux/mutex.h>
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
	/* TODO(lab): a debug message that says which item left which slot */
	conveyor.head = (conveyor.head + 1) % SLOTS;
	conveyor.moved++;
	conveyor_load();
	mutex_unlock(&conveyor.lock);

	schedule_delayed_work(&conveyor.work,
			      msecs_to_jiffies(READ_ONCE(period_ms)));
}

/* TODO(lab): the files state, items and period_ms */

static int __init conveyor_init(void)
{
	unsigned int i;

	if (period_ms < PERIOD_MIN || period_ms > PERIOD_MAX)
		return -EINVAL;
	mutex_init(&conveyor.lock);
	INIT_DELAYED_WORK(&conveyor.work, conveyor_move);
	for (i = 0; i < ITEMS; i++)
		conveyor_load();

	/* TODO(lab): create the directory conveyor in debugfs */

	schedule_delayed_work(&conveyor.work, msecs_to_jiffies(period_ms));
	return 0;
}
module_init(conveyor_init);

static void __exit conveyor_exit(void)
{
	/* TODO(lab): remove the files before the work is cancelled */
	cancel_delayed_work_sync(&conveyor.work);
}
module_exit(conveyor_exit);

MODULE_DESCRIPTION("Debug lab: printk and debugfs");
MODULE_LICENSE("GPL");
