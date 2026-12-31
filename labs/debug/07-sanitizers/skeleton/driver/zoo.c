// SPDX-License-Identifier: GPL-2.0
/*
 * A zoo of bugs that drivers have. Write the name of an operation to
 * /sys/kernel/debug/zoo/op to run it; what it produced is in zoo/result.
 *
 * TODO(lab): every operation has one bug. Find them with the kernel's checkers,
 * fill in answers.txt and fix them.
 */
#include <linux/debugfs.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/uaccess.h>

#define RESULT_MAX 64

struct visit {
	u32 visitors;
	u32 day;
};

struct enclosure {
	u32 number;
	char *food;
};

/* Handed to userspace as it is */
struct zoo_report {
	u8 species;
	u32 animals;
};

static DEFINE_MUTEX(run_lock); /* one operation at a time; protects result */
static char result[RESULT_MAX];
static size_t result_len;
static DEFINE_MUTEX(cage_lock);	  /* the cages; taken before feed_lock */
static DEFINE_MUTEX(feed_lock);	  /* the food store */
static DEFINE_SPINLOCK(log_lock); /* the visitors' log */
static unsigned int fed, cleaned;
static struct dentry *dir;

static __printf(1, 2) void zoo_say(const char *format, ...)
{
	va_list args;

	va_start(args, format);
	result_len = vscnprintf(result, sizeof(result), format, args);
	va_end(args);
}

/* Copy the name of an animal */
static noinline int zoo_heap_oob(void)
{
	static const char animal[] = "giraffe";
	size_t length = strlen(animal);
	char *copy = kmalloc(length, GFP_KERNEL);

	if (!copy)
		return -ENOMEM;
	memcpy(copy, animal, length);
	copy[length] = 0;
	zoo_say("%s\n", copy);
	kfree(copy);
	return 0;
}

/* Close the day's visit and say how many came */
static noinline int zoo_uaf(void)
{
	struct visit *visit = kmalloc(sizeof(*visit), GFP_KERNEL);

	if (!visit)
		return -ENOMEM;
	visit->visitors = 42;
	visit->day = 1;
	kfree(visit);
	zoo_say("visitors=%u\n", READ_ONCE(visit->visitors));
	return 0;
}

/* The food of a week */
static noinline int zoo_stack_oob(void)
{
	static unsigned int week = 7; /* days */
	u32 feed[7];
	unsigned int days = READ_ONCE(week), i;
	u32 sum = 0;

	for (i = 0; i <= days; i++)
		feed[i] = 10 * i;
	for (i = 0; i < days; i++)
		sum += READ_ONCE(feed[i]);
	zoo_say("feed=%u\n", sum);
	return 0;
}

/* Set up an enclosure for an animal. There are only ten. */
static noinline int zoo_build_enclosure(u32 number)
{
	struct enclosure *enclosure;
	int err = -ENOMEM;

	enclosure = kzalloc(sizeof(*enclosure), GFP_KERNEL);
	if (!enclosure)
		return -ENOMEM;
	enclosure->food = kmalloc(128, GFP_KERNEL);
	if (!enclosure->food)
		goto free;
	err = -EINVAL;
	if (number >= 10)
		goto free;
	enclosure->number = number;
	err = 0;
	kfree(enclosure->food);
free:
	kfree(enclosure);
	return err;
}

static noinline int zoo_leak(void)
{
	static u32 wanted = 12;

	zoo_say("%s\n", zoo_build_enclosure(READ_ONCE(wanted)) == -EINVAL
				? "refused"
				: "built");
	return 0;
}

static noinline void zoo_feed(void)
{
	mutex_lock(&cage_lock);
	mutex_lock(&feed_lock);
	fed++;
	mutex_unlock(&feed_lock);
	mutex_unlock(&cage_lock);
}

static noinline void zoo_clean(void)
{
	mutex_lock(&feed_lock);
	mutex_lock(&cage_lock);
	cleaned++;
	mutex_unlock(&cage_lock);
	mutex_unlock(&feed_lock);
}

static noinline int zoo_abba(void)
{
	fed = 0;
	cleaned = 0;
	zoo_feed();
	zoo_clean();
	zoo_say("fed=%u cleaned=%u\n", fed, cleaned);
	return 0;
}

/* Note a visitor in the log */
static noinline int zoo_atomic(void)
{
	char *entry;

	spin_lock(&log_lock);
	entry = kmalloc(32, GFP_KERNEL);
	if (!entry) {
		spin_unlock(&log_lock);
		return -ENOMEM;
	}
	strscpy(entry, "a visitor", 32);
	zoo_say("logged %s\n", entry);
	spin_unlock(&log_lock);
	kfree(entry);
	return 0;
}

static noinline int zoo_uninit(void)
{
	struct zoo_report *report = kmalloc(sizeof(*report), GFP_KERNEL);

	if (!report)
		return -ENOMEM;
	report->species = 1;
	report->animals = 12;
	memcpy(result, report, sizeof(*report));
	result_len = sizeof(*report);
	kfree(report);
	return 0;
}

static const struct {
	const char *name;
	int (*run)(void);
} operations[] = {
	{ "heap-oob", zoo_heap_oob },	{ "uaf", zoo_uaf },
	{ "stack-oob", zoo_stack_oob }, { "leak", zoo_leak },
	{ "abba", zoo_abba },		{ "atomic", zoo_atomic },
	{ "uninit", zoo_uninit },
};

static ssize_t op_write(struct file *file, const char __user *buf, size_t count,
			loff_t *ppos)
{
	char name[16] = "";
	unsigned int i;
	int err = -EINVAL;

	if (count >= sizeof(name))
		return -EINVAL;
	if (copy_from_user(name, buf, count))
		return -EFAULT;

	mutex_lock(&run_lock);
	for (i = 0; i < ARRAY_SIZE(operations); i++) {
		if (sysfs_streq(name, operations[i].name)) {
			err = operations[i].run();
			break;
		}
	}
	mutex_unlock(&run_lock);
	return err ? err : count;
}

static ssize_t result_read(struct file *file, char __user *buf, size_t count,
			   loff_t *ppos)
{
	ssize_t ret;

	mutex_lock(&run_lock);
	ret = simple_read_from_buffer(buf, count, ppos, result, result_len);
	mutex_unlock(&run_lock);
	return ret;
}

static const struct file_operations op_fops = {
	.owner = THIS_MODULE,
	.write = op_write,
};

static const struct file_operations result_fops = {
	.owner = THIS_MODULE,
	.read = result_read,
};

static int __init zoo_init(void)
{
	dir = debugfs_create_dir(KBUILD_MODNAME, NULL);
	debugfs_create_file("op", 0200, dir, NULL, &op_fops);
	debugfs_create_file("result", 0444, dir, NULL, &result_fops);
	return 0;
}
module_init(zoo_init);

static void __exit zoo_exit(void)
{
	debugfs_remove(dir);
}
module_exit(zoo_exit);

MODULE_DESCRIPTION("Debug lab: the memory and locking checkers");
MODULE_LICENSE("GPL");
