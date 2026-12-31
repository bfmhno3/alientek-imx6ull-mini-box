// SPDX-License-Identifier: GPL-2.0
/*
 * Try /dev/samples from user space.
 *
 * samples-test slow    needs the module loaded with period_ms=2000, so that
 *                      there are long stretches without data
 * samples-test stress  needs the default period_ms
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

#include "samples.h"

#define CONFIG "/sys/class/misc/samples/config"
#define DROPPED "/sys/class/misc/samples/dropped"
#define READERS 4
#define MAX_RECORDS (1 << 16)

static void check(int ok, const char *what)
{
	printf("%s: %s\n", ok ? "pass" : "fail", what);
}

static int open_samples(int flags)
{
	int fd = open("/dev/samples", O_RDONLY | flags);

	if (fd < 0) {
		printf("fail: cannot open /dev/samples\n");
		exit(1);
	}
	return fd;
}

static long read_dropped(void)
{
	FILE *f = fopen(DROPPED, "r");
	long n = -1;

	if (!f)
		return -1;
	if (fscanf(f, "%ld", &n) != 1)
		n = -1;
	fclose(f);
	return n;
}

/* Take what is queued. Returns 1 if the end of it was reported with EAGAIN. */
static int drain(int fd)
{
	int flags = fcntl(fd, F_GETFL), i;
	struct sample batch[64];
	ssize_t n = 0;

	fcntl(fd, F_SETFL, flags | O_NONBLOCK);
	for (i = 0; i < 64; i++) {
		n = read(fd, batch, sizeof(batch));
		if (n <= 0)
			break;
	}
	i = n == -1 && errno == EAGAIN;
	fcntl(fd, F_SETFL, flags);
	return i;
}

static int readable(int fd, int timeout_ms)
{
	struct pollfd p = { .fd = fd, .events = POLLIN };

	return poll(&p, 1, timeout_ms) == 1 && (p.revents & POLLIN);
}

static void on_alarm(int sig)
{
}

static void slow(void)
{
	/* No SA_RESTART: the interrupted read() returns to us. */
	struct sigaction sa = { .sa_handler = on_alarm };
	struct itimerval in_200ms = { .it_value = { .tv_usec = 200000 } };
	struct sample batch[64];
	ssize_t n;
	int fd, idle;

	fd = open_samples(0);
	check(read(fd, batch, sizeof(batch[0]) - 1) == -1 && errno == EINVAL,
	      "a read of less than one record gives EINVAL");
	idle = !readable(fd, 100);
	check(idle, "poll times out while there is no data");
	check(idle && readable(fd, 10000), "poll wakes up when data arrives");
	check(drain(fd),
	      "O_NONBLOCK gives EAGAIN once the records are used up");

	n = read(fd, batch, sizeof(batch));
	check(n > 0 && !(n % sizeof(batch[0])),
	      "a blocked read is woken by new records");

	drain(fd);
	sigaction(SIGALRM, &sa, NULL);
	setitimer(ITIMER_REAL, &in_200ms, NULL);
	n = read(fd, batch, sizeof(batch));
	check(n == -1 && errno == EINTR, "a signal interrupts a blocked read");

	/* What one session leaves behind must not reach the next one. */
	idle = readable(fd, 10000);
	close(fd);
	fd = open_samples(O_NONBLOCK);
	check(idle && read(fd, batch, sizeof(batch)) == -1 && errno == EAGAIN,
	      "a new first open sees no records from before");
	close(fd);
}

static atomic_int stop;
static atomic_uint total;
static atomic_uint mixed, miscalculated;
static __u32 seqs[MAX_RECORDS];
static __u32 gains[MAX_RECORDS];

/* The writer only ever writes pairs that keep this relation. */
static __u32 offset_for(__u32 gain)
{
	return gain == 1 ? 0 : gain * 7 + 3;
}

static void *reader(void *arg)
{
	/* Each reader asks for a different number of records. */
	static const int sizes[READERS] = { 1, 3, 16, 100 };
	int id = (int)(long)arg;
	int fd = open_samples(0);
	struct sample batch[100];
	ssize_t n;
	int i;

	while (!atomic_load(&stop)) {
		n = read(fd, batch, sizes[id] * sizeof(batch[0]));
		if (n <= 0)
			break;
		for (i = 0; i < n / (ssize_t)sizeof(batch[0]); i++) {
			const struct sample *s = &batch[i];
			unsigned int slot = atomic_fetch_add(&total, 1);

			if (s->offset != offset_for(s->gain))
				atomic_fetch_add(&mixed, 1);
			if (s->value != s->seq * s->gain + s->offset)
				atomic_fetch_add(&miscalculated, 1);
			if (slot < MAX_RECORDS) {
				seqs[slot] = s->seq;
				gains[slot] = s->gain;
			}
		}
	}
	close(fd);
	return NULL;
}

