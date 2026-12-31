// SPDX-License-Identifier: GPL-2.0
/*
 * Jobs of different lengths, processed by a workqueue. A count written to
 * /sys/kernel/debug/jobs/submit queues that many and waits for them; stats
 * gives how long the jobs of each length took.
 */
#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/irqflags.h>
#include <linux/ktime.h>
#include <linux/math64.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/workqueue.h>

/* TODO(lab): define CREATE_TRACE_POINTS and include "jobs_trace.h" */

#define BATCH_MAX 1000

static const u32 lengths[] = { 64, 128, 192, 256, 320 };

struct job {
	struct work_struct work;
	u32 id;
	u32 len;
};

struct job_stats {
	u64 jobs, total_ns, max_ns;
};

static struct workqueue_struct *queue; /* ordered: one job at a time */
static struct job_stats stats[ARRAY_SIZE(lengths)];
static DEFINE_MUTEX(submit_lock); /* one batch at a time */
static struct dentry *dir;
static u32 next_id, processed;
static u8 data[320];

static noinline u32 jobs_checksum(u32 len)
{
	u32 sum = 0, i;

	for (i = 0; i < len; i++)
		sum = sum * 31 + READ_ONCE(data[i]);
	udelay(len);
	return sum;
}

/* What jobs of this length need in addition */
static noinline void jobs_fixup(u32 len)
{
	udelay(2000);
}

/* Some state that an interrupt must not see half done */
static noinline void jobs_commit(void)
{
	unsigned long flags;

	local_irq_save(flags);
	mdelay(5);
	local_irq_restore(flags);
}

static noinline int jobs_process(struct job *job)
{
	u32 sum = jobs_checksum(job->len);

	if (job->len == 192)
		jobs_fixup(job->len);
	if (++processed % 64 == 0)
		jobs_commit();
	return sum & 1;
}

static void jobs_work(struct work_struct *work)
{
	struct job *job = container_of(work, struct job, work);
	struct job_stats *s = &stats[job->len / 64 - 1];
	u64 start, ns;
	int ret;

	/* TODO(lab): tracepoint job_start */
	start = ktime_get_ns();
	ret = jobs_process(job);
	ns = ktime_get_ns() - start;
	/* TODO(lab): tracepoint job_done */

	s->jobs++;
	s->total_ns += ns;
	s->max_ns = max(s->max_ns, ns);
	kfree(job);
}

static noinline int jobs_queue(u32 len)
{
	struct job *job = kmalloc(sizeof(*job), GFP_KERNEL);

	if (!job)
		return -ENOMEM;
	INIT_WORK(&job->work, jobs_work);
	job->id = next_id++;
	job->len = len;
	/* TODO(lab): tracepoint job_queue */
	queue_work(queue, &job->work);
	return 0;
}

static noinline int jobs_submit(unsigned int count)
{
	int err = 0;

	mutex_lock(&submit_lock);
	while (count-- && !err)
		err = jobs_queue(lengths[next_id * 7 % ARRAY_SIZE(lengths)]);
	flush_workqueue(queue);
	mutex_unlock(&submit_lock);
	return err;
}

static ssize_t submit_write(struct file *file, const char __user *buf,
			    size_t count, loff_t *ppos)
{
	unsigned int jobs;
	int err;

	err = kstrtouint_from_user(buf, count, 0, &jobs);
	if (err)
		return err;
	if (!jobs || jobs > BATCH_MAX)
		return -EINVAL;
	err = jobs_submit(jobs);
	return err ? err : count;
}

static const struct file_operations submit_fops = {
	.owner = THIS_MODULE,
	.write = submit_write,
};

static int stats_show(struct seq_file *m, void *unused)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(lengths); i++) {
		const struct job_stats *s = &stats[i];
		u64 avg = s->jobs ? div64_u64(s->total_ns, s->jobs) : 0;

		seq_printf(m, "len=%u jobs=%llu avg_us=%llu max_us=%llu\n",
			   lengths[i], s->jobs, div_u64(avg, NSEC_PER_USEC),
			   div_u64(s->max_ns, NSEC_PER_USEC));
	}
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(stats);

static int __init jobs_init(void)
{
	queue = alloc_ordered_workqueue("jobs", 0);
	if (!queue)
		return -ENOMEM;
	dir = debugfs_create_dir(KBUILD_MODNAME, NULL);
	debugfs_create_file("submit", 0200, dir, NULL, &submit_fops);
	debugfs_create_file("stats", 0444, dir, NULL, &stats_fops);
	return 0;
}
module_init(jobs_init);

static void __exit jobs_exit(void)
{
	debugfs_remove(dir);
	destroy_workqueue(queue);
}
module_exit(jobs_exit);

MODULE_DESCRIPTION("Debug lab: ftrace");
MODULE_LICENSE("GPL");
