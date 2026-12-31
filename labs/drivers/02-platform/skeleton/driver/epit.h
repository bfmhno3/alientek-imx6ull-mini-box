/* SPDX-License-Identifier: GPL-2.0 */
/* The registers of the i.MX6ULL EPIT that the lab's two modules use */
#ifndef EPIT_H
#define EPIT_H

#include <linux/bits.h>

#define EPIT_CR 0x00   /* control */
#define EPIT_SR 0x04   /* status */
#define EPIT_LR 0x08   /* load */
#define EPIT_CMPR 0x0c /* compare */
#define EPIT_CNR 0x10  /* counter, counts down */

#define EPIT_CR_EN BIT(0)
#define EPIT_CR_ENMOD BIT(1)   /* start from the load value when enabled */
#define EPIT_CR_OCIEN BIT(2)   /* interrupt on compare */
#define EPIT_CR_RLD BIT(3)     /* 0: free-running, 1: set-and-forget */
#define EPIT_CR_WAITEN BIT(19) /* keep counting in wait mode */
#define EPIT_CR_CLKSRC GENMASK(25, 24)
#define EPIT_CR_CLKSRC_HIGHFREQ 2

#define EPIT_SR_OCIF BIT(0) /* write 1 to clear */

#endif
