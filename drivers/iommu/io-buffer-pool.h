/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Dynamic pools of IOMMU mapped bounce buffers.
 *
 * Copyright (C) 2021 Google, Inc.
 */

#ifndef _LINUX_IO_BUFFER_POOL_H
#define _LINUX_IO_BUFFER_POOL_H

struct io_buffer_pool;

#ifdef CONFIG_IOMMU_IO_BUFFER

#include <linux/dma-iommu.h>
#include <linux/iova.h>
#include <linux/swiotlb.h>

int io_buffer_pool_init(struct device *dev, struct iommu_domain *domain,
			struct iova_domain *iovad,
			struct io_buffer_pool **pool);
void io_buffer_pool_destroy(struct io_buffer_pool *pool);
bool io_buffer_pool_sync_single(struct io_buffer_pool *pool,
				dma_addr_t dma_handle, size_t size,
				enum dma_data_direction dir,
				enum dma_sync_target sync_target);
bool io_buffer_pool_sync_sg(struct io_buffer_pool *pool,
			    struct scatterlist *sgl, int nelems,
			    enum dma_data_direction dir,
			    enum dma_sync_target sync_target);
dma_addr_t io_buffer_pool_map_page(struct io_buffer_pool *pool,
				   struct page *page, unsigned long offset,
				   size_t size, int prot, unsigned long attrs);
int io_buffer_pool_map_sg(struct io_buffer_pool *pool, struct device *dev,
			  struct scatterlist *sg, int nents, int prot,
			  unsigned long attrs);
bool io_buffer_pool_unmap_buffer(struct io_buffer_pool *pool,
				 dma_addr_t handle);

#else

int io_buffer_pool_init(struct device *dev, struct iommu_domain *domain,
			struct iova_domain *iovad,
			struct io_buffer_pool **pool)
{
	return 0;
}

void io_buffer_pool_destroy(struct io_buffer_pool *pool)
{
}

bool io_buffer_pool_sync_single(struct io_buffer_pool *pool,
				dma_addr_t dma_handle, size_t size,
				enum dma_data_direction dir,
				enum dma_sync_target sync_target)
{
	return false;
}

bool io_buffer_pool_sync_sg(struct io_buffer_pool *pool,
			    struct scatterlist *sgl, int nelems,
			    enum dma_data_direction dir,
			    enum dma_sync_target sync_target)
{
	return false;
}

dma_addr_t io_buffer_pool_map_page(struct io_buffer_pool *pool,
				   struct page *page, unsigned long offset,
				   size_t size, int prot, unsigned long attrs)
{
	return DMA_MAPPING_ERROR;
}

int io_buffer_pool_map_sg(struct io_buffer_pool *pool, struct device *dev,
			  struct scatterlist *sg, int nents, int prot,
			  unsigned long attrs)
{
	return 0;
}

bool io_buffer_pool_unmap_buffer(struct io_buffer_pool *pool,
				 dma_addr_t handle)
{
	return false;
}

#endif /* CONFIG_IOMMU_IO_BUFFER */

#endif /* _LINUX_IO_BUFFER_POOL_H */
