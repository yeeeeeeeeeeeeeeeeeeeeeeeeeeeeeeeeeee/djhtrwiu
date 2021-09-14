// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/dma-mapping.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/of_device.h>

#include "apu-device.h"
#include "mdw.h"
#include "mdw_mem.h"

struct mdw_mem *mdw_mem_get(int handle)
{
	return mdw_mem_dma_get(handle);
}

static void mdw_mem_delete(struct mdw_mem *m)
{
	struct mdw_fpriv *mpriv = m->mpriv;

	switch (m->type) {
	case MDW_MEM_TYPE_ALLOC:
		mutex_lock(&mpriv->mtx);
		list_del(&m->u_item);
		mutex_unlock(&mpriv->mtx);
		break;
	case MDW_MEM_TYPE_IMPORT:
		list_del(&m->u_item);
		break;
	default:
		break;
	}

	vfree(m);
	mpriv->put(mpriv);
}

static struct mdw_mem *mdw_mem_create(struct mdw_fpriv *mpriv)
{
	struct mdw_mem *m = NULL;

	m = vzalloc(sizeof(*m));
	if (m) {
		m->mpriv = mpriv;
		m->release = mdw_mem_delete;
		mpriv->get(mpriv);
	}

	return m;
}

static void mdw_mem_map_release(struct kref *ref)
{
	struct mdw_mem *m =
			container_of(ref, struct mdw_mem, map_ref);

	switch (m->type) {
	case MDW_MEM_TYPE_INTERNAL:
		mdw_mem_dma_unmap(m);
		break;

	case MDW_MEM_TYPE_ALLOC:
		mdw_mem_dma_unmap(m);
		break;

	case MDW_MEM_TYPE_IMPORT:
		mdw_mem_dma_unimport(m);
		mdw_mem_delete(m);
		break;

	default:
		break;
	}
}

struct mdw_mem *mdw_mem_alloc(struct mdw_fpriv *mpriv, uint32_t size,
			      u32 align, uint64_t flags,
			      enum mdw_mem_type type)
{
	struct mdw_mem *m = NULL;
	int ret = 0;

	m = mdw_mem_create(mpriv);
	if (!m)
		goto out;

	if (type == MDW_MEM_TYPE_INTERNAL)
		m->need_handle = false;
	else
		m->need_handle = true;
	m->size = size;
	m->align = align;
	m->flags = flags;
	ret = mdw_mem_dma_alloc(m);
	if (ret) {
		dev_err(mpriv->mdev->dev, "mdw_mem_dma_alloc Fail (%d)\n", ret);
		goto free_mem;
	}
	m->type = type;

	goto out;

free_mem:
	mdw_mem_delete(m);
	m = NULL;
out:
	return m;
}

int mdw_mem_free(struct mdw_mem *m)
{
	return mdw_mem_dma_free(m);
}

int mdw_mem_map(struct mdw_mem *m)
{
	int ret = 0;

	if (kref_read(&m->map_ref)) {
		kref_get(&m->map_ref);
		ret = 0;
	} else {
		ret = mdw_mem_dma_map(m);
		if (ret) {
			dev_err(m->mpriv->mdev->dev, "map fail %d\n", ret);
			goto out;
		}
		kref_init(&m->map_ref);
	}
out:
	return ret;
}

int mdw_mem_unmap(struct mdw_mem *m)
{
	if (!kref_read(&m->map_ref)) {
		dev_warn(m->mpriv->mdev->dev, "can't unmap mem\n");
		return -EINVAL;
	}
	kref_put(&m->map_ref, mdw_mem_map_release);

	return 0;
}

int mdw_mem_flush(struct mdw_mem *m)
{
	int ret = 0;

	ret = mdw_mem_dma_flush(m);
	if (ret) {
		dev_err(m->mpriv->mdev->dev, "Flush Fail\n");
		ret = -EINVAL;
		goto out;
	}
out:
	return ret;
}

