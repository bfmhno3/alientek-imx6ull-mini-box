// SPDX-License-Identifier: GPL-2.0
/* How long slowdev_read() takes, as histograms for each minor number */
/* First: the headers of libbpf need its types. */
#include <linux/bpf.h>

#include <bpf/bpf_core_read.h>
#include <bpf/bpf_helpers.h>

#include "readlat.h"

char LICENSE[] SEC("license") = "GPL";

/* The registers of the 32-bit kernel: r0 to r15, cpsr and orig_r0 */
struct arm_regs {
	__u32 r[18];
};

/* TODO(lab): the kernel's structures, with the members that you need */

/* TODO(lab): the threshold, and the maps: start times, histograms, events */

SEC("kprobe/slowdev_read")
int read_entry(struct arm_regs *ctx)
{
	/* TODO(lab): remember when this thread entered, and for which minor */
	return 0;
}

/* TODO(lab): the return: histogram and, above the threshold, an event */
