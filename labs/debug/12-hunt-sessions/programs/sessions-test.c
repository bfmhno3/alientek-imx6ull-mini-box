// SPDX-License-Identifier: GPL-2.0
/*
 * sessions-test once: start a session twice, wait and read it.
 * sessions-test run: do that 100 times and check what is read.
 * sessions-test cancel: close sessions before they expire.
 * run and cancel give up after 60 s, even if a call never returns.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include "sessions.h"

#define ROUNDS 100

static int start(int fd, __u32 timeout_ms)
{
	return ioctl(fd, SESS_START, &timeout_ms) ? errno : 0;
}

/* The session's line, "<name> <state>", without the newline */
static int line(int fd, char *buf, size_t size)
{
	ssize_t n = pread(fd, buf, size - 1, 0);

	if (n <= 0)
		return -1;
	buf[n - 1] = 0;
	return 0;
}

/* One session: start, start again, expire, read. 0 if all is as it should. */
static int once(int verbose)
{
	char before[64], after[64], want[80];
	int fd = open("/dev/sessions", O_RDWR), first, second, failed = 1;

	if (fd < 0 || line(fd, before, sizeof(before))) {
		printf("fail: cannot open and read a session\n");
		return 1;
	}
	first = start(fd, 20);
	second = start(fd, 20);
	usleep(100000);
	if (line(fd, after, sizeof(after)))
		after[0] = 0;
	if (verbose)
		printf("before: %s\nSTART: %s\nSTART again: %s\nafter: %s\n",
		       before, strerror(first), strerror(second), after);

	/* "session-7 idle" must have become "session-7 expired" */
	snprintf(want, sizeof(want), "%.*s expired", (int)strcspn(before, " "),
		 before);
	if (first)
		printf("fail: START: %s\n", strerror(first));
	else if (second != EBUSY)
		printf("fail: START while running: %s, not EBUSY\n",
		       strerror(second));
	else if (strcmp(after, want))
		printf("fail: read \"%s\", not \"%s\"\n", after, want);
	else
		failed = 0;
	close(fd);
	return failed;
}

static int run(void)
{
	int i;

	for (i = 0; i < ROUNDS; i++)
		if (once(0))
			return 1;
	printf("pass: all sessions read back as they should\n");
	return 0;
}

static int cancel(void)
{
	char buf[64];
	int i;

	for (i = 0; i < ROUNDS; i++) {
		int fd = open("/dev/sessions", O_RDWR);

		if (fd < 0 || start(fd, 5000) || line(fd, buf, sizeof(buf)) ||
		    !strstr(buf, " running")) {
			printf("fail: cannot start a session\n");
			return 1;
		}
		close(fd);
	}
	printf("pass: sessions can be closed while they run\n");
	return 0;
}

/* Run in a child, so that a stuck call cannot stop the report. */
static int guarded(int (*what)(void))
{
	int tries, status;
	pid_t child = fork();

	if (child < 0)
		return 1;
	if (!child) {
		status = what();
		fflush(stdout);
		_exit(status);
	}
	for (tries = 0; tries < 600; tries++) {
		if (waitpid(child, &status, WNOHANG) == child) {
			if (WIFEXITED(status))
				return WEXITSTATUS(status);
			printf("fail: killed by a signal\n");
			return 1;
		}
		usleep(100000);
	}
	printf("fail: not finished after 60 s\n");
	return 1;
}

int main(int argc, char **argv)
{
	if (argc == 2 && !strcmp(argv[1], "once"))
		return once(1);
	if (argc == 2 && !strcmp(argv[1], "run"))
		return guarded(run);
	if (argc == 2 && !strcmp(argv[1], "cancel"))
		return guarded(cancel);
	fprintf(stderr, "usage: %s once|run|cancel\n", argv[0]);
	return 1;
}