static void *writer(void *arg)
{
	int fd = open(CONFIG, O_WRONLY);
	__u32 gain = 2;
	char buf[32];
	int len;

	while (fd >= 0 && !atomic_load(&stop)) {
		len = snprintf(buf, sizeof(buf), "%u %u", gain,
			       offset_for(gain));
		if (pwrite(fd, buf, len, 0) != len)
			break;
		gain = gain % 1000 + 2;
		usleep(1000);
	}
	if (fd >= 0)
		close(fd);
	return NULL;
}

static int compare(const void *a, const void *b)
{
	__u32 x = *(const __u32 *)a, y = *(const __u32 *)b;

	return x < y ? -1 : x > y;
}

static void readers_and_writer(void)
{
	pthread_t threads[READERS + 1];
	unsigned int i, n, broken = 0, changes = 0;
	long before, after;
	int fd;

	/* The first open empties the FIFO; no record is from before. */
	fd = open_samples(0);
	before = read_dropped();
	for (i = 0; i < READERS; i++)
		pthread_create(&threads[i], NULL, reader, (void *)(long)i);
	pthread_create(&threads[READERS], NULL, writer, NULL);
	sleep(2);
	atomic_store(&stop, 1);
	for (i = 0; i <= READERS; i++)
		pthread_join(threads[i], NULL);
	after = read_dropped();
	close(fd);

	n = atomic_load(&total);
	if (n > MAX_RECORDS)
		n = MAX_RECORDS;
	for (i = 1; i < n; i++)
		changes += gains[i] != gains[i - 1];
	qsort(seqs, n, sizeof(seqs[0]), compare);
	for (i = 1; i < n; i++)
		broken += seqs[i] != seqs[i - 1] + 1;
	printf("%u records, %ld dropped, %u gaps or repeats\n", n,
	       after - before, broken);

	check(n >= 200 && before >= 0 && after == before,
	      "four readers keep up: nothing is dropped");
	check(n >= 200 && !broken, "no sequence number is lost or duplicated");
	check(n >= 200 && !miscalculated && !mixed,
	      "gain and offset always come from the same config");
	check(changes > 10, "a new config takes effect while the readers read");
}

static void overflow(void)
{
	unsigned int count = 0, first_gap = 0, missing = 0;
	struct sample batch[64];
	long before, after;
	__u32 last = 0;
	ssize_t n;
	int fd, i;

	before = read_dropped();
	fd = open_samples(0);
	sleep(2);
	while (count < 3 * SAMPLES_FIFO) {
		n = read(fd, batch, sizeof(batch));
		if (n <= 0)
			break;
		for (i = 0; i < n / (ssize_t)sizeof(batch[0]); i++, count++) {
			if (count && batch[i].seq != last + 1) {
				if (!first_gap)
					first_gap = count;
				missing += batch[i].seq - last - 1;
			}
			last = batch[i].seq;
		}
	}
	close(fd);
	after = read_dropped();
	printf("first gap after %u records, %u missing, %ld dropped\n",
	       first_gap, missing, after - before);
	check(first_gap == SAMPLES_FIFO,
	      "a reader that sleeps finds the FIFO full and in order");
	check(before >= 0 && missing && after - before == (long)missing,
	      "dropped counts the records that did not fit");

	/* A running timer would produce hundreds of records in this second. */
	sleep(1);
	fd = open_samples(0);
	n = read(fd, batch, sizeof(batch));
	check(count && n > 0 && batch[0].seq - last < 200,
	      "nothing is produced while nobody has the device open");
	close(fd);
}

static void two_users(void)
{
	int a = open_samples(0), b = open_samples(0);

	close(a);
	drain(b);
	check(drain(b) && readable(b, 2000),
	      "closing one of two files leaves the timer running");
	close(b);
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc == 2 && !strcmp(argv[1], "slow")) {
		slow();
	} else if (argc == 2 && !strcmp(argv[1], "stress")) {
		readers_and_writer();
		overflow();
		two_users();
	} else {
		fprintf(stderr, "usage: samples-test slow|stress\n");
		return 2;
	}
	return 0;
}
