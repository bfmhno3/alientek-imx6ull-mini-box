/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/* What programs need to talk to /dev/memo */
#ifndef MEMO_H
#define MEMO_H

#include <linux/ioctl.h>
#include <linux/types.h>

struct memo_info {
	__u32 size; /* bytes the buffer holds */
	__u32 used; /* bytes written to it */
};

#define MEMO_IOC_CLEAR _IO('M', 0)
#define MEMO_IOC_GET_INFO _IOR('M', 1, struct memo_info)

#endif
