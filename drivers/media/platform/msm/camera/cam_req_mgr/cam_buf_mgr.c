// SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note

#include <linux/slab.h>

#include "cam_debug_util.h"
#include "cam_mem_mgr.h"
#include "cam_buf_mgr.h"

#define MAX_VMAP_RETRIES 10

struct cmm_page_desc {
	struct page *page;
	struct list_head list;
};

struct cmm_mem_pages {
	struct page **pages;
	u32 size;
	void (*free_fn)(const void *p);
};

struct cmm_dmabuf_attachment {
	struct sg_table sgt;
	enum dma_data_direction dma_dir;
};

static int _cbm_pages_alloc(struct cmm_mem_pages *pages_mem)
{
	struct page **pages;
	unsigned int page_tbl_size;

	pages_mem->free_fn = kfree;
	page_tbl_size = sizeof(struct page *) * (pages_mem->size >> PAGE_SHIFT);
	if (page_tbl_size > SZ_8K) {
		pages = kmalloc(page_tbl_size, __GFP_COMP | __GFP_NORETRY |
					       __GFP_NOWARN);
		if (!pages) {
			pages = vmalloc(page_tbl_size);
			pages_mem->free_fn = vfree;
		}
	} else {
		pages = kmalloc(page_tbl_size, GFP_KERNEL);
	}

	if (!pages)
		return -ENOMEM;

	pages_mem->pages = pages;

	return 0;
}

static int _cbm_pages_clear(struct page **pages, int num_pages)
{
	unsigned int i, j, npg_to_vmap;
	void *ptr = NULL;

	npg_to_vmap = ((VMALLOC_END - VMALLOC_START) / 8) >> PAGE_SHIFT;
	for (i = 0; i < num_pages; i += npg_to_vmap) {
		npg_to_vmap = min(npg_to_vmap, num_pages - i);
		for (j = 0; !ptr && j < MAX_VMAP_RETRIES && npg_to_vmap; ++j) {
			ptr = vmap(&pages[i], npg_to_vmap, VM_IOREMAP,
				   PAGE_KERNEL);
			if (!ptr)
				npg_to_vmap >>= 1;
		}
		if (!ptr)
			return -ENOMEM;

		memset(ptr, 0, npg_to_vmap * PAGE_SIZE);
		vunmap(ptr);
		ptr = NULL;
	}

	return 0;
}

static unsigned int _cbm_pages_process(struct cmm_page_desc *info,
				       struct scatterlist *sg,
				       struct scatterlist *sg_sync,
				       struct cmm_mem_pages *data,
				       unsigned int i)
{
	struct page *page = info->page;
	unsigned int j;

	if (sg_sync) {
		sg_set_page(sg_sync, page, PAGE_SIZE, 0);
		sg_dma_address(sg_sync) = page_to_phys(page);
	}
	sg_set_page(sg, page, PAGE_SIZE, 0);

	sg_dma_address(sg) = page_to_phys(page);
	if (data) {
		for (j = 0; j < 1; ++j)
			data->pages[i++] = nth_page(page, j);
	}
	list_del(&info->list);
	kfree(info);
	return i;
}

static struct cmm_page_desc *_cbm_buf_pages_alloc_gfp(struct cam_buffer *cbuf,
						      unsigned long size)
{
	struct page *page;
	struct cmm_page_desc *info;

	info = kmalloc(sizeof(*info), GFP_KERNEL);
	if (!info)
		return NULL;

	page = alloc_pages((GFP_HIGHUSER | __GFP_NOWARN | __GFP_NORETRY), 0);
	if (!page)
		return NULL;

	info->page = page;
	INIT_LIST_HEAD(&info->list);

	return info;
}

