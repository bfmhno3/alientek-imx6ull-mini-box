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

static void dmacopy_done(void *done)
{
	complete(done);
}

/* The buffers are mapped for DMA; start the engine and wait for it. */
static int dmacopy_transfer(dma_addr_t dst, dma_addr_t src, u32 len)
{
	struct dma_async_tx_descriptor *tx;
	dma_cookie_t cookie;

	tx = dmaengine_prep_dma_memcpy(dmacopy.chan, dst, src, len,
				       DMA_CTRL_ACK | DMA_PREP_INTERRUPT);
	if (!tx)
		return -EIO;

	reinit_completion(&dmacopy.done);
	tx->callback = dmacopy_done;
	tx->callback_param = &dmacopy.done;
	cookie = dmaengine_submit(tx);
	if (dma_submit_error(cookie))
		return -EIO;
	dma_async_issue_pending(dmacopy.chan);

	if (!wait_for_completion_timeout(
		    &dmacopy.done, msecs_to_jiffies(DMACOPY_TIMEOUT_MS))) {
		/* The engine must be done with the buffers before we are. */
		dmaengine_terminate_sync(dmacopy.chan);
		return -ETIMEDOUT;
	}
	return 0;
}

static int dmacopy_copy(u32 len)
{
	/* Map for the device that does the transfer, not for our own. */
	struct device *dev = dmacopy.chan->device->dev;
	dma_addr_t src, dst;
	int ret;

	if (!len || len > size ||
	    !is_dma_copy_aligned(dmacopy.chan->device, 0, 0, len))
		return -EINVAL;

	ret = mutex_lock_interruptible(&dmacopy.lock);
	if (ret)
		return ret;

	/* From here to the unmap, the bytes belong to the device. */
	src = dma_map_single(dev, dmacopy.src, len, DMA_TO_DEVICE);
	if (dma_mapping_error(dev, src)) {
		ret = -ENOMEM;
		goto out_unlock;
	}
	dst = dma_map_single(dev, dmacopy.dst, len, DMA_FROM_DEVICE);
	if (dma_mapping_error(dev, dst)) {
		ret = -ENOMEM;
		goto out_unmap_src;
	}

	ret = dmacopy_transfer(dst, src, len);

	dma_unmap_single(dev, dst, len, DMA_FROM_DEVICE);
out_unmap_src:
	dma_unmap_single(dev, src, len, DMA_TO_DEVICE);
out_unlock:
	mutex_unlock(&dmacopy.lock);
	return ret;
}

static long dmacopy_ioctl(struct file *file, unsigned int cmd,
			  unsigned long arg)
{
	u32 len;

	if (cmd != DMACOPY_IOC_COPY)
		return -ENOTTY;
	if (get_user(len, (u32 __user *)arg))
		return -EFAULT;
	return dmacopy_copy(len);
}

static int dmacopy_mmap(struct file *file, struct vm_area_struct *vma)
{
	/* A private mapping would give the writer its own copy of the page. */
	if (!(vma->vm_flags & VM_SHARED))
		return -EINVAL;
	vm_flags_set(vma, VM_DONTEXPAND);
	/* Checks vm_pgoff and the length against the number of pages. */
	return vm_map_pages(vma, dmacopy.pages, dmacopy.nr_pages);
}

static const struct file_operations dmacopy_fops = {
	.owner = THIS_MODULE,
	.mmap = dmacopy_mmap,
	.unlocked_ioctl = dmacopy_ioctl,
	.compat_ioctl = compat_ptr_ioctl,
};

static struct miscdevice dmacopy_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "dmacopy",
	.fops = &dmacopy_fops,
};

/* A page that is still mapped keeps its own reference and outlives this. */
static void dmacopy_free_buffers(void)
{
	kfree(dmacopy.pages);
	if (dmacopy.dst)
		free_pages_exact(dmacopy.dst, size);
	if (dmacopy.src)
		free_pages_exact(dmacopy.src, size);
}

static int __init dmacopy_alloc_buffers(void)
{
	unsigned long i, n = size >> PAGE_SHIFT;

	/* Zeroed: user space will see what is in them. */
	dmacopy.src = alloc_pages_exact(size, GFP_KERNEL | __GFP_ZERO);
	dmacopy.dst = alloc_pages_exact(size, GFP_KERNEL | __GFP_ZERO);
	dmacopy.nr_pages = 2 * n;
	dmacopy.pages = kmalloc_array(dmacopy.nr_pages, sizeof(*dmacopy.pages),
				      GFP_KERNEL);
	if (!dmacopy.src || !dmacopy.dst || !dmacopy.pages) {
		dmacopy_free_buffers();
		return -ENOMEM;
	}
	for (i = 0; i < n; i++) {
		dmacopy.pages[i] = virt_to_page(dmacopy.src + i * PAGE_SIZE);
		dmacopy.pages[n + i] =
			virt_to_page(dmacopy.dst + i * PAGE_SIZE);
	}
	return 0;
}

static int __init dmacopy_init(void)
{
	dma_cap_mask_t mask;
	int ret;

	if (!size || size > DMACOPY_MAX_SIZE || !PAGE_ALIGNED(size))
		return -EINVAL;

	mutex_init(&dmacopy.lock);
	init_completion(&dmacopy.done);

	dma_cap_zero(mask);
	dma_cap_set(DMA_MEMCPY, mask);
	dmacopy.chan = dma_request_chan_by_mask(&mask);
	if (IS_ERR(dmacopy.chan)) {
		pr_err("dmacopy: no DMA channel that can copy memory\n");
		/* -EPROBE_DEFER means nothing to whoever runs insmod. */
		return -ENODEV;
	}

	ret = dmacopy_alloc_buffers();
	if (ret)
		goto err_chan;

	/* Last: from here on, user space can call in. */
	ret = misc_register(&dmacopy_misc);
	if (ret)
		goto err_buffers;
	return 0;

err_buffers:
	dmacopy_free_buffers();
err_chan:
	dma_release_channel(dmacopy.chan);
	return ret;
}
module_init(dmacopy_init);

static void __exit dmacopy_exit(void)
{
	misc_deregister(&dmacopy_misc);
	dmacopy_free_buffers();
	dma_release_channel(dmacopy.chan);
}
module_exit(dmacopy_exit);

MODULE_DESCRIPTION("Copies between two mapped buffers with a DMA channel");
MODULE_LICENSE("GPL");
