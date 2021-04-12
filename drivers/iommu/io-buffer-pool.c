// SPDX-License-Identifier: GPL-2.0-only
/*
 * Dynamic pools of IOMMU mapped bounce buffers.
 *
 * Copyright (C) 2021 Google, Inc.
 */

#include <linux/dma-iommu.h>
#include <linux/dma-noncoherent.h>
#include <linux/highmem.h>
#include <linux/list.h>
#include <linux/moduleparam.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/swiotlb.h>
#include <linux/workqueue.h>

#include "io-buffer-pool.h"

struct io_buffer_slot {
	struct list_head list;
	void *orig_buffer;
	struct page **bounce_buffer;
	int prot;
	bool old_cache_entry;
};

enum io_buffer_slot_type {
	IO_BUFFER_SLOT_TYPE_RO = 0,
	IO_BUFFER_SLOT_TYPE_WO,
	IO_BUFFER_SLOT_TYPE_RW,
	IO_BUFFER_SLOT_TYPE_COUNT,
};

struct io_buffer_class {
	struct list_head cached_slots[IO_BUFFER_SLOT_TYPE_COUNT];
	struct list_head empty_slots;
	spinlock_t lock;
	dma_addr_t unaligned_iova;
	dma_addr_t iova_base;
	size_t buffer_size;
	struct io_buffer_slot *slots;
};

struct io_buffer_pool {
	struct workqueue_struct *evict_wq;
	struct delayed_work evict_work;
	struct iommu_domain *domain;
	unsigned int nid;
	struct io_buffer_class classes[];
};

#define EVICT_PERIOD_MSEC 5000

static unsigned int num_slots = 1024;
module_param(num_slots, uint, 0);

// A bitmask which selects the buffer classes used by the pool. Bit i enables
// a class with buffer size (1 << i) * PAGE_SIZE.
static u8 class_sizes = 32 | 4 | 1;
module_param(class_sizes, byte, 0);
static unsigned int num_classes;

static unsigned int init_num_classes(void)
{
	unsigned char sizes_mask = class_sizes;
	unsigned int count = 0;

	while (sizes_mask) {
		count += (sizes_mask & 1);
		sizes_mask >>= 1;
	}

	num_classes = count;
	return num_classes;
}

static dma_addr_t io_buffer_slot_to_iova(struct io_buffer_slot *slot,
					 struct io_buffer_class *class)
{
	return class->iova_base + class->buffer_size * (slot - class->slots);
}

static struct list_head *
io_buffer_class_get_cache(struct io_buffer_class *class, int prot)
{
	prot &= (IOMMU_READ | IOMMU_WRITE);
	if (prot == IOMMU_READ)
		return &class->cached_slots[IO_BUFFER_SLOT_TYPE_RO];
	else if (prot == IOMMU_WRITE)
		return &class->cached_slots[IO_BUFFER_SLOT_TYPE_WO];
	BUG_ON(prot == 0);
	return &class->cached_slots[IO_BUFFER_SLOT_TYPE_RW];
}

static void io_buffer_pool_free_slot(struct io_buffer_pool *pool,
				     struct io_buffer_class *class,
				     struct io_buffer_slot *slot)
{
	dma_addr_t iova = io_buffer_slot_to_iova(slot, class);

	__iommu_dma_unmap(pool->domain, iova, class->buffer_size, false);
	__iommu_dma_free_pages(slot->bounce_buffer,
			       class->buffer_size >> PAGE_SHIFT);
}

static void __io_buffer_pool_evict(struct io_buffer_pool *pool,
				   bool pool_teardown)
{
	struct io_buffer_class *class;
	struct io_buffer_slot *slot;
	struct list_head *cache;
	unsigned long flags;
	int i, j;
	bool requeue = false;

	for (i = 0; i < num_classes; i++) {
		class = &pool->classes[i];

		spin_lock_irqsave(&class->lock, flags);
		for (j = 0; j < IO_BUFFER_SLOT_TYPE_COUNT; j++) {
			cache = &class->cached_slots[j];

			while (!list_empty(cache)) {
				slot = list_last_entry(
					cache, struct io_buffer_slot, list);
				if (!pool_teardown && !slot->old_cache_entry)
					break;
				list_del(&slot->list);
				spin_unlock_irqrestore(&class->lock, flags);

				io_buffer_pool_free_slot(pool, class, slot);

				spin_lock_irqsave(&class->lock, flags);
				list_add(&slot->list, &class->empty_slots);
			}

			list_for_each_entry(slot, cache, list) {
				slot->old_cache_entry = 1;
				requeue = true;
			}
		}
		spin_unlock_irqrestore(&class->lock, flags);
	}

	if (!pool_teardown && requeue)
		queue_delayed_work(pool->evict_wq, &pool->evict_work,
				   msecs_to_jiffies(EVICT_PERIOD_MSEC));
}

