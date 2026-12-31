// SPDX-License-Identifier: GPL-2.0
/*
 * Given by the lab: a kernel thread takes a step every 200 ms, towards a target
 * that it never reaches, because the target is wrong. The parameter seed
 * decides what the right one is.
 */
#include <linux/delay.h>
#include <linux/kthread.h>
#include <linux/module.h>

#include "plant.h"

static unsigned int seed = 1;
module_param(seed, uint, 0444);

struct plant_state plant_state;

static struct task_struct *thread;

noinline bool plant_step(void)
{
	plant_state.steps++;
	return READ_ONCE(plant_state.target) == READ_ONCE(plant_state.secret);
}

static int plant_thread(void *unused)
{
	while (!kthread_should_stop()) {
		if (plant_step()) {
			pr_info("plant: target reached after %u steps\n",
				plant_state.steps);
			break;
		}
		msleep_interruptible(200);
	}
	/* kthread_stop() wants the thread to be there still. */
	set_current_state(TASK_INTERRUPTIBLE);
	while (!kthread_should_stop()) {
		schedule();
		set_current_state(TASK_INTERRUPTIBLE);
	}
	__set_current_state(TASK_RUNNING);
	return 0;
}

static int __init plant_init(void)
{
	plant_state.secret = (seed * 2654435761u) >> 16;
	plant_state.target = plant_state.secret + 1;
	thread = kthread_run(plant_thread, NULL, "plant");
	return PTR_ERR_OR_ZERO(thread);
}
module_init(plant_init);

static void __exit plant_exit(void)
{
	kthread_stop(thread);
}
module_exit(plant_exit);

MODULE_DESCRIPTION("Debug lab: something to stop with kgdb");
MODULE_LICENSE("GPL");
