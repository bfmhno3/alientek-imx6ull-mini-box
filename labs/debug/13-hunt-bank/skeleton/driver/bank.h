/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/* The interface of /dev/bank */
#ifndef _BANK_H
#define _BANK_H

#include <linux/ioctl.h>
#include <linux/types.h>

#define BANK_ACCOUNTS 4
#define BANK_OPENING 1000 /* the balance of each account at the start */

struct bank_transfer {
	__u32 from, to; /* accounts, 0 to BANK_ACCOUNTS - 1 */
	__u32 amount;
};

struct bank_balances {
	__s32 balance[BANK_ACCOUNTS];
};

/* Move money; -ENOSPC if the account does not have that much */
#define BANK_TRANSFER _IOW('b', 1, struct bank_transfer)
/* All balances, as they were at one moment */
#define BANK_BALANCES _IOR('b', 2, struct bank_balances)

#endif /* _BANK_H */