static int _cbm_buf_pages_alloc(struct cam_mm_context *cmm,
				struct cam_buffer *cbuf, unsigned long size,
				unsigned long align)
{
	struct cmm_page_desc *info;
	struct cmm_mem_pages data;
	struct sg_table *table;
	struct sg_table table_sync = {0};
	struct scatterlist *sg;
	struct scatterlist *sg_sync;
	struct list_head pages;
	unsigned int nents_sync = 0;
	unsigned long size_remaining = PAGE_ALIGN(size);
	unsigned int sz;
	int rc;
	int i = 0;

	if (!cbuf) {
		CAM_ERR(CAM_MEM, "Invalid context");
		return -EIO;
	}

	if (align > PAGE_SIZE) {
		CAM_ERR(CAM_MEM, "Invalid alignment");
		return -EINVAL;
	}

	if (size / PAGE_SIZE > totalram_pages() / 2) {
		CAM_ERR(CAM_MEM, "Invalid size");
		return -ENOMEM;
	}

	data.size = 0;
	INIT_LIST_HEAD(&pages);

	while (size_remaining > 0) {
		info = _cbm_buf_pages_alloc_gfp(cbuf, size_remaining);
		if (!info)
			goto err;

		sz = PAGE_SIZE;

		list_add_tail(&info->list, &pages);
		data.size += sz;
		++nents_sync;

		size_remaining -= sz;
		i++;
	}

	rc = _cbm_pages_alloc(&data);
	if (rc) {
		CAM_ERR(CAM_MEM, "Cannot allocate pages");
		goto err;
	}

	table = kzalloc(sizeof(*table), GFP_KERNEL);
	if (!table) {
		CAM_ERR(CAM_MEM, "Cannot allocate table");
		goto err_free_data_pages;
	}

	rc = sg_alloc_table(table, i, GFP_KERNEL);
	if (rc) {
		CAM_ERR(CAM_MEM, "Cannot allocate sg table");
		goto err1;
	}

	if (nents_sync) {
		rc = sg_alloc_table(&table_sync, nents_sync, GFP_KERNEL);
		if (rc) {
			CAM_ERR(CAM_MEM, "Cannot allocate nents");
			goto err_free_sg;
		}
	}

	i = 0;
	sg = table->sgl;
	sg_sync = table_sync.sgl;

	do {
		info = list_first_entry_or_null(&pages, struct cmm_page_desc,
						list);
		if (info) {
			i = _cbm_pages_process(info, sg, sg_sync, &data, i);
			sg_sync = sg_next(sg_sync);
		}
		sg = sg_next(sg);

	} while (sg);

	rc = _cbm_pages_clear(data.pages, data.size >> PAGE_SHIFT);
	if (rc) {
		CAM_ERR(CAM_MEM, "Unable to zero pages\n");
		goto err_free_sg2;
	}

	if (nents_sync) {
		dma_sync_sg_for_device(cmm->dev, table_sync.sgl,
				       table_sync.nents, DMA_BIDIRECTIONAL);
	}

	cbuf->dma_sgt = table;
	if (nents_sync)
		sg_free_table(&table_sync);

	data.free_fn(data.pages);

	return 0;

err_free_sg2:
	for_each_sg(table->sgl, sg, table->nents, i)
		__free_pages(sg_page(sg), 0);
	if (nents_sync)
		sg_free_table(&table_sync);
err_free_sg:
	sg_free_table(table);
err1:
	kfree(table);
err_free_data_pages:
	data.free_fn(data.pages);
err:
	return -ENOMEM;
}

static void _cbm_buf_pages_free(struct cam_buffer *cbuf)
{
	struct sg_table *table = cbuf->dma_sgt;
	struct scatterlist *sg;
	LIST_HEAD(pages);
	int i;

	for_each_sg(table->sgl, sg, table->nents, i)
		__free_pages(sg_page(sg), 0);
	sg_free_table(table);
	kfree(table);
}

