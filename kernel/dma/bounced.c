// SPDX-License-Identifier: GPL-2.0
/*
 * Bounced DMA operations that bounces the data to given memory region.
 */
#include <linux/dma-direct.h>
#include <linux/dma-mapping.h>
#include <linux/dma-noncoherent.h>
#include <linux/io.h>
#include <linux/slab.h>

struct dma_bounced_mem {
	void		**orig_addr;
	void		*virt_base;
	dma_addr_t	device_base;
	dma_addr_t	device_end;
	unsigned long	pages;
	unsigned long	*bitmap;
	spinlock_t	spinlock;
};

static void *dma_bounced_get_orig_virt(struct device *dev, dma_addr_t dma_addr)
{
	struct dma_bounced_mem *mem = dev->dma_bounced_mem;
	unsigned long idx = (dma_addr - mem->device_base) >> PAGE_SHIFT;

	if (dma_addr < mem->device_base || dma_addr >= mem->device_end)
		return NULL;

	return mem->orig_addr[idx];
}

static void *dma_bounced_get_virt(struct device *dev, dma_addr_t dma_addr)
{
	struct dma_bounced_mem *mem = dev->dma_bounced_mem;

	if (dma_addr < mem->device_base || dma_addr >= mem->device_end)
		return NULL;

	return (dma_addr - mem->device_base) + mem->virt_base;
}

static void dma_bounced_set_orig_virt(struct device *dev, dma_addr_t dma_addr,
				      void *orig_addr)
{
	struct dma_bounced_mem *mem = dev->dma_bounced_mem;
	unsigned long idx = (dma_addr - mem->device_base) >> PAGE_SHIFT;

	if (dma_addr < mem->device_base || dma_addr >= mem->device_end)
		return;

	mem->orig_addr[idx] = orig_addr;
}

static void dma_bounced_sync_single_for_cpu(struct device *dev,
					    dma_addr_t dma_addr, size_t size,
					    enum dma_data_direction dir)
{
	void *orig_virt = dma_bounced_get_orig_virt(dev, dma_addr);
	void *bounced_virt = dma_bounced_get_virt(dev, dma_addr);

	if (!orig_virt || !bounced_virt)
		return;

	dma_direct_sync_single_for_cpu(dev, dma_addr, size, dir);

	if (dir == DMA_FROM_DEVICE || dir == DMA_BIDIRECTIONAL)
		memcpy(orig_virt, bounced_virt, size);
}

static void dma_bounced_sync_single_for_device(struct device *dev,
					       dma_addr_t dma_addr, size_t size,
					       enum dma_data_direction dir)
{
	void *orig_virt = dma_bounced_get_orig_virt(dev, dma_addr);
	void *bounced_virt = dma_bounced_get_virt(dev, dma_addr);

	if (!orig_virt || !bounced_virt)
		return;

	if (dir == DMA_TO_DEVICE || dir == DMA_BIDIRECTIONAL)
		memcpy(bounced_virt, orig_virt, size);

	dma_direct_sync_single_for_device(dev, dma_addr, size, dir);
}

static void dma_bounced_sync_sg_for_cpu(struct device *dev,
					struct scatterlist *sgl, int nents,
					enum dma_data_direction dir)
{
	struct scatterlist *sg;
	int i;

	for_each_sg(sgl, sg, nents, i) {
		dma_bounced_sync_single_for_cpu(dev, sg->dma_address,
						sg->length, dir);
	}
}

static void dma_bounced_sync_sg_for_device(struct device *dev,
					   struct scatterlist *sgl, int nents,
					   enum dma_data_direction dir)
{
	struct scatterlist *sg;
	int i;

	for_each_sg(sgl, sg, nents, i) {
		dma_bounced_sync_single_for_device(dev, sg->dma_address,
						   sg->length, dir);
	}
}

