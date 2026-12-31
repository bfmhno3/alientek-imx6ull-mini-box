// SPDX-License-Identifier: GPL-2.0
/* A sparse disk in memory: pages are allocated when they are first written */
#include <linux/blk-mq.h>
#include <linux/blkdev.h>
#include <linux/highmem.h>
#include <linux/math64.h>
#include <linux/minmax.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/sysfs.h>
#include <linux/xarray.h>

#define RAMBLK_MAX_MB 1024
#define RAMBLK_QUEUE_DEPTH 64

static unsigned int size_mb = 16;
module_param(size_mb, uint, 0444);
MODULE_PARM_DESC(size_mb, "Size of the disk in MiB, 1 to 1024");

static unsigned int logical_block_size = SECTOR_SIZE;
module_param(logical_block_size, uint, 0444);
MODULE_PARM_DESC(logical_block_size,
		 "Smallest unit of a transfer, 512 to the page size");

struct ramblk {
	struct blk_mq_tag_set tag_set;
	struct gendisk *disk;
	struct mutex lock;   /* protects pages, their contents and nr_pages */
	struct xarray pages; /* index: offset on the disk in pages */
	unsigned long nr_pages;
};

static struct ramblk ramblk;

/*
 * TODO(lab): the data path. A function for blk_mq_ops.queue_rq that starts the
 * request, serves REQ_OP_READ, REQ_OP_WRITE and REQ_OP_DISCARD from the pages
 * in the xarray and ends the request. Only a write allocates pages; what has
 * none reads as zeros. A discard frees the pages it covers entirely and zeroes
 * the rest of its range.
 */

/* TODO(lab): the block_device_operations and the sysfs attribute "pages" */

static int __init ramblk_init(void)
{
	mutex_init(&ramblk.lock);
	xa_init(&ramblk.pages);

	/*
	 * TODO(lab): check size_mb; allocate the tag set (BLK_MQ_F_BLOCKING)
	 * and the disk with its queue_limits; name it "ramblk0", set its
	 * capacity and add it with the attribute. Undo what was done if a step
	 * fails.
	 */
	return 0;
}
module_init(ramblk_init);

static void __exit ramblk_exit(void)
{
	/* TODO(lab): remove the disk, then free the tag set and every page */
}
module_exit(ramblk_exit);

MODULE_DESCRIPTION("Sparse RAM disk");
MODULE_LICENSE("GPL");
