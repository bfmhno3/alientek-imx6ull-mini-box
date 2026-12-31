// SPDX-License-Identifier: GPL-2.0
/*
 * slow-reader <minor> <count> <name>: read /dev/slowdev<minor> count times
 * under the given process name.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/prctl.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	char path[32], byte;
	int fd, i, count;

	if (argc != 4) {
		fprintf(stderr, "usage: %s <minor> <count> <name>\n", argv[0]);
		return 1;
	}
	snprintf(path, sizeof(path), "/dev/slowdev%d", atoi(argv[1]));
	count = atoi(argv[2]);
	prctl(PR_SET_NAME, argv[3]);
	fd = open(path, O_RDONLY);
	if (fd < 0) {
		perror(path);
		return 1;
	}
	for (i = 0; i < count; i++) {
		if (read(fd, &byte, 1) != 1) {
			perror("read");
			return 1;
		}
	}
	printf("%s pid=%d read %d times\n", argv[3], getpid(), count);
	return 0;
}