int mdw_mem_invalidate(struct mdw_mem *m)
{
	int ret = 0;

	ret = mdw_mem_dma_invalidate(m);
	if (ret) {
		dev_err(m->mpriv->mdev->dev, "Invalidate Fail\n");
		ret = -EINVAL;
		goto out;
	}
out:
	return ret;
}

static struct mdw_mem *mdw_mem_import(struct mdw_fpriv *mpriv,
				      u64 handle, uint32_t size)
{
	struct mdw_mem *m = NULL;

	m = mdw_mem_create(mpriv);
	if (!m)
		return NULL;

	m->size = size;
	m->handle = handle;
	if (mdw_mem_dma_import(m)) {
		dev_err(mpriv->mdev->dev, "import fail\n");
		goto free_mem;
	}

	m->type = MDW_MEM_TYPE_IMPORT;
	kref_init(&m->map_ref);
	list_add_tail(&m->u_item, &mpriv->mems);

	goto out;

free_mem:
	mdw_mem_delete(m);
	m = NULL;
out:
	return m;
}

void mdw_mem_mpriv_release(struct mdw_fpriv *mpriv)
{
	struct mdw_mem *m = NULL, *tmp = NULL;
	int i = 0, ref_cnt = 0;

	list_for_each_entry_safe(m, tmp, &mpriv->mems, u_item) {
		ref_cnt = kref_read(&m->map_ref);
		for (i = 0; i < ref_cnt; i++)
			kref_put(&m->map_ref, mdw_mem_map_release);
	}
}

static int mdw_mem_ioctl_alloc(struct mdw_fpriv *mpriv,
			       union mdw_mem_args *args)
{
	struct mdw_mem_in *in = (struct mdw_mem_in *)args;
	struct mdw_mem *m = NULL;
	int ret = 0;

	if (!in->alloc.size) {
		dev_err(mpriv->mdev->dev, "invalid size(%u)\n", in->alloc.size);
		return -EINVAL;
	}

	m = mdw_mem_alloc(mpriv, in->alloc.size, in->alloc.align,
			  in->alloc.flags, MDW_MEM_TYPE_ALLOC);
	memset(args, 0, sizeof(*args));
	if (!m) {
		dev_err(mpriv->mdev->dev, "mdw_mem_alloc fail\n");
		return -ENOMEM;
	}

	args->out.alloc.handle = m->handle;

	mutex_lock(&mpriv->mtx);
	list_add_tail(&m->u_item, &mpriv->mems);
	mutex_unlock(&mpriv->mtx);

	return ret;
}

static int mdw_mem_ioctl_map(struct mdw_fpriv *mpriv,
			     union mdw_mem_args *args)
{
	struct mdw_mem_in *in = (struct mdw_mem_in *)args;
	struct mdw_mem *m = NULL;
	int ret = -ENOMEM, handle = (int)in->map.handle;
	u32 size = in->map.size;

	memset(args, 0, sizeof(*args));

	mutex_lock(&mpriv->mtx);
	m = mdw_mem_get(handle);
	if (!m) {
		/* mem not alloc from apu, import buffer */
		m = mdw_mem_import(mpriv, handle, size);
		if (m)
			ret = 0;
		goto out;
	}

	/* already exist */
	ret = mdw_mem_map(m);
	if (ret)
		dev_err(mpriv->mdev->dev, "map fail\n");

out:
	if (m)
		args->out.map.device_va = m->device_va;
	mutex_unlock(&mpriv->mtx);

	return ret;
}

static int mdw_mem_ioctl_unmap(struct mdw_fpriv *mpriv,
			       union mdw_mem_args *args)
{
	struct mdw_mem_in *in = (struct mdw_mem_in *)args;
	struct mdw_mem *m = NULL;
	int ret = -ENOMEM, handle = in->unmap.handle;

	memset(args, 0, sizeof(*args));

	mutex_lock(&mpriv->mtx);
	m = mdw_mem_get(handle);
	if (!m)
		goto out;