static void *_cbm_buf_kmap(struct cam_buf_desc *dsc)
{
	struct cam_buffer *cbuf = dsc->cbuf;
	struct scatterlist *sg;
	int i, j;
	void *vaddr;
	pgprot_t pgprot;
	struct sg_table *table = cbuf->dma_sgt;
	int npages = PAGE_ALIGN(cbuf->size) / PAGE_SIZE;
	struct page **pages = vmalloc(sizeof(struct page *) * npages);
	struct page **tmp = pages;

	if (!pages)
		return ERR_PTR(-ENOMEM);

	if (dsc->flags & CAM_MEM_FLAG_CACHE)
		pgprot = PAGE_KERNEL;
	else
		pgprot = pgprot_writecombine(PAGE_KERNEL);

	for_each_sg(table->sgl, sg, table->nents, i) {
		int npages_this_entry = PAGE_ALIGN(sg->length) / PAGE_SIZE;
		struct page *page = sg_page(sg);

		WARN_ON(i >= npages);
		for (j = 0; j < npages_this_entry; j++)
			*(tmp++) = page++;
	}
	vaddr = vmap(pages, npages, VM_MAP, pgprot);
	vfree(pages);

	if (!vaddr) {
		CAM_ERR(CAM_MEM, "Unable to vmap pages\n");
		return ERR_PTR(-ENOMEM);
	}

	return vaddr;
}

static void _cbm_buf_kunmap(struct cam_buffer *cbuf)
{
	vunmap(cbuf->vaddr);
}

static void _cbm_buf_desc_destroy(struct kref *kref)
{
	struct cam_buf_desc *dsc = container_of(kref, struct cam_buf_desc, ref);

	WARN_ON(!dsc);
	WARN_ON(!dsc->cbuf);

	_cbm_buf_kunmap(dsc->cbuf);

	cam_buf_mgr_buf_free(dsc->cbuf);

	kfree(dsc);
}

static vm_fault_t _mm_dmabuf_vm_fault(struct vm_fault *vmf)
{
	struct vm_area_struct *vma = vmf->vma;
	struct cam_buffer *cbuf = vma->vm_private_data;

	if (vmf->pgoff > cbuf->num_pages)
		return VM_FAULT_SIGBUS;

	vmf->page = cbuf->pages[vmf->pgoff];
	get_page(vmf->page);

	return 0;
}

static const struct vm_operations_struct cam_dmabuf_vm_ops = {
	.fault = _mm_dmabuf_vm_fault,
};

static int _ops_dmabuf_attach(struct dma_buf *dmabuf,
			      struct dma_buf_attachment *dbuf_attach)
{
	struct cam_buf_desc *dsc = dmabuf->priv;
	struct cam_buffer *cbuf = dsc->cbuf;
	struct cmm_dmabuf_attachment *attach;
	unsigned int i;
	struct scatterlist *rd, *wr;
	struct sg_table *sgt;
	int rc;

	attach = kzalloc(sizeof(*attach), GFP_KERNEL);
	if (!attach)
		return -ENOMEM;

	sgt = &attach->sgt;
	rc = sg_alloc_table(sgt, cbuf->dma_sgt->orig_nents, GFP_KERNEL);
	if (rc) {
		kfree(attach);
		return -ENOMEM;
	}

	rd = cbuf->dma_sgt->sgl;
	wr = sgt->sgl;
	for (i = 0; i < sgt->orig_nents; ++i) {
		sg_set_page(wr, sg_page(rd), rd->length, rd->offset);
		rd = sg_next(rd);
		wr = sg_next(wr);
	}

	attach->dma_dir = DMA_NONE;
	dbuf_attach->priv = attach;

	return 0;
}

static void _ops_dmabuf_detach(struct dma_buf *dmabuf,
			       struct dma_buf_attachment *db_attach)
{
	struct cmm_dmabuf_attachment *attach = db_attach->priv;
	struct sg_table *sgt;

	if (!attach)
		return;

	sgt = &attach->sgt;

	if (attach->dma_dir != DMA_NONE)
		dma_unmap_sg(db_attach->dev, sgt->sgl, sgt->orig_nents,
			     attach->dma_dir);
	sg_free_table(sgt);
	kfree(attach);
	db_attach->priv = NULL;
}

static struct sg_table *_ops_dmabuf_map(struct dma_buf_attachment *attachment,
					enum dma_data_direction direction)
{
	struct dma_buf *dmabuf = attachment->dmabuf;
	struct cam_buf_desc *dsc = dmabuf->priv;
	struct cam_buffer *cbuf = dsc->cbuf;
	struct sg_table *table;
	struct scatterlist *sg, *sg_orig;
	int rc, i;

