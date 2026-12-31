// SPDX-License-Identifier: GPL-2.0
/*
 * /dev/scan folds a text to lower case and looks keys up in a table. The length
 * of the text is taken once, and the keys are hashed.
 */
#include <linux/ctype.h>
#include <linux/fs.h>
#include <linux/hashtable.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/uaccess.h>

#include "scan.h"

struct entry {
	struct hlist_node node;
	u32 key;
	u32 value;
};

static DEFINE_HASHTABLE(index_by_key, ilog2(SCAN_ENTRIES));

static char *text;
static struct entry *table;
static DEFINE_MUTEX(lock); /* one request at a time works on the text */

/* Every chunk of the text weighs one more than the one before it. */
static noinline u32 scan_fold(void)
{
	u32 sum = 0;
	size_t i, j, length = strlen(text);

	for (i = 0; i * SCAN_CHUNK < length; i++) {
		for (j = i * SCAN_CHUNK; j < (i + 1) * SCAN_CHUNK && text[j];
		     j++) {
			text[j] = tolower(text[j]);
			sum += (u8)text[j] * (i + 1);
		}
	}
	return sum;
}

static noinline u32 scan_lookup(u32 key)
{
	struct entry *entry;

	hash_for_each_possible(index_by_key, entry, node, key)
		if (entry->key == key)
			return entry->value;
	return 0;
}

static long scan_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct scan_request __user *user = (void __user *)arg;
	struct scan_request request;
	u32 i;

	if (cmd != SCAN_IOC_RUN)
		return -ENOTTY;
	if (copy_from_user(&request, user, sizeof(request)))
		return -EFAULT;

	mutex_lock(&lock);
	request.folded = scan_fold();
	request.found = 0;
	for (i = 0; i < SCAN_LOOKUPS; i++)
		request.found += scan_lookup(
			scan_key((request.seed + i * 17) % SCAN_ENTRIES));
	mutex_unlock(&lock);

	return copy_to_user(user, &request, sizeof(request)) ? -EFAULT : 0;
}

static const struct file_operations scan_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = scan_ioctl,
};

static struct miscdevice scan_device = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "scan",
	.fops = &scan_fops,
};

static int __init scan_init(void)
{
	u32 state = 1, i;
	int err = -ENOMEM;

	text = kmalloc(SCAN_TEXT_SIZE, GFP_KERNEL);
	table = kmalloc_array(SCAN_ENTRIES, sizeof(*table), GFP_KERNEL);
	if (!text || !table)
		goto free;
	for (i = 0; i < SCAN_TEXT_SIZE - 1; i++)
		text[i] = scan_letter(&state);
	text[i] = 0;
	for (i = 0; i < SCAN_ENTRIES; i++) {
		table[i].key = scan_key(i);
		table[i].value = 7 * i + 3;
		hash_add(index_by_key, &table[i].node, table[i].key);
	}

	err = misc_register(&scan_device);
	if (!err)
		return 0;
free:
	kfree(table);
	kfree(text);
	return err;
}
module_init(scan_init);

static void __exit scan_exit(void)
{
	misc_deregister(&scan_device);
	kfree(table);
	kfree(text);
}
module_exit(scan_exit);

MODULE_DESCRIPTION("Debug lab: something slow to profile");
MODULE_LICENSE("GPL");
