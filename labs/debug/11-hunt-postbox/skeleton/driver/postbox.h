/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/* The interface of /dev/postbox: write() posts a message */
#ifndef _POSTBOX_H
#define _POSTBOX_H

#include <linux/ioctl.h>
#include <linux/types.h>

#define POSTBOX_MESSAGE_MAX 64 /* bytes of one message */

struct postbox_stats {
	__u32 posted;
	__u32 delivered;
};

/* Return when every message posted before has been delivered */
#define POSTBOX_FLUSH _IO('p', 1)
#define POSTBOX_STATS _IOR('p', 2, struct postbox_stats)

#endif /* _POSTBOX_H */
