/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/* The interface of /dev/recorder: it keeps what was written last */
#ifndef _RECORDER_H
#define _RECORDER_H

/* At most this much of a write is kept; write() returns how much */
#define RECORDER_MAX (32 * 1024)

#endif /* _RECORDER_H */
