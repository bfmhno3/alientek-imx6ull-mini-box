/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/* What programs need to talk to /dev/samples */
#ifndef SAMPLES_H
#define SAMPLES_H

#include <linux/types.h>

/* One read() returns whole records only. */
struct sample {
	__u32 seq; /* counts every record produced, also the dropped ones */
	__u32 gain;
	__u32 offset;
	__u32 value; /* seq * gain + offset */
};

/* Records the timer produces in one go, and records the FIFO holds */
#define SAMPLES_BURST 8
#define SAMPLES_FIFO 256

#endif
