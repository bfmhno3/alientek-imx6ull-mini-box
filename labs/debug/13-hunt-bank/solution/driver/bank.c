// SPDX-License-Identifier: GPL-2.0
/*
 * /dev/bank: transfers between a few accounts. Every transfer leaves a record
 * in the audit log. The sum of all balances never changes.
 */
#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/minmax.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/uaccess.h>

#include "bank.h"

struct account {
	struct mutex lock; /* protects balance */
	s32 balance;
};

static struct account accounts[BANK_ACCOUNTS];

/* Two accounts are always locked in the order of their numbers. */
static void bank_lock(u32 a, u32 b)
{
	mutex_lock(&accounts[min(a, b)].lock);
	mutex_lock_nested(&accounts[max(a, b)].lock, SINGLE_DEPTH_NESTING);
}

static void bank_unlock(u32 a, u32 b)
{
	mutex_unlock(&accounts[max(a, b)].lock);
	mutex_unlock(&accounts[min(a, b)].lock);
}

/* The audit log is on a slow medium. */
static void bank_audit(const struct bank_transfer *t)
{
	usleep_range(1000, 1500);
	pr_debug("moved %u from %u to %u\n", t->amount, t->from, t->to);
}

/*
 * Looking at the balance and changing it is one critical section. The audit is
 * slow and needs none of it, so it comes afterwards.
 */
static int bank_move(const struct bank_transfer *t)
{
	bank_lock(t->from, t->to);
	if (accounts[t->from].balance < (s64)t->amount) {
		bank_unlock(t->from, t->to);
		return -ENOSPC;
	}
	accounts[t->from].balance -= t->amount;
	accounts[t->to].balance += t->amount;
	bank_unlock(t->from, t->to);

	bank_audit(t);
	return 0;
}

static void bank_read_balances(struct bank_balances *b)
{
	unsigned int i;

	for (i = 0; i < BANK_ACCOUNTS; i++)
		mutex_lock_nest_lock(&accounts[i].lock, &accounts[0].lock);
	for (i = 0; i < BANK_ACCOUNTS; i++)
		b->balance[i] = accounts[i].balance;
	for (i = BANK_ACCOUNTS; i--;)
		mutex_unlock(&accounts[i].lock);
}

static long bank_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct bank_balances balances;
	struct bank_transfer transfer;

	switch (cmd) {
	case BANK_TRANSFER:
		if (copy_from_user(&transfer, (void __user *)arg,
				   sizeof(transfer)))
			return -EFAULT;
		if (transfer.from >= BANK_ACCOUNTS ||
		    transfer.to >= BANK_ACCOUNTS ||
		    transfer.from == transfer.to)
			return -EINVAL;
		return bank_move(&transfer);
	case BANK_BALANCES:
		bank_read_balances(&balances);
		if (copy_to_user((void __user *)arg, &balances,
				 sizeof(balances)))
			return -EFAULT;
		return 0;
	default:
		return -ENOTTY;
	}
}

static const struct file_operations bank_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = bank_ioctl,
};

static struct miscdevice bank_device = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "bank",
	.fops = &bank_fops,
};

static int __init bank_init(void)
{
	unsigned int i;

	for (i = 0; i < BANK_ACCOUNTS; i++) {
		mutex_init(&accounts[i].lock);
		accounts[i].balance = BANK_OPENING;
	}
	return misc_register(&bank_device);
}
module_init(bank_init);

static void __exit bank_exit(void)
{
	misc_deregister(&bank_device);
}
module_exit(bank_exit);

MODULE_DESCRIPTION("Debug lab: a bank");
MODULE_LICENSE("GPL");
