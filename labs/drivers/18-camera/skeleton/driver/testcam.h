/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/* What the test camera shows, shared by the driver and the capture program */
#ifndef TESTCAM_H
#define TESTCAM_H

#include <linux/types.h>

#define TESTCAM_NAME "testcam" /* the card name, programs look for it */
#define TESTCAM_FPS 30
#define TESTCAM_BARS 8
#define TESTCAM_STEP 4 /* pixels that the bars move to the left per frame */

/* The RGB565 value of column x (the same in every row) of frame 'sequence' */
static inline __u16 testcam_pixel(__u32 x, __u32 width, __u32 sequence)
{
	/* white, yellow, cyan, green, magenta, red, blue, black */
	static const __u16 bars[TESTCAM_BARS] = {
		0xffff, 0xffe0, 0x07ff, 0x07e0, 0xf81f, 0xf800, 0x001f, 0x0000,
	};

	x = (x + sequence * TESTCAM_STEP) % width;
	return bars[x / (width / TESTCAM_BARS)];
}

#endif
