/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _PLANT_H
#define _PLANT_H

#include <linux/types.h>

struct plant_state {
	u32 secret; /* the target that would end it */
	u32 target; /* where the plant is heading */
	u32 steps;
};

/* Not static, so that each has a name of its own in every debugger */
extern struct plant_state plant_state;
bool plant_step(void);

#endif /* _PLANT_H */
