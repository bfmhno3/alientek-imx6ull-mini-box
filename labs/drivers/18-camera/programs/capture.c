// SPDX-License-Identifier: GPL-2.0
/*
 * Exercises the test camera. It finds the device by its card name and prints
 * "pass: <what>" or "fail: <what>".
 *
 *	capture formats			format ioctls
 *	capture stream WIDTHxHEIGHT	30 frames: numbers, times, picture
 *	capture cycles			stream three times
 *	capture buffers			stop with queued buffers, run out of
 * them capture gone			wait until the device goes away
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "testcam.h"

#define FRAMES 30
#define BUFFERS 8

static const enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
static uint16_t *maps[BUFFERS];
static size_t map_size;

static void result(int ok, const char *what)
{
	printf("%s: %s\n", ok ? "pass" : "fail", what);
	fflush(stdout);
}

/* For what the rest cannot go on without */
static void must(int ret, const char *what)
{
	if (ret < 0) {
		printf("fail: %s: %s\n", what, strerror(errno));
		exit(1);
	}
}

static int open_camera(void)
{
	struct v4l2_capability cap;
	char path[32];
	int i, fd;

	for (i = 0; i < 64; i++) {
		snprintf(path, sizeof(path), "/dev/video%d", i);
		fd = open(path, O_RDWR | O_NONBLOCK);
		if (fd < 0)
			continue;
		if (!ioctl(fd, VIDIOC_QUERYCAP, &cap) &&
		    !strcmp((char *)cap.card, TESTCAM_NAME))
			return fd;
		close(fd);
	}
	printf("fail: no video device with the card name %s\n", TESTCAM_NAME);
	exit(1);
}

static struct v4l2_format format(uint32_t width, uint32_t height,
				 uint32_t pixelformat)
{
	struct v4l2_format f = { .type = type };

	f.fmt.pix.width = width;
	f.fmt.pix.height = height;
	f.fmt.pix.pixelformat = pixelformat;
	f.fmt.pix.field = V4L2_FIELD_INTERLACED;
	return f;
}

static int is_format(const struct v4l2_format *f, uint32_t width,
		     uint32_t height)
{
	const struct v4l2_pix_format *p = &f->fmt.pix;

	return p->width == width && p->height == height &&
	       p->pixelformat == V4L2_PIX_FMT_RGB565 &&
	       p->field == V4L2_FIELD_NONE && p->bytesperline == width * 2 &&
	       p->sizeimage == width * height * 2;
}

/* S_FMT (or TRY_FMT) of one size gives another */
static int adjusts(int fd, unsigned long request, uint32_t width,
		   uint32_t height, uint32_t pixelformat, uint32_t to_width,
		   uint32_t to_height)
{
	struct v4l2_format f = format(width, height, pixelformat);

	return !ioctl(fd, request, &f) && is_format(&f, to_width, to_height);
}

