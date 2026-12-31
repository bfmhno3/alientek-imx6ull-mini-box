/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/* The interface of /dev/sessions: each open file is a session */
#ifndef _SESSIONS_H
#define _SESSIONS_H

#include <linux/ioctl.h>
#include <linux/types.h>

#define SESSION_TIMEOUT_MAX 10000 /* ms */

/* Start the session; it expires after this many milliseconds */
#define SESS_START _IOW('s', 1, __u32)

#endif /* _SESSIONS_H */
