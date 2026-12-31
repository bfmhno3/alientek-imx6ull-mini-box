// SPDX-License-Identifier: GPL-2.0
/* How long slowdev_read() takes, as histograms for each minor number */
/* First: the headers of libbpf need its types. */
#include <linux/bpf.h>

#include <bpf/bpf_core_read.h>
#include <bpf/bpf_helpers.h>

#include "readlat.h"

char LICENSE[] SEC("license") = "GPL";

/*
 * The kernel is 32-bit, but a BPF program's long and pointers are 64-bit. So
 * the registers are described here, and not read with the macros of
 * bpf_tracing.h.
 */
struct arm_regs {
	__u32 r[18];
};

/*
 * Only the members that are used. CO-RE finds their place in the running
 * kernel. A pointer of the kernel has 4 bytes, so only 4 may be read of it.
 */
struct inode {
	__u32 i_rdev;
} __attribute__((preserve_access_index));

struct file {
	void *f_inode;
} __attribute__((preserve_access_index));

/* Set by the loader before the program is loaded */
const volatile __u32 threshold_us = 1000;

struct start {
	__u64 ns;
	__u32 minor;
};

struct {
	__uint(type, BPF_MAP_TYPE_HASH);
	__uint(max_entries, 128);
	__type(key, __u32); /* thread */
	__type(value, struct start);
} starts SEC(".maps");

struct {
	__uint(type, BPF_MAP_TYPE_ARRAY);
	__uint(max_entries, MINORS *SLOTS);
	__type(key, __u32);
	__type(value, __u64);
} hist SEC(".maps");

struct {
	__uint(type, BPF_MAP_TYPE_RINGBUF);
	__uint(max_entries, 16 * 1024);
} events SEC(".maps");

SEC("kprobe/slowdev_read")
int read_entry(struct arm_regs *ctx)
{
	const struct file *file = (void *)(long)ctx->r[0];
	const struct inode *inode;
	__u32 tid = bpf_get_current_pid_tgid();
	__u32 pointer = 0, rdev = 0;
	struct start start;

	bpf_core_read(&pointer, sizeof(pointer), &file->f_inode);
	inode = (void *)(long)pointer;
	bpf_core_read(&rdev, sizeof(rdev), &inode->i_rdev);

	start.minor = rdev & 0xfffff; /* MINOR() */
	start.ns = bpf_ktime_get_ns();
	bpf_map_update_elem(&starts, &tid, &start, BPF_ANY);
	return 0;
}

SEC("kretprobe/slowdev_read")
int read_return(void *ctx)
{
	__u32 tid = bpf_get_current_pid_tgid();
	__u32 us, slot, key;
	struct start *start;
	struct event *event;
	__u64 *count;

	start = bpf_map_lookup_elem(&starts, &tid);
	if (!start)
		return 0;
	/* Fits 32 bits for anything below 4 s; no 64-bit division needed. */
	us = (__u32)(bpf_ktime_get_ns() - start->ns) / 1000;

	for (slot = 0; slot < SLOTS - 1; slot++)
		if (us >> slot <= 1)
			break;
	key = start->minor * SLOTS + slot;
	count = bpf_map_lookup_elem(&hist, &key);
	if (count)
		__sync_fetch_and_add(count, 1);

	if (us >= threshold_us) {
		event = bpf_ringbuf_reserve(&events, sizeof(*event), 0);
		if (event) {
			bpf_get_current_comm(event->comm, sizeof(event->comm));
			event->pid = bpf_get_current_pid_tgid() >> 32;
			event->minor = start->minor;
			event->us = us;
			bpf_ringbuf_submit(event, 0);
		}
	}
	bpf_map_delete_elem(&starts, &tid);
	return 0;
}
