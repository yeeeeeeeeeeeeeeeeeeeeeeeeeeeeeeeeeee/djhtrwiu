// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/slab.h>

#include <linux/dma-buf.h>
#include <linux/dma-mapping.h>
#include <asm/mman.h>
#include <linux/slab.h>
#include <linux/mod_devicetable.h>
#include <linux/platform_device.h>
#include <linux/highmem.h>

#include "mdw_cmn.h"
#include "mdw_mem_cmn.h"
#include "dma_buf_driver.h"

#define APUSYS_DMA_PAGE_SIZE PAGE_SIZE

struct mdw_mem_dev {
	struct device *dev;
};

static struct mdw_mem_dev md;


static int check_arg(struct apusys_kmem *mem)
{
	int ret = 0;

	if (!mem)
		return -EINVAL;

	if ((mem->align != 0) &&
		((mem->align > APUSYS_DMA_PAGE_SIZE) ||
		((APUSYS_DMA_PAGE_SIZE % mem->align) != 0))) {
		mdw_drv_err("invalid alignment: %d\n", mem->align);
		return -EINVAL;
	}
	if (mem->cache > 1) {
		mdw_drv_err("invalid cache setting: %d\n", mem->cache);
		return -EINVAL;
	}
	if ((mem->iova_size % APUSYS_DMA_PAGE_SIZE) != 0) {
		mdw_drv_err("invalid iova_size: 0x%x\n",
			mem->iova_size);
		return -EINVAL;
	}

	return ret;
}


static int mdw_mem_dma_map_kva(struct apusys_kmem *mem)
{
	void *buffer = NULL;
	struct dma_buf *d = NULL;
	int ret = 0;

	if (!md.dev)
		return -ENODEV;

	if (!mem)
		return -EINVAL;

	d = dma_buf_get(mem->fd);
	if (IS_ERR_OR_NULL(d)) {
		ret = PTR_ERR(d);
		mdw_drv_err("dma_buf_get(%d) failed: %d\n", mem->fd, ret);
		return -EBADF;
	}

	ret = dma_buf_begin_cpu_access(d, DMA_FROM_DEVICE);
	if (ret) {
		mdw_drv_err("dma_buf_begin_cpu_access fail(%p)\n", d);
		goto err;
	}
	/* map kernel va*/
	//buffer = dma_buf_kmap(d, 0);

	buffer = dma_buf_vmap(d);
	if (IS_ERR_OR_NULL(buffer)) {
		mdw_drv_err("map kernel va fail(%p)\n",	d);
		ret = -ENOMEM;
		goto err;
	}

	mem->d = d;
	mem->kva = (uint64_t)buffer;
	apu_mem_dbg(mem);

err:
	if (ret)
		dma_buf_put(d);

	return ret;
}

static int mdw_mem_dma_map_iova(struct apusys_kmem *mem)
{
	int ret = 0;
	struct dma_buf_attachment *attach;
	struct sg_table *sgt;
	struct dma_buf *d = NULL;

	if (!md.dev)
		return -ENODEV;

	/* check argument */
	if (check_arg(mem))
		return -EINVAL;

	d = dma_buf_get(mem->fd);

	if (IS_ERR_OR_NULL(d)) {
		ret = PTR_ERR(d);
		mdw_drv_err("dma_buf_get(%d) failed: %d\n", mem->fd, ret);
		return -EBADF;
	}

	attach = dma_buf_attach(d, md.dev);
	if (IS_ERR(attach)) {
		ret = PTR_ERR(attach);
		mdw_drv_err("dma_buf_attach failed: %d\n", ret);
		goto free_import;
	}

	sgt = dma_buf_map_attachment(attach, DMA_BIDIRECTIONAL);
	if (IS_ERR(sgt)) {
		ret = PTR_ERR(sgt);
		mdw_drv_err("dma_buf_map_attachment failed: %d\n", ret);
		goto free_attach;
	}

	mem->iova = sg_dma_address(sgt->sgl);
	mem->iova_size = sg_dma_len(sgt->sgl);
	mem->attach = attach;
	mem->sgt = sgt;
	mem->d = d;

	apu_mem_dbg(mem);

	return ret;

free_attach:
	dma_buf_detach(d, attach);
free_import:
	dma_buf_put(d);
	return ret;

}