	table = kzalloc(sizeof(*table), GFP_KERNEL);
	if (!table)
		return NULL;

	rc = sg_alloc_table(table, cbuf->dma_sgt->nents, GFP_KERNEL);
	if (rc) {
		kfree(table);
		return NULL;
	}

	sg_orig = cbuf->dma_sgt->sgl;
	for_each_sg(table->sgl, sg, table->nents, i) {
		memcpy(sg, sg_orig, sizeof(*sg));
		sg_orig = sg_next(sg_orig);
	}

	return table;
}

static void _ops_dmabuf_unmap(struct dma_buf_attachment *attachment,
			      struct sg_table *table,
			      enum dma_data_direction direction)
{
	sg_free_table(table);
	kfree(table);
}

static int _ops_dmabuf_mmap(struct dma_buf *dmabuf, struct vm_area_struct *vma)
{
	struct cam_buf_desc *dsc = dmabuf->priv;
	struct cam_buffer *cbuf = dsc->cbuf;
	struct sg_table *table = cbuf->dma_sgt;
	unsigned long addr = vma->vm_start;
	unsigned long offset = vma->vm_pgoff * PAGE_SIZE;
	struct scatterlist *sg;
	int i, rc = 0;

	if (!cbuf) {
		CAM_ERR(CAM_MEM, "Ivalid camera buffer");
		return -EIO;
	}

	if (!(dsc->flags & CAM_MEM_FLAG_CACHE))
		vma->vm_page_prot = pgprot_writecombine(vma->vm_page_prot);

	for_each_sg(table->sgl, sg, table->nents, i) {
		struct page *page = sg_page(sg);
		unsigned long remainder = vma->vm_end - addr;
		unsigned long len = sg->length;

		if (offset >= sg->length) {
			offset -= sg->length;
			continue;
		} else if (offset) {
			page += offset / PAGE_SIZE;
			len = sg->length - offset;
			offset = 0;
		}
		len = min(len, remainder);
		rc = remap_pfn_range(vma, addr, page_to_pfn(page), len,
				     vma->vm_page_prot);
		if (rc)
			break;
		addr += len;
		if (addr >= vma->vm_end)
			break;
	}

	vma->vm_ops = &cam_dmabuf_vm_ops;

	if (rc)
		CAM_ERR(CAM_MEM, "failure mapping cbuf to userspace");

	return rc;
}

static void _ops_dmabuf_release(struct dma_buf *dmabuf)
{
}

static int _ops_dmabuf_beg_cpu_access(struct dma_buf *dmabuf,
				      enum dma_data_direction direction)
{
	struct cam_buf_desc *dsc = dmabuf->priv;
	struct cam_buffer *cbuf;
	void *vaddr = NULL;

	if (!dsc || !dsc->cbuf) {
		CAM_ERR(CAM_MEM, "failure to begin cpu access");
		return -EIO;
	}

	vaddr = cbuf->vaddr;

	return PTR_ERR_OR_ZERO(vaddr);
}

static int _ops_dmabuf_end_cpu_access(struct dma_buf *dmabuf,
				      enum dma_data_direction direction)
{
	struct cam_buf_desc *dsc = dmabuf->priv;

	if (!dsc) {
		CAM_ERR(CAM_MEM, "failure to end cpu access");
		return -EIO;
	}

	return 0;
}

struct dma_buf_ops cam_dmabuf_ops = {
	.attach			= _ops_dmabuf_attach,
	.detach			= _ops_dmabuf_detach,
	.map_dma_buf		= _ops_dmabuf_map,
	.unmap_dma_buf		= _ops_dmabuf_unmap,
	.mmap			= _ops_dmabuf_mmap,
	.release		= _ops_dmabuf_release,
	.begin_cpu_access	= _ops_dmabuf_beg_cpu_access,
	.end_cpu_access		= _ops_dmabuf_end_cpu_access,
};

