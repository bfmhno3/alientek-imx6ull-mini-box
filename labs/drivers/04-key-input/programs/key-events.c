// SPDX-License-Identifier: GPL-2.0
/*
 * Open the input device "mini-key" and print the key events it sends, for as
 * many seconds as the argument says. "ready" means that it is open.
 */
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

static int open_by_name(const char *wanted)
{
	char path[32], name[64];
	int i, fd;

	for (i = 0; i < 32; i++) {
		snprintf(path, sizeof(path), "/dev/input/event%d", i);
		fd = open(path, O_RDONLY);
		if (fd < 0)
			continue;
		if (ioctl(fd, EVIOCGNAME(sizeof(name)), name) > 0 &&
		    !strcmp(name, wanted))
			return fd;
		close(fd);
	}
	return -1;
}

int main(int argc, char **argv)
{
	struct input_event event;
	struct pollfd pfd = { .events = POLLIN };
	time_t end;

	if (argc != 2) {
		fprintf(stderr, "usage: %s <seconds>\n", argv[0]);
		return 1;
	}
	setvbuf(stdout, NULL, _IOLBF, 0);
	pfd.fd = open_by_name("mini-key");
	if (pfd.fd < 0) {
		printf("there is no input device named mini-key\n");
		return 1;
	}
	printf("ready\n");
	end = time(NULL) + atoi(argv[1]);
	while (time(NULL) < end) {
		if (poll(&pfd, 1, 100) <= 0)
			continue;
		/* Fails once the device is gone. */
		if (read(pfd.fd, &event, sizeof(event)) != sizeof(event))
			break;
		if (event.type == EV_KEY)
			printf("code %u value %d\n", event.code, event.value);
	}
	return 0;
}
