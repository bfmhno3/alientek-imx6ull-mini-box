// SPDX-License-Identifier: GPL-2.0
/* Two buffers that user space maps, and a DMA channel to copy between them */
#include <linux/completion.h>
#include <linux/dma-mapping.h>
#include <linux/dmaengine.h>
#include <linux/fs.h>
#include <linux/gfp.h>
#include <linux/miscdevice.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/sizes.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

#include "dmacopy.h"

#define DMACOPY_MAX_SIZE SZ_4M
#define DMACOPY_TIMEOUT_MS 1000

static unsigned int size = SZ_64K;
module_param(size, uint, 0444);
MODULE_PARM_DESC(size, "Bytes of each buffer, whole pages, up to 4 MiB");

struct dmacopy {
	struct mutex lock; /* one copy at a time */
	struct completion done;
	struct dma_chan *chan;
	/* Physically contiguous, as dma_map_single() requires */
	void *src, *dst;
	/* The pages of src, then those of dst: what mmap() offsets count in */
	struct page **pages;
	unsigned long nr_pages;
};

static struct dmacopy dmacopy;

/*
 * TODO(lab): the DMACOPY_IOC_COPY ioctl: check the length, map both buffers for
 * the channel's device, prepare and submit a memcpy descriptor with a callback,
 * wait with a timeout, terminate the channel if it expires, and unmap.
 */

/* TODO(lab): mmap. Only shared mappings, only within the two buffers. */

static int __init dmacopy_init(void)
{
	/* TODO(lab): refuse a size that makes no sense */

	mutex_init(&dmacopy.lock);
	init_completion(&dmacopy.done);

	/*
	 * TODO(lab): get a DMA_MEMCPY channel, allocate the two buffers and the
	 * array of their pages, and register the misc device "dmacopy". Without
	 * a channel, fail with -ENODEV. Undo what was done if a step fails.
	 */
	return 0;
}
module_init(dmacopy_init);

static void __exit dmacopy_exit(void)
{
	/* TODO(lab): undo dmacopy_init(), in reverse order */
}
module_exit(dmacopy_exit);

MODULE_DESCRIPTION("Copies between two mapped buffers with a DMA channel");
MODULE_LICENSE("GPL");
