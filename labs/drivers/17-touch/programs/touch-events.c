// SPDX-License-Identifier: GPL-2.0
/*
 * Open the input device "gt911-mini" and print its axes, then one line for
 * every frame it sends, for as many seconds as the argument says:
 *
 *	frame touch=1 <tracking id>:<x>,<y> ...
 *
 * with the contacts in slot order. "ready" means that the device is open.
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

#define MAX_SLOTS 16

/* The argument of EVIOCGMTSLOTS */
struct slot_values {
	__u32 code;
	__s32 values[MAX_SLOTS];
};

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
	/* Only changes are sent, so start from what the device has now. */
	struct slot_values id = { .code = ABS_MT_TRACKING_ID };
	struct slot_values x = { .code = ABS_MT_POSITION_X };
	struct slot_values y = { .code = ABS_MT_POSITION_Y };
	struct input_absinfo abs_x, abs_y, abs_slot;
	struct pollfd pfd = { .events = POLLIN };
	int slot, slots, touch = 0, i;
	struct input_event event;
	time_t end;

	if (argc != 2) {
		fprintf(stderr, "usage: %s <seconds>\n", argv[0]);
		return 1;
	}
	setvbuf(stdout, NULL, _IOLBF, 0);
	pfd.fd = open_by_name("gt911-mini");
	if (pfd.fd < 0) {
		printf("there is no input device named gt911-mini\n");
		return 1;
	}
	if (ioctl(pfd.fd, EVIOCGABS(ABS_MT_POSITION_X), &abs_x) ||
	    ioctl(pfd.fd, EVIOCGABS(ABS_MT_POSITION_Y), &abs_y) ||
	    ioctl(pfd.fd, EVIOCGABS(ABS_MT_SLOT), &abs_slot) ||
	    ioctl(pfd.fd, EVIOCGMTSLOTS(sizeof(id)), &id) < 0 ||
	    ioctl(pfd.fd, EVIOCGMTSLOTS(sizeof(x)), &x) < 0 ||
	    ioctl(pfd.fd, EVIOCGMTSLOTS(sizeof(y)), &y) < 0) {
		perror("this is not a multitouch device");
		return 1;
	}
	slot = abs_slot.value;
	slots = abs_slot.maximum + 1;
	if (slots > MAX_SLOTS)
		slots = MAX_SLOTS;
	printf("axis x %d %d\n", abs_x.minimum, abs_x.maximum);
	printf("axis y %d %d\n", abs_y.minimum, abs_y.maximum);
	printf("slots %d\n", slots);
	printf("ready\n");

	end = time(NULL) + atoi(argv[1]);
	while (time(NULL) < end) {
		if (poll(&pfd, 1, 100) <= 0)
			continue;
		/* Fails once the device is gone. */
		if (read(pfd.fd, &event, sizeof(event)) != sizeof(event))
			break;
		if (event.type == EV_KEY && event.code == BTN_TOUCH) {
			touch = event.value;
		} else if (event.type == EV_ABS && event.code == ABS_MT_SLOT) {
			slot = event.value;
		} else if (event.type == EV_ABS && slot < slots) {
			if (event.code == ABS_MT_TRACKING_ID)
				id.values[slot] = event.value;
			else if (event.code == ABS_MT_POSITION_X)
				x.values[slot] = event.value;
			else if (event.code == ABS_MT_POSITION_Y)
				y.values[slot] = event.value;
		} else if (event.type == EV_SYN && event.code == SYN_REPORT) {
			printf("frame touch=%d", touch);
			for (i = 0; i < slots; i++)
				if (id.values[i] >= 0)
					printf(" %d:%d,%d", id.values[i],
					       x.values[i], y.values[i]);
			printf("\n");
		}
	}
	return 0;
}
