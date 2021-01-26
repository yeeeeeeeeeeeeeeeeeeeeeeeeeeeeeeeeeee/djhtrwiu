/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#ifndef __APUSYS_MDW_MEM_H__
#define __APUSYS_MDW_MEM_H__

#include <linux/time.h>
#include <linux/ktime.h>

#include "apusys_drv.h"

enum {
	APUSYS_MEM_PROP_NONE,
	APUSYS_MEM_PROP_ALLOC,
	APUSYS_MEM_PROP_IMPORT,
	APUSYS_MEM_PROP_MAP,
	APUSYS_MEM_PROP_MAX,
};

enum {
	APUSYS_MEM_OP_NONE,
	APUSYS_MEM_OP_ALLOC,
	APUSYS_MEM_OP_FREE,
	APUSYS_MEM_OP_IMPORT,
	APUSYS_MEM_OP_UNIMPORT,
	APUSYS_MEM_OP_MAP,
	APUSYS_MEM_OP_UNMAP,
	APUSYS_MEM_OP_MAP_KVA,
	APUSYS_MEM_OP_UNMAP_KVA,
	APUSYS_MEM_OP_MAP_IOVA,
	APUSYS_MEM_OP_UNMAP_IOVA,
	APUSYS_MEM_OP_MAX,
};


struct apusys_kmem {
	unsigned long long uva;
	unsigned long long kva;
	unsigned int iova;
	unsigned int size;
	unsigned int iova_size;

	unsigned int align;
	unsigned int cache;

	int mem_type;
	/**< memory types:
	 *  APUSYS_MEM_DRAM_ION, APUSYS_MEM_DRAM_DMA, APUSYS_MEM_VLM
	 */

	int fd; /**< file descriptor shared from ION or DMA buffer */
	int property;
	/**< source of the memory:
	 *  APUSYS_MEM_PROP_ALLOC, APUSYS_MEM_PROP_IMPORT
	 */

	unsigned long long khandle; /**< [ION] kernel handle imported from fd */

	struct dma_buf *d; /**< [AOSP] DMA buffer */
	struct dma_buf_attachment *attach;
	/**< [AOSP] DMA buffer attachment used to get scatter list table */
	struct sg_table *sgt; /**< [AOSP] scatter list table used to map iova */


};

struct mdw_mem {
	struct apusys_kmem kmem;
	struct list_head m_item; // to mem list
	struct list_head u_item; // to usr list
};


struct mdw_mem_history {
	struct apusys_kmem kmem;
	struct list_head h_item; // to history list
	int op;  // Memory Operation
	ktime_t stamp;
};


int mdw_mem_alloc(struct mdw_mem *m);
int mdw_mem_free(struct mdw_mem *m);
int mdw_mem_map(struct mdw_mem *m);
int mdw_mem_unmap(struct mdw_mem *m);
int mdw_mem_import(struct mdw_mem *m);
int mdw_mem_unimport(struct mdw_mem *m);
int mdw_mem_flush(struct apusys_kmem *km);
int mdw_mem_invalidate(struct apusys_kmem *km);
int mdw_mem_map_iova(struct apusys_kmem *km);
int mdw_mem_map_kva(struct apusys_kmem *km);
int mdw_mem_unmap_iova(struct apusys_kmem *km);
int mdw_mem_unmap_kva(struct apusys_kmem *km);
int mdw_mem_init(void);
void mdw_mem_exit(void);


unsigned int mdw_mem_get_support(void);
void mdw_mem_get_vlm(unsigned int *start, unsigned int *size);

void mdw_mem_u2k(struct apusys_mem *umem, struct apusys_kmem *kmem);
void mdw_mem_k2u(struct apusys_kmem *kmem, struct apusys_mem *umem);
uint64_t apusys_mem_query_kva(uint32_t iova);
uint32_t apusys_mem_query_iova(uint64_t kva);
int mdw_mem_history_print(struct seq_file *s);

#endif
