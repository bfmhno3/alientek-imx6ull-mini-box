// SPDX-License-Identifier: GPL-2.0
/*
 * A DMA controller made of software, given with the lab: QEMU's SDMA never
 * moves a byte. It offers one DMA_MEMCPY channel and copies from one bus
 * address to another in a work item, using the CPU.
 *
 * To a client it behaves like hardware: it only sees the addresses that the
 * client got from the DMA mapping API, works on its own time and reports the
 * end through the descriptor's callback.
 */
#include <linux/dma-direct.h>
#include <linux/dmaengine.h>
#include <linux/highmem.h>
#include <linux/minmax.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/workqueue.h>

#include "virt-dma.h"

static bool stall;
module_param(stall, bool, 0644);
MODULE_PARM_DESC(stall, "Never complete a transfer, to exercise timeouts");

/* For the lab's check: what was asked of the engine */
static unsigned int copies;
module_param(copies, uint, 0444);
MODULE_PARM_DESC(copies, "Transfers completed");

static unsigned int aborted;
module_param(aborted, uint, 0444);
MODULE_PARM_DESC(aborted, "Transfers dropped by dmaengine_terminate_*()");

struct memcpy_desc {
	struct virt_dma_desc vd;
	dma_addr_t dst, src;
	size_t len;
};

struct memcpy_engine {
	struct dma_device dma;
	struct virt_dma_chan vc;
	struct work_struct work;
	/* The descriptor being copied, NULL once terminated; under vc.lock */
	struct virt_dma_desc *active;
};

static struct memcpy_engine *to_engine(struct dma_chan *chan)
{
	return container_of(chan, struct memcpy_engine, vc.chan);
}

static void memcpy_phys(phys_addr_t dst, phys_addr_t src, size_t len)
{
	while (len) {
		size_t n = min3(len, PAGE_SIZE - offset_in_page(dst),
				PAGE_SIZE - offset_in_page(src));
		char *to = kmap_local_page(pfn_to_page(PHYS_PFN(dst)));
		char *from = kmap_local_page(pfn_to_page(PHYS_PFN(src)));

		memcpy(to + offset_in_page(dst), from + offset_in_page(src), n);
		kunmap_local(from);
		kunmap_local(to);
		dst += n;
		src += n;
		len -= n;
		cond_resched();
	}
}

static void memcpy_work(struct work_struct *work)
{
	struct memcpy_engine *engine =
		container_of(work, struct memcpy_engine, work);
	struct device *dev = engine->dma.dev;

	while (!READ_ONCE(stall)) {
		struct virt_dma_desc *vd;
		struct memcpy_desc *desc;

		spin_lock_irq(&engine->vc.lock);
		vd = vchan_next_desc(&engine->vc);
		if (vd) {
			list_del(&vd->node);
			engine->active = vd;
		}
		spin_unlock_irq(&engine->vc.lock);
		if (!vd)
			return;

		desc = container_of(vd, struct memcpy_desc, vd);
		memcpy_phys(dma_to_phys(dev, desc->dst),
			    dma_to_phys(dev, desc->src), desc->len);

		spin_lock_irq(&engine->vc.lock);
		if (engine->active == vd) {
			engine->active = NULL;
			copies++;
			/* A tasklet calls the client's callback. */
			vchan_cookie_complete(vd);
			vd = NULL;
		}
		spin_unlock_irq(&engine->vc.lock);
		/* Terminated while it ran: nobody else will free it. */
		if (vd)
			kfree(desc);
	}
}

static struct dma_async_tx_descriptor *memcpy_prep(struct dma_chan *chan,
						   dma_addr_t dst,
						   dma_addr_t src, size_t len,
						   unsigned long flags)
{
	struct memcpy_desc *desc = kzalloc(sizeof(*desc), GFP_NOWAIT);

	if (!desc)
		return NULL;
	desc->dst = dst;
	desc->src = src;
	desc->len = len;
	return vchan_tx_prep(&to_engine(chan)->vc, &desc->vd, flags);
}

