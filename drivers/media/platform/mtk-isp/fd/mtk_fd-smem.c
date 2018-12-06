// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Frederic Chen <frederic.chen@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <asm/cacheflush.h>
#include <linux/iommu.h>
#include <linux/module.h>
#include <linux/of_address.h>
#include <linux/of_fdt.h>
#include <linux/of_reserved_mem.h>
#include <linux/platform_device.h>
#include <linux/platform_data/mtk_scp.h>
#include <linux/slab.h>
#include <media/videobuf2-dma-contig.h>
#include "mtk_fd-smem.h"

static struct dma_map_ops smem_dma_ops;

struct mtk_fd_smem_dev {
	struct device *dev;
	struct sg_table sgt;
	struct page **smem_pages;
	int num_smem_pages;
	phys_addr_t smem_base;
	dma_addr_t smem_dma_base;
	int smem_size;
	struct dma_map_ops smem_dma_ops;
};

struct dma_coherent_mem {
	void		*virt_base;
	dma_addr_t	device_base;
	unsigned long	pfn_base;
	int		size;
	int		flags;
	unsigned long	*bitmap;
	spinlock_t	spinlock; /* protect dma_coherent_mem member */
	bool		use_dev_dma_pfn_offset;
};

static struct dma_coherent_mem *dev_get_coherent_memory(struct device *dev)
{
	if (dev && dev->dma_mem)
		return dev->dma_mem;
	return NULL;
}

phys_addr_t mtk_fd_smem_iova_to_phys(struct device *dev, dma_addr_t iova)
{
	struct iommu_domain *domain;
	phys_addr_t addr;
	phys_addr_t limit;
	struct mtk_fd_smem_dev *smem_dev = dev_get_drvdata(dev);

	domain = iommu_get_domain_for_dev(dev);
	if (!domain) {
		dev_warn(dev, "No iommu group domain\n");
		return 0;
	}

	addr = iommu_iova_to_phys(domain, iova);
	limit = smem_dev->smem_base + smem_dev->smem_size;
	if (addr < smem_dev->smem_base || addr >= limit) {
		dev_err(smem_dev->dev,
			"Unexpected scp_daddr %pa (must >= %pa and <%pa)\n",
			&addr, &smem_dev->smem_base, &limit);
		return 0;
	}
	dev_dbg(smem_dev->dev, "Pa verifcation pass: %pa(>=%pa, <%pa)\n",
		&addr, &smem_dev->smem_base, &limit);
	return addr;
}

/********************************************
 * MTK FD SMEM DMA ops *
 ********************************************/
static int mtk_fd_smem_get_sgtable(struct device *dev,
				   struct sg_table *sgt,
				    void *cpu_addr,
				    dma_addr_t dma_addr,
				    size_t size, unsigned long attrs)
{
	struct mtk_fd_smem_dev *smem_dev = dev_get_drvdata(dev);
	int n_pages_align;
	int size_align;
	int page_start;
	unsigned long long offset_p;

	phys_addr_t paddr = mtk_fd_smem_iova_to_phys(smem_dev->dev, dma_addr);

	offset_p = (unsigned long long)paddr -
		(unsigned long long)smem_dev->smem_base;

	dev_dbg(dev, "%s: dma_addr(%pad), cpu_addr(%p), pa(%pa), size(%d)\n",
		__func__, &dma_addr, cpu_addr, &paddr, size);

	size_align = round_up(size, PAGE_SIZE);
	n_pages_align = size_align >> PAGE_SHIFT;
	page_start = offset_p >> PAGE_SHIFT;

	dev_dbg(dev, "%s: page_start(%d), page pa(%llx), pa(%pa), aligned size(%d)\n",
		__func__,
		page_start,
		page_to_phys(*(smem_dev->smem_pages + page_start)),
		&paddr,
		size_align
		);

	if (!smem_dev) {
		dev_err(dev, "can't get sgtable from smem_dev\n");
		return -EINVAL;
	}

	dev_dbg(dev, "%s: get sgt of the smem: %d pages\n", __func__,
		n_pages_align);

	return sg_alloc_table_from_pages(sgt,
					 smem_dev->smem_pages + page_start,
					 n_pages_align,
					 0, size_align, GFP_KERNEL);
}

