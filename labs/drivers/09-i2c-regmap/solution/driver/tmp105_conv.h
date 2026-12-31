/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Between the temperature registers of the TMP105 and millidegrees Celsius.
 * The registers hold two's complement, in steps of 1/16 degree, in bits 15:4.
 */
#ifndef TMP105_CONV_H
#define TMP105_CONV_H

#include <linux/math.h>
#include <linux/minmax.h>
#include <linux/types.h>

/* The lowest and the highest value a register can hold */
#define TMP105_MIN_MC (-128000L)
#define TMP105_MAX_MC 127937L

static inline long tmp105_reg_to_mc(u16 reg)
{
	/* The shift keeps the sign and drops the unused bits */
	return ((s16)reg >> 4) * 1000L / 16;
}

/* The nearest register value; what does not fit is clamped */
static inline u16 tmp105_mc_to_reg(long mc)
{
	mc = clamp(mc, TMP105_MIN_MC, TMP105_MAX_MC);
	return DIV_ROUND_CLOSEST(mc * 16, 1000L) * 16;
}

#endif
