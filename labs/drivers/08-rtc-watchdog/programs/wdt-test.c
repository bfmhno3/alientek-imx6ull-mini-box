// SPDX-License-Identifier: GPL-2.0
/*
 * Use /dev/watchdog0 the way a supervisor would, then close it without "V" and
 * stop feeding it: a working driver lets the system reset. Takes about half a
 * minute.
 */
#include <fcntl.h>
#include <linux/watchdog.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define DEVICE "/dev/watchdog0"
#define TIMEOUT 8
#define PRETIMEOUT 2
/* Longer than TIMEOUT: only something that pings keeps the system up. */
#define LONGER (TIMEOUT + 4)

static int failed;

static void check(int ok, const char *what)
{
	printf("%s: %s\n", ok ? "pass" : "fail", what);
	failed |= !ok;
}

static int set(int fd, unsigned long set_request, unsigned long get_request,
	       int value)
{
	int now = -1;

	if (ioctl(fd, set_request, &value) || ioctl(fd, get_request, &now))
		return -1;
	return now;
}

int main(void)
{
	int fd, i, ok = 1;

	setvbuf(stdout, NULL, _IOLBF, 0);
	fd = open(DEVICE, O_WRONLY);
	if (fd < 0) {
		perror("fail: open " DEVICE);
		return 1;
	}

	check(set(fd, WDIOC_SETTIMEOUT, WDIOC_GETTIMEOUT, 200) == 200,
	      "a time-out longer than the hardware's is accepted");
	check(set(fd, WDIOC_SETTIMEOUT, WDIOC_GETTIMEOUT, TIMEOUT) == TIMEOUT,
	      "the time-out can be set");
	check(set(fd, WDIOC_SETPRETIMEOUT, WDIOC_GETPRETIMEOUT, PRETIMEOUT) ==
		      PRETIMEOUT,
	      "the pretimeout can be set");

	for (i = 0; i < LONGER; i++) {
		sleep(1);
		ok &= !ioctl(fd, WDIOC_KEEPALIVE, 0);
	}
	check(ok, "fed for longer than the time-out");

	/* "V" asks to stop. This hardware cannot: the kernel has to feed it. */
	ok = write(fd, "V", 1) == 1;
	ok &= !close(fd);
	sleep(LONGER);
	check(ok, "alive after a magic close");

	fd = open(DEVICE, O_WRONLY);
	check(fd >= 0, "the watchdog can be opened again");
	if (failed)
		return 1;

	/*
	 * Closed without "V", nobody may feed it: not this program, and not the
	 * kernel on its behalf.
	 */
	printf("starving: the reset is due in %d s\n", TIMEOUT);
	close(fd);
	for (;;)
		pause();
}
