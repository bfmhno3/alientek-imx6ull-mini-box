// SPDX-License-Identifier: GPL-2.0
/*
 * readlat [-t threshold_us] [-d seconds]: trace slowdev_read(), print the reads
 * that take longer than the threshold and, at the end, the histograms.
 */
#include <bpf/bpf.h>
#include <bpf/libbpf.h>
#include <stdio.h>

#include "readlat.h"
#include "readlat.skel.h"

int main(int argc, char **argv)
{
	/*
	 * TODO(lab): read the options, then open, load and attach the skeleton
	 * (readlat_bpf__open() and friends). Once attached, print "ready" and
	 * flush. Until the time is up, print the events as
	 *   slow comm=<name> pid=<pid> minor=<minor> us=<us>
	 * and then a line for each slot of the histograms that is not empty:
	 *   hist minor=<minor> low_us=<lower bound> count=<count>
	 */
	fprintf(stderr, "readlat: not written yet\n");
	return 1;
}
