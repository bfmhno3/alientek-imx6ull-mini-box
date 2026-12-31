// SPDX-License-Identifier: GPL-2.0
/*
 * request-test submit <work_us> <timeout_ms>: one request.
 * request-test steady <seconds>: short requests with a generous limit, one
 * after the other.
 * request-test late: 20 requests, over 5 s, that cannot be done in time.
 * steady and late give up after 60 s.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "request.h"

static int fd;

static long long now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

/* 0 or the error, and how long it took */
static int submit(__u32 work_us, __u32 timeout_ms, long long *ms)
{
	struct request_submit s = { work_us, timeout_ms };
	long long start = now_ms();
	int error = ioctl(fd, REQ_SUBMIT, &s) ? errno : 0;

	*ms = now_ms() - start;
	return error;
}

static int steady(int seconds)
{
	long long end = now_ms() + seconds * 1000LL, ms;
	unsigned int count = 0, failed = 0;

	while (now_ms() < end) {
		int error = submit(2000, 400, &ms);

		count++;
		if (error && ++failed <= 3)
			printf("at %lld ms: %s after %lld ms\n", now_ms(),
			       strerror(error), ms);
		/* The share of failures then follows the share of time. */
		usleep(10000);
	}
	if (failed)
		printf("fail: %u of %u requests failed\n", failed, count);
	else
		printf("pass: none of the requests failed\n");
	return 0;
}

static int late(void)
{
	unsigned int i, wrong = 0;
	long long start = now_ms(), ms;

	for (i = 0; i < 20; i++) {
		int error;

		while (now_ms() < start + i * 250)
			usleep(1000);
		error = submit(1000000, 100, &ms);
		if (error != ETIMEDOUT || ms < 100 || ms > 300) {
			printf("at %lld ms: %s after %lld ms\n", now_ms(),
			       error ? strerror(error) : "done", ms);
			wrong++;
		}
	}
	if (wrong)
		printf("fail: %u of 20 did not time out as they should\n",
		       wrong);
	else
		printf("pass: each times out after 100 to 300 ms\n");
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

static int late_child(int unused)
{
	return late();
}

int main(int argc, char **argv)
{
	long long ms;

	fd = open("/dev/request", O_RDWR);
	if (fd < 0) {
		perror("/dev/request");
		return 1;
	}
	if (argc == 4 && !strcmp(argv[1], "submit")) {
		int error = submit(atoi(argv[2]), atoi(argv[3]), &ms);

		printf("%s after %lld ms\n", error ? strerror(error) : "done",
		       ms);
		return !!error;
	}
	if (argc == 3 && !strcmp(argv[1], "steady"))
		return guarded(steady, atoi(argv[2]));
	if (argc == 2 && !strcmp(argv[1], "late"))
		return guarded(late_child, 0);
	fprintf(stderr,
		"usage: %s submit <work_us> <timeout_ms> | steady <seconds> | "
		"late\n",
		argv[0]);
	return 1;
}
