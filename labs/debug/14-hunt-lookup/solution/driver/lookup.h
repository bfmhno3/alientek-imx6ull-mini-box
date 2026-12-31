/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/* The interface of /dev/lookup: a table of values, one for each key */
#ifndef _LOOKUP_H
#define _LOOKUP_H

#include <linux/ioctl.h>
#include <linux/types.h>

#define LOOKUP_KEYS 64 /* keys are 0 to LOOKUP_KEYS - 1; values start as 0 */

struct lookup_pair {
	__u32 key;
	__u32 value;
};

struct lookup_stats {
	__u32 lookups;
	__u32 updates;
};

#define LOOKUP_GET _IOWR('l', 1, struct lookup_pair)
#define LOOKUP_UPDATE _IOW('l', 2, struct lookup_pair)
#define LOOKUP_STATS _IOR('l', 3, struct lookup_stats)

#endif /* _LOOKUP_H */
