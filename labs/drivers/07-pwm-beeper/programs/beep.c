// SPDX-License-Identifier: GPL-2.0
/* Sound the buzzer through its input device: beep [-t <hz>] on|off|<ms> */
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define DEVICE_NAME "mini-beeper"

static int open_beeper(void)
{
	char path[32], name[64];

	for (int i = 0; i < 32; i++) {
		snprintf(path, sizeof(path), "/dev/input/event%d", i);
		int fd = open(path, O_RDWR);

		if (fd < 0)
			continue;
		if (ioctl(fd, EVIOCGNAME(sizeof(name)), name) > 0 &&
		    !strcmp(name, DEVICE_NAME))
			return fd;
		close(fd);
	}
	return -1;
}

static void send(int fd, int code, int value)
{
	struct input_event event = {
		.type = EV_SND,
		.code = code,
		.value = value,
	};

	if (write(fd, &event, sizeof(event)) != sizeof(event)) {
		perror("write");
		exit(1);
	}
}

int main(int argc, char **argv)
{
	int code = SND_BELL, value = 1;

	if (argc == 4 && !strcmp(argv[1], "-t")) {
		code = SND_TONE;
		value = atoi(argv[2]);
		argv += 2;
		argc -= 2;
	}
	if (argc != 2) {
		fprintf(stderr, "usage: beep [-t <hz>] on|off|<ms>\n");
		return 1;
	}

	int fd = open_beeper();

	if (fd < 0) {
		fprintf(stderr, "no input device named %s\n", DEVICE_NAME);
		return 1;
	}

	unsigned long sounds = 0;

	if (ioctl(fd, EVIOCGBIT(EV_SND, sizeof(sounds)), &sounds) >= 0 &&
	    (sounds & (1UL << SND_BELL)) && (sounds & (1UL << SND_TONE)))
		printf("pass: the buzzer offers SND_BELL and SND_TONE\n");

	if (!strcmp(argv[1], "on")) {
		send(fd, code, value);
	} else if (!strcmp(argv[1], "off")) {
		send(fd, code, 0);
	} else {
		send(fd, code, value);
		usleep(atoi(argv[1]) * 1000);
		send(fd, code, 0);
	}
	close(fd);
	return 0;
}
