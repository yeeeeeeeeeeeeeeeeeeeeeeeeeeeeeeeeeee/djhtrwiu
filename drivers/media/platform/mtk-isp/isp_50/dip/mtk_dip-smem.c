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
#include <linux/slab.h>
#include <media/videobuf2-dma-contig.h>
#include "mtk_dip-smem.h"

#define MTK_DIP_SMEM_DEV_NAME "MTK-DIP-SMEM"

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

phys_addr_t mtk_dip_smem_iova_to_phys(struct mtk_dip_smem_dev *smem_dev,
				      dma_addr_t iova)
{
		struct iommu_domain *smem_dom;
		phys_addr_t addr;
		phys_addr_t limit;

		if (!smem_dev)
			return 0;

		smem_dom = iommu_get_domain_for_dev(&smem_dev->dev);

		if (!smem_dom)
			return 0;

		addr = iommu_iova_to_phys(smem_dom, iova);

		limit = smem_dev->smem_base + smem_dev->smem_size;

		if (addr < smem_dev->smem_base || addr >= limit) {
			dev_err(&smem_dev->dev,
				"Unexpected scp_daddr %pa (must >= %pa and <%pa)\n",
				&addr, &smem_dev->smem_base, &limit);
			return 0;
		}
		dev_dbg(&smem_dev->dev, "Pa verifcation pass: %pa(>=%pa, <%pa)\n",
			&addr, &smem_dev->smem_base, &limit);
		return addr;
}

/********************************************
 * MTK DIP SMEM DMA ops *
 ********************************************/
