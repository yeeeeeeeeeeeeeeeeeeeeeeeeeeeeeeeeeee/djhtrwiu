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

#ifndef __DMA_BUF_CORE_H__
#define __DMA_BUF_CORE_H__

#include <linux/mm_types.h>
#include <linux/mutex.h>
#include <linux/poll.h>
#include <linux/dma-buf.h>

#define DMA_BUF_TAG "[dma_buf]"
/*#define DMA_BUF_DEBUG*/
#ifdef DMA_BUF_DEBUG
#define LOG_DBG(format, args...)    pr_debug(DMA_BUF_TAG " " format, ##args)
#else
#define LOG_DBG(format, args...)
#endif
#define LOG_INF(format, args...)    pr_info(DMA_BUF_TAG " " format, ##args)
#define LOG_WRN(format, args...)    pr_info(DMA_BUF_TAG "[warn] " format, ##args)
#define LOG_ERR(format, args...)    pr_info(DMA_BUF_TAG "[error] " format, ##args)


struct dma_manage {
	struct device *dev;
};

struct dma_kbuffer {
	struct device *dev;
	unsigned int memory;
	unsigned int is_cached;

	void *mem_priv;
	unsigned int dma_addr;	/* IOVA */
	void *vaddr;		/* kernel virtual address */
	struct dma_buf *dbuf;
	unsigned int dbuf_mapped;
	unsigned int length;	/* buffer size */
	int dma_fd;		/* for DMABUF */
};


int dbuf_init(struct device *dev);
void dbuf_deinit(void);
#endif