static void io_buffer_pool_evict(struct work_struct *work)
{
	struct io_buffer_pool *pool = container_of(
		to_delayed_work(work), struct io_buffer_pool, evict_work);
	__io_buffer_pool_evict(pool, false);
}

int io_buffer_class_init(struct io_buffer_class *class, struct device *dev,
			 struct iommu_domain *domain, size_t buffer_size)
{
	int j;

	class->slots = kcalloc(num_slots, sizeof(*class->slots), GFP_KERNEL);
	if (!class->slots)
		return -ENOMEM;

	spin_lock_init(&class->lock);
	for (j = 0; j < IO_BUFFER_SLOT_TYPE_COUNT; j++)
		INIT_LIST_HEAD(&class->cached_slots[j]);
	INIT_LIST_HEAD(&class->empty_slots);
	for (j = 0; j < num_slots; j++)
		list_add_tail(&class->slots[j].list, &class->empty_slots);

	class->buffer_size = buffer_size;
	class->unaligned_iova = __iommu_dma_alloc_iova(
		domain, buffer_size * (num_slots + 1), dma_get_mask(dev), dev);
	if (!class->unaligned_iova) {
		kfree(class->slots);
		return -ENOSPC;
	}

	// Since the class's buffer size is a power of 2, aligning the
	// class's base iova to that power of 2 ensures that no slot has
	// has a segment which falls across a segment boundary.
	class->iova_base = ALIGN(class->unaligned_iova, class->buffer_size);
	return 0;
}

int io_buffer_pool_init(struct device *dev, struct iommu_domain *domain,
			struct iova_domain *iovad,
			struct io_buffer_pool **pool_out)
{
	int i = -1, ret;
	u8 class_size_mask;
	struct io_buffer_pool *pool = *pool_out;

	if (pool) {
		for (i = 0; i < num_classes; i++) {
			struct io_buffer_class *class = pool->classes + i;
			dma_addr_t iova_end = class->iova_base +
					      class->buffer_size * num_slots;
			if (~dma_get_mask(dev) & (iova_end - 1)) {
				pr_err("io-buffer-pool out of range of %s\n",
				       dev_name(dev));
				return -EFAULT;
			}
		}
		if (pool->nid != dev_to_node(dev))
			pr_warn("node mismatch: pool=%d dev=%d\n", pool->nid,
				dev_to_node(dev));
		return 0;
	}

	*pool_out = NULL;

	if (init_num_classes() == 0 || num_slots == 0)
		return 0;

	pool = kzalloc(sizeof(*pool) +
			       sizeof(struct io_buffer_class) * num_classes,
		       GFP_KERNEL);
	if (!pool)
		return -ENOMEM;

	INIT_DELAYED_WORK(&pool->evict_work, io_buffer_pool_evict);
	pool->evict_wq = create_singlethread_workqueue("io-buffer-pool");
	if (!pool->evict_wq) {
		ret = -ENOMEM;
		goto out_wq_alloc_fail;
	}

	for (i = 0, class_size_mask = class_sizes; i < num_classes; i++) {
		int bit_idx;
		size_t buffer_size;

		bit_idx = ffs(class_size_mask) - 1;
		BUG_ON(bit_idx < 0);
		buffer_size = iova_align(iovad, PAGE_SIZE) << bit_idx;
		class_size_mask &= ~(1 << bit_idx);

		ret = io_buffer_class_init(pool->classes + i, dev, domain,
					   buffer_size);
		if (ret)
			goto out_class_init_fail;
	}