static void test_formats(int fd)
{
	static const uint32_t sizes[][2] = { { 320, 240 }, { 640, 480 } };
	struct v4l2_requestbuffers req = { .count = 2,
					   .type = type,
					   .memory = V4L2_MEMORY_MMAP };
	struct v4l2_streamparm parm = { .type = type };
	struct v4l2_fmtdesc desc = { .type = type };
	struct v4l2_format f;
	int ok, i;

	ok = !ioctl(fd, VIDIOC_ENUM_FMT, &desc) &&
	     desc.pixelformat == V4L2_PIX_FMT_RGB565;
	desc.index = 1;
	ok = ok && ioctl(fd, VIDIOC_ENUM_FMT, &desc) < 0 && errno == EINVAL;
	result(ok, "RGB565 is the only pixel format");

	ok = 1;
	for (i = 0; i < 2; i++) {
		struct v4l2_frmsizeenum size = { .index = i,
						 .pixel_format =
							 V4L2_PIX_FMT_RGB565 };
		struct v4l2_frmivalenum ival = { .pixel_format =
							 V4L2_PIX_FMT_RGB565,
						 .width = sizes[i][0],
						 .height = sizes[i][1] };

		ok = ok && !ioctl(fd, VIDIOC_ENUM_FRAMESIZES, &size) &&
		     size.discrete.width == sizes[i][0] &&
		     size.discrete.height == sizes[i][1] &&
		     !ioctl(fd, VIDIOC_ENUM_FRAMEINTERVALS, &ival) &&
		     ival.discrete.numerator == 1 &&
		     ival.discrete.denominator == TESTCAM_FPS;
	}
	result(ok,
	       "the sizes are 320x240 and 640x480, at 30 frames per second");

	ok = adjusts(fd, VIDIOC_S_FMT, 320, 240, V4L2_PIX_FMT_RGB565, 320,
		     240) &&
	     adjusts(fd, VIDIOC_S_FMT, 640, 480, V4L2_PIX_FMT_RGB565, 640, 480);
	result(ok, "S_FMT sets both sizes");

	ok = adjusts(fd, VIDIOC_S_FMT, 100, 100, V4L2_PIX_FMT_YUYV, 320, 240) &&
	     adjusts(fd, VIDIOC_S_FMT, 1920, 1080, V4L2_PIX_FMT_MJPEG, 640,
		     480);
	result(ok, "S_FMT turns what it cannot do into the nearest it can");

	f = format(0, 0, 0);
	ok = adjusts(fd, VIDIOC_TRY_FMT, 300, 200, V4L2_PIX_FMT_RGB565, 320,
		     240) &&
	     !ioctl(fd, VIDIOC_G_FMT, &f) && is_format(&f, 640, 480);
	result(ok, "TRY_FMT changes nothing");

	parm.parm.capture.timeperframe.numerator = 1;
	parm.parm.capture.timeperframe.denominator = 10;
	ok = !ioctl(fd, VIDIOC_S_PARM, &parm) &&
	     parm.parm.capture.timeperframe.numerator == 1 &&
	     parm.parm.capture.timeperframe.denominator == TESTCAM_FPS;
	result(ok, "S_PARM answers with 30 frames per second");

	ok = !ioctl(fd, VIDIOC_REQBUFS, &req);
	f = format(320, 240, V4L2_PIX_FMT_RGB565);
	ok = ok && ioctl(fd, VIDIOC_S_FMT, &f) < 0 && errno == EBUSY;
	result(ok, "S_FMT with buffers allocated gives EBUSY");
}

static void set_size(int fd, uint32_t width, uint32_t height)
{
	struct v4l2_format f = format(width, height, V4L2_PIX_FMT_RGB565);

	must(ioctl(fd, VIDIOC_S_FMT, &f), "S_FMT");
}

static void map_buffers(int fd)
{
	struct v4l2_requestbuffers req = { .count = BUFFERS,
					   .type = type,
					   .memory = V4L2_MEMORY_MMAP };
	int i;

	must(ioctl(fd, VIDIOC_REQBUFS, &req), "REQBUFS");
	if (req.count < BUFFERS) {
		printf("fail: REQBUFS gave only %u buffers\n", req.count);
		exit(1);
	}
	for (i = 0; i < BUFFERS; i++) {
		struct v4l2_buffer buf = { .index = i,
					   .type = type,
					   .memory = V4L2_MEMORY_MMAP };

		must(ioctl(fd, VIDIOC_QUERYBUF, &buf), "QUERYBUF");
		map_size = buf.length;
		maps[i] = mmap(NULL, buf.length, PROT_READ, MAP_SHARED, fd,
			       buf.m.offset);
		must(maps[i] == MAP_FAILED ? -1 : 0, "mmap");
	}
}

static void unmap_buffers(int fd)
{
	struct v4l2_requestbuffers req = { .type = type,
					   .memory = V4L2_MEMORY_MMAP };
	int i;

	for (i = 0; i < BUFFERS; i++)
		must(munmap(maps[i], map_size), "munmap");
	must(ioctl(fd, VIDIOC_REQBUFS, &req), "REQBUFS 0");
}

