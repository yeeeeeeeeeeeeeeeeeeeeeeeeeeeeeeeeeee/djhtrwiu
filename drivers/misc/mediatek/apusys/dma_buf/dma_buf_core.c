/*
 * Copyright (c) 2020 MediaTek Inc.
 * Author: JB Tsai <jb.tsai@mediatek.com>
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

#include <linux/err.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mm.h>
#include <linux/poll.h>
#include <linux/slab.h>
#include <linux/sched.h>
#include <linux/freezer.h>
#include <linux/kthread.h>
#include <linux/firmware.h>
#include <linux/iommu.h>

#include "dma_buf_driver.h"
#include "dma_buf_core.h"
#include "dma_buf_contig.h"

struct dma_manage *dbuf_mng;

static int __dma_buf_mmap_alloc(struct dma_kbuffer *dmab)
{
	enum dma_data_direction dma_dir = DMA_BIDIRECTIONAL;
	void *mem_priv;

	/*
	 * Allocate memory for all planes in this buffer
	 * NOTE: mmapped areas should be page aligned
	 */
	unsigned long size = PAGE_ALIGN(dmab->length);

	dmab->length = size;

    //LOG_INF("[%s] mng->alloc_ctx = 0x%x, size = %d\n", __FUNCTION__, mng->alloc_ctx, size);
	mem_priv = dma_dc_alloc(dmab->dev, size, dma_dir, 0, dmab->is_cached);
	if (IS_ERR_OR_NULL(mem_priv))
		goto free;

	/* Associate allocator private data with this plane */
	dmab->mem_priv = mem_priv;
	dmab->dma_addr = *(int *)dma_dc_cookie(mem_priv);
	dmab->vaddr = dma_dc_vaddr(mem_priv);

	return 0;
free:
	dmab->mem_priv = NULL;

	return -ENOMEM;
}

static void __dma_buf_mmap_free(struct dma_kbuffer *dmab)
{
	if (!dmab->mem_priv)
		return;

	dma_dc_put(dmab->mem_priv);
	dmab->mem_priv = NULL;
}

static void __dma_buf_dmabuf_put(struct dma_kbuffer *dmab)
{
	if (!dmab->mem_priv)
		return;

	if (dmab->dbuf_mapped)
		dma_dc_unmap_dmabuf(dmab->mem_priv);

	dma_dc_detach_dmabuf(dmab->mem_priv);
	dma_buf_put(dmab->dbuf);
	dmab->mem_priv = NULL;
	dmab->dbuf = NULL;
	dmab->dbuf_mapped = 0;
}

static int __dma_buf_mem_import(struct dma_kbuffer *dmab,
				unsigned int dma_fd)
{
	void *mem_priv;
	int ret;
	enum dma_data_direction dma_dir = DMA_BIDIRECTIONAL;
	struct dma_buf *dbuf = dma_buf_get(dma_fd);

	if (IS_ERR_OR_NULL(dbuf)) {
		LOG_ERR("invalid dmabuf fd\n");
		ret = -EINVAL;
		goto err;
	}

	/* use DMABUF size if length is not provided */
	dmab->length = dbuf->size;

	/* Acquire each plane's memory */
	mem_priv =
	    dma_dc_attach_dmabuf(dmab->dev, dbuf, dmab->length,
					dma_dir);
	if (IS_ERR(mem_priv)) {
		LOG_ERR("failed to attach dmabuf\n");
		ret = PTR_ERR(mem_priv);
		dma_buf_put(dbuf);
		goto err;
	}

	dmab->dbuf = dbuf;
	dmab->mem_priv = mem_priv;

	/* TODO: This pins the buffer(s) with  dma_buf_map_attachment()).. but
	 * really we want to do this just before the DMA, not while queueing
	 * the buffer(s)..
	 */
	ret = dma_dc_map_dmabuf(dmab->mem_priv);
	if (ret) {
		LOG_ERR("failed to map dmabuf\n");
		goto err;
	}
	dmab->dbuf_mapped = 1;

	/*
	 * Now that everything is in order, copy relevant information
	 * provided by userspace.
	 */
	dmab->dma_fd = dma_fd;
	dmab->dma_addr = *(int *)dma_dc_cookie(mem_priv);
	dmab->vaddr = dma_dc_vaddr(mem_priv);

	return 0;
err:
	/* In case of errors, release planes that were already acquired */
	__dma_buf_dmabuf_put(dmab);

	return ret;
}

