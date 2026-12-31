// SPDX-License-Identifier: GPL-2.0
/* A camera without a sensor: V4L2 capture of moving colour bars */
#include <linux/hrtimer.h>
#include <linux/ktime.h>
#include <linux/list.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/workqueue.h>
#include <media/v4l2-common.h>
#include <media/v4l2-dev.h>
#include <media/v4l2-device.h>
#include <media/v4l2-ioctl.h>
#include <media/videobuf2-dma-contig.h>
#include <media/videobuf2-v4l2.h>

#include "testcam.h"

#define TESTCAM_MAX_WIDTH 640
#define TESTCAM_PERIOD_NS (NSEC_PER_SEC / TESTCAM_FPS)

struct testcam_buffer {
	struct vb2_v4l2_buffer vb; /* must be first: vb2 allocates the struct */
	struct list_head list;
};

struct testcam {
	struct v4l2_device v4l2_dev;
	struct video_device vdev;
	struct vb2_queue queue;
	struct mutex lock; /* serialises the ioctls and the queue operations */
	struct v4l2_pix_format fmt; /* fixed while the queue has buffers */

	struct hrtimer timer;
	struct work_struct work;
	spinlock_t slock; /* protects the list and the frame state below */
	struct list_head buffers; /* queued, waiting to be filled */
	u32 frames;		  /* frames since streaming started */
	u64 frame_ns;		  /* time of the newest frame */
	bool fresh; /* the newest frame has not been handled yet */

	__le16 line[TESTCAM_MAX_WIDTH]; /* one row, only the work uses it */
};

static void testcam_fill_format(struct v4l2_pix_format *fmt, u32 width,
				u32 height)
{
	memset(fmt, 0, sizeof(*fmt));
	fmt->width = width;
	fmt->height = height;
	fmt->pixelformat = V4L2_PIX_FMT_RGB565;
	fmt->field = V4L2_FIELD_NONE;
	fmt->bytesperline = width * 2;
	fmt->sizeimage = fmt->bytesperline * height;
	fmt->colorspace = V4L2_COLORSPACE_SRGB;
}

/*
 * TODO(lab): the frame source. An hrtimer that ticks TESTCAM_FPS times a
 * second, counts the frame, notes its time and queues the work; the work takes
 * a queued buffer, draws the bars with testcam_pixel() and hands the buffer
 * back to vb2 with its sequence number and timestamp.
 */

/*
 * TODO(lab): the vb2_ops: queue_setup, buf_prepare, buf_queue,
 * start_streaming and stop_streaming. stop_streaming has to give back every
 * buffer that buf_queue got.
 */

/*
 * TODO(lab): the v4l2_ioctl_ops and the v4l2_file_operations. vb2 has ready
 * made functions for the buffer ioctls and for mmap, poll and release.
 */

static int testcam_probe(struct platform_device *pdev)
{
	struct testcam *cam;

	cam = kzalloc(sizeof(*cam), GFP_KERNEL);
	if (!cam)
		return -ENOMEM;

	mutex_init(&cam->lock);
	spin_lock_init(&cam->slock);
	INIT_LIST_HEAD(&cam->buffers);
	testcam_fill_format(&cam->fmt, 640, 480);
	platform_set_drvdata(pdev, cam);

	/*
	 * TODO(lab): set up the work and the timer, register the v4l2_device,
	 * initialise the vb2_queue and register the video device. Think about
	 * who may still use cam after the device is unbound.
	 */
	return 0;
}

static void testcam_remove(struct platform_device *pdev)
{
	struct testcam *cam = platform_get_drvdata(pdev);

	/* TODO(lab): unregister everything; free cam when nobody uses it */
	mutex_destroy(&cam->lock);
	kfree(cam);
}

static const struct of_device_id testcam_of_match[] = {
	{ .compatible = "alientek,test-camera" }, {}
};
MODULE_DEVICE_TABLE(of, testcam_of_match);

static struct platform_driver testcam_driver = {
	.probe = testcam_probe,
	.remove = testcam_remove,
	.driver = {
		.name = TESTCAM_NAME,
		.of_match_table = testcam_of_match,
	},
};
module_platform_driver(testcam_driver);

MODULE_DESCRIPTION("A V4L2 camera that shows moving colour bars");
MODULE_LICENSE("GPL");
