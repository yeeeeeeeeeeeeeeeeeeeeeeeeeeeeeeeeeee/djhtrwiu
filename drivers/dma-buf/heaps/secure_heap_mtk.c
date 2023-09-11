// SPDX-License-Identifier: GPL-2.0
/*
 * DMABUF secure heap exporter
 *
 * Copyright (C) 2023 MediaTek Inc.
 */
#include <linux/cma.h>
#include <linux/dma-buf.h>
#include <linux/err.h>
#include <linux/module.h>
#include <linux/of_reserved_mem.h>
#include <linux/slab.h>
#include <linux/tee_drv.h>
#include <linux/uuid.h>

#include "secure_heap.h"

#define TZ_TA_MEM_UUID_MTK	"4477588a-8476-11e2-ad15-e41f1390d676"

#define TEE_PARAM_NUM		4

enum mtk_secure_mem_type {
	/*
	 * MediaTek static chunk memory carved out for TrustZone. The memory
	 * management is inside the TEE.
	 */
	MTK_SECURE_MEMORY_TYPE_CM_TZ	= 1,
	/*
	 * MediaTek dynamic chunk memory carved out from CMA.
	 * In normal case, the CMA could be used in kernel; When SVP start, we will
	 * allocate whole this CMA and pass whole the CMA PA and size into TEE to
	 * protect it, then the detail memory management also is inside the TEE.
	 */
	MTK_SECURE_MEMORY_TYPE_CM_CMA	= 2,
};

enum mtk_secure_buffer_tee_cmd {
	/*
	 * TZCMD_SECMEM_ZALLOC: Allocate the zeroed secure memory from TEE.
	 *
	 * [in]  value[0].a: The buffer size.
	 *       value[0].b: alignment.
	 * [in]  value[1].a: enum secure_memory_type.
	 * [in]  value[2].a: pa base in cma case.
	 *       value[2].b: The buffer size in cma case.
	 * [out] value[3].a: The secure handle.
	 */
	MTK_TZCMD_SECMEM_ZALLOC	= 0x10000, /* MTK TEE Command ID Base */

	/*
	 * TZCMD_SECMEM_FREE: Free secure memory.
	 *
	 * [in]  value[0].a: The secure handle of this buffer, It's value[3].a of
	 *                   TZCMD_SECMEM_ZALLOC.
	 * [out] value[1].a: return value, 0 means successful, otherwise fail.
	 */
	MTK_TZCMD_SECMEM_FREE	= 0x10001,
};

struct mtk_secure_heap_data {
	struct tee_context	*tee_ctx;
	u32			tee_session;

	const enum mtk_secure_mem_type mem_type;

	struct page		*cma_page;
	unsigned long		cma_used_size;
	struct mutex		lock; /* lock for cma_used_size */
};

static int mtk_tee_ctx_match(struct tee_ioctl_version_data *ver, const void *data)
{
	return ver->impl_id == TEE_IMPL_ID_OPTEE;
}

static int mtk_tee_session_init(struct mtk_secure_heap_data *data)
{
	struct tee_param t_param[TEE_PARAM_NUM] = {0};
	struct tee_ioctl_open_session_arg arg = {0};
	uuid_t ta_mem_uuid;
	int ret;

	data->tee_ctx = tee_client_open_context(NULL, mtk_tee_ctx_match, NULL, NULL);
	if (IS_ERR(data->tee_ctx)) {
		pr_err_once("%s: open context failed, ret=%ld\n", __func__,
			    PTR_ERR(data->tee_ctx));
		return -ENODEV;
	}

	arg.num_params = TEE_PARAM_NUM;
	arg.clnt_login = TEE_IOCTL_LOGIN_PUBLIC;
	ret = uuid_parse(TZ_TA_MEM_UUID_MTK, &ta_mem_uuid);
	if (ret)
		goto close_context;
	memcpy(&arg.uuid, &ta_mem_uuid.b, sizeof(ta_mem_uuid));

	ret = tee_client_open_session(data->tee_ctx, &arg, t_param);
	if (ret < 0 || arg.ret) {
		pr_err_once("%s: open session failed, ret=%d:%d\n",
			    __func__, ret, arg.ret);
		ret = -EINVAL;
		goto close_context;
	}
	data->tee_session = arg.session;
	return 0;

close_context:
	tee_client_close_context(data->tee_ctx);
	return ret;
}

