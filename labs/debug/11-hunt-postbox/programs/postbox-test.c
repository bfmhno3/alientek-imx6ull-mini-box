// SPDX-License-Identifier: GPL-2.0
/*
 * postbox-test post <text> | flush | stats: one operation on /dev/postbox.
 * postbox-test run: 50 times post 8 messages and flush. It gives up after 10 s,
 * even if a call never returns.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include "postbox.h"

#define ROUNDS 50
#define MESSAGES 8

static int rounds(int fd)
{
	int round, i;

	for (round = 0; round < ROUNDS; round++) {
		struct postbox_stats stats;

		for (i = 0; i < MESSAGES; i++) {
			if (write(fd, "letter", 6) != 6) {
				perror("write");
				return 1;
			}
		}
		if (ioctl(fd, POSTBOX_FLUSH) ||
		    ioctl(fd, POSTBOX_STATS, &stats)) {
			perror("ioctl");
			return 1;
		}
		if (stats.delivered != stats.posted) {
			printf("fail: after flush %u of %u are delivered\n",
			       stats.delivered, stats.posted);
			return 1;
		}
	}
	printf("pass: every flush finds everything delivered\n");
	return 0;
}

/* Run the rounds in a child, so that a stuck call cannot stop the report. */
static int run(int fd)
{
	int tries, status;
	pid_t child = fork();

	if (child < 0)
		return 1;
	if (!child) {
		status = rounds(fd);
		fflush(stdout);
		_exit(status);
	}
	for (tries = 0; tries < 100; tries++) {
		if (waitpid(child, &status, WNOHANG) == child) {
			if (status)
				return 1;
			printf("pass: all rounds finish within 10 s\n");
			return 0;
		}
		usleep(100000);
	}
	printf("fail: not finished after 10 s\n");
	return 1;
}

int main(int argc, char **argv)
{
	struct postbox_stats stats;
	int fd;

	fd = open("/dev/postbox", O_RDWR);
	if (fd < 0) {
		perror("/dev/postbox");
		return 1;
	}
	if (argc == 3 && !strcmp(argv[1], "post")) {
		if (write(fd, argv[2], strlen(argv[2])) < 0) {
			perror("write");
			return 1;
		}
		return 0;
	}
	if (argc == 2 && !strcmp(argv[1], "flush"))
		return ioctl(fd, POSTBOX_FLUSH) ? 1 : 0;
	if (argc == 2 && !strcmp(argv[1], "stats")) {
		if (ioctl(fd, POSTBOX_STATS, &stats))
			return 1;
		printf("posted %u delivered %u\n", stats.posted,
		       stats.delivered);
		return 0;
	}
	if (argc == 2 && !strcmp(argv[1], "run"))
		return run(fd);
	fprintf(stderr, "usage: %s post <text> | flush | stats | run\n",
		argv[0]);
	return 1;
}
