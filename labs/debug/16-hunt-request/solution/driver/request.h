/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/* The interface of /dev/request: hand work to a device and wait for it */
#ifndef _REQUEST_H
#define _REQUEST_H

#include <linux/ioctl.h>
#include <linux/types.h>

#define REQ_WORK_MAX 2000000 /* us */
#define REQ_TIMEOUT_MAX 4000 /* ms */

struct request_submit {
	__u32 work_us;	  /* how long the device takes for this */
	__u32 timeout_ms; /* how long the caller is ready to wait */
};

/* 0 once the device is done, -ETIMEDOUT if it is not done in time */
#define REQ_SUBMIT _IOW('r', 1, struct request_submit)

#endif /* _REQUEST_H */
