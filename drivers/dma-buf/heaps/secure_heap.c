// SPDX-License-Identifier: GPL-2.0
/*
 * DMABUF secure heap exporter
 *
 * Copyright (C) 2023 MediaTek Inc.
 */

#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <linux/err.h>
#include <linux/slab.h>

#include "secure_heap.h"

struct secure_heap_attachment {
	struct sg_table			*table;
};

static int secure_heap_memory_allocate(struct secure_heap *sec_heap, struct secure_buffer *sec_buf)
{
	const struct secure_heap_ops *ops = sec_heap->ops;
	int ret;

	ret = ops->memory_alloc(sec_heap, sec_buf);
	if (ret)
		return ret;

	if (ops->secure_the_memory) {
		ret = ops->secure_the_memory(sec_heap, sec_buf);
		if (ret)
			goto sec_memory_free;
	}
	return 0;

sec_memory_free:
	ops->memory_free(sec_heap, sec_buf);
	return ret;
}

static void secure_heap_memory_free(struct secure_heap *sec_heap, struct secure_buffer *sec_buf)
{
	const struct secure_heap_ops *ops = sec_heap->ops;

	if (ops->unsecure_the_memory)
		ops->unsecure_the_memory(sec_heap, sec_buf);

	ops->memory_free(sec_heap, sec_buf);
}

static int secure_heap_attach(struct dma_buf *dmabuf, struct dma_buf_attachment *attachment)
{
	struct secure_buffer *sec_buf = dmabuf->priv;
	struct secure_heap_attachment *a;
	struct sg_table *table;
	int ret;

	a = kzalloc(sizeof(*a), GFP_KERNEL);
	if (!a)
		return -ENOMEM;

	table = kzalloc(sizeof(*table), GFP_KERNEL);
	if (!table) {
		ret = -ENOMEM;
		goto err_free_attach;
	}

	ret = sg_alloc_table(table, 1, GFP_KERNEL);
	if (ret)
		goto err_free_sgt;
	sg_set_page(table->sgl, 0, sec_buf->size, 0);

	a->table = table;
	attachment->priv = a;

	return 0;

err_free_sgt:
	kfree(table);
err_free_attach:
	kfree(a);
	return ret;
}

static void secure_heap_detach(struct dma_buf *dmabuf, struct dma_buf_attachment *attachment)
{
	struct secure_heap_attachment *a = attachment->priv;

	sg_free_table(a->table);
	kfree(a->table);
	kfree(a);
}

static struct sg_table *
secure_heap_map_dma_buf(struct dma_buf_attachment *attachment, enum dma_data_direction direction)
{
	struct secure_heap_attachment *a = attachment->priv;
	struct dma_buf *dmabuf = attachment->dmabuf;
	struct secure_buffer *sec_buf = dmabuf->priv;
	struct sg_table *table = a->table;

	/*
	 * Technically dma_address refers to the address used by HW, But for secure buffer
	 * we don't know its dma_address in kernel, Instead, we only know its "secure handle".
	 * Thus use this property to save the "secure handle", and the user will use it to
	 * obtain the real address in secure world.
	 *
	 * Note: CONFIG_DMA_API_DEBUG requires it to be aligned with PAGE_SIZE.
	 */
	if (sec_buf->secure_address) {
		sg_dma_address(table->sgl) = sec_buf->secure_address;
		sg_dma_len(table->sgl) = sec_buf->size;
	}
	return table;
}

static void
secure_heap_unmap_dma_buf(struct dma_buf_attachment *attachment, struct sg_table *table,
			  enum dma_data_direction direction)
{
	struct secure_heap_attachment *a = attachment->priv;

	WARN_ON(a->table != table);
	sg_dma_address(table->sgl) = 0;
	sg_dma_len(table->sgl) = 0;
}

static int
secure_heap_dma_buf_begin_cpu_access(struct dma_buf *dmabuf, enum dma_data_direction direction)
{
	return -EPERM;
}

static int
secure_heap_dma_buf_end_cpu_access(struct dma_buf *dmabuf, enum dma_data_direction direction)
{
	return -EPERM;
}

static int secure_heap_dma_buf_mmap(struct dma_buf *dmabuf, struct vm_area_struct *vma)
{
	return -EPERM;
}

static void secure_heap_free(struct dma_buf *dmabuf)
{
	struct secure_buffer *sec_buf = dmabuf->priv;
	struct secure_heap *sec_heap = dma_heap_get_drvdata(sec_buf->heap);

	secure_heap_memory_free(sec_heap, sec_buf);
	kfree(sec_buf);
}

static const struct dma_buf_ops sec_heap_buf_ops = {
	.attach		= secure_heap_attach,
	.detach		= secure_heap_detach,
	.map_dma_buf	= secure_heap_map_dma_buf,
	.unmap_dma_buf	= secure_heap_unmap_dma_buf,
	.begin_cpu_access = secure_heap_dma_buf_begin_cpu_access,
	.end_cpu_access	= secure_heap_dma_buf_end_cpu_access,
	.mmap		= secure_heap_dma_buf_mmap,
	.release	= secure_heap_free,
};

static struct dma_buf *
secure_heap_allocate(struct dma_heap *heap, unsigned long size,
		     unsigned long fd_flags, unsigned long heap_flags)
{
	struct secure_heap *sec_heap = dma_heap_get_drvdata(heap);
	const struct secure_heap_ops *ops = sec_heap->ops;
	struct secure_buffer *sec_buf;
	DEFINE_DMA_BUF_EXPORT_INFO(exp_info);
	struct dma_buf *dmabuf;
	int ret;

	/*
	 * In some implements, TEE is required to protect buffer. However TEE probe
	 * may be late, Thus heap_init is performed when the first buffer is requested.
	 */
	if (ops->heap_init) {
		ret = ops->heap_init(sec_heap);
		if (ret)
			return ERR_PTR(ret);
	}

	sec_buf = kzalloc(sizeof(*sec_buf), GFP_KERNEL);
	if (!sec_buf)
		return ERR_PTR(-ENOMEM);

	sec_buf->size = ALIGN(size, PAGE_SIZE);
	sec_buf->heap = heap;

	ret = secure_heap_memory_allocate(sec_heap, sec_buf);
	if (ret)
		goto err_free_buf;
	exp_info.exp_name = dma_heap_get_name(heap);
	exp_info.ops = &sec_heap_buf_ops;
	exp_info.size = sec_buf->size;
	exp_info.flags = fd_flags;
	exp_info.priv = sec_buf;

	dmabuf = dma_buf_export(&exp_info);
	if (IS_ERR(dmabuf)) {
		ret = PTR_ERR(dmabuf);
		goto err_free_sec_mem;
	}
	return dmabuf;

err_free_sec_mem:
	secure_heap_memory_free(sec_heap, sec_buf);
err_free_buf:
	kfree(sec_buf);
	return ERR_PTR(ret);
}

static const struct dma_heap_ops sec_heap_ops = {
	.allocate = secure_heap_allocate,
};

int secure_heap_add(struct secure_heap *sec_heap)
{
	struct dma_heap_export_info exp_info;
	struct dma_heap *heap;

	exp_info.name = sec_heap->name;
	exp_info.ops = &sec_heap_ops;
	exp_info.priv = (void *)sec_heap;

	heap = dma_heap_add(&exp_info);
	if (IS_ERR(heap))
		return PTR_ERR(heap);
	return 0;
}
EXPORT_SYMBOL_GPL(secure_heap_add);