static void dma_bounced_unmap_page(struct device *dev, dma_addr_t dma_addr,
				   size_t size, enum dma_data_direction dir,
				   unsigned long attrs)
{
	struct dma_bounced_mem *mem = dev->dma_bounced_mem;
	void *orig_virt = dma_bounced_get_orig_virt(dev, dma_addr);
	void *bounced_virt = dma_bounced_get_virt(dev, dma_addr);
	int pageno = (dma_addr - mem->device_base) >> PAGE_SHIFT;
	int order = get_order(size);
	unsigned long flags;

	if (!orig_virt || !bounced_virt)
		return;

	if (!(attrs & DMA_ATTR_SKIP_CPU_SYNC))
		dma_bounced_sync_single_for_cpu(dev, dma_addr, size, dir);

	dma_bounced_set_orig_virt(dev, dma_addr, NULL);

	spin_lock_irqsave(&mem->spinlock, flags);
	bitmap_release_region(mem->bitmap, pageno, order);
	spin_unlock_irqrestore(&mem->spinlock, flags);
}

static dma_addr_t dma_bounced_map_page(struct device *dev, struct page *page,
				       unsigned long offset, size_t size,
				       enum dma_data_direction dir,
				       unsigned long attrs)
{
	struct dma_bounced_mem *mem = dev->dma_bounced_mem;
	dma_addr_t dma_addr;
	void *orig_virt, *bounced_virt;
	unsigned long flags;
	int pageno;
	int order = get_order(size);

	spin_lock_irqsave(&mem->spinlock, flags);
	pageno = bitmap_find_free_region(mem->bitmap, mem->pages, order);
	spin_unlock_irqrestore(&mem->spinlock, flags);

	if (unlikely(pageno < 0))
		return DMA_MAPPING_ERROR;

	orig_virt = page_to_virt(page) + offset;
	bounced_virt = mem->virt_base + (pageno << PAGE_SHIFT);

	dma_addr = mem->device_base + (pageno << PAGE_SHIFT);
	dma_bounced_set_orig_virt(dev, dma_addr, orig_virt);

	if (!(attrs & DMA_ATTR_SKIP_CPU_SYNC))
		dma_bounced_sync_single_for_device(dev, dma_addr, size, dir);

	return dma_addr;
}

static void dma_bounced_unmap_sg(struct device *dev, struct scatterlist *sgl,
				 int nents, enum dma_data_direction dir,
				 unsigned long attrs)
{
	struct scatterlist *sg;
	int i;

	for_each_sg(sgl, sg, nents, i) {
		dma_bounced_unmap_page(dev, sg->dma_address, sg_dma_len(sg),
				       dir, attrs);
	}
}

static int dma_bounced_map_sg(struct device *dev, struct scatterlist *sgl,
			      int nents, enum dma_data_direction dir,
			      unsigned long attrs)
{
	int i;
	struct scatterlist *sg;

	for_each_sg(sgl, sg, nents, i) {
		sg->dma_address = dma_bounced_map_page(
			dev, sg_page(sg), sg->offset, sg->length, dir, attrs);
		if (sg->dma_address == DMA_MAPPING_ERROR)
			goto out_unmap;
		sg_dma_len(sg) = sg->length;
	}

	return nents;

out_unmap:
	dma_bounced_unmap_sg(dev, sgl, i, dir, attrs | DMA_ATTR_SKIP_CPU_SYNC);
	return 0;
}

static size_t dma_bounced_max_mapping_size(struct device *dev)
{
	return dev->dma_bounced_mem->pages << PAGE_SHIFT;
}

const struct dma_map_ops dma_bounced_ops = {
	.alloc			= NULL,
	.free			= NULL,
	.mmap			= NULL,
	.get_sgtable		= NULL,
	.sync_single_for_cpu	= dma_bounced_sync_single_for_cpu,
	.sync_single_for_device = dma_bounced_sync_single_for_device,
	.sync_sg_for_cpu	= dma_bounced_sync_sg_for_cpu,
	.sync_sg_for_device	= dma_bounced_sync_sg_for_device,
	.map_page		= dma_bounced_map_page,
	.unmap_page		= dma_bounced_unmap_page,
	.map_sg			= dma_bounced_map_sg,
	.unmap_sg		= dma_bounced_unmap_sg,
	.unmap_resource		= NULL,
	.map_resource		= NULL,
	.cache_sync		= NULL,
	.dma_supported		= dma_direct_supported,
	.get_required_mask	= dma_direct_get_required_mask,
	.max_mapping_size	= dma_bounced_max_mapping_size,
	.get_merge_boundary	= NULL,
};
