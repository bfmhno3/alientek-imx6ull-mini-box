// SPDX-License-Identifier: GPL-2.0
/* Try /dev/memo from user space. Expects the default size of 4096. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "memo.h"

#define SIZE 4096

static void check(int ok, const char *what)
{
	printf("%s: %s\n", ok ? "pass" : "fail", what);
}

/* The whole content, read from the start */
static ssize_t contents(int fd, char *buf)
{
	ssize_t n, total = 0;

	if (lseek(fd, 0, SEEK_SET))
		return -1;
	while ((n = read(fd, buf + total, SIZE - total)) > 0)
		total += n;
	return n < 0 ? -1 : total;
}

int main(void)
{
	static const char zeros[10];
	struct memo_info info = { 0 };
	/* volatile: or the compiler objects to what these tests are about */
	void *volatile bad = (void *)1;
	char buf[SIZE], fill[100];
	struct stat st;
	int fd;

	fd = open("/dev/memo", O_RDWR | O_TRUNC);
	if (fd < 0 || fstat(fd, &st) || !S_ISCHR(st.st_mode)) {
		printf("fail: there is no character device /dev/memo\n");
		return 1;
	}
	check(write(fd, "hello", 5) == 5 && contents(fd, buf) == 5 &&
		      !memcmp(buf, "hello", 5),
	      "what is written is read back");
	check(lseek(fd, 0, SEEK_END) == 5,
	      "the end of the file is what was written");
	check(lseek(fd, 1, SEEK_SET) == 1 && write(fd, "EY", 2) == 2 &&
		      contents(fd, buf) == 5 && !memcmp(buf, "hEYlo", 5),
	      "a seek and a write overwrite in place");

	memset(fill, 'a', sizeof(fill));
	lseek(fd, 0, SEEK_SET);
	write(fd, fill, sizeof(fill));
	close(fd);
	fd = open("/dev/memo", O_RDWR | O_TRUNC);
	check(contents(fd, buf) == 0, "O_TRUNC empties the buffer");
	check(lseek(fd, 10, SEEK_SET) == 10 && write(fd, "x", 1) == 1 &&
		      contents(fd, buf) == 11 && !memcmp(buf, zeros, 10),
	      "what a seek skipped reads as zeros");

	check(lseek(fd, SIZE - 3, SEEK_SET) == SIZE - 3 &&
		      write(fd, "12345678", 8) == 3,
	      "a write that does not fit is short");
	check(write(fd, "4", 1) == -1 && errno == ENOSPC,
	      "a write at the end of the buffer gives ENOSPC");
	check(lseek(fd, SIZE + 1, SEEK_SET) == -1 && errno == EINVAL,
	      "a seek past the buffer gives EINVAL");

	lseek(fd, 0, SEEK_SET);
	check(write(fd, bad, 4) == -1 && errno == EFAULT,
	      "a write from a bad address gives EFAULT");
	check(read(fd, bad, 4) == -1 && errno == EFAULT,
	      "a read to a bad address gives EFAULT");

	check(!ioctl(fd, MEMO_IOC_GET_INFO, &info) && info.size == SIZE &&
		      info.used == SIZE,
	      "MEMO_IOC_GET_INFO reports size and use");
	check(ioctl(fd, MEMO_IOC_GET_INFO, bad) == -1 && errno == EFAULT,
	      "an ioctl with a bad address gives EFAULT");
	check(!ioctl(fd, MEMO_IOC_CLEAR) && contents(fd, buf) == 0,
	      "MEMO_IOC_CLEAR empties the buffer");
	check(ioctl(fd, _IO('x', 9)) == -1 && errno == ENOTTY,
	      "an unknown ioctl gives ENOTTY");
	close(fd);
	return 0;
}
