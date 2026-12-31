// SPDX-License-Identifier: GPL-2.0
/*
 * Time vault_seal() of vault.ko with a kretprobe, without changing that module.
 * /sys/kernel/debug/seal_time/stats has the result.
 */
#include <linux/debugfs.h>
#include <linux/kprobes.h>
#include <linux/ktime.h>
#include <linux/minmax.h>
#include <linux/module.h>
#include <linux/seq_file.h>
#include <linux/spinlock.h>

static DEFINE_SPINLOCK(lock); /* protects the four numbers */
static u64 calls, min_ns, max_ns, total_ns;
static struct dentry *dir;

/* Each call that has not returned yet has an instance with its own data. */
static int seal_entry(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	*(u64 *)ri->data = ktime_get_ns();
	return 0;
}

static int seal_return(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	u64 ns = ktime_get_ns() - *(u64 *)ri->data;
	unsigned long flags;

	spin_lock_irqsave(&lock, flags);
	min_ns = calls ? min(min_ns, ns) : ns;
	max_ns = max(max_ns, ns);
	total_ns += ns;
	calls++;
	spin_unlock_irqrestore(&lock, flags);
	return 0;
}

static struct kretprobe seal_probe = {
	.kp.symbol_name = "vault_seal",
	.entry_handler = seal_entry,
	.handler = seal_return,
	.data_size = sizeof(u64),
};

static int stats_show(struct seq_file *m, void *unused)
{
	unsigned long flags;

	spin_lock_irqsave(&lock, flags);
	seq_printf(m, "count=%llu min_ns=%llu max_ns=%llu total_ns=%llu\n",
		   calls, min_ns, max_ns, total_ns);
	spin_unlock_irqrestore(&lock, flags);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(stats);

static int __init seal_time_init(void)
{
	int err = register_kretprobe(&seal_probe);

	if (err)
		return err;
	dir = debugfs_create_dir(KBUILD_MODNAME, NULL);
	debugfs_create_file("stats", 0444, dir, NULL, &stats_fops);
	return 0;
}
module_init(seal_time_init);

static void __exit seal_time_exit(void)
{
	debugfs_remove(dir);
	unregister_kretprobe(&seal_probe);
	if (seal_probe.nmissed)
		pr_info("seal_time: missed %d returns\n", seal_probe.nmissed);
}
module_exit(seal_time_exit);

MODULE_DESCRIPTION("Debug lab: a kretprobe");
MODULE_LICENSE("GPL");