	pool->domain = domain;
	pool->nid = dev_to_node(dev);

	*pool_out = pool;
	return 0;

out_class_init_fail:
	while (--i >= 0) {
		struct io_buffer_class *class = pool->classes + i;

		__iommu_dma_free_iova(domain->iova_cookie,
				      class->unaligned_iova,
				      class->buffer_size * (num_slots + 1));
		kfree(class->slots);
	}
	destroy_workqueue(pool->evict_wq);
out_wq_alloc_fail:
	kfree(pool);
	return ret;
}

void io_buffer_pool_destroy(struct io_buffer_pool *pool)
{
	int i;

	if (!pool)
		return;

	cancel_delayed_work_sync(&pool->evict_work);
	destroy_workqueue(pool->evict_wq);
	__io_buffer_pool_evict(pool, true);

	for (i = 0; i < num_classes; i++) {
		struct io_buffer_class *class = pool->classes + i;

		__iommu_dma_free_iova(pool->domain->iova_cookie,
				      class->unaligned_iova,
				      class->buffer_size * (num_slots + 1));
		kfree(class->slots);
	}
	kfree(pool);
}

static bool io_buffer_pool_find_buffer(struct io_buffer_pool *pool,
				       dma_addr_t handle,
				       struct io_buffer_class **class,
				       struct io_buffer_slot **slot)
{
	int i;
	struct io_buffer_class *cur;

	for (i = 0; i < num_classes; i++) {
		cur = pool->classes + i;
		if (handle >= cur->iova_base &&
		    handle < cur->iova_base + cur->buffer_size * num_slots) {
			*class = cur;
			*slot = cur->slots +
				(handle - cur->iova_base) / cur->buffer_size;
			return true;
		}
	}
	return false;
}

bool io_buffer_pool_unmap_buffer(struct io_buffer_pool *pool, dma_addr_t handle)
{
	struct io_buffer_slot *slot;
	struct io_buffer_class *class;
	struct list_head *cache;
	unsigned long flags;

	if (!pool || !io_buffer_pool_find_buffer(pool, handle, &class, &slot))
		return false;

	spin_lock_irqsave(&class->lock, flags);

	cache = io_buffer_class_get_cache(class, slot->prot);
	if (list_empty(cache))
		queue_delayed_work(pool->evict_wq, &pool->evict_work,
				   msecs_to_jiffies(EVICT_PERIOD_MSEC));

	slot->orig_buffer = NULL;
	list_add(&slot->list, cache);
	slot->old_cache_entry = 0;

	spin_unlock_irqrestore(&class->lock, flags);
	return true;
}

static bool io_buffer_pool_fill_slot(struct io_buffer_pool *pool,
				     struct io_buffer_class *class,
				     struct io_buffer_slot *slot, int prot)
{
	dma_addr_t iova = io_buffer_slot_to_iova(slot, class);
	struct sg_table sgt;
	unsigned int count;
	size_t mapped = 0;

	count = class->buffer_size >> PAGE_SHIFT;
	slot->bounce_buffer = __iommu_dma_alloc_pages(
		count, (pool->domain->pgsize_bitmap | PAGE_SIZE) >> PAGE_SHIFT,
		pool->nid, GFP_ATOMIC, GFP_ATOMIC);
	if (!slot->bounce_buffer)
		return false;

	if (sg_alloc_table_from_pages(&sgt, slot->bounce_buffer, count, 0,
				      class->buffer_size, GFP_ATOMIC))
		goto out_free_pages;

	mapped = iommu_map_sg_atomic(pool->domain, iova, sgt.sgl,
				     sgt.orig_nents, prot);

	sg_free_table(&sgt);

out_free_pages:
	if (mapped < class->buffer_size) {
		__iommu_dma_free_pages(slot->bounce_buffer, count);
		return false;
	}

	slot->prot = prot;
	return true;
}