static int
mtk_tee_service_call(struct tee_context *tee_ctx, u32 session,
		     unsigned int command, struct tee_param *params)
{
	struct tee_ioctl_invoke_arg arg = {0};
	int ret;

	arg.num_params = TEE_PARAM_NUM;
	arg.session = session;
	arg.func = command;

	ret = tee_client_invoke_func(tee_ctx, &arg, params);
	if (ret < 0 || arg.ret) {
		pr_err("%s: cmd %d ret %d:%x.\n", __func__, command, ret, arg.ret);
		ret = -EOPNOTSUPP;
	}
	return ret;
}

static int mtk_tee_secure_memory(struct secure_heap *sec_heap, struct secure_buffer *sec_buf)
{
	struct mtk_secure_heap_data *data = sec_heap->priv_data;
	struct tee_param params[TEE_PARAM_NUM] = {0};
	int ret;

	params[0].attr = TEE_IOCTL_PARAM_ATTR_TYPE_VALUE_INPUT;
	params[0].u.value.a = sec_buf->size;
	params[0].u.value.b = PAGE_SIZE;
	params[1].attr = TEE_IOCTL_PARAM_ATTR_TYPE_VALUE_INPUT;
	params[1].u.value.a = data->mem_type;
	params[2].attr = TEE_IOCTL_PARAM_ATTR_TYPE_VALUE_INPUT;
	if (sec_heap->cma && data->mem_type == MTK_SECURE_MEMORY_TYPE_CM_CMA) {
		params[2].u.value.a = sec_heap->cma_paddr;
		params[2].u.value.b = sec_heap->cma_size;
	}
	params[3].attr = TEE_IOCTL_PARAM_ATTR_TYPE_VALUE_OUTPUT;
	ret = mtk_tee_service_call(data->tee_ctx, data->tee_session,
				   MTK_TZCMD_SECMEM_ZALLOC, params);
	if (ret)
		return -ENOMEM;

	sec_buf->secure_address = params[3].u.value.a;
	return 0;
}

static void mtk_tee_unsecure_memory(struct secure_heap *sec_heap, struct secure_buffer *sec_buf)
{
	struct mtk_secure_heap_data *data = sec_heap->priv_data;
	struct tee_param params[TEE_PARAM_NUM] = {0};

	params[0].attr = TEE_IOCTL_PARAM_ATTR_TYPE_VALUE_INPUT;
	params[0].u.value.a = sec_buf->secure_address;
	params[1].attr = TEE_IOCTL_PARAM_ATTR_TYPE_VALUE_OUTPUT;

	mtk_tee_service_call(data->tee_ctx, data->tee_session,
			     MTK_TZCMD_SECMEM_FREE, params);
	if (params[1].u.value.a)
		pr_err("%s, unsecure buffer(0x%llx) fail(%lld) from TEE.\n",
		       sec_heap->name, sec_buf->secure_address, params[1].u.value.a);
}

static int mtk_secure_memory_allocate(struct secure_heap *sec_heap, struct secure_buffer *sec_buf)
{
	/* The memory allocating is within the TEE. */
	return 0;
}

static void mtk_secure_memory_free(struct secure_heap *sec_heap, struct secure_buffer *sec_buf)
{
}

static int mtk_secure_memory_cma_allocate(struct secure_heap *sec_heap,
					  struct secure_buffer *sec_buf)
{
	struct mtk_secure_heap_data *data = sec_heap->priv_data;
	/*
	 * Allocate CMA only when allocating buffer for the first time, and just
	 * increase cma_used_size at the other time, Actually the memory
	 * allocating is within the TEE.
	 */
	mutex_lock(&data->lock);
	if (data->cma_used_size)
		goto add_size;

	mutex_unlock(&data->lock);
	data->cma_page = cma_alloc(sec_heap->cma, sec_heap->cma_size >> PAGE_SHIFT,
				   get_order(PAGE_SIZE), false);
	if (!data->cma_page)
		return -ENOMEM;

	mutex_lock(&data->lock);
add_size:
	data->cma_used_size += sec_buf->size;
	mutex_unlock(&data->lock);

	return 0;
}