struct device *dbuf_get_dev()
{
	return dbuf_mng->dev;
}



/** @ingroup IP_group_dma_internal_function
 * @par Description
 *     To create buffer.
 * @param[out]
 *     mng: pointer to the dma memory manage.
 * @param[out]
 *     alloc_ctx: pointer to the alloc buffer contex.
 * @return
 *     0, successful to creat buffer. \n
 *     -ENOMEM, out of memory.
 * @par Boundary case and Limitation
 *     none.
 * @par Error case and Error handling
 *     If allocating buffer memory fails, return -ENOMEM.
 * @par Call graph and Caller graph (refer to the graph below)
 * @par Refer to the source code
 */
int dbuf_alloc(struct dbuf_alloc *alloc_ctx)
{
	struct device *dev = dbuf_mng->dev;
	struct dma_kbuffer *dmab;
	int ret;
	struct dma_buf *dbuf;
	unsigned int flags;

	if (alloc_ctx->type == DBUF_TYPE_ALLOC) {
		/* Allocate videobuf buffer structures */
		dmab = kzalloc(sizeof(struct dma_kbuffer), GFP_KERNEL);
		if (!dmab) 
			return -ENOMEM;

		dmab->dev = dev;
		dmab->length = alloc_ctx->req_size;
		dmab->memory = alloc_ctx->type;
		dmab->is_cached = alloc_ctx->cache_flag;

		ret = __dma_buf_mmap_alloc(dmab);
		if (ret) {
			LOG_ERR("failed allocating memory\n");
			kfree(dmab);
			return ret;
		}

		alloc_ctx->handle = (u64)dmab;
		alloc_ctx->buf_size = dmab->length;
		alloc_ctx->iova_addr = dmab->dma_addr;
		alloc_ctx->iova_size = PAGE_ALIGN(dmab->length);
		alloc_ctx->kva = (uint64_t) dmab->vaddr;

		/* EXPORT BUF */
		if (alloc_ctx->exp_flag) {
			flags = O_RDWR | O_CLOEXEC;

			dbuf = dma_dc_get_dmabuf(dmab->mem_priv,
							flags & O_ACCMODE);
			if (IS_ERR_OR_NULL(dbuf)) {
				LOG_ERR("failed to export buffer\n");
				__dma_buf_mmap_free(dmab);
				kfree(dmab);
				return -EINVAL;
			}

			ret = dma_buf_fd(dbuf, flags & ~O_ACCMODE);
			if (ret < 0) {
				LOG_ERR("buffer, failed to export (%d)\n",
					 ret);
				dma_buf_put(dbuf);
				__dma_buf_mmap_free(dmab);
				kfree(dmab);
				return ret;
			}

			alloc_ctx->exp_fd = ret;
		}
	} else {
		/* Allocate videobuf buffer structures */
		dmab = kzalloc(sizeof(struct dma_kbuffer), GFP_KERNEL);
		if (!dmab) {
			return -EINVAL;
		}

		dmab->dev = dev;
		dmab->length = 0;
		dmab->memory = alloc_ctx->type;

		ret = __dma_buf_mem_import(dmab, alloc_ctx->imp_fd);
		if (ret) {
			LOG_ERR("failed importing memory\n");
			kfree(dmab);
			return -EINVAL;
		}

		alloc_ctx->handle = (u64)dmab;
		alloc_ctx->buf_size = dmab->length;
		alloc_ctx->iova_addr = dmab->dma_addr;
		alloc_ctx->iova_size = dmab->length;
		alloc_ctx->exp_fd = alloc_ctx->imp_fd;
		alloc_ctx->kva = (uint64_t) dmab->vaddr;
	}

	return 0;
}