static void queue(int fd, int index)
{
	struct v4l2_buffer buf = { .index = index,
				   .type = type,
				   .memory = V4L2_MEMORY_MMAP };

	must(ioctl(fd, VIDIOC_QBUF, &buf), "QBUF");
}

static struct v4l2_buffer dequeue(int fd)
{
	struct v4l2_buffer buf = { .type = type, .memory = V4L2_MEMORY_MMAP };
	struct pollfd p = { .fd = fd, .events = POLLIN };

	if (poll(&p, 1, 2000) != 1) {
		printf("fail: no frame within 2 s\n");
		exit(1);
	}
	must(ioctl(fd, VIDIOC_DQBUF, &buf), "DQBUF");
	return buf;
}

static int right_picture(const uint16_t *frame, uint32_t width, uint32_t height,
			 uint32_t sequence)
{
	uint16_t want[640], row[640];
	uint32_t x, y;

	for (x = 0; x < width; x++)
		want[x] = testcam_pixel(x, width, sequence);
	for (y = 0; y < height; y++) {
		/* A copy first: the buffer is uncached and slow to compare. */
		memcpy(row, frame + y * width, width * 2);
		if (memcmp(row, want, width * 2))
			return 0;
	}
	return 1;
}

static int compare_u64(const void *a, const void *b)
{
	const uint64_t *x = a, *y = b;

	return (*x > *y) - (*x < *y);
}

static int in_time(double ns)
{
	double period = 1e9 / TESTCAM_FPS;

	return ns >= 0.8 * period && ns <= 1.2 * period;
}

static void test_stream(int fd, uint32_t width, uint32_t height)
{
	int consecutive = 1, monotonic = 1, picture = 1, i;
	uint64_t times[FRAMES], gaps[FRAMES - 1];
	char what[128];
	double median, mean;

	set_size(fd, width, height);
	map_buffers(fd);
	for (i = 0; i < BUFFERS; i++)
		queue(fd, i);
	must(ioctl(fd, VIDIOC_STREAMON, &type), "STREAMON");

	for (i = 0; i < FRAMES; i++) {
		struct v4l2_buffer buf = dequeue(fd);
		struct timespec ts;
		uint64_t now;

		clock_gettime(CLOCK_MONOTONIC, &ts);
		now = ts.tv_sec * 1000000000ULL + ts.tv_nsec;
		times[i] = buf.timestamp.tv_sec * 1000000000ULL +
			   buf.timestamp.tv_usec * 1000ULL;
		monotonic &= (buf.flags & V4L2_BUF_FLAG_TIMESTAMP_MASK) ==
				     V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC &&
			     times[i] <= now &&
			     now - times[i] < 1000000000ULL &&
			     (!i || times[i] > times[i - 1]);
		consecutive &= buf.sequence == (uint32_t)i;
		picture &= buf.bytesused == width * height * 2 &&
			   right_picture(maps[buf.index], width, height,
					 buf.sequence);
		queue(fd, buf.index);
	}
	must(ioctl(fd, VIDIOC_STREAMOFF, &type), "STREAMOFF");
	unmap_buffers(fd);

	for (i = 0; i < FRAMES - 1; i++)
		gaps[i] = times[i + 1] - times[i];
	mean = (double)(times[FRAMES - 1] - times[0]) / (FRAMES - 1);
	qsort(gaps, FRAMES - 1, sizeof(gaps[0]), compare_u64);
	median = gaps[(FRAMES - 1) / 2];

#define REPORT(ok, text)                                                       \
	(snprintf(what, sizeof(what), "%ux%u: %s", width, height, text),       \
	 result(ok, what))
	REPORT(consecutive, "30 frames with sequence numbers 0 to 29");
	REPORT(monotonic, "timestamps of the monotonic clock, rising");
	REPORT(in_time(median) && in_time(mean), "frames are 33 ms apart");
	REPORT(picture, "every frame has the bars at the right place");
	printf("spacing: median %.1f ms, mean %.1f ms\n", median / 1e6,
	       mean / 1e6);
}

