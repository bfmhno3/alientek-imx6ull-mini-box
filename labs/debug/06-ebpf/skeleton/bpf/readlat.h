/* SPDX-License-Identifier: GPL-2.0 */
/* What the eBPF program and its loader share */
#define MINORS 2
/* Slot n counts the reads of 2^n to 2^(n+1)-1 us; slot 0 also those of 0 us. */
#define SLOTS 32

struct event {
	char comm[16];
	__u32 pid;
	__u32 minor;
	__u32 us;
};
