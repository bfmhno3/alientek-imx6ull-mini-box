// SPDX-License-Identifier: GPL-2.0
/*
 * scan-test verify compares /dev/scan with the same computation done here,
 * scan-test bench measures how long 20 requests take.
 */
#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "scan.h"

#define BENCH_REQUESTS 20

static void expected(__u32 seed, __u32 *folded, __u32 *found)
{
	__u32 state = 1, i;

	*folded = 0;
	*found = 0;
	for (i = 0; i < SCAN_TEXT_SIZE - 1; i++)
		*folded += tolower(scan_letter(&state)) * (i / SCAN_CHUNK + 1);
	for (i = 0; i < SCAN_LOOKUPS; i++)
		*found += 7 * ((seed + i * 17) % SCAN_ENTRIES) + 3;
}

static int verify(int fd)
{
	static const __u32 seeds[] = { 0, 1, 4095, 123456789 };
	unsigned int i;

	for (i = 0; i < sizeof(seeds) / sizeof(seeds[0]); i++) {
		struct scan_request request = { .seed = seeds[i] };
		__u32 folded, found;

		expected(seeds[i], &folded, &found);
		if (ioctl(fd, SCAN_IOC_RUN, &request) ||
		    request.folded != folded || request.found != found) {
			printf("fail: seed %u gives %u %u, not %u %u\n",
			       seeds[i], request.folded, request.found, folded,
			       found);
			return 1;
		}
	}
	printf("pass: the results are right\n");
	return 0;
}

static int bench(int fd)
{
	struct timespec start, end;
	__u32 i;

	clock_gettime(CLOCK_MONOTONIC, &start);
	for (i = 0; i < BENCH_REQUESTS; i++) {
		struct scan_request request = { .seed = i };

		if (ioctl(fd, SCAN_IOC_RUN, &request)) {
			perror("SCAN_IOC_RUN");
			return 1;
		}
	}
	clock_gettime(CLOCK_MONOTONIC, &end);
	printf("bench: %lld ms\n",
	       (end.tv_sec - start.tv_sec) * 1000LL +
		       (end.tv_nsec - start.tv_nsec) / 1000000);
	return 0;
}

int main(int argc, char **argv)
{
	int fd = open("/dev/scan", O_RDWR);

	if (fd < 0) {
		perror("/dev/scan");
		return 1;
	}
	if (argc == 2 && !strcmp(argv[1], "verify"))
		return verify(fd);
	if (argc == 2 && !strcmp(argv[1], "bench"))
		return bench(fd);
	fprintf(stderr, "usage: %s verify|bench\n", argv[0]);
	return 1;
}