static void test_cycles(int fd)
{
	int ok = 1, cycle, i;

	set_size(fd, 320, 240);
	map_buffers(fd);
	for (cycle = 0; cycle < 3; cycle++) {
		for (i = 0; i < BUFFERS; i++)
			queue(fd, i);
		must(ioctl(fd, VIDIOC_STREAMON, &type), "STREAMON");
		for (i = 0; i < 5; i++) {
			struct v4l2_buffer buf = dequeue(fd);

			ok &= buf.sequence == (uint32_t)i &&
			      right_picture(maps[buf.index], 320, 240,
					    buf.sequence);
			queue(fd, buf.index);
		}
		must(ioctl(fd, VIDIOC_STREAMOFF, &type), "STREAMOFF");
	}
	unmap_buffers(fd);
	result(ok, "three stream cycles, each from sequence 0");
}

static void test_buffers(int fd)
{
	struct v4l2_buffer first, second;
	int ok = 1, i;

	set_size(fd, 640, 480);
	map_buffers(fd);

	/* Stop at once: all buffers are still with the driver. */
	for (i = 0; i < BUFFERS; i++)
		queue(fd, i);
	must(ioctl(fd, VIDIOC_STREAMON, &type), "STREAMON");
	must(ioctl(fd, VIDIOC_STREAMOFF, &type), "STREAMOFF");
	for (i = 0; i < BUFFERS; i++) {
		struct v4l2_buffer buf = { .index = i,
					   .type = type,
					   .memory = V4L2_MEMORY_MMAP };

		must(ioctl(fd, VIDIOC_QUERYBUF, &buf), "QUERYBUF");
		ok &= !(buf.flags &
			(V4L2_BUF_FLAG_QUEUED | V4L2_BUF_FLAG_DONE));
	}
	result(ok, "STREAMOFF with queued buffers gives them all back");

	/* One buffer only, and it stays away for about ten frames. */
	queue(fd, 0);
	must(ioctl(fd, VIDIOC_STREAMON, &type), "STREAMON");
	first = dequeue(fd);
	usleep(333000);
	queue(fd, 0);
	second = dequeue(fd);
	result(first.index == 0 && second.index == 0,
	       "a buffer can be queued again after STREAMOFF");
	result(second.sequence >= first.sequence + 5,
	       "frames without a buffer leave a gap in the sequence numbers");

	/* Leave while streaming, with buffers queued: close has to stop it. */
	for (i = 0; i < BUFFERS; i++)
		queue(fd, i);
}

static void test_gone(int fd)
{
	struct v4l2_capability cap;
	int i;

	printf("opened\n");
	fflush(stdout);
	for (i = 0; i < 100; i++) {
		if (ioctl(fd, VIDIOC_QUERYCAP, &cap) < 0) {
			result(errno == ENODEV,
			       "after unbind an open file gets ENODEV");
			return;
		}
		usleep(100000);
	}
	result(0, "after unbind an open file gets ENODEV");
}

int main(int argc, char **argv)
{
	const char *test = argc > 1 ? argv[1] : "";
	unsigned int width, height;
	int fd = open_camera();

	if (!strcmp(test, "formats")) {
		test_formats(fd);
	} else if (!strcmp(test, "stream") && argc > 2 &&
		   sscanf(argv[2], "%ux%u", &width, &height) == 2 &&
		   width <= 640) {
		test_stream(fd, width, height);
	} else if (!strcmp(test, "cycles")) {
		test_cycles(fd);
	} else if (!strcmp(test, "buffers")) {
		test_buffers(fd);
	} else if (!strcmp(test, "gone")) {
		test_gone(fd);
	} else {
		fprintf(stderr,
			"usage: %s formats|stream WxH|cycles|buffers|gone\n",
			argv[0]);
		return 2;
	}
	close(fd);
	return 0;
}
