/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/* What programs need to talk to /dev/dmacopy */
#ifndef DMACOPY_H
#define DMACOPY_H

#include <linux/ioctl.h>
#include <linux/types.h>

/*
 * mmap() offset 0 is the source buffer, offset `size` (the module parameter)
 * the destination. The ioctl copies the first *arg bytes from one to the other.
 */
#define DMACOPY_IOC_COPY _IOW('D', 0, __u32)

#endif
