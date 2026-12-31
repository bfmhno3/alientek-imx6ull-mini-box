// SPDX-License-Identifier: GPL-2.0
/*
 * Time vault_seal() of vault.ko with a kretprobe, without changing that module.
 * /sys/kernel/debug/seal_time/stats has the result.
 */
#include <linux/kprobes.h>
#include <linux/module.h>

/* TODO(lab): the time of the entry goes into the instance, see ri->data */

/*
 * TODO(lab): debugfs file stats:
 * "count=%llu min_ns=%llu max_ns=%llu total_ns=%llu"
 */

static int __init seal_time_init(void)
{
	/* TODO(lab): register_kretprobe() */
	return 0;
}
module_init(seal_time_init);

static void __exit seal_time_exit(void)
{
	/* TODO(lab): undo it, in the right order */
}
module_exit(seal_time_exit);

MODULE_DESCRIPTION("Debug lab: a kretprobe");
MODULE_LICENSE("GPL");
