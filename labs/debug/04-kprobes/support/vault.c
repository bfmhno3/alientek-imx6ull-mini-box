// SPDX-License-Identifier: GPL-2.0
/*
 * Given by the lab, and not to be changed: four threads put things into a
 * vault. One of them sometimes brings the wrong key. A count written to
 * /sys/kernel/debug/vault/run lets them make that many attempts and waits for
 * them. There are no tracepoints in here.
 */
#include <linux/atomic.h>
#include <linux/completion.h>
#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/kthread.h>
#include <linux/ktime.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/random.h>
#include <linux/seq_file.h>
#include <linux/wait.h>

#include "vault.h"

#define VAULT_KEY 0x5ec2e7
#define THREADS 4
#define ATTEMPTS_MAX 1000

/* Which thread has the wrong key; chosen at random unless given */
static int bad = -1;
module_param(bad, int, 0);

static const char *const names[THREADS] = { "clerk", "porter", "courier",
					    "auditor" };
static const char *const things[THREADS] = { "deed", "coin", "letter",
					     "ledger" };

static struct vault vault = { .key = VAULT_KEY };
static struct task_struct *threads[THREADS];
static DECLARE_WAIT_QUEUE_HEAD(work);
static DECLARE_COMPLETION(finished);
static DEFINE_MUTEX(run_lock); /* one run at a time */
static atomic_t budget, running;
static struct dentry *dir;

noinline int vault_store(struct vault *v, u32 key, const char *name)
{
	int ret = 0;

	mutex_lock(&v->lock);
	if (key == v->key)
		v->stored++;
	else
		v->rejected++, ret = -EACCES;
	mutex_unlock(&v->lock);
	return ret;
}

noinline void vault_seal(struct vault *v)
{
	u64 start = ktime_get_ns(), ns;

	udelay(100 + get_random_u32_below(2900));
	ns = ktime_get_ns() - start;
	mutex_lock(&v->lock);
	v->seals++;
	v->seal_max_ns = max(v->seal_max_ns, ns);
	mutex_unlock(&v->lock);
}

static int vault_thread(void *data)
{
	long who = (long)data;
	unsigned int n = 0;
	char name[16];

	while (!kthread_should_stop()) {
		u32 key = VAULT_KEY;

		wait_event_interruptible(work, atomic_read(&budget) > 0 ||
						       kthread_should_stop());
		if (atomic_dec_if_positive(&budget) < 0)
			continue;
		if (who == bad && get_random_u32_below(5) < 2)
			key += 1 + get_random_u32_below(100);
		snprintf(name, sizeof(name), "%s-%u", things[who], n++);
		if (!vault_store(&vault, key, name))
			vault_seal(&vault);
		if (atomic_dec_and_test(&running))
			complete(&finished);
		/* Let the others have a turn. */
		usleep_range(200, 400);
	}
	return 0;
}

static ssize_t run_write(struct file *file, const char __user *buf,
			 size_t count, loff_t *ppos)
{
	unsigned int attempts;
	int err;

	err = kstrtouint_from_user(buf, count, 0, &attempts);
	if (err)
		return err;
	if (!attempts || attempts > ATTEMPTS_MAX)
		return -EINVAL;
	mutex_lock(&run_lock);
	reinit_completion(&finished);
	atomic_set(&running, attempts);
	atomic_set(&budget, attempts);
	wake_up_all(&work);
	wait_for_completion(&finished);
	mutex_unlock(&run_lock);
	return count;
}

static const struct file_operations run_fops = {
	.owner = THIS_MODULE,
	.write = run_write,
};

static int stats_show(struct seq_file *m, void *unused)
{
	mutex_lock(&vault.lock);
	seq_printf(m, "stored=%llu rejected=%llu seals=%llu seal_max_ns=%llu\n",
		   vault.stored, vault.rejected, vault.seals,
		   vault.seal_max_ns);
	mutex_unlock(&vault.lock);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(stats);

static void vault_stop(void)
{
	unsigned int i;

	for (i = 0; i < THREADS && threads[i]; i++)
		kthread_stop(threads[i]);
}

static int __init vault_init(void)
{
	long i;

	if (bad < 0 || bad >= THREADS)
		bad = get_random_u32_below(THREADS);
	mutex_init(&vault.lock);
	for (i = 0; i < THREADS; i++) {
		struct task_struct *task;

		task = kthread_run(vault_thread, (void *)i, "%s", names[i]);
		if (IS_ERR(task)) {
			vault_stop();
			return PTR_ERR(task);
		}
		threads[i] = task;
	}
	dir = debugfs_create_dir(KBUILD_MODNAME, NULL);
	debugfs_create_file("run", 0200, dir, NULL, &run_fops);
	debugfs_create_file("stats", 0444, dir, NULL, &stats_fops);
	return 0;
}
module_init(vault_init);

static void __exit vault_exit(void)
{
	debugfs_remove(dir);
	vault_stop();
}
module_exit(vault_exit);

MODULE_DESCRIPTION("Debug lab: something to probe");
MODULE_LICENSE("GPL");