static void *mtk_fd_smem_get_cpu_addr(struct mtk_fd_smem_dev *smem_dev,
				      struct scatterlist *sg)
{
	struct device *dev = smem_dev->dev;
	struct dma_coherent_mem *dma_mem =
		dev_get_coherent_memory(dev);

	phys_addr_t addr = (phys_addr_t)sg_phys(sg);

	if (addr < smem_dev->smem_base ||
	    addr > smem_dev->smem_base + smem_dev->smem_size) {
		dev_err(dev, "%s: Invalid paddr %pa from sg\n",
			__func__, &addr);
		return NULL;
	}

	return dma_mem->virt_base + (addr - smem_dev->smem_base);
}

static void mtk_fd_smem_sync_sg_for_cpu(struct device *dev,
					struct scatterlist *sgl,
					 int nelems,
					 enum dma_data_direction dir)
{
	struct mtk_fd_smem_dev *smem_dev =
		dev_get_drvdata(dev);
	void *cpu_addr;

	cpu_addr = mtk_fd_smem_get_cpu_addr(smem_dev, sgl);

	dev_dbg(dev, "%s: paddr(%p),vaddr(%p),size(%d)\n",
		__func__, sg_phys(sgl), cpu_addr, sgl->length);

	if (cpu_addr)
		__dma_unmap_area(cpu_addr, sgl->length, dir);
}

static void mtk_fd_smem_sync_sg_for_device(struct device *dev,
					   struct scatterlist *sgl,
					    int nelems,
					    enum dma_data_direction dir)
{
	struct mtk_fd_smem_dev *smem_dev =
			dev_get_drvdata(dev);
	void *cpu_addr;

	cpu_addr = mtk_fd_smem_get_cpu_addr(smem_dev, sgl);

	dev_dbg(dev, "%s: pa(%p),va(%p),size(%d),dir(%d)\n",
		__func__, sg_phys(sgl), cpu_addr, sgl->length, dir);

	if (cpu_addr)
		__dma_map_area(cpu_addr, sgl->length, dir);
}

static void mtk_fd_smem_setup_dma_ops(struct device *dev,
				       struct dma_map_ops *smem_ops)
{
	memcpy((void *)smem_ops, dev->dma_ops, sizeof(*smem_ops));
	smem_ops->get_sgtable = mtk_fd_smem_get_sgtable;
	smem_ops->sync_sg_for_device = mtk_fd_smem_sync_sg_for_device;
	smem_ops->sync_sg_for_cpu = mtk_fd_smem_sync_sg_for_cpu;
	set_dma_ops(dev, smem_ops);
}


void mtk_fd_smem_alloc_dev_release(struct device *smem_dev)
{
	device_unregister(smem_dev);
}

static int __init mtk_fd_smem_dma_setup(struct reserved_mem *rmem)
{
	unsigned long node = rmem->fdt_node;

	if (of_get_flat_dt_prop(node, "reusable", NULL))
		return -EINVAL;

	if (!of_get_flat_dt_prop(node, "no-map", NULL)) {
		pr_err("Reserved memory: regions without no-map are not yet supported\n");
		return -EINVAL;
	}

	pr_debug("Reserved memory: created DMA memory pool at %pa, size %ld MiB\n",
		 &rmem->base, (unsigned long)rmem->size / SZ_1M);
	return 0;
}

