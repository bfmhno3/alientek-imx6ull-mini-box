/* SPDX-License-Identifier: GPL-2.0 */
/* Numbers that the driver and its test program agree on */
#ifndef PAIRNET_H
#define PAIRNET_H

/* Frames the ring of one direction holds. A power of two. */
#define PAIRNET_RING 64

/* Frames one call of the NAPI poll function may deliver at most */
#define PAIRNET_WEIGHT 16

#endif
