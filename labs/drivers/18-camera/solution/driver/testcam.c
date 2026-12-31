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

static const struct v4l2_frmsize_discrete testcam_sizes[] = {
	{ 320, 240 },
	{ 640, 480 },
};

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

/* The "sensor": one tick per frame, in interrupt context */
static enum hrtimer_restart testcam_tick(struct hrtimer *timer)
{
	struct testcam *cam = container_of(timer, struct testcam, timer);
	unsigned long flags;

	spin_lock_irqsave(&cam->slock, flags);
	cam->frames++;
	cam->frame_ns = ktime_get_ns();
	cam->fresh = true;
	spin_unlock_irqrestore(&cam->slock, flags);

	/* Filling 600 KiB takes too long for this context. */
	queue_work(system_highpri_wq, &cam->work);
	hrtimer_forward_now(timer, ns_to_ktime(TESTCAM_PERIOD_NS));
	return HRTIMER_RESTART;
}

static void testcam_draw(struct testcam *cam, void *vaddr, u32 sequence)
{
	u32 width = cam->fmt.width;
	u32 x, y;

	for (x = 0; x < width; x++)
		cam->line[x] = cpu_to_le16(testcam_pixel(x, width, sequence));
	for (y = 0; y < cam->fmt.height; y++)
		memcpy(vaddr + y * cam->fmt.bytesperline, cam->line, width * 2);
}

static void testcam_work(struct work_struct *work)
{
	struct testcam *cam = container_of(work, struct testcam, work);
	struct testcam_buffer *buf = NULL;
	u32 sequence = 0;
	u64 frame_ns = 0;

	spin_lock_irq(&cam->slock);
	/*
	 * The work may have been queued again while it was about to take a
	 * frame: do not deliver that frame twice.
	 */
	if (cam->fresh) {
		cam->fresh = false;
		/* Without a buffer the frame is lost, its number with it. */
		buf = list_first_entry_or_null(&cam->buffers,
					       struct testcam_buffer, list);
		if (buf)
			list_del(&buf->list);
		sequence = cam->frames - 1;
		frame_ns = cam->frame_ns;
	}
	spin_unlock_irq(&cam->slock);
	if (!buf)
		return;

	/* The buffer is off the list: only this function knows it now. */
	testcam_draw(cam, vb2_plane_vaddr(&buf->vb.vb2_buf, 0), sequence);
	buf->vb.sequence = sequence;
	buf->vb.field = V4L2_FIELD_NONE;
	buf->vb.vb2_buf.timestamp = frame_ns;
	vb2_buffer_done(&buf->vb.vb2_buf, VB2_BUF_STATE_DONE);
}

static int testcam_queue_setup(struct vb2_queue *q, unsigned int *nbuffers,
			       unsigned int *nplanes, unsigned int sizes[],
			       struct device *alloc_devs[])
{
	struct testcam *cam = vb2_get_drv_priv(q);

	/* VIDIOC_CREATE_BUFS passes sizes of its own. */
	if (*nplanes)
		return sizes[0] < cam->fmt.sizeimage ? -EINVAL : 0;

	*nplanes = 1;
	sizes[0] = cam->fmt.sizeimage;
	return 0;
}

static int testcam_buf_prepare(struct vb2_buffer *vb)
{
	struct testcam *cam = vb2_get_drv_priv(vb->vb2_queue);

	if (vb2_plane_size(vb, 0) < cam->fmt.sizeimage)
		return -EINVAL;
	vb2_set_plane_payload(vb, 0, cam->fmt.sizeimage);
	return 0;
}

static void testcam_buf_queue(struct vb2_buffer *vb)
{
	struct testcam *cam = vb2_get_drv_priv(vb->vb2_queue);
	struct testcam_buffer *buf =
		container_of(to_vb2_v4l2_buffer(vb), struct testcam_buffer, vb);

	spin_lock_irq(&cam->slock);
	list_add_tail(&buf->list, &cam->buffers);
	spin_unlock_irq(&cam->slock);
}

static int testcam_start_streaming(struct vb2_queue *q, unsigned int count)
{
	struct testcam *cam = vb2_get_drv_priv(q);

	/* Neither the timer nor the work runs here: no lock needed. */
	cam->frames = 0;
	cam->fresh = false;
	hrtimer_start(&cam->timer, ns_to_ktime(TESTCAM_PERIOD_NS),
		      HRTIMER_MODE_REL);
	return 0;
}