static int mtk_dip_smem_get_sgtable(struct device *dev,
				    struct sg_table *sgt,
				    void *cpu_addr,
				    dma_addr_t dma_addr,
				    size_t size, unsigned long attrs)
{
	struct mtk_dip_smem_dev *smem_dev = dev_get_drvdata(dev);
	int n_pages_align;
	int size_align;
	int page_start;
	unsigned long long offset_p;

	phys_addr_t paddr = mtk_dip_smem_iova_to_phys(smem_dev, dma_addr);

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

static void *mtk_dip_smem_get_cpu_addr(struct mtk_dip_smem_dev *smem_dev,
				       struct scatterlist *sg)
{
	struct device *dev = &smem_dev->dev;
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

static void mtk_dip_smem_sync_sg_for_cpu(struct device *dev,
					 struct scatterlist *sgl,
					 int nelems,
					 enum dma_data_direction dir)
{
	struct mtk_dip_smem_dev *smem_dev =
		dev_get_drvdata(dev);
	void *cpu_addr;

	cpu_addr = mtk_dip_smem_get_cpu_addr(smem_dev, sgl);

	dev_dbg(dev, "%s: paddr(%p),vaddr(%p),size(%d)\n",
		__func__, sg_phys(sgl), cpu_addr, sgl->length);

	if (cpu_addr)
		__dma_unmap_area(cpu_addr, sgl->length, dir);
}

static void mtk_dip_smem_sync_sg_for_device(struct device *dev,
					    struct scatterlist *sgl,
					    int nelems,
					    enum dma_data_direction dir)
{
	struct mtk_dip_smem_dev *smem_dev =
			dev_get_drvdata(dev);
	void *cpu_addr;

	cpu_addr = mtk_dip_smem_get_cpu_addr(smem_dev, sgl);

	dev_dbg(dev, "%s: pa(%p),va(%p),size(%d),dir(%d)\n",
		__func__, sg_phys(sgl), cpu_addr, sgl->length, dir);

	if (cpu_addr)
		__dma_map_area(cpu_addr, sgl->length, dir);
}

static int mtk_dip_smem_setup_dma_ops(struct mtk_dip_smem_dev *smem_dev)
{
	memcpy((void *)&smem_dev->smem_dma_ops, smem_dev->dev.parent->dma_ops,
	       sizeof(smem_dev->smem_dma_ops));

	smem_dev->smem_dma_ops.get_sgtable =
		mtk_dip_smem_get_sgtable;
	smem_dev->smem_dma_ops.sync_sg_for_device =
		mtk_dip_smem_sync_sg_for_device;
	smem_dev->smem_dma_ops.sync_sg_for_cpu =
		mtk_dip_smem_sync_sg_for_cpu;
	smem_dev->dev.dma_ops = &smem_dev->smem_dma_ops;

	dev_dbg(&smem_dev->dev, "setup smem_dma_ops: %p\n",
		smem_dev->dev.dma_ops);

	return 0;
}

void mtk_dip_smem_alloc_dev_release(struct mtk_dip_smem_dev *smem_dev)
{
	device_unregister(&smem_dev->dev);
}

int mtk_dip_smem_alloc_dev_init(struct mtk_dip_smem_dev *smem_dev,
				struct device *parent)
{
	int i;
	int ret;
	struct device *dev;
	struct device_node *node;
	struct iommu_domain *smem_dom;
	struct reserved_mem *r_mem;
	phys_addr_t reserved_mem_base;
	phys_addr_t addr;
	int reserved_mem_size;
	dma_addr_t dma_addr;
	int size_align;
	struct page **pages;
	int n_pages;
	struct sg_table *sgt;

	dev = &smem_dev->dev;
	dev->parent = parent;
	dev->iommu_group = parent->iommu_group;
	dev_set_name(&smem_dev->dev, "dip-smem");
	set_dma_ops(dev, get_dma_ops(parent));

	ret = dma_set_coherent_mask(dev, DMA_BIT_MASK(32));
	if (ret)
		dev_warn(dev, "No suitable DMA available\n");

	vb2_dma_contig_set_max_seg_size(dev, DMA_BIT_MASK(32));

	ret = device_register(dev);
	if (ret)
		dev_err(parent, "Failed to register smem device\n");

	dev_dbg(dev, "init alloc dev(%p), parent(%p)\n", dev, dev->parent);

	dev_set_drvdata(dev, smem_dev);
	node = of_parse_phandle(parent->of_node, "memory-region", 0);
	if (!node) {
		dev_err(parent, "no memory-region specified\n");
		return -EINVAL;
	}

	r_mem = of_reserved_mem_lookup(node);
	if (!r_mem) {
		dev_err(parent, "of_reserved_mem_lookup failed\n");
		return ret;
	}

	reserved_mem_base = r_mem->base;
	reserved_mem_size = r_mem->size;
	sgt = &smem_dev->sgt;
	size_align = round_down(reserved_mem_size, PAGE_SIZE);
	n_pages = size_align >> PAGE_SHIFT;
	pages = kmalloc_array(n_pages, sizeof(struct page *),
			      GFP_KERNEL);
	if (!pages)
		return -ENOMEM;

	for (i = 0; i < n_pages; i++)
		pages[i] = phys_to_page(reserved_mem_base
					+ i * PAGE_SIZE);

	ret = sg_alloc_table_from_pages(sgt, pages, n_pages, 0,
					size_align, GFP_KERNEL);

	if (ret) {
		dev_err(dev, "failed to get alloc sg table\n");
		return -ENOMEM;
	}

	dma_map_sg_attrs(dev, sgt->sgl, sgt->nents,
			 DMA_BIDIRECTIONAL,
			 DMA_ATTR_SKIP_CPU_SYNC);
	dma_addr = sg_dma_address(sgt->sgl);
	smem_dom = iommu_get_domain_for_dev(dev);
	addr = iommu_iova_to_phys(smem_dom, dma_addr);
	if (addr != reserved_mem_base)
		dev_warn(dev,
			 "incorrect pa(%pa) of smem_dma_base, should be %pa\n",
			 &addr, &reserved_mem_base);

	ret = dma_declare_coherent_memory(dev,
					  reserved_mem_base,
					  dma_addr, size_align,
					  DMA_MEMORY_EXCLUSIVE);

	dev_dbg(dev, "Coherent mem base(%pa,%pad),size(%ld),ret(%d)\n",
		&reserved_mem_base, &dma_addr, size_align, ret);

	smem_dev->smem_base = reserved_mem_base;
	smem_dev->smem_size = size_align;
	smem_dev->smem_pages = pages;
	smem_dev->num_smem_pages = n_pages;
	smem_dev->smem_dma_base = dma_addr;

	dev_dbg(dev, "smem_dev setting (%pa,%d,%p,%d)\n",
		&smem_dev->smem_base, smem_dev->smem_size,
		smem_dev->smem_pages, smem_dev->num_smem_pages);

	ret = mtk_dip_smem_setup_dma_ops(smem_dev);

	return ret;
}

static int __init mtk_dip_smem_dma_setup(struct reserved_mem *rmem)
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

RESERVEDMEM_OF_DECLARE(mtk_dip_smem,
		       "mediatek,reserve-memory-dip-smem",
		       mtk_dip_smem_dma_setup);

MODULE_AUTHOR("Frederic Chen <frederic.chen@mediatek.com>");
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("Mediatek Camera DIP shared memory alloc device");

