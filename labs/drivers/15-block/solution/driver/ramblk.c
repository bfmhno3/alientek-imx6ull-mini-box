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

/* Return the page with this index, allocating a zeroed one if there is none. */
static struct page *ramblk_get_page(struct ramblk *rb, pgoff_t index)
{
	struct page *page = xa_load(&rb->pages, index);

	if (page)
		return page;

	/*
	 * GFP_NOIO: reclaiming memory for this allocation must not start I/O,
	 * which could end up waiting for this very request.
	 */
	page = alloc_page(GFP_NOIO | __GFP_ZERO | __GFP_HIGHMEM);
	if (!page)
		return NULL;
	if (xa_is_err(xa_store(&rb->pages, index, page, GFP_NOIO))) {
		__free_page(page);
		return NULL;
	}
	rb->nr_pages++;
	return page;
}

/*
 * Copy one segment of a request to or from position pos of the disk. A segment
 * lies within one page of memory, but not necessarily within one of the disk.
 */
static blk_status_t ramblk_copy(struct ramblk *rb, const struct bio_vec *bv,
				loff_t pos, bool write)
{
	unsigned int done, len;

	for (done = 0; done < bv->bv_len; done += len, pos += len) {
		unsigned int offset = offset_in_page(pos);
		unsigned int mem = bv->bv_offset + done;
		pgoff_t index = pos >> PAGE_SHIFT;
		struct page *page;

		len = min_t(unsigned int, bv->bv_len - done,
			    PAGE_SIZE - offset);
		if (write) {
			page = ramblk_get_page(rb, index);
			if (!page)
				return BLK_STS_IOERR;
			memcpy_page(page, offset, bv->bv_page, mem, len);
		} else {
			page = xa_load(&rb->pages, index);
			if (page)
				memcpy_page(bv->bv_page, mem, page, offset,
					    len);
			else
				memzero_page(bv->bv_page, mem, len);
		}
	}
	return BLK_STS_OK;
}

static blk_status_t ramblk_transfer(struct ramblk *rb, struct request *rq)
{
	loff_t pos = blk_rq_pos(rq) << SECTOR_SHIFT;
	bool write = req_op(rq) == REQ_OP_WRITE;
	struct req_iterator iter;
	struct bio_vec bv;

	rq_for_each_segment(bv, rq, iter) {
		blk_status_t status = ramblk_copy(rb, &bv, pos, write);

		if (status != BLK_STS_OK)
			return status;
		pos += bv.bv_len;
	}
	return BLK_STS_OK;
}

/* Zero len bytes at pos, which do not cross a page boundary. */
static void ramblk_zero(struct ramblk *rb, loff_t pos, unsigned int len)
{
	struct page *page = xa_load(&rb->pages, pos >> PAGE_SHIFT);

	if (page && len)
		memzero_page(page, offset_in_page(pos), len);
}

/* Free the pages with index first to last, both included. */
static void ramblk_free_pages(struct ramblk *rb, pgoff_t first, pgoff_t last)
{
	unsigned long index;
	struct page *page;

	xa_for_each_range(&rb->pages, index, page, first, last) {
		xa_erase(&rb->pages, index);
		__free_page(page);
		rb->nr_pages--;
	}
}

/* Free the pages that the range covers entirely and zero the rest of it. */
static void ramblk_discard(struct ramblk *rb, loff_t pos, unsigned int len)
{
	loff_t end = pos + len;
	pgoff_t first = DIV_ROUND_UP_ULL(pos, PAGE_SIZE);
	pgoff_t stop = end >> PAGE_SHIFT; /* one past the last whole page */

	/* The range lies inside one page and touches neither of its ends. */
	if (first > stop) {
		ramblk_zero(rb, pos, len);
		return;
	}
	ramblk_zero(rb, pos, ((loff_t)first << PAGE_SHIFT) - pos);
	ramblk_zero(rb, (loff_t)stop << PAGE_SHIFT, offset_in_page(end));
	if (first < stop)
		ramblk_free_pages(rb, first, stop - 1);
}