	ret = mdw_mem_unmap(m);

out:
	mutex_unlock(&mpriv->mtx);

	return ret;
}

static int mdw_mem_ioctl_flush(struct mdw_fpriv *mpriv,
			       union mdw_mem_args *args)
{
	struct mdw_mem_in *in = (struct mdw_mem_in *)args;
	struct mdw_mem *m = NULL;
	int ret = -ENOMEM, handle = in->flush.handle;

	memset(args, 0, sizeof(*args));

	mutex_lock(&mpriv->mtx);
	m = mdw_mem_get(handle);
	if (!m)
		goto out;

	ret = mdw_mem_flush(m);
out:
	mutex_unlock(&mpriv->mtx);
	return ret;
}

static int mdw_mem_ioctl_invalidate(struct mdw_fpriv *mpriv,
				    union mdw_mem_args *args)
{
	struct mdw_mem_in *in = (struct mdw_mem_in *)args;
	struct mdw_mem *m = NULL;
	int ret = -ENOMEM, handle = in->invalidate.handle;

	memset(args, 0, sizeof(*args));

	mutex_lock(&mpriv->mtx);
	m = mdw_mem_get(handle);
	if (!m)
		goto out;

	ret = mdw_mem_invalidate(m);
out:
	mutex_unlock(&mpriv->mtx);
	return ret;
}

int mdw_mem_ioctl(struct mdw_fpriv *mpriv, void *data)
{
	union mdw_mem_args *args = (union mdw_mem_args *)data;
	int ret = 0;

	switch (args->in.op) {
	case MDW_MEM_IOCTL_ALLOC:
		ret = mdw_mem_ioctl_alloc(mpriv, args);
		break;

	case MDW_MEM_IOCTL_MAP:
		ret = mdw_mem_ioctl_map(mpriv, args);
		break;

	case MDW_MEM_IOCTL_FREE:
		pr_warn("not suppot free\n");
		ret = -EFAULT;
		break;

	case MDW_MEM_IOCTL_UNMAP:
		ret = mdw_mem_ioctl_unmap(mpriv, args);
		break;

	case MDW_MEM_IOCTL_FLUSH:
		ret = mdw_mem_ioctl_flush(mpriv, args);
		break;

	case MDW_MEM_IOCTL_INVALIDATE:
		ret = mdw_mem_ioctl_invalidate(mpriv, args);
		break;

	default:
		ret = -EINVAL;
		break;
	}

	return ret;
}

int mdw_mem_init(struct mdw_device *mdev)
{
	int ret = 0;

	ret = dma_set_mask_and_coherent(mdev->dma_dev, APU_MEM_DMA_MASK);
	if (ret) {
		dev_info(mdev->dev, "unable to set DMA mask coherent: %d\n",
			 ret);
		return ret;
	}

	return mdw_mem_dma_init();
}

void mdw_mem_deinit(struct mdw_device *mdev)
{
	mdw_mem_dma_deinit();
}

uint64_t apusys_mem_query_kva(uint64_t iova)
{
	return mdw_mem_dma_query_kva(iova);
}

uint64_t apusys_mem_query_iova(uint64_t kva)
{
	return mdw_mem_dma_query_iova(kva);
}

int apusys_mem_flush_kva(void *kva, uint32_t size)
{
	struct mdw_mem *m = NULL;
	int ret = 0;

	m = mdw_mem_dma_query_mem((uint64_t)kva);
	if (!m) {
		pr_err("No Mem\n");
		ret = -ENOMEM;
		goto out;
	}

	ret = mdw_mem_flush(m);

out:
	return ret;
}

int apusys_mem_invalidate_kva(void *kva, uint32_t size)
{
	struct mdw_mem *m = NULL;
	int ret = 0;

	m = mdw_mem_dma_query_mem((uint64_t)kva);
	if (!m) {
		pr_err("No Mem\n");
		ret = -ENOMEM;
		goto out;
	}

	ret = mdw_mem_invalidate(m);
out:
	return ret;
}
