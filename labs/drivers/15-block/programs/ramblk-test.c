// SPDX-License-Identifier: GPL-2.0
/*
 * Read, write and discard /dev/ramblk0 with O_DIRECT, so that every access
 * reaches the driver as it was made. Run it on a freshly loaded module: it
 * relies on the parts it has not written being empty.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <linux/fs.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define DEVICE "/dev/ramblk0"
#define PAGE 4096
#define REGION (1024 * 1024)
#define BASE (4 * 1024 * 1024)

static int fd;
/* Off a page boundary, so that pages of memory and of the disk do not line up
 */
static unsigned char *buffer;
/* What the REGION bytes at BASE of the disk have to contain */
static unsigned char shadow[REGION];

static void check(int ok, const char *what)
{
	printf("%s: %s\n", ok ? "pass" : "FAIL", what);
}

static long pages(void)
{
	FILE *file = fopen("/sys/block/ramblk0/pages", "r");
	long n = -1000000;

	if (!file)
		return n;
	if (fscanf(file, "%ld", &n) != 1)
		n = -1000000;
	fclose(file);
	return n;
}

static int disk_read(size_t length, off_t offset)
{
	memset(buffer, 0xaa, length);
	return pread(fd, buffer, length, offset) == (ssize_t)length;
}

/* Write random bytes at this offset into the region. */
static int region_write(size_t offset, size_t length)
{
	size_t i;

	for (i = 0; i < length; i++)
		buffer[i] = rand();
	memcpy(shadow + offset, buffer, length);
	return pwrite(fd, buffer, length, BASE + offset) == (ssize_t)length;
}

static int region_matches(size_t offset, size_t length)
{
	return disk_read(length, BASE + offset) &&
	       !memcmp(buffer, shadow + offset, length);
}

/* Discard this part of the region. It has to read as zeros afterwards. */
static int region_discard(size_t offset, size_t length)
{
	uint64_t range[2] = { BASE + offset, length };

	memset(shadow + offset, 0, length);
	return !ioctl(fd, BLKDISCARD, range);
}

int main(void)
{
	size_t block, blocks, i;
	uint64_t size;
	long before;
	int sector;
	int ok;

	fd = open(DEVICE, O_RDWR | O_DIRECT);
	if (fd < 0 || ioctl(fd, BLKSSZGET, &sector) ||
	    ioctl(fd, BLKGETSIZE64, &size) ||
	    posix_memalign((void **)&buffer, PAGE, REGION + PAGE)) {
		perror(DEVICE);
		return 1;
	}
	buffer += 512;
	block = sector;
	blocks = REGION / block;
	srand(1);

	before = pages();
	ok = disk_read(REGION, BASE);
	for (i = 0; i < REGION; i++)
		ok &= !buffer[i];
	check(ok, "what was never written reads as zeros");
	check(before >= 0 && pages() == before, "reading allocates no page");

	for (i = 0; i < block; i++)
		buffer[i] = i * 3 + 1;
	ok = pwrite(fd, buffer, block, size - block) == (ssize_t)block;
	check(ok && pages() == before + 1,
	      "a write of one block allocates one page");
	ok = disk_read(block, size - block);
	for (i = 0; i < block; i++)
		ok &= buffer[i] == (unsigned char)(i * 3 + 1);
	check(ok, "the last block of the disk can be written and read");

	/* Odd block numbers and lengths: no access is aligned to a page. */
	ok = 1;
	for (i = 0; i < 200 && ok; i++) {
		size_t start = (rand() % (blocks / 2 - 16)) * 2 + 1;

		ok = region_write(start * block, (rand() % 16 + 1) * block);
	}
	for (i = 0; i < 200 && ok; i++) {
		size_t start = (rand() % (blocks / 2 - 16)) * 2 + 1;

		ok = region_matches(start * block, (rand() % 16 + 1) * block);
	}
	check(ok && region_matches(0, REGION),
	      "a random pattern at odd block offsets reads back");

	ok = region_write(0, REGION);
	before = pages();
	ok &= region_discard(16 * PAGE, 32 * PAGE);
	check(ok && pages() == before - 32,
	      "discard frees the pages of the range");
	check(ok && region_matches(0, REGION),
	      "a discarded range reads as zeros and its neighbours are kept");

	if (block < PAGE) {
		before = pages();
		ok = region_discard(block, block);
		check(ok && pages() == before && region_matches(0, PAGE),
		      "discarding part of a page zeroes it and keeps the page");

		/* The end of one page, two whole ones, the start of a fourth */
		before = pages();
		ok = region_discard(64 * PAGE + block, 3 * PAGE);
		check(ok && pages() == before - 2 &&
			      region_matches(64 * PAGE, 4 * PAGE),
		      "an unaligned discard frees only the pages it covers");
	}
	return 0;
}