static dma_addr_t io_buffer_pool_map_buffer(struct io_buffer_pool *pool,
					    void *orig_buffer, size_t size,
					    int prot, unsigned long attrs)
{
	struct io_buffer_slot *slot = NULL, *tmp;
	struct io_buffer_class *class = NULL;
	struct list_head *cache;
	dma_addr_t iova = DMA_MAPPING_ERROR;
	unsigned long flags;
	int i;

	if (!pool)
		return iova;

	for (i = 0; i < num_classes; i++) {
		class = pool->classes + i;
		if (size <= class->buffer_size)
			break;
	}

	if (i == num_classes)
		return iova;

	spin_lock_irqsave(&class->lock, flags);

	cache = io_buffer_class_get_cache(class, prot);
	if (!list_empty(cache)) {
		list_for_each_entry(tmp, cache, list) {
			if (tmp->prot == prot) {
				slot = tmp;
				list_del(&slot->list);
				break;
			}
		}
	}

	if (slot == NULL) {
		if (list_empty(&class->empty_slots))
			goto unlock;

		slot = list_first_entry(&class->empty_slots,
					struct io_buffer_slot, list);

		if (!io_buffer_pool_fill_slot(pool, class, slot, prot))
			goto unlock;

		list_del(&slot->list);
		iova = io_buffer_slot_to_iova(slot, class);
	}

	iova = io_buffer_slot_to_iova(slot, class);
	slot->orig_buffer = orig_buffer;

unlock:
	spin_unlock_irqrestore(&class->lock, flags);
	return iova;
}

dma_addr_t io_buffer_pool_map_page(struct io_buffer_pool *pool,
				   struct page *page, unsigned long offset,
				   size_t size, int prot, unsigned long attrs)
{
	dma_addr_t iova = io_buffer_pool_map_buffer(pool, page, offset + size,
						    prot, attrs);
	return iova != DMA_MAPPING_ERROR ? iova + offset : iova;
}

int io_buffer_pool_map_sg(struct io_buffer_pool *pool, struct device *dev,
			  struct scatterlist *sg, int nents, int prot,
			  unsigned long attrs)
{
	struct scatterlist *s;
	unsigned int size = 0;
	dma_addr_t iova;
	int i;

	for_each_sg(sg, s, nents, i) {
		size += s->length;
	}

	iova = io_buffer_pool_map_buffer(pool, sg, size, prot, attrs);
	if (iova == DMA_MAPPING_ERROR)
		return 0;

	i = 0;
	while (size > 0) {
		unsigned int seg_size = min(size, dma_get_max_seg_size(dev));

		sg_dma_len(sg) = seg_size;
		sg_dma_address(sg) = iova;

		sg = sg_next(sg);
		size -= seg_size;
		iova += seg_size;
		i++;
	}

	if (sg) {
		sg_dma_address(sg) = DMA_MAPPING_ERROR;
		sg_dma_len(sg) = 0;
	}

	return i;
}

static bool io_buffer_needs_sync(enum dma_data_direction dir,
				 enum dma_sync_target sync_target)
{
	return dir == DMA_BIDIRECTIONAL ||
	       (dir == DMA_TO_DEVICE && sync_target == SYNC_FOR_DEVICE) ||
	       (dir == DMA_FROM_DEVICE && sync_target == SYNC_FOR_CPU);
}

static void io_buffer_pool_do_sync(struct io_buffer_pool *pool,
				   struct io_buffer_class *class,
				   struct io_buffer_slot *slot,
				   size_t bounce_offset, struct page *orig,
				   size_t orig_offset, size_t size,
				   enum dma_data_direction dir,
				   enum dma_sync_target sync_target)
{
	bool needs_buffer_sync = io_buffer_needs_sync(dir, sync_target);
	char *orig_lowmem_ptr;
	bool dma_is_coherent = slot->prot & IOMMU_CACHE;

	if (dma_is_coherent && !needs_buffer_sync)
		return;

	orig_lowmem_ptr = PageHighMem(orig) ? NULL : page_to_virt(orig);