static void testcam_stop_streaming(struct vb2_queue *q)
{
	struct testcam *cam = vb2_get_drv_priv(q);
	struct testcam_buffer *buf;

	/* In this order: the timer queues the work. */
	hrtimer_cancel(&cam->timer);
	cancel_work_sync(&cam->work);

	/* Every buffer that buf_queue got has to go back to vb2. */
	spin_lock_irq(&cam->slock);
	while (!list_empty(&cam->buffers)) {
		buf = list_first_entry(&cam->buffers, struct testcam_buffer,
				       list);
		list_del(&buf->list);
		vb2_buffer_done(&buf->vb.vb2_buf, VB2_BUF_STATE_ERROR);
	}
	spin_unlock_irq(&cam->slock);
}

static const struct vb2_ops testcam_qops = {
	.queue_setup = testcam_queue_setup,
	.buf_prepare = testcam_buf_prepare,
	.buf_queue = testcam_buf_queue,
	.start_streaming = testcam_start_streaming,
	.stop_streaming = testcam_stop_streaming,
};

static int testcam_querycap(struct file *file, void *priv,
			    struct v4l2_capability *cap)
{
	strscpy(cap->driver, TESTCAM_NAME, sizeof(cap->driver));
	strscpy(cap->card, TESTCAM_NAME, sizeof(cap->card));
	strscpy(cap->bus_info, "platform:" TESTCAM_NAME, sizeof(cap->bus_info));
	return 0;
}

static int testcam_enum_input(struct file *file, void *priv,
			      struct v4l2_input *input)
{
	if (input->index)
		return -EINVAL;
	input->type = V4L2_INPUT_TYPE_CAMERA;
	strscpy(input->name, "colour bars", sizeof(input->name));
	return 0;
}

static int testcam_g_input(struct file *file, void *priv, unsigned int *i)
{
	*i = 0;
	return 0;
}

static int testcam_s_input(struct file *file, void *priv, unsigned int i)
{
	return i ? -EINVAL : 0;
}

static int testcam_enum_fmt(struct file *file, void *priv,
			    struct v4l2_fmtdesc *desc)
{
	if (desc->index)
		return -EINVAL;
	desc->pixelformat = V4L2_PIX_FMT_RGB565;
	return 0;
}

static int testcam_g_fmt(struct file *file, void *priv, struct v4l2_format *f)
{
	struct testcam *cam = video_drvdata(file);

	f->fmt.pix = cam->fmt;
	return 0;
}

/* Never fails: it changes what was asked for into what can be done. */
static int testcam_try_fmt(struct file *file, void *priv, struct v4l2_format *f)
{
	const struct v4l2_frmsize_discrete *size;

	size = v4l2_find_nearest_size(testcam_sizes, ARRAY_SIZE(testcam_sizes),
				      width, height, f->fmt.pix.width,
				      f->fmt.pix.height);
	testcam_fill_format(&f->fmt.pix, size->width, size->height);
	return 0;
}

static int testcam_s_fmt(struct file *file, void *priv, struct v4l2_format *f)
{
	struct testcam *cam = video_drvdata(file);

	/* The buffers that exist were sized for the old format. */
	if (vb2_is_busy(&cam->queue))
		return -EBUSY;
	testcam_try_fmt(file, priv, f);
	cam->fmt = f->fmt.pix;
	return 0;
}

static bool testcam_has_size(u32 width, u32 height)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(testcam_sizes); i++)
		if (testcam_sizes[i].width == width &&
		    testcam_sizes[i].height == height)
			return true;
	return false;
}

static int testcam_enum_framesizes(struct file *file, void *priv,
				   struct v4l2_frmsizeenum *size)
{
	if (size->pixel_format != V4L2_PIX_FMT_RGB565 ||
	    size->index >= ARRAY_SIZE(testcam_sizes))
		return -EINVAL;
	size->type = V4L2_FRMSIZE_TYPE_DISCRETE;
	size->discrete = testcam_sizes[size->index];
	return 0;
}

static int testcam_enum_frameintervals(struct file *file, void *priv,
				       struct v4l2_frmivalenum *ival)
{
	if (ival->index || ival->pixel_format != V4L2_PIX_FMT_RGB565 ||
	    !testcam_has_size(ival->width, ival->height))
		return -EINVAL;
	ival->type = V4L2_FRMIVAL_TYPE_DISCRETE;
	ival->discrete.numerator = 1;
	ival->discrete.denominator = TESTCAM_FPS;
	return 0;
}

/* Both G_PARM and S_PARM: there is only one frame rate. */
static int testcam_parm(struct file *file, void *priv,
			struct v4l2_streamparm *parm)
{
	if (parm->type != V4L2_BUF_TYPE_VIDEO_CAPTURE)
		return -EINVAL;
	memset(&parm->parm, 0, sizeof(parm->parm));
	parm->parm.capture.capability = V4L2_CAP_TIMEPERFRAME;
	parm->parm.capture.timeperframe.numerator = 1;
	parm->parm.capture.timeperframe.denominator = TESTCAM_FPS;
	parm->parm.capture.readbuffers = 2;
	return 0;
}