static void mtk_secure_memory_cma_free(struct secure_heap *sec_heap,
				       struct secure_buffer *sec_buf)
{
	struct mtk_secure_heap_data *data = sec_heap->priv_data;
	bool cma_is_empty;

	mutex_lock(&data->lock);
	data->cma_used_size -= sec_buf->size;
	cma_is_empty = !data->cma_used_size;
	mutex_unlock(&data->lock);

	if (cma_is_empty)
		cma_release(sec_heap->cma, data->cma_page,
			    sec_heap->cma_size >> PAGE_SHIFT);
}

static int mtk_secure_heap_init(struct secure_heap *sec_heap)
{
	struct mtk_secure_heap_data *data = sec_heap->priv_data;

	if (!data->tee_ctx)
		return mtk_tee_session_init(data);
	return 0;
}

static const struct secure_heap_ops mtk_sec_mem_ops_cma = {
	.heap_init		= mtk_secure_heap_init,
	.memory_alloc		= mtk_secure_memory_cma_allocate,
	.memory_free		= mtk_secure_memory_cma_free,
	.secure_the_memory	= mtk_tee_secure_memory,
	.unsecure_the_memory	= mtk_tee_unsecure_memory,
};

static const struct secure_heap_ops mtk_sec_mem_ops = {
	.heap_init		= mtk_secure_heap_init,
	.memory_alloc		= mtk_secure_memory_allocate,
	.memory_free		= mtk_secure_memory_free,
	.secure_the_memory	= mtk_tee_secure_memory,
	.unsecure_the_memory	= mtk_tee_unsecure_memory,
};

static struct mtk_secure_heap_data mtk_sec_heap_data = {
	.mem_type = MTK_SECURE_MEMORY_TYPE_CM_TZ,
};

static struct mtk_secure_heap_data mtk_sec_heap_data_cma = {
	.mem_type = MTK_SECURE_MEMORY_TYPE_CM_CMA,
};

static struct secure_heap mtk_secure_heaps[] = {
	{
		.name		= "secure_mtk_cm",
		.ops		= &mtk_sec_mem_ops,
		.priv_data	= &mtk_sec_heap_data,
	},
	{
		.name		= "secure_mtk_cma",
		.ops		= &mtk_sec_mem_ops_cma,
		.priv_data	= &mtk_sec_heap_data_cma,
	},
};

static int __init mtk_secure_cma_init(struct reserved_mem *rmem)
{
	struct mtk_secure_heap_data *data;
	struct secure_heap *sec_heap = mtk_secure_heaps, *sec_heap_cma = NULL;
	struct cma *sec_cma;
	int ret, i;

	for (i = 0; i < ARRAY_SIZE(mtk_secure_heaps); i++, sec_heap++) {
		data = sec_heap->priv_data;
		if (data->mem_type == MTK_SECURE_MEMORY_TYPE_CM_CMA) {
			sec_heap_cma = sec_heap;
			break;
		}
	}
	if (!sec_heap_cma)
		return -EINVAL;

	ret = cma_init_reserved_mem(rmem->base, rmem->size, 0, rmem->name,
				    &sec_cma);
	if (ret) {
		pr_err("%s: %s set up CMA fail\n", __func__, rmem->name);
		return ret;
	}

	sec_heap_cma->cma = sec_cma;
	sec_heap_cma->cma_paddr = rmem->base;
	sec_heap_cma->cma_size = rmem->size;
	return 0;
}

RESERVEDMEM_OF_DECLARE(secure_cma, "mediatek,dynamic-secure-region", mtk_secure_cma_init);

static int mtk_sec_heap_init(void)
{
	struct secure_heap *sec_heap = mtk_secure_heaps;
	struct mtk_secure_heap_data *data;
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(mtk_secure_heaps); i++, sec_heap++) {
		data = sec_heap->priv_data;
		if (data->mem_type == MTK_SECURE_MEMORY_TYPE_CM_CMA && !sec_heap->cma)
			return -EINVAL;
		if (!secure_heap_add(sec_heap))
			mutex_init(&data->lock);
	}
	return 0;
}

module_init(mtk_sec_heap_init);
MODULE_DESCRIPTION("MediaTek Secure Heap Driver");
MODULE_LICENSE("GPL");
