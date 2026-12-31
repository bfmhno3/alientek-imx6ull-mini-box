/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/* The interface of /dev/scan */
#ifndef _SCAN_H
#define _SCAN_H

#include <linux/ioctl.h>
#include <linux/types.h>

#define SCAN_TEXT_SIZE (64 * 1024) /* the text, with its final 0 */
#define SCAN_CHUNK 128		   /* bytes that have the same weight */
#define SCAN_ENTRIES 4096	   /* entries of the table */
#define SCAN_LOOKUPS 4096	   /* lookups for one request */

/* The text: upper and lower case letters from a fixed generator */
static inline char scan_letter(__u32 *state)
{
	*state = *state * 1103515245 + 12345;
	return (((*state >> 24) & 1) ? 'a' : 'A') + (*state >> 16) % 26;
}

/* Entry i of the table has this key and the value 7 * i + 3. */
static inline __u32 scan_key(__u32 i)
{
	return i * 2654435761u;
}

struct scan_request {
	__u32 seed;   /* in: which keys to look up */
	__u32 folded; /* out: the weighted sum of the text in lower case */
	__u32 found;  /* out: the sum of the values found */
};

#define SCAN_IOC_RUN _IOWR('s', 1, struct scan_request)

#endif /* _SCAN_H */
