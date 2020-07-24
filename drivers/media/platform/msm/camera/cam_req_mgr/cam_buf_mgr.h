/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */

#ifndef _CAM_BUF_MGR_H
#define _CAM_BUF_MGR_H

struct cam_mm_context;

/**
 * struct cam_buffer - metadata for a particular camera buffer
 * @dma_sgt:		sgt table
 * @size:		size of the buffer
 * @vaddr:		the kernel address
 * @pages:		flat array of pages in the buffer
 * @num_pages:		pages count
 * @attachments:	dma-buf	attachments
 */
struct cam_buffer {
	struct sg_table *dma_sgt;
	size_t size;
	void *vaddr;
	struct page **pages;
	unsigned int num_pages;
	struct list_head attachments;
};

/**
 * struct cam_buf_desc - camera buffer descriptor
 * @ref:		reference counter
 * @cbuf:		camera buffer
 * @flags:		buffer flags
 * @flags:		memory region ID
 * @ctx:		camera memory manager context
 */
struct cam_buf_desc {
	struct kref ref;
	struct cam_buffer *cbuf;
	unsigned long flags;
	enum cam_smmu_region_id region;
	struct cam_mm_context *ctx;
};

struct cam_buffer *cam_buf_mgr_buf_alloc(struct cam_mm_context *ctx,
					 unsigned long len,
					 unsigned long align);

void cam_buf_mgr_buf_free(struct cam_buffer *cbuf);

struct cam_buf_desc *cam_buf_mgr_desc_create(struct cam_mm_context *ctx,
					     struct cam_buffer *cbuf,
					     uint32_t flags);

struct dma_buf *cam_buf_mgr_buf_export(struct cam_buf_desc *dsc);

void *cam_buf_mgr_desc_get(struct cam_buf_desc *dsc);

void cam_buf_mgr_desc_put(struct cam_buf_desc *dsc);

int cam_buf_mgr_get_size(struct cam_buf_desc *dsc, size_t *size);

int cam_buf_mgr_get_vaddr(struct cam_buf_desc *dsc, size_t *vaddr);

/**
 * @brief: Initializes the buffer manager
 *
 * @cmm:   Memory manager context
 *
 * @return Status of operation. Negative in case of error. Zero otherwise.
 */
int cam_buf_mgr_init(struct cam_mm_context *cmm);

/**
 * @brief:  Tears down the buffer manager
 *
 * @cmm:   Memory manager context
 *
 * @return None
 */
void cam_buf_mgr_exit(struct cam_mm_context *cmm);

#endif /* _CAM_BUF_MGR_H */