static const struct v4l2_ioctl_ops testcam_ioctl_ops = {
	.vidioc_querycap = testcam_querycap,
	.vidioc_enum_input = testcam_enum_input,
	.vidioc_g_input = testcam_g_input,
	.vidioc_s_input = testcam_s_input,
	.vidioc_enum_fmt_vid_cap = testcam_enum_fmt,
	.vidioc_g_fmt_vid_cap = testcam_g_fmt,
	.vidioc_try_fmt_vid_cap = testcam_try_fmt,
	.vidioc_s_fmt_vid_cap = testcam_s_fmt,
	.vidioc_enum_framesizes = testcam_enum_framesizes,
	.vidioc_enum_frameintervals = testcam_enum_frameintervals,
	.vidioc_g_parm = testcam_parm,
	.vidioc_s_parm = testcam_parm,

	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_expbuf = vb2_ioctl_expbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
};

static const struct v4l2_file_operations testcam_fops = {
	.owner = THIS_MODULE,
	.open = v4l2_fh_open,
	.release = vb2_fop_release,
	.unlocked_ioctl = video_ioctl2,
	.mmap = vb2_fop_mmap,
	.poll = vb2_fop_poll,
};

/* Called when the device is unbound and the last file is closed. */
static void testcam_release(struct v4l2_device *v4l2_dev)
{
	struct testcam *cam = container_of(v4l2_dev, struct testcam, v4l2_dev);

	v4l2_device_unregister(&cam->v4l2_dev);
	mutex_destroy(&cam->lock);
	kfree(cam);
}

static int testcam_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct video_device *vdev;
	struct vb2_queue *q;
	struct testcam *cam;
	int ret;

	/* Not devm: open files may outlive the binding. */
	cam = kzalloc(sizeof(*cam), GFP_KERNEL);
	if (!cam)
		return -ENOMEM;

	mutex_init(&cam->lock);
	spin_lock_init(&cam->slock);
	INIT_LIST_HEAD(&cam->buffers);
	INIT_WORK(&cam->work, testcam_work);
	hrtimer_setup(&cam->timer, testcam_tick, CLOCK_MONOTONIC,
		      HRTIMER_MODE_REL);
	testcam_fill_format(&cam->fmt, 640, 480);

	/* Before v4l2_device_register(), which would put its own pointer. */
	platform_set_drvdata(pdev, cam);
	ret = v4l2_device_register(dev, &cam->v4l2_dev);
	if (ret) {
		mutex_destroy(&cam->lock);
		kfree(cam);
		return ret;
	}
	/* From here on testcam_release() frees cam. */
	cam->v4l2_dev.release = testcam_release;

	q = &cam->queue;
	q->type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	q->io_modes = VB2_MMAP;
	q->drv_priv = cam;
	q->buf_struct_size = sizeof(struct testcam_buffer);
	q->ops = &testcam_qops;
	q->mem_ops = &vb2_dma_contig_memops;
	q->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
	q->lock = &cam->lock;
	q->dev = dev; /* whose DMA memory the buffers are */
	ret = vb2_queue_init(q);
	if (ret)
		goto put;

	vdev = &cam->vdev;
	strscpy(vdev->name, TESTCAM_NAME, sizeof(vdev->name));
	vdev->v4l2_dev = &cam->v4l2_dev;
	vdev->queue = q;
	vdev->lock = &cam->lock;
	vdev->fops = &testcam_fops;
	vdev->ioctl_ops = &testcam_ioctl_ops;
	vdev->release = video_device_release_empty; /* part of cam */
	vdev->device_caps = V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_STREAMING;
	video_set_drvdata(vdev, cam);

	/* User space can open the device as soon as this returns. */
	ret = video_register_device(vdev, VFL_TYPE_VIDEO, -1);
	if (ret)
		goto put;
	return 0;

put:
	v4l2_device_put(&cam->v4l2_dev);
	return dev_err_probe(dev, ret, "cannot register the video device\n");
}

static void testcam_remove(struct platform_device *pdev)
{
	struct testcam *cam = platform_get_drvdata(pdev);

	/* Removes the node and, if it is streaming, stops the stream. */
	vb2_video_unregister_device(&cam->vdev);
	v4l2_device_disconnect(&cam->v4l2_dev);
	v4l2_device_put(&cam->v4l2_dev);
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