struct dma_buf *cam_buf_mgr_buf_export(struct cam_buf_desc *dsc)
{
	DEFINE_DMA_BUF_EXPORT_INFO(exp_info);
	struct cam_buffer *cbuf;
	struct dma_buf *dmabuf;

	cbuf = dsc->cbuf;

	exp_info.ops = &cam_dmabuf_ops;
	exp_info.size = cbuf->size;
	exp_info.flags = O_RDWR;
	exp_info.priv = dsc;

	dmabuf = dma_buf_export(&exp_info);
	if (IS_ERR(dmabuf))
		return dmabuf;

	return dmabuf;
}

void cam_buf_mgr_buf_free(struct cam_buffer *cbuf)
{
	_cbm_buf_pages_free(cbuf);
	kfree(cbuf);
}

struct cam_buffer *cam_buf_mgr_buf_alloc(struct cam_mm_context *cmm,
					 unsigned long len,
					 unsigned long align)
{
	struct cam_buffer *cbuf;
	struct sg_table *table;
	struct scatterlist *sg;
	int rc, i;

	cbuf = kzalloc(sizeof(*cbuf), GFP_KERNEL);
	if (!cbuf) {
		CAM_ERR(CAM_MEM, "Cannot create cbuf context");
		return ERR_PTR(-ENOMEM);
	}

	rc = _cbm_buf_pages_alloc(cmm, cbuf, len, align);
	if (rc) {
		CAM_ERR(CAM_MEM, "Cannot allocate cbuf");
		goto alloc_err;
	}

	cbuf->size = len;

	table = cbuf->dma_sgt;
	if (IS_ERR(table)) {
		CAM_ERR(CAM_MEM, "Cannot create cbuf dma_sgt table");
		goto map_error;
	}

	cbuf->dma_sgt = table;

	for_each_sg(cbuf->dma_sgt->sgl, sg, cbuf->dma_sgt->nents, i) {
		sg_dma_address(sg) = sg_phys(sg);
		sg_dma_len(sg) = sg->length;
	}

	return cbuf;

map_error:
	_cbm_buf_pages_free(cbuf);
alloc_err:
	kfree(cbuf);
	return NULL;
}

struct cam_buf_desc *cam_buf_mgr_desc_create(struct cam_mm_context *ctx,
					     struct cam_buffer *cbuf,
					     uint32_t flags)
{
	struct cam_buf_desc *dsc;

	WARN_ON(!cbuf);

	dsc = kzalloc(sizeof(*dsc), GFP_KERNEL);
	if (!dsc)
		return NULL;

	kref_init(&dsc->ref);

	dsc->flags = flags;
	dsc->ctx   = ctx;
	dsc->cbuf  = cbuf;

	cbuf->vaddr = _cbm_buf_kmap(dsc);

	return dsc;
}

void *cam_buf_mgr_desc_get(struct cam_buf_desc *dsc)
{
	struct cam_buffer *cbuf = dsc->cbuf;

	WARN_ON(!cbuf);

	kref_get(&dsc->ref);

	return cbuf->vaddr;
}

void cam_buf_mgr_desc_put(struct cam_buf_desc *dsc)
{
	kref_put(&dsc->ref, _cbm_buf_desc_destroy);
}

int cam_buf_mgr_get_vaddr(struct cam_buf_desc *dsc, size_t *vaddr)
{
	struct cam_buffer *cbuf = dsc->cbuf;

	WARN_ON(!cbuf);

	*vaddr = (uintptr_t)cbuf->vaddr;

	return 0;
}

int cam_buf_mgr_get_size(struct cam_buf_desc *dsc, size_t *size)
{
	struct cam_buffer *cbuf = dsc->cbuf;

	WARN_ON(!cbuf);

	*size = cbuf->size;

	return 0;
}

int cam_buf_mgr_init(struct cam_mm_context *cmm)
{
	cmm->ops = &cam_dmabuf_ops;

	return 0;
}

void cam_buf_mgr_exit(struct cam_mm_context *cmm)
{
	cmm->ops = NULL;
}