static int mdw_mem_dma_unmap_iova(struct apusys_kmem *mem)
{
	if (!md.dev)
		return -ENODEV;

	if (check_arg(mem) || (IS_ERR_OR_NULL(mem->d)) ||
		IS_ERR_OR_NULL(mem->attach) ||
		IS_ERR_OR_NULL(mem->sgt))
		return -EINVAL;

	dma_buf_unmap_attachment(mem->attach, mem->sgt, DMA_BIDIRECTIONAL);
	dma_buf_detach(mem->d, mem->attach);
	dma_buf_put(mem->d);
	apu_mem_dbg(mem);
	mem->sgt = NULL;
	mem->attach = NULL;


	return 0;
}

static int mdw_mem_dma_unmap_kva(struct apusys_kmem *mem)
{
	int ret = 0;

	if (!md.dev)
		return -ENODEV;

	if (check_arg(mem) || IS_ERR_OR_NULL(mem->d))
		return -EINVAL;

	//dma_buf_kunmap(mem->d, 0, (void *)mem->kva);
	dma_buf_vunmap(mem->d, (void *)mem->kva);
	ret = dma_buf_end_cpu_access(mem->d, DMA_FROM_DEVICE);
	if (ret)
		mdw_drv_err("dma_buf_end_cpu_access fail(%p): %d\n",
			mem->d, ret);
	dma_buf_put(mem->d);
	apu_mem_dbg(mem);

	return ret;

}

static int mdw_mem_dma_alloc(struct apusys_kmem *mem)
{
	struct dbuf_alloc alloc_buf = {0};
	int ret = 0;

	/* check argument */
	if (!mem) {
		mdw_drv_err("invalid argument\n");
		return -EINVAL;
	}
	alloc_buf.type = DBUF_TYPE_ALLOC;
	alloc_buf.req_size = mem->size;
	alloc_buf.exp_flag = 1;
	dbuf_alloc(&alloc_buf);



	if (alloc_buf.buf_size > alloc_buf.iova_size) {
		mdw_drv_err("invalid iova size %x/%x\n", alloc_buf.buf_size ,alloc_buf.iova_size);
		return -EINVAL;
	}

	mem->iova = alloc_buf.iova_addr;
	mem->iova_size = alloc_buf.iova_size;
	mem->fd = (int) alloc_buf.exp_fd;
	mem->khandle = alloc_buf.handle;
	mem->kva = alloc_buf.kva;

	mdw_mem_debug("mem->fd %d\n", mem->fd);
	apu_mem_dbg(mem);

	return ret;


}

static int mdw_mem_dma_free(struct apusys_kmem *mem)
{
	struct dbuf_free free_buf = {0};

	free_buf.handle = mem->khandle;

	dbuf_free(&free_buf);

	apu_mem_dbg(mem);
	return 0;
}

static int mdw_mem_dma_flush(struct apusys_kmem *mem)
{

	return -EINVAL;
}

static int mdw_mem_dma_invalidate(struct apusys_kmem *mem)
{

	return -EINVAL;
}

static int mdw_mem_dma_init(void)
{
	mdw_mem_debug("+\n");

	md.dev = dbuf_get_dev();
	if (!md.dev) {
		mdw_drv_err("get dma device null\n");
		return -ENODEV;
	}

	return 0;
}

static void mdw_mem_dma_exit(void)
{
	mdw_mem_debug("-\n");

	md.dev = NULL;
}


static struct mdw_mem_ops mem_dma_ops = {
	.init = mdw_mem_dma_init,
	.exit = mdw_mem_dma_exit,
	.alloc = mdw_mem_dma_alloc,
	.free = mdw_mem_dma_free,
	.flush = mdw_mem_dma_flush,
	.invalidate = mdw_mem_dma_invalidate,
	.map_kva = mdw_mem_dma_map_kva,
	.unmap_kva = mdw_mem_dma_unmap_kva,
	.map_iova = mdw_mem_dma_map_iova,
	.unmap_iova = mdw_mem_dma_unmap_iova
};

struct mdw_mem_ops *mdw_mops_dma(void)
{
	return &mem_dma_ops;
}
