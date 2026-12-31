// SPDX-License-Identifier: GPL-2.0
/*
 * Exercise /dev/dmacopy. Without an argument, test mappings and copies.
 * "stall": expect a copy to time out. "hold": map, close and sleep.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "dmacopy.h"

#define DEVICE "/dev/dmacopy"

static void check(int ok, const char *what)
{
	printf("%s: %s\n", ok ? "pass" : "FAIL", what);
}

static size_t buffer_size(void)
{
	FILE *file = fopen("/sys/module/dmacopy/parameters/size", "r");
	size_t size = 0;

	if (!file)
		return 0;
	if (fscanf(file, "%zu", &size) != 1)
		size = 0;
	fclose(file);
	return size;
}

static unsigned char *map(int fd, size_t length, int flags, size_t offset)
{
	return mmap(NULL, length, PROT_READ | PROT_WRITE, flags, fd, offset);
}

static int copy(int fd, __u32 len)
{
	return ioctl(fd, DMACOPY_IOC_COPY, &len) ? errno : 0;
}

/* Copy len bytes; they must arrive, and the rest of dst must not change. */
static int copy_is_right(int fd, unsigned char *src, unsigned char *dst,
			 size_t size, size_t len, unsigned int seed)
{
	size_t i;

	for (i = 0; i < size; i++) {
		src[i] = i * 7 + i / 251 + seed;
		dst[i] = 0xee;
	}
	if (copy(fd, len) || memcmp(dst, src, len))
		return 0;
	for (i = len; i < size; i++)
		if (dst[i] != 0xee)
			return 0;
	return 1;
}

static int refused(const void *mapping, int error)
{
	return mapping == MAP_FAILED && errno == error;
}

int main(int argc, char **argv)
{
	size_t size = buffer_size(), page = sysconf(_SC_PAGESIZE);
	unsigned char *src, *dst;
	int fd = open(DEVICE, O_RDWR);
	size_t i;
	int ok;

	if (fd < 0 || !size) {
		perror(DEVICE);
		return 1;
	}

	if (argc > 1 && !strcmp(argv[1], "stall")) {
		check(copy(fd, size) == ETIMEDOUT,
		      "a copy that never completes gives ETIMEDOUT");
		return 0;
	}

	src = map(fd, size, MAP_SHARED, 0);
	dst = map(fd, size, MAP_SHARED, size);
	if (src == MAP_FAILED || dst == MAP_FAILED) {
		perror("mmap");
		return 1;
	}

	if (argc > 1 && !strcmp(argv[1], "hold")) {
		close(fd);
		puts("mapped");
		fflush(stdout);
		sleep(3);
		src[0] = dst[0];
		return 0;
	}
	check(1, "the source and destination buffers can be mapped");

	for (i = 0, ok = 1; i < size; i++)
		ok &= !src[i] && !dst[i];
	/* Only true right after the module was loaded. */
	check(ok, "the buffers start out zeroed");

	check(copy_is_right(fd, src, dst, size, 1, 1),
	      "a copy of 1 byte is right");
	check(copy_is_right(fd, src, dst, size, 4096, 2),
	      "a copy of 4096 bytes is right");
	check(copy_is_right(fd, src, dst, size, size, 3),
	      "a copy of the whole buffer is right");

	memset(dst, 0xee, size);
	check(copy(fd, 0) == EINVAL, "a copy of 0 bytes gives EINVAL");
	check(copy(fd, size + 1) == EINVAL && dst[0] == 0xee,
	      "a copy longer than the buffer gives EINVAL");
	check(ioctl(fd, DMACOPY_IOC_COPY, NULL) && errno == EFAULT,
	      "an ioctl with a bad address gives EFAULT");
	check(ioctl(fd, _IO('D', 1)) && errno == ENOTTY,
	      "an unknown ioctl gives ENOTTY");

	check(refused(map(fd, 2 * size + page, MAP_SHARED, 0), ENXIO) &&
		      refused(map(fd, 2 * page, MAP_SHARED, 2 * size - page),
			      ENXIO) &&
		      refused(map(fd, page, MAP_SHARED, 2 * size), ENXIO),
	      "a mapping past the end fails");
	check(refused(map(fd, size, MAP_PRIVATE, 0), EINVAL),
	      "a private mapping is refused");

	/* The mappings hold the file, not the descriptor. */
	close(fd);
	memset(src, 0x5a, size);
	fd = open(DEVICE, O_RDWR);
	check(fd >= 0 && !copy(fd, size) && !memcmp(dst, src, size),
	      "the mappings survive close");
	return 0;
}