static void memcpy_issue_pending(struct dma_chan *chan)
{
	struct memcpy_engine *engine = to_engine(chan);
	unsigned long flags;

	spin_lock_irqsave(&engine->vc.lock, flags);
	if (vchan_issue_pending(&engine->vc))
		schedule_work(&engine->work);
	spin_unlock_irqrestore(&engine->vc.lock, flags);
}

/* May be called in atomic context, so it cannot wait for the work item. */
static int memcpy_terminate_all(struct dma_chan *chan)
{
	struct memcpy_engine *engine = to_engine(chan);
	unsigned long flags;
	LIST_HEAD(head);

	spin_lock_irqsave(&engine->vc.lock, flags);
	aborted += list_count_nodes(&engine->vc.desc_submitted) +
		   list_count_nodes(&engine->vc.desc_issued) + !!engine->active;
	engine->active = NULL;
	vchan_get_all_descriptors(&engine->vc, &head);
	spin_unlock_irqrestore(&engine->vc.lock, flags);
	vchan_dma_desc_free_list(&engine->vc, &head);
	return 0;
}

/* This is what waits: after it, the client may unmap and free its buffers. */
static void memcpy_synchronize(struct dma_chan *chan)
{
	struct memcpy_engine *engine = to_engine(chan);

	flush_work(&engine->work);
	vchan_synchronize(&engine->vc);
}

static void memcpy_free_chan_resources(struct dma_chan *chan)
{
	memcpy_synchronize(chan);
	vchan_free_chan_resources(&to_engine(chan)->vc);
}

static void memcpy_desc_free(struct virt_dma_desc *vd)
{
	kfree(container_of(vd, struct memcpy_desc, vd));
}

static int __init memcpy_probe(struct platform_device *pdev)
{
	struct memcpy_engine *engine;
	struct dma_device *dma;

	engine = devm_kzalloc(&pdev->dev, sizeof(*engine), GFP_KERNEL);
	if (!engine)
		return -ENOMEM;
	platform_set_drvdata(pdev, engine);

	/*
	 * The "DMA" goes through the CPU's cache, so there is nothing for the
	 * streaming DMA API to write back or invalidate. Without this, a board
	 * with a real cache would discard the copy at dma_unmap_single().
	 */
	pdev->dev.dma_coherent = true;

	dma = &engine->dma;
	dma->dev = &pdev->dev;
	INIT_LIST_HEAD(&dma->channels);
	dma_cap_set(DMA_MEMCPY, dma->cap_mask);
	dma->directions = BIT(DMA_MEM_TO_MEM);
	dma->residue_granularity = DMA_RESIDUE_GRANULARITY_DESCRIPTOR;
	dma->device_prep_dma_memcpy = memcpy_prep;
	dma->device_issue_pending = memcpy_issue_pending;
	dma->device_tx_status = dma_cookie_status;
	dma->device_terminate_all = memcpy_terminate_all;
	dma->device_synchronize = memcpy_synchronize;
	dma->device_free_chan_resources = memcpy_free_chan_resources;

	INIT_WORK(&engine->work, memcpy_work);
	engine->vc.desc_free = memcpy_desc_free;
	vchan_init(&engine->vc, dma);

	return dma_async_device_register(dma);
}

static void memcpy_remove(struct platform_device *pdev)
{
	struct memcpy_engine *engine = platform_get_drvdata(pdev);

	/* A client's channel holds this module, so none is left by now. */
	dma_async_device_unregister(&engine->dma);
	cancel_work_sync(&engine->work);
	tasklet_kill(&engine->vc.task);
}

static struct platform_driver memcpy_driver = {
	.remove = memcpy_remove,
	.driver.name = "memcpy_engine",
};

static struct platform_device *memcpy_pdev;

static int __init memcpy_init(void)
{
	memcpy_pdev = platform_create_bundle(&memcpy_driver, memcpy_probe, NULL,
					     0, NULL, 0);
	return PTR_ERR_OR_ZERO(memcpy_pdev);
}
module_init(memcpy_init);

static void __exit memcpy_exit(void)
{
	platform_device_unregister(memcpy_pdev);
	platform_driver_unregister(&memcpy_driver);
}
module_exit(memcpy_exit);

MODULE_DESCRIPTION("A DMA memcpy channel that copies with the CPU");
MODULE_LICENSE("GPL");