static int mtk_fd_reserved_drm_sg_init(struct mtk_fd_smem_dev *smem_dev)
{
	u32 size_align, n_pages;
	struct device *dev = smem_dev->dev;
	struct sg_table *sgt = &smem_dev->sgt;
	struct page **pages;
	dma_addr_t dma_addr;
	unsigned int i;
	int ret;

	smem_dev->smem_base = scp_get_reserve_mem_phys(SCP_FD_MEM2_ID);
	smem_dev->smem_size = scp_get_reserve_mem_size(SCP_FD_MEM2_ID);
	if (!smem_dev->smem_base || !smem_dev->smem_size)
		return -EPROBE_DEFER;

	dev_info(dev, "%s dev:0x%pK base:%pad size:%u MiB\n",
		 __func__,
		 smem_dev->dev,
		 &smem_dev->smem_base,
		 (smem_dev->smem_size / SZ_1M));

	size_align = PAGE_ALIGN(smem_dev->smem_size);
	n_pages = size_align >> PAGE_SHIFT;

	pages = kmalloc_array(n_pages, sizeof(struct page *), GFP_KERNEL);
	if (!pages)
		return -ENOMEM;

	for (i = 0; i < n_pages; i++)
		pages[i] = phys_to_page(smem_dev->smem_base + i * PAGE_SIZE);

	ret = sg_alloc_table_from_pages(sgt, pages, n_pages, 0,
					size_align, GFP_KERNEL);
	if (ret) {
		dev_err(dev, "failed to alloca sg table:%d\n", ret);
		goto fail_table_alloc;
	}
	sgt->nents = dma_map_sg_attrs(dev, sgt->sgl, sgt->orig_nents,
				      DMA_BIDIRECTIONAL,
				      DMA_ATTR_SKIP_CPU_SYNC);
	if (!sgt->nents) {
		dev_err(dev, "failed to dma sg map\n");
		goto fail_map;
	}

	dma_addr = sg_dma_address(sgt->sgl);
	ret = dma_declare_coherent_memory(dev, smem_dev->smem_base,
					  dma_addr, size_align,
					  DMA_MEMORY_EXCLUSIVE);
	if (ret) {
		dev_err(dev, "Unable to declare smem  memory:%d\n", ret);
		goto fail_map;
	}

	dev_info(dev, "Coherent mem pa:%pad/%pad, size:%d\n",
		 &smem_dev->smem_base, &dma_addr, size_align);

	smem_dev->smem_size = size_align;
	smem_dev->smem_pages = pages;
	smem_dev->smem_dma_base = dma_addr;

	return 0;

fail_map:
	sg_free_table(sgt);
fail_table_alloc:
	while (n_pages--)
		__free_page(pages[n_pages]);
	kfree(pages);

	return -ENOMEM;
}

/* DMA memory related helper functions */
static void mtk_fd_memdev_release(struct device *dev)
{
	vb2_dma_contig_clear_max_seg_size(dev);
}

static struct device *mtk_fd_alloc_smem_dev(struct device *dev,
					     const char *name)
{
	struct device *child;
	int ret;

	child = devm_kzalloc(dev, sizeof(*child), GFP_KERNEL);
	if (!child)
		return NULL;

	child->parent = dev;
	child->iommu_group = dev->iommu_group;
	child->release = mtk_fd_memdev_release;
	dev_set_name(child, name);
	set_dma_ops(child, get_dma_ops(dev));
	child->dma_mask = dev->dma_mask;
	ret = dma_set_coherent_mask(child, DMA_BIT_MASK(32));
	if (ret)
		return NULL;

	vb2_dma_contig_set_max_seg_size(child, DMA_BIT_MASK(32));

	if (device_register(child)) {
		device_del(child);
		return NULL;
	}

	return child;
}

int mtk_fd_reserved_memory_init(struct mtk_fd_dev *fd_dev)
{
	struct device *dev = &fd_dev->pdev->dev;
	struct mtk_fd_smem_dev *smem_dev;
	int ret;

	/* Allocate context */
	smem_dev = devm_kzalloc(dev, sizeof(*smem_dev), GFP_KERNEL);
	if (!smem_dev)
		return -ENOMEM;

	smem_dev->dev = mtk_fd_alloc_smem_dev(dev, "fd-smem");
	if (!smem_dev->dev) {
		dev_err(dev, "failed to alloc smem device\n");
		return -ENODEV;
	}
	dev_set_drvdata(smem_dev->dev, smem_dev);
	fd_dev->smem_alloc_dev = smem_dev->dev;

	ret = mtk_fd_reserved_drm_sg_init(smem_dev);
	if (ret)
		return ret;

	mtk_fd_smem_setup_dma_ops(smem_dev->dev, &smem_dma_ops);

	return 0;
}

RESERVEDMEM_OF_DECLARE(mtk_fd_smem,
		       "mediatek,reserve-memory-fd_smem",
		       mtk_fd_smem_dma_setup);

MODULE_AUTHOR("Frederic Chen <frederic.chen@mediatek.com>");
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("Mediatek Camera FD shared memory alloc device");

