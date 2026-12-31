// SPDX-License-Identifier: GPL-2.0
/*
 * lookup-test get <key> | update <key> <value> | stats: one operation.
 * lookup-test run: one process makes 300 updates and reads each value back,
 * another one makes 500 lookups at the same time; both report how long they
 * took. Gives up after 60 s.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "lookup.h"

#define UPDATES 300
#define LOOKUPS 500

static int fd;

static long long now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

static __u32 get(__u32 key)
{
	struct lookup_pair pair = { key, 0 };

	if (ioctl(fd, LOOKUP_GET, &pair)) {
		perror("LOOKUP_GET");
		exit(1);
	}
	return pair.value;
}

static void update(__u32 key, __u32 value)
{
	struct lookup_pair pair = { key, value };

	if (ioctl(fd, LOOKUP_UPDATE, &pair)) {
		perror("LOOKUP_UPDATE");
		exit(1);
	}
}

static struct lookup_stats stats(void)
{
	struct lookup_stats s;

	if (ioctl(fd, LOOKUP_STATS, &s)) {
		perror("LOOKUP_STATS");
		exit(1);
	}
	return s;
}

static void writer(void)
{
	long long start = now_ms();
	__u32 i;

	for (i = 0; i < UPDATES; i++) {
		update(i % LOOKUP_KEYS, i + 1);
		if (get(i % LOOKUP_KEYS) != i + 1) {
			printf("fail: an update is not seen right after it\n");
			exit(1);
		}
	}
	printf("updates: %lld ms\n", now_ms() - start);
	printf("pass: every update is seen right after it\n");
}

static void reader(void)
{
	long long start = now_ms();
	int i;

	for (i = 0; i < LOOKUPS; i++) {
		get(i % LOOKUP_KEYS);
		usleep(200);
	}
	printf("lookups: %lld ms\n", now_ms() - start);
}

static int run(void)
{
	struct lookup_stats before = stats(), after;
	int tries, left = 2, i;

	for (i = 0; i < 2; i++) {
		if (!fork()) {
			i ? reader() : writer();
			fflush(stdout);
			exit(0);
		}
	}
	for (tries = 0; left && tries < 600; tries++) {
		int status;

		while (waitpid(-1, &status, WNOHANG) > 0) {
			if (status)
				return 1;
			left--;
		}
		usleep(100000);
	}
	if (left) {
		printf("fail: not finished after 60 s\n");
		return 1;
	}
	after = stats();
	if (after.updates - before.updates == UPDATES &&
	    after.lookups - before.lookups == LOOKUPS + UPDATES)
		printf("pass: the statistics count every call\n");
	else
		printf("fail: the statistics count %u updates, %u lookups\n",
		       after.updates - before.updates,
		       after.lookups - before.lookups);
	return 0;
}

int main(int argc, char **argv)
{
	fd = open("/dev/lookup", O_RDWR);
	if (fd < 0) {
		perror("/dev/lookup");
		return 1;
	}
	if (argc == 3 && !strcmp(argv[1], "get")) {
		printf("%u\n", get(atoi(argv[2])));
		return 0;
	}
	if (argc == 4 && !strcmp(argv[1], "update")) {
		update(atoi(argv[2]), atoi(argv[3]));
		return 0;
	}
	if (argc == 2 && !strcmp(argv[1], "stats")) {
		struct lookup_stats s = stats();

		printf("lookups %u updates %u\n", s.lookups, s.updates);
		return 0;
	}
	if (argc == 2 && !strcmp(argv[1], "run"))
		return run();
	fprintf(stderr,
		"usage: %s get <key> | update <key> <value> | stats | run\n",
		argv[0]);
	return 1;
}