/** @ingroup IP_group_dma_internal_function
 * @par Description
 *     To free the created buffer.
 * @param[out]
 *     mng: pointer to the dma memory manage.
 * @param[out]
 *     free_ctx: pointer to the free buffer.
 * @return
 *     0, successful to free the created buffer. \n
 *     -EINVAL, wrong input parameter.
 * @par Boundary case and Limitation
 *     none.
 * @par Error case and Error handling
 *     If enter an wrong memory, return -EINVAL.
 * @par Call graph and Caller graph (refer to the graph below)
 * @par Refer to the source code
 */
int dbuf_free(struct dbuf_free *free_ctx)
{
	struct dma_kbuffer *dmab;

	dmab = (struct dma_kbuffer *)free_ctx->handle;

	if (dmab->memory == DBUF_TYPE_ALLOC)
		__dma_buf_mmap_free(dmab);
	else if (dmab->memory == DBUF_TYPE_IMPORT)
		__dma_buf_dmabuf_put(dmab);
	else
		return -EINVAL;

	kfree(dmab);

	return 0;
}

int dbuf_map_iova(int fd, struct dbuf_map_iova *iova_ctx)
{
	struct dma_buf *dbuf;
	struct dma_kbuffer *dmab;

	dmab = kzalloc(sizeof(struct dma_kbuffer), GFP_KERNEL);
	if (!dmab) {
		return -EINVAL;
	}

	dbuf = dma_buf_get(fd);
	if (IS_ERR_OR_NULL(dbuf)) {
		LOG_ERR("invalid dmabuf fd\n");
		kfree(dmab);
		return -EINVAL;
	}

	dmab->dbuf = dbuf;
	iova_ctx->handle = (u64)dmab;
	iova_ctx->iova_addr = *(int *)dma_dc_cookie(dbuf->priv);
	iova_ctx->iova_size = dbuf->size;

	return 0;
}

int dbuf_map_kva(int fd, struct dbuf_map_kva *kva_ctx)
{
	struct dma_buf *dbuf;
	struct dma_kbuffer *dmab;

	dmab = kzalloc(sizeof(struct dma_kbuffer), GFP_KERNEL);
	if (!dmab) {
		return -EINVAL;
	}

	dbuf = dma_buf_get(fd);
	if (IS_ERR_OR_NULL(dbuf)) {
		LOG_ERR("invalid dmabuf fd\n");
		kfree(dmab);
		return -EINVAL;
	}

	dmab->dbuf = dbuf;
	kva_ctx->handle = (u64)dmab;
	kva_ctx->kva = (uint64_t) dma_dc_vaddr(dbuf->priv);

	return 0;
}

int dbuf_ummap_iova(struct dbuf_map_iova *iova_ctx)
{
	struct dma_kbuffer *dmab;

	dmab = (struct dma_kbuffer *)iova_ctx->handle;
	dma_buf_put(dmab->dbuf);
	kfree(dmab);

	return 0;
}

int dbuf_ummap_kva(struct dbuf_map_kva *kva_ctx)
{
	struct dma_kbuffer *dmab;

	dmab = (struct dma_kbuffer *)kva_ctx->handle;
	dma_buf_put(dmab->dbuf);
	kfree(dmab);

	return 0;
}

int dbuf_init(struct device *dev)
{
	int ret = 0;

	if (dbuf_mng != NULL) {
		LOG_ERR("dbuf_mng has already created\n");
		return ret;
	}

	dbuf_mng = kzalloc(sizeof(*dbuf_mng), GFP_KERNEL);
	if (IS_ERR(dbuf_mng))
		return -ENOMEM;

	dbuf_mng->dev = dev;

	return ret;
}

void dbuf_deinit(void)
{
	if (dbuf_mng == NULL)
		return;

	kfree(dbuf_mng);
	dbuf_mng = NULL;
}

