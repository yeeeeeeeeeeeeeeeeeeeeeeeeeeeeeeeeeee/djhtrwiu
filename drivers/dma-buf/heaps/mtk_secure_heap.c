// SPDX-License-Identifier: GPL-2.0
/*
 * DMABUF mtk_secure_heap exporter
 *
 * Copyright (C) 2022 MediaTek Inc.
 */

#define pr_fmt(fmt) "dma_heap: mtk_sec: "fmt

#include <linux/dma-buf.h>
#include <linux/dma-mapping.h>
#include <linux/dma-heap.h>
#include <linux/err.h>
#include <linux/module.h>
#include <linux/scatterlist.h>
#include <linux/slab.h>

#if IS_ENABLED(CONFIG_MTK_IN_HOUSE_TEE_SUPPORT)
#include <linux/tee_drv.h>
#include <linux/uuid.h>
#include <uapi/linux/tee.h>
// #include "trustzone/tz_cross/trustzone.h"
#include "trustzone/tz_cross/ta_mem.h"
// #include "trustzone/kree/system.h"
#include "trustzone/kree/mem.h"
#endif

struct mtk_secure_heap_buffer {
	struct dma_heap		*heap;
	unsigned long		len;

#if IS_ENABLED(CONFIG_MTK_IN_HOUSE_TEE_SUPPORT)
	KREE_SECURECM_HANDLE	sec_handle;
#endif
};

struct mtk_secure_heap_attachment {
	struct sg_table		*table;
	bool			mapped;
};

struct mtk_secure_heap;

struct mtk_secure_heap_ops {
	int (*init_heap)(struct mtk_secure_heap *);
	int (*allocate)(struct mtk_secure_heap *, struct mtk_secure_heap_buffer *);
	void (*release)(struct mtk_secure_heap *, struct mtk_secure_heap_buffer *);
	int (*export_handle)(struct mtk_secure_heap_buffer *, struct sg_table *);
	void (*revoke_handle)(struct mtk_secure_heap_buffer *, struct sg_table *);
};

struct mtk_secure_heap {
	struct dma_heap		*heap;
	const char		*name;
	const struct mtk_secure_heap_ops *ops;

#if IS_ENABLED(CONFIG_MTK_IN_HOUSE_TEE_SUPPORT)
	const enum kree_mem_type mem_type;
	KREE_SESSION_HANDLE	mem_session;
	struct mutex		lock;
#endif
};

static int
mtk_sec_heap_attach(struct dma_buf *dmabuf, struct dma_buf_attachment *attachment)
{
	struct mtk_secure_heap_buffer *sec_buf = dmabuf->priv;
	struct mtk_secure_heap_attachment *a;
	struct sg_table *table;
	int ret = 0;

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
	sg_set_page(table->sgl, 0, sec_buf->len, 0);

	a->table = table;
	a->mapped = false;
	attachment->priv = a;

	return 0;

err_free_sgt:
	kfree(table);
err_free_attach:
	kfree(a);
	return ret;
}

static void
mtk_sec_heap_detach(struct dma_buf *dmabuf, struct dma_buf_attachment *attachment)
{
	struct mtk_secure_heap_attachment *a = attachment->priv;

	sg_free_table(a->table);
	kfree(a->table);
	kfree(a);
}

static struct sg_table *
mtk_sec_heap_map_dma_buf(struct dma_buf_attachment *attachment, enum dma_data_direction direction)
{
	struct mtk_secure_heap_attachment *a = attachment->priv;
	struct dma_buf *dmabuf = attachment->dmabuf;
	struct mtk_secure_heap_buffer *sec_buf = dmabuf->priv;
	struct sg_table *table = a->table;
	struct mtk_secure_heap *sec_heap;

	sec_heap = (struct mtk_secure_heap *)dma_heap_get_drvdata(sec_buf->heap);
	if (sec_heap->ops->export_handle(sec_buf, table))
		return NULL;

	a->mapped = true;
	return table;
}

static void
mtk_sec_heap_unmap_dma_buf(struct dma_buf_attachment *attachment, struct sg_table *table,
			   enum dma_data_direction direction)
{
	struct mtk_secure_heap_attachment *a = attachment->priv;
	struct dma_buf *dmabuf = attachment->dmabuf;
	struct mtk_secure_heap_buffer *sec_buf = dmabuf->priv;
	struct mtk_secure_heap *sec_heap;

	WARN_ON(a->table != table);

	sec_heap = (struct mtk_secure_heap *)dma_heap_get_drvdata(sec_buf->heap);
	a->mapped = false;
	sec_heap->ops->revoke_handle(sec_buf, table);
}

static int
mtk_sec_heap_dma_buf_begin_cpu_access(struct dma_buf *dmabuf, enum dma_data_direction direction)
{
	return -EPERM;
}

