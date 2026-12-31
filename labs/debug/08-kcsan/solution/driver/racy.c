// SPDX-License-Identifier: GPL-2.0
/*
 * Two threads hand messages over to each other while a third one ticks. A count
 * written to /sys/kernel/debug/racy/run runs that many rounds; racy/stats has
 * what came out.
 */
#include <linux/atomic.h>
#include <linux/completion.h>
#include <linux/debugfs.h>
#include <linux/kthread.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/processor.h>
#include <linux/sched.h>
#include <linux/seq_file.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>

#define ROUNDS_MAX 30000 /* fits into the marks */

/* How far each side got. Two bit fields in one word. */
struct marks {
	u32 sent : 15;
	u32 received : 17;
};

static struct {
	atomic_t hits; /* both sides count here */
	bool stop;     /* tells the ticker to finish */
	u32 message;   /* valid while ready is set */
	bool ready;
	spinlock_t mark_lock; /* one lock: the fields share a word */
	struct marks marks;
	u32 progress; /* rounds sent, only for the statistics */
	u32 errors, lag;
	unsigned int rounds;
} racy;

static DEFINE_MUTEX(run_lock); /* one run at a time */
static DECLARE_COMPLETION(workers_done);
static DECLARE_COMPLETION(ticker_done);
static struct dentry *dir;

static int racy_producer(void *unused)
{
	unsigned int i;

	for (i = 0; i < racy.rounds; i++) {
		atomic_inc(&racy.hits);

		/* The consumer is done with the last message. */
		while (smp_load_acquire(&racy.ready)) {
			cpu_relax();
			cond_resched();
		}
		racy.message = 3 * i;
		/* The message is visible before the flag is. */
		smp_store_release(&racy.ready, true);

		spin_lock(&racy.mark_lock);
		racy.marks.sent++;
		spin_unlock(&racy.mark_lock);
		racy.progress = i + 1;
	}
	kthread_complete_and_exit(&workers_done, 0);
}

static int racy_consumer(void *unused)
{
	unsigned int i;
	u32 lag = 0;

	for (i = 0; i < racy.rounds; i++) {
		atomic_inc(&racy.hits);

		/* Pairs with the release that set the flag. */
		while (!smp_load_acquire(&racy.ready)) {
			cpu_relax();
			cond_resched();
		}
		if (racy.message != 3 * i)
			racy.errors++;
		/* Done reading: the producer may write the next one. */
		smp_store_release(&racy.ready, false);

		spin_lock(&racy.mark_lock);
		racy.marks.received++;
		spin_unlock(&racy.mark_lock);
		/*
		 * A rough figure for the statistics: any value the producer
		 * has had is good enough, so the race is intended.
		 */
		lag = max(lag, data_race(racy.progress) - i);
	}
	racy.lag = lag;
	kthread_complete_and_exit(&workers_done, 0);
}

static int racy_ticker(void *unused)
{
	while (!READ_ONCE(racy.stop)) {
		cpu_relax();
		cond_resched();
	}
	kthread_complete_and_exit(&ticker_done, 0);
}

static int racy_run(unsigned int rounds)
{
	struct task_struct *producer, *consumer, *ticker;

	atomic_set(&racy.hits, 0);
	racy.stop = false;
	racy.ready = false;
	racy.marks = (struct marks){};
	racy.progress = 0;
	racy.errors = 0;
	racy.rounds = rounds;
	reinit_completion(&workers_done);
	reinit_completion(&ticker_done);

	ticker = kthread_run(racy_ticker, NULL, "racy_ticker");
	if (IS_ERR(ticker))
		return PTR_ERR(ticker);
	producer = kthread_create(racy_producer, NULL, "racy_producer");
	consumer = kthread_create(racy_consumer, NULL, "racy_consumer");
	if (!IS_ERR(producer) && !IS_ERR(consumer)) {
		wake_up_process(producer);
		wake_up_process(consumer);
		wait_for_completion(&workers_done);
		wait_for_completion(&workers_done);
	}
	WRITE_ONCE(racy.stop, true);
	wait_for_completion(&ticker_done);

	/* A thread that was never woken up only has to be stopped. */
	if (IS_ERR(producer) || IS_ERR(consumer)) {
		if (!IS_ERR(producer))
			kthread_stop(producer);
		if (!IS_ERR(consumer))
			kthread_stop(consumer);
		return -ENOMEM;
	}
	return 0;
}

static ssize_t run_write(struct file *file, const char __user *buf,
			 size_t count, loff_t *ppos)
{
	unsigned int rounds;
	int err;

	err = kstrtouint_from_user(buf, count, 0, &rounds);
	if (err)
		return err;
	if (!rounds || rounds > ROUNDS_MAX)
		return -EINVAL;
	mutex_lock(&run_lock);
	err = racy_run(rounds);
	mutex_unlock(&run_lock);
	return err ? err : count;
}

static const struct file_operations run_fops = {
	.owner = THIS_MODULE,
	.write = run_write,
};

static int stats_show(struct seq_file *m, void *unused)
{
	mutex_lock(&run_lock);
	seq_printf(m, "rounds=%u hits=%d errors=%u sent=%u received=%u\n",
		   racy.rounds, atomic_read(&racy.hits), racy.errors,
		   racy.marks.sent, racy.marks.received);
	mutex_unlock(&run_lock);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(stats);

static int __init racy_init(void)
{
	spin_lock_init(&racy.mark_lock);
	dir = debugfs_create_dir(KBUILD_MODNAME, NULL);
	debugfs_create_file("run", 0200, dir, NULL, &run_fops);
	debugfs_create_file("stats", 0444, dir, NULL, &stats_fops);
	return 0;
}
module_init(racy_init);

static void __exit racy_exit(void)
{
	debugfs_remove(dir);
}
module_exit(racy_exit);

MODULE_DESCRIPTION("Debug lab: data races for KCSAN");
MODULE_LICENSE("GPL");
