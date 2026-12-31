// SPDX-License-Identifier: GPL-2.0
/*
 * recorder-test check: write and read back.
 * recorder-test fill <count>: write 64 KiB count times.
 * Both give up after 60 s.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "recorder.h"

#define BIG (64 * 1024)

static char out[BIG], in[BIG];

static int same(size_t length, ssize_t want)
{
	int fd = open("/dev/recorder", O_RDWR);
	ssize_t written, got = 0, n;
	size_t i;

	if (fd < 0)
		return 0;
	for (i = 0; i < length; i++)
		out[i] = (i * 7 + i / 4096 + length) & 0xff;
	written = write(fd, out, length);
	while ((n = read(fd, in + got, sizeof(in) - got)) > 0)
		got += n;
	close(fd);
	if (written == want && got == want && !memcmp(in, out, want))
		return 1;
	printf("fail: wrote %zu: write gave %zd, read %zd\n", length, written,
	       got);
	return 0;
}

static int check(int unused)
{
	if (same(100, 100) && same(RECORDER_MAX, RECORDER_MAX))
		printf("pass: what was written reads back\n");
	if (same(BIG, RECORDER_MAX))
		printf("pass: of a long write the first 32 KiB are kept\n");
	return 0;
}

static int fill(int count)
{
	int fd = open("/dev/recorder", O_WRONLY), i;

	if (fd < 0) {
		perror("/dev/recorder");
		return 1;
	}
	for (i = 0; i < count; i++) {
		if (write(fd, out, BIG) != RECORDER_MAX) {
			perror("fail: write");
			return 1;
		}
	}
	printf("pass: wrote %d times\n", count);
	return 0;
}

/* Run in a child, so that a stuck call cannot stop the report. */
static int guarded(int (*what)(int), int argument)
{
	int tries, status;
	pid_t child = fork();

	if (child < 0)
		return 1;
	if (!child) {
		status = what(argument);
		fflush(stdout);
		_exit(status);
	}
	for (tries = 0; tries < 600; tries++) {
		if (waitpid(child, &status, WNOHANG) == child)
			return !WIFEXITED(status) || WEXITSTATUS(status);
		usleep(100000);
	}
	printf("fail: not finished after 60 s\n");
	return 1;
}

int main(int argc, char **argv)
{
	if (argc == 2 && !strcmp(argv[1], "check"))
		return guarded(check, 0);
	if (argc == 3 && !strcmp(argv[1], "fill"))
		return guarded(fill, atoi(argv[2]));
	fprintf(stderr, "usage: %s check | fill <count>\n", argv[0]);
	return 1;
}