static int
mtk_sec_heap_dma_buf_end_cpu_access(struct dma_buf *dmabuf, enum dma_data_direction direction)
{
	return -EPERM;
}

static int
mtk_sec_heap_dma_buf_mmap(struct dma_buf *dmabuf, struct vm_area_struct *vma)
{
	return -EPERM;
}

static int
mtk_sec_heap_dma_buf_vmap(struct dma_buf *dmabuf, struct dma_buf_map *map)
{
	return -EPERM;
}

static void
mtk_sec_heap_dma_buf_vunmap(struct dma_buf *dmabuf, struct dma_buf_map *map)
{
}

static void mtk_sec_heap_free(struct dma_buf *dmabuf)
{
	struct mtk_secure_heap_buffer *sec_buf = dmabuf->priv;
	struct mtk_secure_heap *sec_heap;

	sec_heap = (struct mtk_secure_heap *)dma_heap_get_drvdata(sec_buf->heap);
	sec_heap->ops->release(sec_heap, sec_buf);
	kfree(sec_buf);
}

static const struct dma_buf_ops mtk_sec_heap_buf_ops = {
	.attach		= mtk_sec_heap_attach,
	.detach		= mtk_sec_heap_detach,
	.map_dma_buf	= mtk_sec_heap_map_dma_buf,
	.unmap_dma_buf	= mtk_sec_heap_unmap_dma_buf,
	.begin_cpu_access = mtk_sec_heap_dma_buf_begin_cpu_access,
	.end_cpu_access	= mtk_sec_heap_dma_buf_end_cpu_access,
	.mmap		= mtk_sec_heap_dma_buf_mmap,
	.vmap		= mtk_sec_heap_dma_buf_vmap,
	.vunmap		= mtk_sec_heap_dma_buf_vunmap,
	.release	= mtk_sec_heap_free,
};

static struct dma_buf *
mtk_sec_heap_allocate(struct dma_heap *heap, unsigned long len,
		      unsigned long fd_flags, unsigned long heap_flags)
{
	struct mtk_secure_heap *sec_heap = dma_heap_get_drvdata(heap);
	struct mtk_secure_heap_buffer *sec_buf;
	DEFINE_DMA_BUF_EXPORT_INFO(exp_info);
	struct dma_buf *dmabuf;
	int ret;

	sec_buf = kzalloc(sizeof(*sec_buf), GFP_KERNEL);
	if (!sec_buf)
		return ERR_PTR(-ENOMEM);

	sec_buf->len = len;
	sec_buf->heap = heap;

	ret = sec_heap->ops->allocate(sec_heap, sec_buf);
	if (ret)
		goto err_free_buf;

	exp_info.exp_name = dma_heap_get_name(sec_buf->heap);
	exp_info.ops = &mtk_sec_heap_buf_ops;
	exp_info.size = sec_buf->len;
	exp_info.flags = fd_flags;
	exp_info.priv = sec_buf;

	dmabuf = dma_buf_export(&exp_info);
	if (IS_ERR(dmabuf)) {
		ret = PTR_ERR(dmabuf);
		goto err_free_sec_mem;
	}

	return dmabuf;

err_free_sec_mem:
	sec_heap->ops->release(sec_heap, sec_buf);
err_free_buf:
	kfree(sec_buf);
	return ERR_PTR(ret);
}

static const struct dma_heap_ops mtk_sec_heap_ops = {
	.allocate	= mtk_sec_heap_allocate,
};

#if IS_ENABLED(CONFIG_MTK_IN_HOUSE_TEE_SUPPORT)

static int mtk_kree_init_heap(struct mtk_secure_heap *sec_heap)
{
	sec_heap->mem_session = KREE_SESSION_HANDLE_NULL;
	mutex_init(&sec_heap->lock);
	return 0;
}

#define TEEC_PAYLOAD_REF_COUNT	4

static int mtk_kree_dev_match(struct tee_ioctl_version_data *t, const void *v)
{
	return 1;
}

