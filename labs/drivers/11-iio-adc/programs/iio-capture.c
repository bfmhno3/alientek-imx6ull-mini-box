// SPDX-License-Identifier: GPL-2.0
/*
 * iio-capture <channel>=<value>...
 *
 * Let an hrtimer trigger at 100 Hz drive the buffer of the IIO device
 * "adc_mini", read scans of the named voltage channels from its character
 * device, and compare them with the expected raw values. Channels in ascending
 * order, which is the order they have in a scan.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>

#define IIO "/sys/bus/iio/devices"
#define TRIGGER "capture"
#define TRIGGER_DIR "/sys/kernel/config/iio/triggers/hrtimer/" TRIGGER
#define SCANS 20
#define MAX_CHANNELS 10

static char device[64]; /* /sys/bus/iio/devices/iio:deviceN */

static int write_file(const char *dir, const char *name, const char *value)
{
	char path[256];
	int fd, ok;

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	fd = open(path, O_WRONLY);
	if (fd < 0) {
		perror(path);
		return -1;
	}
	ok = write(fd, value, strlen(value)) == (ssize_t)strlen(value);
	if (!ok)
		perror(path);
	close(fd);
	return ok ? 0 : -1;
}

/* Find the entry of IIO whose name attribute is <name>. */
static int find(const char *prefix, const char *name, char *dir, size_t size)
{
	char path[128], line[64];
	FILE *file;

	for (int i = 0; i < 16; i++) {
		snprintf(dir, size, IIO "/%s%d", prefix, i);
		snprintf(path, sizeof(path), "%s/name", dir);
		file = fopen(path, "r");
		if (!file)
			continue;
		line[0] = '\0';
		if (!fgets(line, sizeof(line), file))
			line[0] = '\0';
		fclose(file);
		line[strcspn(line, "\n")] = '\0';
		if (!strcmp(line, name))
			return 0;
	}
	fprintf(stderr, "no %s called %s\n", prefix, name);
	return -1;
}

static int capture(int n, const int *channels, const long *expected)
{
	/* u16 per channel, then the timestamp, aligned to 8 bytes */
	size_t stamp_at = (2 * n + 7) / 8 * 8, size = stamp_at + 8;
	union {
		unsigned char bytes[32];
		uint16_t values[16];
	} scan;
	int64_t stamp, first = 0, last = 0;
	int wrong = 0, unordered = 0, i, fd;
	char path[128];
	long period;

	snprintf(path, sizeof(path), "/dev/%s", strrchr(device, '/') + 1);
	fd = open(path, O_RDONLY);
	if (fd < 0) {
		perror(path);
		return -1;
	}
	if (write_file(device, "buffer/enable", "1"))
		goto fail;

	for (i = 0; i < SCANS; i++) {
		struct pollfd wait = { .fd = fd, .events = POLLIN };

		if (poll(&wait, 1, 2000) != 1 ||
		    read(fd, scan.bytes, size) != (ssize_t)size) {
			fprintf(stderr, "no scan %d\n", i);
			goto fail;
		}
		memcpy(&stamp, scan.bytes + stamp_at, sizeof(stamp));
		for (int c = 0; c < n; c++) {
			if (scan.values[c] != expected[c])
				wrong++;
			if (i == 0)
				printf("channel %d: %u\n", channels[c],
				       scan.values[c]);
		}
		if (i == 0)
			first = stamp;
		else if (stamp <= last)
			unordered++;
		last = stamp;
	}

	if (wrong)
		printf("fail: %d wrong values\n", wrong);
	else
		printf("pass: %d scans with the expected values\n", SCANS);
	period = (last - first) / (SCANS - 1) / 1000;
	if (!unordered && period > 5000 && period < 20000)
		printf("pass: rising timestamps about 10 ms apart\n");
	else
		printf("fail: %d timestamps out of order, mean period %ld us\n",
		       unordered, period);

	/* The buffer is running: a direct read must be refused. */
	snprintf(path, sizeof(path), "%s/in_voltage%d_raw", device,
		 channels[0]);
	i = open(path, O_RDONLY);
	if (i >= 0 && read(i, scan.bytes, sizeof(scan.bytes)) < 0 &&
	    errno == EBUSY)
		printf("pass: a direct read during capture gives EBUSY\n");
	else
		printf("fail: a direct read during capture was not refused "
		       "with EBUSY\n");
	if (i >= 0)
		close(i);

	close(fd);
	return write_file(device, "buffer/enable", "0");
fail:
	close(fd);
	write_file(device, "buffer/enable", "0");
	return -1;
}

int main(int argc, char **argv)
{
	int channels[MAX_CHANNELS], n = argc - 1, ret = 1;
	long expected[MAX_CHANNELS];
	char trigger[64], name[64];

	if (n < 1 || n > MAX_CHANNELS) {
		fprintf(stderr, "usage: %s <channel>=<value>...\n", argv[0]);
		return 1;
	}
	for (int i = 0; i < n; i++)
		if (sscanf(argv[i + 1], "%d=%ld", &channels[i], &expected[i]) !=
		    2)
			return 1;

	if (find("iio:device", "adc_mini", device, sizeof(device)))
		return 1;
	if (mount("none", "/sys/kernel/config", "configfs", 0, NULL) &&
	    errno != EBUSY) {
		perror("mount configfs");
		return 1;
	}
	/*
	 * Creating the directory creates the trigger. It is left there: in
	 * Linux 6.18 removing it writes to freed memory (see the README).
	 */
	if (mkdir(TRIGGER_DIR, 0755) && errno != EEXIST) {
		perror(TRIGGER_DIR);
		return 1;
	}
	if (find("trigger", TRIGGER, trigger, sizeof(trigger)) ||
	    write_file(trigger, "sampling_frequency", "100") ||
	    write_file(device, "trigger/current_trigger", TRIGGER))
		return 1;
	for (int i = 0; i < n; i++) {
		snprintf(name, sizeof(name), "scan_elements/in_voltage%d_en",
			 channels[i]);
		if (write_file(device, name, "1"))
			goto detach;
	}
	if (write_file(device, "scan_elements/in_timestamp_en", "1"))
		goto detach;

	ret = capture(n, channels, expected) ? 1 : 0;

detach:
	for (int i = 0; i < n; i++) {
		snprintf(name, sizeof(name), "scan_elements/in_voltage%d_en",
			 channels[i]);
		write_file(device, name, "0");
	}
	write_file(device, "trigger/current_trigger", "\n");
	return ret;
}
