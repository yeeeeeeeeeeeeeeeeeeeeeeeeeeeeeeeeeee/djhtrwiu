/*
 * Copyright 2014 Canonical
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * THE COPYRIGHT HOLDER(S) OR AUTHOR(S) BE LIABLE FOR ANY CLAIM, DAMAGES OR
 * OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 *
 * Authors: Andreas Pokorny
 */

#include <linux/dma-buf.h>
#include <drm/ttm/ttm_page_alloc.h>
#include "virtgpu_drv.h"

const struct dma_buf_ops virtgpu_dmabuf_ops =  {
	.attach = drm_gem_map_attach,
	.detach = drm_gem_map_detach,
	.map_dma_buf = drm_gem_map_dma_buf,
	.unmap_dma_buf = drm_gem_unmap_dma_buf,
	.release = drm_gem_dmabuf_release,
	.map = drm_gem_dmabuf_kmap,
	.map_atomic = drm_gem_dmabuf_kmap_atomic,
	.unmap = drm_gem_dmabuf_kunmap,
	.unmap_atomic = drm_gem_dmabuf_kunmap_atomic,
	.mmap = drm_gem_dmabuf_mmap,
	.vmap = drm_gem_dmabuf_vmap,
	.vunmap = drm_gem_dmabuf_vunmap,
};

struct dma_buf *virtgpu_gem_prime_export(struct drm_device *dev,
					 struct drm_gem_object *obj,
					 int flags)
{
	struct dma_buf *buf;

	buf = drm_gem_prime_export(dev, obj, flags);
	if (!IS_ERR(buf))
		buf->ops = &virtgpu_dmabuf_ops;

	return buf;
}

struct drm_gem_object *virtgpu_gem_prime_import(struct drm_device *dev,
						struct dma_buf *buf)
{
	struct drm_gem_object *obj;

	if (buf->ops == &virtgpu_dmabuf_ops) {
		obj = buf->priv;
		if (obj->dev == dev) {
			/*
			 * Importing dmabuf exported from our own gem increases
			 * refcount on gem itself instead of f_count of dmabuf.
			 */
			drm_gem_object_get(obj);
			return obj;
		}
	}

	return drm_gem_prime_import(dev, buf);
}

struct sg_table *virtgpu_gem_prime_get_sg_table(struct drm_gem_object *gobj)
{
	struct virtio_gpu_object *obj = gem_to_virtio_gpu_obj(gobj);
	unsigned long npages = obj->tbo.num_pages;

	return drm_prime_pages_to_sg(obj->tbo.ttm->pages, npages);
}

void *virtgpu_gem_prime_vmap(struct drm_gem_object *gobj)
{
	struct virtio_gpu_object *obj = gem_to_virtio_gpu_obj(gobj);
	int ret;

	ret = ttm_bo_kmap(&obj->tbo, 0, obj->tbo.num_pages,
			  &obj->dma_buf_vmap);
	if (ret)
		return ERR_PTR(ret);

	return obj->dma_buf_vmap.virtual;
}

void virtgpu_gem_prime_vunmap(struct drm_gem_object *gobj, void *vaddr)
{
	struct virtio_gpu_object *obj = gem_to_virtio_gpu_obj(gobj);

	ttm_bo_kunmap(&obj->dma_buf_vmap);
}

int virtgpu_gem_prime_mmap(struct drm_gem_object *gobj,
			   struct vm_area_struct *vma)
{
	struct virtio_gpu_object *obj = gem_to_virtio_gpu_obj(gobj);
	int ret = 0;

	ret = ttm_fbdev_mmap(vma, &obj->tbo);
	vma->vm_pgoff = drm_vma_node_start(&obj->tbo.vma_node);

	return ret;
}
