// SPDX-License-Identifier: GPL-2.0
/*
 * readlat [-t threshold_us] [-d seconds]: trace slowdev_read(), print the reads
 * that take longer than the threshold and, at the end, the histograms.
 */
#include <bpf/bpf.h>
#include <bpf/libbpf.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#include "readlat.h"
#include "readlat.skel.h"

static int print_event(void *ctx, void *data, size_t size)
{
	const struct event *event = data;

	printf("slow comm=%s pid=%u minor=%u us=%u\n", event->comm, event->pid,
	       event->minor, event->us);
	return 0;
}

static void print_histograms(int map)
{
	__u32 minor, slot;

	for (minor = 0; minor < MINORS; minor++) {
		for (slot = 0; slot < SLOTS; slot++) {
			__u32 key = minor * SLOTS + slot;
			__u64 count;

			if (bpf_map_lookup_elem(map, &key, &count))
				continue;
			if (count)
				printf("hist minor=%u low_us=%u count=%llu\n",
				       minor, slot ? 1u << slot : 0,
				       (unsigned long long)count);
		}
	}
}

int main(int argc, char **argv)
{
	unsigned int threshold = 1000, seconds = 10;
	struct ring_buffer *events = NULL;
	struct readlat_bpf *skel;
	time_t end;
	int opt, err = 1;

	while ((opt = getopt(argc, argv, "t:d:")) != -1) {
		if (opt == 't') {
			threshold = strtoul(optarg, NULL, 0);
		} else if (opt == 'd') {
			seconds = strtoul(optarg, NULL, 0);
		} else {
			fprintf(stderr, "usage: %s [-t us] [-d seconds]\n",
				argv[0]);
			return 1;
		}
	}

	skel = readlat_bpf__open();
	if (!skel)
		return 1;
	skel->rodata->threshold_us = threshold;
	if (readlat_bpf__load(skel) || readlat_bpf__attach(skel))
		goto out;
	events = ring_buffer__new(bpf_map__fd(skel->maps.events), print_event,
				  NULL, NULL);
	if (!events)
		goto out;

	printf("ready\n");
	fflush(stdout);
	end = time(NULL) + seconds;
	while (time(NULL) < end)
		ring_buffer__poll(events, 100);
	ring_buffer__consume(events);
	print_histograms(bpf_map__fd(skel->maps.hist));
	err = 0;
out:
	ring_buffer__free(events);
	/* Destroying the skeleton detaches the probes. */
	readlat_bpf__destroy(skel);
	return err;
}