/* May sleep, because the tag set has BLK_MQ_F_BLOCKING. */
static blk_status_t ramblk_queue_rq(struct blk_mq_hw_ctx *hctx,
				    const struct blk_mq_queue_data *bd)
{
	struct ramblk *rb = hctx->queue->queuedata;
	struct request *rq = bd->rq;
	blk_status_t status = BLK_STS_OK;

	blk_mq_start_request(rq);

	mutex_lock(&rb->lock);
	switch (req_op(rq)) {
	case REQ_OP_READ:
	case REQ_OP_WRITE:
		status = ramblk_transfer(rb, rq);
		break;
	case REQ_OP_DISCARD:
		ramblk_discard(rb, blk_rq_pos(rq) << SECTOR_SHIFT,
			       blk_rq_bytes(rq));
		break;
	default:
		status = BLK_STS_NOTSUPP;
	}
	mutex_unlock(&rb->lock);

	/*
	 * The result of the transfer goes to whoever submitted the request.
	 * The return value only says that the driver has taken it.
	 */
	blk_mq_end_request(rq, status);
	return BLK_STS_OK;
}

static const struct blk_mq_ops ramblk_mq_ops = {
	.queue_rq = ramblk_queue_rq,
};

static const struct block_device_operations ramblk_fops = {
	.owner = THIS_MODULE,
};

static ssize_t pages_show(struct device *dev, struct device_attribute *attr,
			  char *buf)
{
	struct ramblk *rb = dev_to_disk(dev)->private_data;
	unsigned long nr_pages;

	mutex_lock(&rb->lock);
	nr_pages = rb->nr_pages;
	mutex_unlock(&rb->lock);
	return sysfs_emit(buf, "%lu\n", nr_pages);
}
static DEVICE_ATTR_RO(pages);

static struct attribute *ramblk_attrs[] = {
	&dev_attr_pages.attr,
	NULL,
};
ATTRIBUTE_GROUPS(ramblk);

static int __init ramblk_init(void)
{
	struct queue_limits lim = {
		/* The block layer refuses sizes it cannot handle. */
		.logical_block_size = logical_block_size,
		.physical_block_size = PAGE_SIZE,
		.discard_granularity = PAGE_SIZE,
		.max_hw_discard_sectors = UINT_MAX,
	};
	struct ramblk *rb = &ramblk;
	struct gendisk *disk;
	int ret;

	if (!size_mb || size_mb > RAMBLK_MAX_MB)
		return -EINVAL;

	mutex_init(&rb->lock);
	xa_init(&rb->pages);

	rb->tag_set.ops = &ramblk_mq_ops;
	rb->tag_set.nr_hw_queues = 1;
	rb->tag_set.queue_depth = RAMBLK_QUEUE_DEPTH;
	rb->tag_set.numa_node = NUMA_NO_NODE;
	rb->tag_set.flags = BLK_MQ_F_BLOCKING;
	ret = blk_mq_alloc_tag_set(&rb->tag_set);
	if (ret)
		return ret;

	disk = blk_mq_alloc_disk(&rb->tag_set, &lim, rb);
	if (IS_ERR(disk)) {
		ret = PTR_ERR(disk);
		goto free_tag_set;
	}
	rb->disk = disk;
	disk->fops = &ramblk_fops;
	disk->private_data = rb;
	strscpy(disk->disk_name, "ramblk0");
	set_capacity(disk, (sector_t)size_mb << (20 - SECTOR_SHIFT));

	/* I/O can arrive before this returns. */
	ret = device_add_disk(NULL, disk, ramblk_groups);
	if (ret)
		goto put_disk;
	return 0;

put_disk:
	put_disk(disk);
free_tag_set:
	blk_mq_free_tag_set(&rb->tag_set);
	return ret;
}
module_init(ramblk_init);

static void __exit ramblk_exit(void)
{
	/* No new requests after this, and none still in flight. */
	del_gendisk(ramblk.disk);
	put_disk(ramblk.disk);
	blk_mq_free_tag_set(&ramblk.tag_set);
	ramblk_free_pages(&ramblk, 0, ULONG_MAX);
	xa_destroy(&ramblk.pages);
}
module_exit(ramblk_exit);

MODULE_DESCRIPTION("Sparse RAM disk");
MODULE_LICENSE("GPL");