	while (size) {
		size_t copy_len, bounce_page_offset;
		struct page *bounce_page;

		bounce_page = slot->bounce_buffer[bounce_offset / PAGE_SIZE];
		bounce_page_offset = bounce_offset % PAGE_SIZE;

		copy_len = size;
		if (copy_len + bounce_page_offset > PAGE_SIZE) {
			size_t new_copy_len = PAGE_SIZE - bounce_page_offset;
			size_t page_idx = bounce_offset / PAGE_SIZE;
			int consecutive_pages = 1;

			while (++page_idx < class->buffer_size / PAGE_SIZE &&
			       new_copy_len < copy_len) {
				if (nth_page(bounce_page, consecutive_pages) !=
				    slot->bounce_buffer[page_idx])
					break;
				consecutive_pages++;
				new_copy_len =
					min(copy_len, new_copy_len + PAGE_SIZE);
			}
			copy_len = new_copy_len;
		}

		if (!dma_is_coherent && sync_target == SYNC_FOR_CPU) {
			phys_addr_t paddr = page_to_phys(bounce_page);

			arch_sync_dma_for_cpu(paddr + bounce_page_offset,
					      copy_len, dir);
		}

		if (needs_buffer_sync) {
			char *bounce_ptr =
				page_to_virt(bounce_page) + bounce_page_offset;

			if (!orig_lowmem_ptr) {
				size_t remaining = copy_len;
				size_t offset = orig_offset % PAGE_SIZE;
				unsigned long flags;
				size_t orig_page_idx = orig_offset / PAGE_SIZE;

				while (remaining) {
					char *orig_ptr;
					size_t sz = min(remaining,
							PAGE_SIZE - offset);

					local_irq_save(flags);
					orig_ptr = kmap_atomic(
						nth_page(orig, orig_page_idx));
					if (sync_target == SYNC_FOR_CPU) {
						memcpy(orig_ptr + offset,
						       bounce_ptr, sz);
					} else {
						memcpy(bounce_ptr,
						       orig_ptr + offset, sz);
					}
					kunmap_atomic(orig_ptr);
					local_irq_restore(flags);

					remaining -= sz;
					orig_page_idx += 1;
					bounce_ptr += sz;
					offset = 0;
				}
			} else if (sync_target == SYNC_FOR_CPU) {
				memcpy(orig_lowmem_ptr + orig_offset,
				       bounce_ptr, copy_len);
			} else {
				memcpy(bounce_ptr,
				       orig_lowmem_ptr + orig_offset, copy_len);
			}
		}

		if (!dma_is_coherent && sync_target == SYNC_FOR_DEVICE) {
			phys_addr_t paddr = page_to_phys(bounce_page);

			arch_sync_dma_for_device(paddr + bounce_page_offset,
						 copy_len, dir);
		}

		bounce_offset += copy_len;
		orig_offset += copy_len;
		size -= copy_len;
	}
}

bool io_buffer_pool_sync_single(struct io_buffer_pool *pool,
				dma_addr_t dma_handle, size_t size,
				enum dma_data_direction dir,
				enum dma_sync_target sync_target)
{
	struct io_buffer_slot *slot;
	struct io_buffer_class *class;
	size_t offset;

	if (!pool ||
	    !io_buffer_pool_find_buffer(pool, dma_handle, &class, &slot))
		return false;

	offset = dma_handle - io_buffer_slot_to_iova(slot, class);
	io_buffer_pool_do_sync(pool, class, slot, offset, slot->orig_buffer,
			       offset, size, dir, sync_target);

	return true;
}

bool io_buffer_pool_sync_sg(struct io_buffer_pool *pool,
			    struct scatterlist *sgl, int nelems,
			    enum dma_data_direction dir,
			    enum dma_sync_target sync_target)
{
	struct io_buffer_slot *slot;
	struct io_buffer_class *class;
	struct scatterlist *iter;
	size_t bounce_offset;
	int i;

	if (!pool || !io_buffer_pool_find_buffer(pool, sg_dma_address(sgl),
						 &class, &slot))
		return false;

	// In the non io-buffer-pool case, iommu_dma_map_sg syncs before setting
	// up the new mapping's dma address. This check handles false positives
	// in find_buffer caused by sgl being reused for a non io-buffer-pool
	// case after being used with the io-buffer-pool.
	if (slot->orig_buffer != sgl)
		return false;

	bounce_offset = 0;
	for_each_sg(sgl, iter, nelems, i) {
		io_buffer_pool_do_sync(pool, class, slot, bounce_offset,
				       sg_page(iter), iter->offset,
				       iter->length, dir, sync_target);
		bounce_offset += iter->length;
	}

	return true;
}
