/*
 * Copyright (c) 2017 MediaTek Inc.
 * Author: Fish Wu <fish.wu@mediatek.com>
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

#ifndef __DMA_BUF_CONTIG_H__
#define __DMA_BUF_CONTIG_H__

#include "dma_buf_core.h"
#include <linux/dma-mapping.h>

void dma_dc_put(void *buf_priv);
void *dma_dc_alloc(struct device *dev, unsigned long size,
			  enum dma_data_direction dma_dir, gfp_t gfp_flags,
			  unsigned int is_cached);
struct dma_buf *dma_dc_get_dmabuf(void *buf_priv, unsigned long flags);
void *dma_dc_cookie(void *buf_priv);
void *dma_dc_vaddr(void *buf_priv);
int dma_dc_mmap(void *buf_priv, struct vm_area_struct *vma);
void dma_dc_prepare(void *buf_priv);
void dma_dc_finish(void *buf_priv);
int dma_dc_map_dmabuf(void *mem_priv);
void dma_dc_unmap_dmabuf(void *mem_priv);
void *dma_dc_attach_dmabuf(struct device *dev,
				  struct dma_buf *dbuf,
				  unsigned long size,
				  enum dma_data_direction dma_dir);
void dma_dc_detach_dmabuf(void *mem_priv);
unsigned int dma_dc_num_users(void *buf_priv);

#endif