static KREE_SESSION_HANDLE
mtk_kree_get_mem_session(struct mtk_secure_heap *sec_heap)
{
	struct tee_param params[TEEC_PAYLOAD_REF_COUNT];
	struct tee_ioctl_open_session_arg arg;
	static struct tee_context *tee_ctx;
	uuid_t ta_mem_uuid;
	int ret;

	mutex_lock(&sec_heap->lock);
	if (sec_heap->mem_session == KREE_SESSION_HANDLE_NULL) {
		tee_ctx = tee_client_open_context(NULL, mtk_kree_dev_match,
						  NULL, NULL);
		if (IS_ERR(tee_ctx)) {
			pr_err("%s: open context failed, ret=%d\n",
			       sec_heap->name, PTR_ERR(tee_ctx));
			/* Do not allow create TA_MEM session to fail. */
			BUG_ON(1);
		}

		memset(&arg, 0, sizeof(arg));
		arg.num_params = TEEC_PAYLOAD_REF_COUNT;
		arg.clnt_login = TEE_IOCTL_LOGIN_PUBLIC;
		uuid_parse(TZ_TA_MEM_UUID, &ta_mem_uuid);
		memcpy(&arg.uuid, &ta_mem_uuid.b, sizeof(UUID_SIZE));
		memset(params, 0, sizeof(params));

		ret = tee_client_open_session(tee_ctx, &arg, params);
		if (ret || (arg.ret != 0)) {
			pr_err("%s: open session failed, ret=%d:%d\n",
			       sec_heap->name, ret, arg.ret);
			/* Do not allow create TA_MEM session to fail. */
			BUG_ON(1);
		}

		sec_heap->mem_session = arg.session;
	}
	mutex_unlock(&sec_heap->lock);

	return sec_heap->mem_session;
}

static int
mtk_kree_chunkmem_allocate(struct mtk_secure_heap *sec_heap, struct mtk_secure_heap_buffer *sec_buf)
{
	KREE_SESSION_HANDLE mem_session = mtk_kree_get_mem_session(sec_heap);
	KREE_SECURECM_HANDLE sec_handle = 0;
	int ret;

	/* Always to request zeroed buffer with 4K align */
	ret = KREE_ZallocSecurechunkmemWithTagEx(mem_session, &sec_handle, sec_heap->mem_type,
						 SZ_4K, sec_buf->len, sec_heap->name);
	if (ret != TZ_RESULT_SUCCESS) {
		pr_err("%s: allocation failed, len=0x%lx, ret=%d\n",
		       sec_heap->name, sec_buf->len, ret);
		return -ENOMEM;
	}

	sec_buf->sec_handle = sec_handle;
	return 0;
}

static void
mtk_kree_chunkmem_release(struct mtk_secure_heap *sec_heap, struct mtk_secure_heap_buffer *sec_buf)
{
	KREE_SESSION_HANDLE mem_session = mtk_kree_get_mem_session(sec_heap);
	int ret;

	ret = KREE_UnreferenceSecurechunkmem(mem_session, sec_buf->sec_handle);
	if (ret != TZ_RESULT_SUCCESS)
		pr_err("%s: unreference failed, ret=%d\n", sec_heap->name, ret);
}

static int
mtk_kree_export_handle(struct mtk_secure_heap_buffer *sec_buf, struct sg_table *table)
{
	/* Export secure buffer handle by dma address of sg_table. */
	sg_dma_address(table->sgl) = sec_buf->sec_handle;
	sg_dma_len(table->sgl) = sec_buf->len;
	return 0;
}

static void
mtk_kree_revoke_handle(struct mtk_secure_heap_buffer *sec_buf, struct sg_table *table)
{
	sg_dma_address(table->sgl) = 0;
}

static const struct mtk_secure_heap_ops mtk_kree_chunkmem_ops = {
	.init_heap		= mtk_kree_init_heap,
	.allocate		= mtk_kree_chunkmem_allocate,
	.release		= mtk_kree_chunkmem_release,
	.export_handle		= mtk_kree_export_handle,
	.revoke_handle		= mtk_kree_revoke_handle,
};

static struct mtk_secure_heap mtk_sec_heap[] = {
	{
		.name		= "mtk_svp",
		.mem_type	= KREE_MEM_SEC_CM_TZ,
		.ops		= &mtk_kree_chunkmem_ops,
	},
#if IS_ENABLED(CONFIG_MTEE_CMA_SECURE_MEMORY)
	{
		.name		= "mtk_svp_cma",
		.mem_type	= KREE_MEM_SEC_CM_CMA,
		.ops		= &mtk_kree_chunkmem_ops,
	},
#endif
};

static int mtk_sec_heap_init(void)
{
	struct mtk_secure_heap *sec_heap = mtk_sec_heap;
	struct dma_heap_export_info exp_info;
	struct dma_heap *heap;
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(mtk_sec_heap); i++, sec_heap++) {
		if (sec_heap->ops->init_heap(sec_heap))
			return -EFAULT;

		exp_info.name = sec_heap->name;
		exp_info.ops = &mtk_sec_heap_ops;
		exp_info.priv = (void *)sec_heap;

		heap = dma_heap_add(&exp_info);
		if (IS_ERR(heap))
			return PTR_ERR(heap);

		sec_heap->heap = heap;
		pr_debug("add %s heap success\n", sec_heap->name);
	}

	return 0;
}

module_init(mtk_sec_heap_init);
MODULE_DESCRIPTION("MediaTek DMA Secure Heap Driver");
MODULE_LICENSE("GPL v2");

#endif	/* CONFIG_MTK_IN_HOUSE_TEE_SUPPORT */
