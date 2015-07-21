/*
 * Hardware Compressed RAM block device
 * Copyright (C) 2015 Google Inc.
 *
 * Sonny Rao <sonnyrao@chromium.org>
 *
 */

#ifdef CONFIG_HWZRAM_DEBUG
#define DEBUG
#endif

#include <asm/page.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/idr.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/highmem.h>
#include <linux/kernel.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/of.h>
#include <linux/pci.h>
#include <linux/platform_device.h>
#include <linux/sched.h>
#include <linux/spinlock.h>
#include <linux/timer.h>
#include <asm/atomic.h>
#include <asm/cacheflush.h>
#include <asm/irqflags.h>
#include <asm/page.h>
#include "hwzram_impl.h"


/* global ID number for zram devices */
static DEFINE_IDA(hwzram_ida);

/* list of all unclaimed hwzram devices */
static LIST_HEAD(hwzram_list);
static DEFINE_SPINLOCK(hwzram_list_lock);

static bool hwzram_force_non_coherent = false;
static bool hwzram_force_4B_reg_access = true;
static bool hwzram_force_timer = false;

/*
 * TODO:
 *
 * use Decompression Interrupts
 * use Decompression result write
 * support hash option
 * support client specified buffers or sizes
 * handle errors properly
 */

static bool inline hwzram_non_coherent(struct hwzram_impl *hwz)
{
	if (hwzram_force_non_coherent ||
	    hwz->need_cache_flush ||
	    hwz->need_cache_invalidate)
		return true;
	return false;
}

/* !!! hack allocator for now TODO(sonnyrao) fix this */
static dma_addr_t hwzram_alloc_size(struct hwzram_impl *hwz, uint16_t size,
				    gfp_t gfp_flags)
{
	unsigned int index = ffs(size) - 1 - ZRAM_MIN_SIZE_SHIFT;
	struct kmem_cache *cache = hwz->allocator.size_allocator[index];
	void *virt;

	pr_devel("[%s] %s %s size %u (idx %u) cache %p\n", current->comm,
		 hwz->name, __func__, size, index, cache);

	virt = kmem_cache_alloc(cache, gfp_flags);
	if (virt) {
		atomic64_inc(&hwz->allocator.size_count[index]);
		if (hwzram_non_coherent(hwz)) {
			dma_addr_t daddr = dma_map_single(hwz->dev,
							  virt,
							  size,
							  DMA_FROM_DEVICE);
			if (dma_mapping_error(hwz->dev, daddr)) {
				pr_err("%s: error dma mapping %p\n",
				       hwz->name, virt);
				kmem_cache_free(cache, virt);
				return 0;
			}
			return daddr;
		} else {
			return virt_to_phys(virt);
		}
	} else {
		pr_devel("[%s] %s %s size %u failed\n", current->comm,
			 __func__, hwz->name, size);
	}

	return 0;
}

void hwzram_impl_free_buffers(struct hwzram_impl *hwz, phys_addr_t *bufs,
			      unsigned int num_bufs)
{
	int i;
	phys_addr_t addr;
	uint16_t size;
	int index;
	struct kmem_cache *cache;

	for (i = 0; i < num_bufs; i++) {
		addr = bufs[i];
		if (!addr)
			continue;
		size = ENCODED_ADDR_TO_SIZE(addr);
		addr = ENCODED_ADDR_TO_PHYS(addr);
		BUG_ON(!size);
		index = ffs(size) - 1 - ZRAM_MIN_SIZE_SHIFT;
		cache = hwz->allocator.size_allocator[index];

		pr_devel("%s: freeing encoded %pa size %u addr %pa "
			" cache %p\n",
			__func__, &bufs[i], size, &addr, cache);


		kmem_cache_free(cache, phys_to_virt(addr));
		atomic64_dec(&hwz->allocator.size_count[index]);
	}
}

/* TODO(sonnyrao) when using non-hacky allocator need to count fragmentation */
uint64_t hwzram_impl_get_total_used(struct hwzram_impl *hwz)
{
	int i;
	uint64_t tmp, total = 0;
	for (i = 0; i < ZRAM_NUM_OF_POSSIBLE_SIZES; i++) {
		tmp = atomic64_read(&hwz->allocator.size_count[i]);
		pr_devel("%s: size(%u) count 0x%llx total 0x%llx\n",
			 __func__,
			 (1 << (i + ZRAM_MIN_SIZE_SHIFT)),
			 tmp,
			 (tmp << (i + ZRAM_MIN_SIZE_SHIFT)));
		total += tmp << (i + ZRAM_MIN_SIZE_SHIFT);
	}
	pr_devel("%s: returning 0x%llx\n", __func__, total);
	return total;
}

static void hwzram_allocator_destroy(struct hwzram_impl_allocator *allocator)
{
	int j;
	for (j = 0 ; j < ZRAM_NUM_OF_POSSIBLE_SIZES; j++)
		if (allocator->size_allocator[j])
			kmem_cache_destroy(allocator->size_allocator[j]);
}

static int hwzram_allocator_init(struct hwzram_impl_allocator *allocator,
				 unsigned int id)
{
	int i;

	memset(allocator, 0, sizeof(*allocator));
	/* one slab for each possible size 64 through 4096 */
	for (i = 0; i < ZRAM_NUM_OF_POSSIBLE_SIZES; i++) {
		char name[32];
		unsigned int size = 1 << (i + ZRAM_MIN_SIZE_SHIFT);
		snprintf(name, 32, "hwzram-%u-size-%u", id, size);
		allocator->size_allocator[i] = kmem_cache_create(name,
								 size, size,
							      SLAB_CACHE_DMA |
							      SLAB_HWCACHE_ALIGN,
							      NULL);
		if (!allocator->size_allocator[i]) {
			pr_err("unable to create alloctor for size %u\n", size);
			hwzram_allocator_destroy(allocator);

			return -1;

		}
		atomic64_set(&allocator->size_count[i], 0);
		pr_devel("created slab %s at %p\n", name, allocator->size_allocator[i]);
	}

	return 0;
}

static void hwzram_write_register(struct hwzram_impl *hwz, unsigned int offset,
				  uint64_t val)
{
	if (!hwz->full_width_reg_access) {
		volatile uint32_t *lo = (uint32_t *)&hwz->regs[offset];
		volatile uint32_t *hi = (uint32_t *)&hwz->regs[offset +
						     sizeof(uint32_t)];
		writel(val >> 32ULL, hi);
		writel(val & 0xFFFFFFFFULL, lo);
	} else {
#if defined(writeq)
		volatile uint64_t *reg = (uint64_t*)&hwz->regs[offset];
		writeq(val, reg);
#endif
	}
}

static uint64_t hwzram_read_register(struct hwzram_impl *hwz,
				     unsigned int offset)
{
	uint64_t ret;

	if (!hwz->full_width_reg_access) {
		volatile uint32_t *lo = (uint32_t*)(hwz->regs + offset);
		volatile uint32_t *hi = (uint32_t*)(hwz->regs + offset +
					   sizeof(uint32_t));
		ret = (uint64_t)readl(hi) << 32ULL;
		ret |= (uint64_t)readl(lo);
	} else {
#if defined(readq)
		ret = readq(hwz->regs + offset);
#endif
	}

	return ret;
}

static void hwzram_impl_dump_regs(struct hwzram_impl *hwz)
{
	unsigned int offset = 0;
	pr_info("%s: dump_regs: global\n", hwz->name);
	for (offset = ZRAM_HWID; offset <= ZRAM_ERR_MSK; offset += 8)
		pr_info("%s: 0x%03X: 0x%016llX\n", hwz->name, offset,
			hwzram_read_register(hwz, offset));

	pr_info("%s: dump_regs: compression\n", hwz->name);
	for (offset = ZRAM_CDESC_LOC; offset <= ZRAM_CINTERP_CTRL; offset += 8)
		pr_info("%s: 0x%03X: 0x%016llX\n", hwz->name, offset,
			hwzram_read_register(hwz, offset));

	pr_info("%s: dump_regs: vendor\n", hwz->name);
	for (offset = ZRAM_BUSCFG; offset <= 0x118; offset += 8)
		pr_info("%s: 0x%03X: 0x%016llX\n", hwz->name, offset,
			hwzram_read_register(hwz, offset));

}

static void update_complete_index(struct hwzram_impl *hwz);

static void hwzram_impl_rearm_timer(struct hwzram_impl *hwz)
{
	if (hwz->need_timer) {
		pr_devel("%s: %s: timer expires 0x%lx mod to 0x%lx\n",
			 hwz->name, __func__, hwz->timer.expires,
			 jiffies + HWZRAM_TIMER_DELAY);
		if (timer_pending(&hwz->timer)) {
			pr_devel("%s %s pending\n", hwz->name, __func__);
			mod_timer(&hwz->timer, jiffies + HWZRAM_TIMER_DELAY);
		} else {
			hwz->timer.expires = jiffies + HWZRAM_TIMER_DELAY;
			add_timer(&hwz->timer);
		}
	}
}

static void abort_incomplete_descriptors(struct hwzram_impl *hwz)
{
	uint16_t new_complete_index = hwzram_read_register(hwz,
							   ZRAM_CDESC_CTRL) &
		ZRAM_CDESC_CTRL_COMPLETE_IDX_MASK;
	int i;

	uint16_t masked_write_index = hwz->write_index & hwz->fifo_index_mask;
	new_complete_index &= hwz->fifo_index_mask;

	for (i = new_complete_index; i != masked_write_index;
	     i = (i + 1) & hwz->fifo_index_mask) {
		struct hwzram_impl_completion *cmpl = hwz->completions[i];
		if (cmpl) {
			cmpl->status = HWZRAM_ERROR_HALTED;
			cmpl->callback(cmpl);
			hwz->completions[i] = NULL;
		}
	}
}

static void hwzram_impl_timer_fn(unsigned long data)
{
	struct hwzram_impl *hwz = (void *)data;
	unsigned int compr, decompr, error;
	unsigned long flags;
	u64 intrp_sts = hwzram_read_register(hwz, ZRAM_INTRP_STS);

	pr_devel("%s: (%s) intrp_sts 0x%llx\n", hwz->name, __func__,
		(unsigned long long)intrp_sts);

	compr   = ZRAM_INTRP_STS_COMPR(intrp_sts);
	decompr = ZRAM_INTRP_STS_DECOMPR(intrp_sts);
	error   = ZRAM_INTRP_STS_ERROR(intrp_sts);

	/* !!! if error handle errors */
	if (error) {
		pr_err("%s: error interrupt was active\n", hwz->name);
		hwzram_impl_dump_regs(hwz);
		return;
	}

	spin_lock_irqsave(&hwz->fifo_lock, flags);
	error = hwzram_read_register(hwz, ZRAM_ERR_COND);
	if (error) {
		pr_err("%s: error condition interrupt non-zero 0x%llx\n",
		       hwz->name, (u64)error);
		hwzram_impl_dump_regs(hwz);
		abort_incomplete_descriptors(hwz);
		spin_unlock_irqrestore(&hwz->fifo_lock, flags);
		return;
	}

	/* always update index, we can race with interrupt clearing */
	update_complete_index(hwz);

	if (compr) {
		hwzram_write_register(hwz, ZRAM_INTRP_STS,
				      1 << ZRAM_INTRP_STS_COMPR_SHIFT);
	}

	if ((hwz->need_timer) && (hwz->write_index != hwz->complete_index))
		hwzram_impl_rearm_timer(hwz);

	spin_unlock_irqrestore(&hwz->fifo_lock, flags);
}

static irqreturn_t hwzram_impl_irq(int irq, void *data)
{
	pr_devel("%s irq %d\n", __func__, irq);
	hwzram_impl_timer_fn((unsigned long)data);
	return IRQ_HANDLED;
}

/* wait up to a millisecond for reset */
#define HWZRAM_RESET_WAIT_TIME 10
#define HWZRAM_MAX_RESET_WAIT 100

static int hwzram_reset(struct hwzram_impl *hwz)
{
	uint64_t tmp = (uint64_t)-1ULL;
	unsigned int count = 0;

	hwzram_write_register(hwz, ZRAM_GCTRL, tmp);
	while (count < HWZRAM_MAX_RESET_WAIT &&
	       hwzram_read_register(hwz, ZRAM_GCTRL)) {
		usleep_range(HWZRAM_RESET_WAIT_TIME,
			     HWZRAM_RESET_WAIT_TIME * 2);
		count++;
	}

	if (count == HWZRAM_MAX_RESET_WAIT) {
		pr_warn("%s: timeout waiting for reset\n",
			hwz->name);
		return 1;
	}

	return 0;
}

static void hwzram_platform_init(struct hwzram_impl *hwz,
				 unsigned int vendor, unsigned int device)
{
	if ((vendor == ZRAM_VENDOR_ID_GOOGLE) &&
	    (device == 0)) {
		/* needed for FPGA bringup */
		hwzram_write_register(hwz, ZRAM_BUSCFG2, 0x0000000033003000LL);
		hwzram_write_register(hwz, ZRAM_BUSCFG, 0x0030030030030000LL);
		hwzram_write_register(hwz, ZRAM_PROT, 0);
		hwzram_write_register(hwz, 0x118, 0x188LL);
	}

}

static void hwzram_compr_fifo_init(struct hwzram_impl *hwz)
{
	uint64_t data = ffs(hwz->fifo_size) - 1;

	if (!hwz->fifo_fixed) {
		if (hwz->fifo_dma_addr) {
			data |= (uint64_t)hwz->fifo_dma_addr;
		} else {
			data |= (uint64_t)virt_to_phys(hwz->fifo);
		}
	}

	hwzram_write_register(hwz, ZRAM_CDESC_LOC, data);

	data = 1ULL << ZRAM_CDESC_CTRL_COMPRESS_ENABLE_SHIFT;
	hwzram_write_register(hwz, ZRAM_CDESC_CTRL, data);
}

struct hwzram_impl *hwzram_get_impl(void)
{
	unsigned long flags;
	struct hwzram_impl *hwz = NULL;

	spin_lock_irqsave(&hwzram_list_lock, flags);
	if (!list_empty(&hwzram_list)) {
		hwz = container_of(hwzram_list.next, struct hwzram_impl,
				   hwzram_list);
		list_del(hwzram_list.next);
		pr_devel("%s: found impl %s\n", __func__, hwz->name);
	} else {
		pr_devel("%s: no hwzram_impl found\n", __func__);
	}
	spin_unlock_irqrestore(&hwzram_list_lock, flags);

	return hwz;
}

void hwzram_return_impl(struct hwzram_impl *hwz)
{
	unsigned long flags;

	spin_lock_irqsave(&hwzram_list_lock, flags);
	list_add_tail(&hwz->hwzram_list, &hwzram_list);
	spin_unlock_irqrestore(&hwzram_list_lock, flags);
}

/* initialize hardware zram block */
struct hwzram_impl *hwzram_impl_init(struct device *dev, uint16_t fifo_size,
				     phys_addr_t regs, int irq)
{
	struct hwzram_impl *hwz;
	int ret, i;
	uint64_t hwid, hwfeatures, hwfeatures2;
	unsigned int desc_size;

	/* verify fifo_size is a power of two and less than 32k */
	if (!fifo_size ||
	    ffs(fifo_size) != fls(fifo_size) ||
	    (fifo_size > HWZRAM_MAX_FIFO_SIZE)) {
		pr_err("invalid fifo size %u\n", fifo_size);
		return ERR_PTR(-EINVAL);
	}

	hwz = devm_kzalloc(dev, sizeof(*hwz), GFP_KERNEL);
	if (!hwz) {
		pr_err("unable to allocate hwzram_impl object\n");
		return ERR_PTR(-ENOMEM);
	}
	hwz->dev = dev;
	hwz->fifo_size = fifo_size;
	hwz->fifo_index_mask = fifo_size - 1;
	hwz->fifo_color_mask = (fifo_size << 1) - 1;
	hwz->write_index = hwz->complete_index = 0;

	hwz->completions = devm_kzalloc(dev,
					fifo_size *
					sizeof(struct hwzram_impl_completion*),
					GFP_KERNEL);
	if (!hwz->completions) {
		pr_err("unable to allocate completions array\n");
		devm_kfree(dev, hwz);
		return ERR_PTR(-ENOMEM);
	}

	hwz->id = ida_simple_get(&hwzram_ida, 0, 0, GFP_KERNEL);
	if (hwz->id < 0) {
		pr_err("unable to get id\n");
		ret = -ENOMEM;
		goto out_free_completions;
	}

	snprintf(hwz->name, HWZRAM_IMPL_MAX_NAME, "hwzram%u", hwz->id);
	pr_devel("%s: probing zram device\n", hwz->name);

	INIT_LIST_HEAD(&hwz->hwzram_list);
	spin_lock(&hwzram_list_lock);
	list_add_tail(&hwz->hwzram_list, &hwzram_list);
	spin_unlock(&hwzram_list_lock);

	hwz->regs = devm_ioremap(hwz->dev, regs, HWZRAM_REGS_SIZE);
	if (!hwz->regs) {
		pr_err("%s: ioremap failed\n", hwz->name);
		ret = -EINVAL;
		goto out_free_id;
	}

	hwid = hwzram_read_register(hwz, ZRAM_HWID);
	hwfeatures = hwzram_read_register(hwz, ZRAM_HWFEATURES);
	hwfeatures2 = hwzram_read_register(hwz, ZRAM_HWFEATURES2);

	if (ZRAM_FEATURES2_FIFOS(hwfeatures2) < 1) {
		pr_err("unexpected zram device with 0 fifos\n");
		ret = -ENODEV;
		goto out_unmap_regs;
	}

	if (ZRAM_FEATURES2_FIFOS(hwfeatures2) > 1)
		pr_warn("Multiple fifos found, currently unsupported\n");

	hwz->descriptor_type = ZRAM_FEATURES2_DESC_TYPE(hwfeatures2);
	hwz->fifo_fixed = ZRAM_FEATURES2_DESC_FIXED(hwfeatures2);
	hwz->max_buffer_count = ZRAM_FEATURES2_BUF_MAX(hwfeatures2);
	hwz->need_cache_flush = ZRAM_FEATURES2_RD_COHERENT(hwfeatures2);
	hwz->need_cache_invalidate = ZRAM_FEATURES2_WR_COHERENT(hwfeatures2);
	hwz->decompr_cmd_count = ZRAM_FEATURES2_DECOMPR_CMDS(hwfeatures2);

	pr_info("%s: desc_type %u fifo_fixed %u max_bufs %u non-coherent %u "
		" decompress commmand sets %u\n",
		hwz->name, hwz->descriptor_type, hwz->fifo_fixed,
		hwz->max_buffer_count, hwzram_non_coherent(hwz),
		hwz->decompr_cmd_count);

	if (hwz->descriptor_type)
		hwz->descriptor_size = sizeof(struct compr_desc_1);
	else
		hwz->descriptor_size = sizeof(struct compr_desc_0);
	desc_size = hwz->descriptor_size;

	if ((ZRAM_HWID_VENDOR(hwid) != ZRAM_VENDOR_ID_GOOGLE) ||
	    hwzram_force_4B_reg_access) {
		pr_info("%s: using 4B register accesses\n", hwz->name);
		hwz->full_width_reg_access = false;
	} else {
		pr_info("%s: using 8B register accesses\n", hwz->name);
		hwz->full_width_reg_access = true;
	}

	if (!hwz->max_buffer_count) {
		pr_err("%s: max buffer count is 0!\n", hwz->name);
		ret = -ENODEV;
		goto out_unmap_regs;
	}

	if (!hwz->decompr_cmd_count) {
		pr_err("%s: error: no decompression engines found!\n",
		       hwz->name);
		ret = -ENODEV;
		goto out_unmap_regs;
	}

	hwz->decompr_locks = devm_kzalloc(hwz->dev,
					  sizeof(spinlock_t) *
					  hwz->decompr_cmd_count,
					  GFP_KERNEL);
	if (!hwz->decompr_locks) {
		pr_err("%s unable to allocate memory for decompression\n",
			hwz->name);
		ret = -ENOMEM;
		goto out_unmap_regs;
	}

	for (i = 0; i < hwz->decompr_cmd_count; i++)
		spin_lock_init(hwz->decompr_locks + i);

	/*
	 * driver allocates fifo in regular memory - dma non-coherent case
	 * if we must do flushes or invalidates we need to use the
	 * dma api to get mappings
	 */
	if (!hwz->fifo_fixed &&
	    (hwzram_non_coherent(hwz))) {
		init_dma_attrs(&hwz->fifo_dma_attrs);
		dma_set_attr(DMA_ATTR_WRITE_COMBINE, &hwz->fifo_dma_attrs);

		hwz->fifo = dma_alloc_attrs(hwz->dev, fifo_size * desc_size,
					    &hwz->fifo_dma_addr, GFP_KERNEL,
					    &hwz->fifo_dma_attrs);
		if (!hwz->fifo) {
			pr_err("%s unable to alloc dma fifo\n", hwz->name);
			ret = -ENOMEM;
			goto out_free_mem;
		}
		pr_info("%s: fifo_dma_addr = %pad fifo = %p\n",
			 hwz->name, &hwz->fifo_dma_addr, hwz->fifo);
	}

	/* driver allocates fifo in regular memory - dma coherent case */
	if (!hwz->fifo_fixed && !hwzram_non_coherent(hwz)) {
		hwz->fifo_alloc = devm_kzalloc(hwz->dev,
					       fifo_size * (desc_size + 1),
					       GFP_KERNEL | GFP_DMA);
		if (!hwz->fifo_alloc) {
			pr_err("%s: unable to allocate fifo\n", hwz->name);
			ret = -ENOMEM;
			goto out_free_mem;
		}

		hwz->fifo = PTR_ALIGN(hwz->fifo_alloc, desc_size);
		{
			phys_addr_t pfifo = virt_to_phys(hwz->fifo);
			pr_info("%s: fifo is %p phys %pap\n", hwz->name,
				hwz->fifo, &pfifo);
		}

	}

	/* driver maps in fixed fifo */
	if (hwz->fifo_fixed) {
		phys_addr_t fifo_addr = hwzram_read_register(hwz,
							     ZRAM_CDESC_LOC);
		fifo_addr &= ZRAM_CDESC_LOC_BASE_MASK;
		pr_info("%s: using fixed fifo at %pap\n", hwz->name,
			&fifo_addr);
		/* TODO(sonnyrao) look at using ioremap_wc() for better performance */
		hwz->fifo = devm_ioremap(hwz->dev, fifo_addr,
					 fifo_size * desc_size);
		if (!hwz->fifo) {
			pr_err("%s: unable to map HW fifo\n", hwz->name);
			ret = -EIO;
			goto out_free_mem;

		}
	}

	if (irq) {
		hwz->irq = irq;
		ret = devm_request_irq(hwz->dev, irq, hwzram_impl_irq,
				       0, hwz->name, hwz);
		if (ret) {
			pr_err("%s: unable to request irq %u ret %d\n",
				hwz->name, irq, ret);
			ret = -EINVAL;
			goto out_free_mem;
		}
	}

	if (!irq || hwzram_force_timer) {
		pr_info("%s: no irq defined, falling back to timer\n",
			hwz->name);
		hwz->need_timer = true;
		setup_timer(&hwz->timer, hwzram_impl_timer_fn,
			    (unsigned long) hwz);
	}

	if (hwzram_allocator_init(&hwz->allocator, hwz->id))
		goto out_free_irq;

	spin_lock_init(&hwz->fifo_lock);

	mutex_init(&hwz->cached_bufs_lock);

	/* reset the block */
	hwzram_reset(hwz);

	hwzram_platform_init(hwz, ZRAM_HWID_VENDOR(hwid),
			     ZRAM_HWID_DEVICE(hwid));

	/* set up the fifo and enable */
	hwzram_compr_fifo_init(hwz);

	/* enable all the interrupts */
	hwzram_write_register(hwz, ZRAM_INTRP_MASK, 0ULL);

	return hwz;

out_free_irq:
	if (hwz->irq)
		devm_free_irq(hwz->dev, hwz->irq, hwz);

out_free_mem:
	if (hwz->fifo_dma_addr) {
		dma_free_attrs(hwz->dev, hwz->fifo_size * desc_size,
			       hwz->fifo, hwz->fifo_dma_addr,
			       &hwz->fifo_dma_attrs);
	}
	if (hwz->fifo_alloc)
		devm_kfree(hwz->dev, hwz->fifo_alloc);
	if (hwz->fifo_fixed)
		devm_iounmap(hwz->dev, hwz->fifo);

	if (hwz->decompr_locks)
		devm_kfree(hwz->dev, hwz->decompr_locks);

out_unmap_regs:
	devm_iounmap(hwz->dev, hwz->regs);

out_free_id:
	ida_simple_remove(&hwzram_ida, hwz->id);

out_free_completions:
	devm_kfree(dev, hwz->completions);

	return ERR_PTR(ret);
}

void hwzram_impl_destroy(struct hwzram_impl *hwz)
{
	if (hwz->need_timer && timer_pending(&hwz->timer))
		del_timer_sync(&hwz->timer);

	hwzram_allocator_destroy(&hwz->allocator);
	if (hwz->irq)
		devm_free_irq(hwz->dev, hwz->irq, hwz);

	if (hwz->fifo_alloc)
		devm_kfree(hwz->dev, hwz->fifo_alloc);
	else if (hwz->fifo_dma_addr) {
		unsigned int desc_size = sizeof(struct compr_desc_0);
		if (hwz->descriptor_type)
			desc_size = sizeof(struct compr_desc_1);
		dma_free_attrs(hwz->dev, hwz->fifo_size * desc_size,
			       hwz->fifo, hwz->fifo_dma_addr,
			       &hwz->fifo_dma_attrs);
	}
	if (hwz->fifo_fixed)
		devm_iounmap(hwz->dev, hwz->fifo);
	devm_iounmap(hwz->dev, hwz->regs);
	ida_simple_remove(&hwzram_ida, hwz->id);
	devm_kfree(hwz->dev, hwz->completions);
	devm_kfree(hwz->dev, hwz);
}

static void refill_cached_bufs(struct hwzram_impl *hwz, phys_addr_t *bufs)
{
	int i;
	uint16_t size;
	phys_addr_t addr;

	/* !!! hack for now, 128 to 4096 */
	for (i = 0; i < ZRAM_NUM_OF_FREE_BLOCKS; i++) {
		if (bufs[i])
			continue;

		size = 1 << (i + ZRAM_MIN_SIZE_SHIFT + 1);
		addr = hwzram_alloc_size(hwz, size, GFP_KERNEL);
		if (addr) {
			bufs[i] = PHYS_ADDR_TO_ENCODED(addr, size);
		} else {
			/* try harder, one size lower */
			size = size >> 1;
			pr_devel("%s: trying harder (%u)\n", __func__ ,size);
			if (size >= 64) {
				addr = hwzram_alloc_size(hwz, size, GFP_KERNEL );
				if (addr)
					bufs[i] = PHYS_ADDR_TO_ENCODED(addr, size);
			}
		}

	}
}


/* maps and flushes page for DMA, returns dma address via src_out */
static int hwzram_cache_flush_src(struct hwzram_impl *hwz,
				  struct page *src_page,
				  dma_addr_t *src_out)
{
	dma_addr_t src = page_to_phys(src_page);

	if (hwz->need_cache_flush || hwzram_force_non_coherent) {
		phys_addr_t old_src = src;
		src = phys_to_dma(hwz->dev, src);
		pr_devel("%s: %s xlate phys %pap to dma %pad\n",
			hwz->name, __func__, &old_src,
			&src);

		src = dma_map_page(hwz->dev, src_page, 0,
				   UNCOMPRESSED_BLOCK_SIZE,
				   DMA_TO_DEVICE);
		if (dma_mapping_error(hwz->dev, src)) {
			pr_err("%s: dma_map_page failed on %pad\n",
			       hwz->name, &old_src);
			return -ENOMEM;
		}
		pr_devel("%s: %s dma_map_page returned %pad\n",
			hwz->name, __func__, &src);
		dma_sync_single_for_device(hwz->dev,
					   src,
					   UNCOMPRESSED_BLOCK_SIZE,
					   DMA_TO_DEVICE);
	}

	*src_out = src;
	return 0;
}

static int setup_desc_1(struct hwzram_impl *hwz, dma_addr_t src,
			struct compr_desc_1 *desc, phys_addr_t *bufs)
{
	int i, empty_dest_bufs = 0;

	desc->u2.src_addr = src >> UNCOMPRESSED_BLOCK_SIZE_LOG2;

	/* for now always interrupt */
	desc->u2.status.interrupt_request = 1;

	/* mark it as pend for hardware */
	desc->u2.status.status = HWZRAM_PEND;

	for (i = 0; i < ZRAM_NUM_OF_FREE_BLOCKS; i++) {
		if (!desc->dst_addr[i]) {
			if (bufs[i]) {
				desc->dst_addr[i] = bufs[i] >>
					(ZRAM_MIN_SIZE_SHIFT - 1);
				bufs[i] = 0;
			} else
				empty_dest_bufs++;

		}
	}

	if (empty_dest_bufs == ZRAM_NUM_OF_FREE_BLOCKS)
		return -ENOMEM;

	return 0;
}

static int setup_desc_0(struct hwzram_impl *hwz, dma_addr_t src,
			struct compr_desc_0 *desc, phys_addr_t *bufs)
{
	int i, empty_dest_bufs = 0;

	pr_devel("%s: %s: desc = %p src = %pad\n",
		 hwz->name, __func__, desc, &src);

	desc->u1.src_addr = src;
	desc->u1.s1.intr_request = 1;

	/* mark it as pend for hardware */
	desc->u1.s1.status = HWZRAM_PEND;

	/* !!! hack for now, 128 to 4096 */
	for (i = 0; i < ZRAM_NUM_OF_FREE_BLOCKS; i++) {
		if (!desc->dst_addr[i]) {
			if (bufs[i]) {
				desc->dst_addr[i] = bufs[i];
				bufs[i] = 0;
			} else
				empty_dest_bufs++;
		}
	}

	if (empty_dest_bufs == ZRAM_NUM_OF_FREE_BLOCKS)
		return -ENOMEM;

	return 0;
}

static void convert_desc1(struct compr_desc_0 *dest,
			  struct compr_desc_1 *src,
			  dma_addr_t src_copy)
{
	int i;

	dest->hash = src->u1.hash;
	dest->compr_len = src->u2.status.compressed_size;
	dest->buf_sel = src->u2.status.buf_sel;
	/*
	 * for type 1 descriptors the source gets clobbered
	 * so we have to use a copy from the completion struct
	 */
	dest->u1.src_addr = src_copy;
	dest->u1.s1.status = src->u2.status.status;
	dest->u1.s1.intr_request = src->u2.status.interrupt_request;


	for (i = 0 ; i < ZRAM_NUM_OF_FREE_BLOCKS; i++)
		dest->dst_addr[i] = src->dst_addr[i] << 5;
}

static int process_completed_descriptor(struct hwzram_impl *hwz,
					uint16_t fifo_index,
					struct hwzram_impl_completion *cmpl)
{
	struct compr_desc_0 *desc;
	struct compr_desc_1 *desc1 = NULL;
	struct compr_desc_0 tmp;

	if (!hwz->fifo_fixed &&
	    (hwz->need_cache_invalidate || hwzram_force_non_coherent)) {
		dma_addr_t daddr = hwz->fifo_dma_addr +
			(fifo_index *  hwz->descriptor_size);
		dma_sync_single_for_cpu(hwz->dev,
					daddr,
					hwz->descriptor_size,
					DMA_FROM_DEVICE);
	}

	/* we handle type 1 descriptors by converting to type 0 first */
	if (hwz->descriptor_type) {
		desc1 = hwz->fifo + (fifo_index * hwz->descriptor_size);
		convert_desc1(&tmp, desc1, cmpl->src_copy);
		desc = &tmp;
	} else {
		desc = hwz->fifo +
			(fifo_index * hwz->descriptor_size);
	}

	pr_devel("%s: desc 0x%x status 0x%x len %u src 0x%pap\n", hwz->name,
		 fifo_index, desc->u1.s1.status, desc->compr_len,
		 &desc->u1.src_addr);

	cmpl->status = desc->u1.s1.status;
	cmpl->compr_size = desc->compr_len;
	memset(cmpl->buffers, 0, sizeof(dma_addr_t) *
	       HWZRAM_MAX_BUFFERS_USED);

	if (hwzram_non_coherent(hwz)) {
		dma_addr_t src = desc->u1.src_addr &
			ZRAM_COMPR_DESC_0_SRC_MASK;

		dma_unmap_page(hwz->dev, src,
			       UNCOMPRESSED_BLOCK_SIZE,
			       DMA_TO_DEVICE);
	}

	switch (cmpl->status) {
	/* normal case, compression completed successfully or buffer copied */
	case HWZRAM_COPIED:
	case HWZRAM_COMPRESSED:
	{
		unsigned int buf_sel = 0;
		int i;

		buf_sel = desc->buf_sel;
		for (i = 0; i < hwz->max_buffer_count; i++) {
			unsigned int index = ffs(buf_sel);
			if (index) {
				dma_addr_t addr = desc->dst_addr[index - 1];
				uint16_t size = ENCODED_ADDR_TO_SIZE(addr);
				pr_devel("%s: desc 0x%x used buf %pad (%u)\n",
					hwz->name, fifo_index, &addr, size);

				if (hwzram_non_coherent(hwz)) {
					dma_addr_t daddr = ENCODED_ADDR_TO_PHYS(addr);
					addr = dma_to_phys(hwz->dev, daddr);
					dma_unmap_single(hwz->dev, daddr, size,
							 DMA_FROM_DEVICE);
					addr = PHYS_ADDR_TO_ENCODED(addr, size);
				}
				cmpl->buffers[i] = addr;

				/* clear the entry in the descriptor */
				desc->dst_addr[index - 1]  = 0;
				if (desc1)
					desc1->dst_addr[index -1] = 0;
				buf_sel = buf_sel & ~(1 << (index -1));
			}
		}
	}
	break;
	/* hardware read the page and found it was all zeros */
	case HWZRAM_ZERO:
	/* uncompressible page or wasn't enough space in dest buffers */
	case HWZRAM_ABORT:
		break;

	/* an error occurred, but hardware is still progressing */
	case HWZRAM_ERROR_CONTINUE:
		pr_err("%s: got error on descriptor 0x%x\n", hwz->name,
		       fifo_index);
		break;

	/* a fairly bad error occurred, need to reset the fifo */
	case HWZRAM_ERROR_HALTED:
		pr_err("%s: got fifo error on descriptor 0x%x\n",
		       hwz->name, fifo_index);
		break;

	/*
	 * this shouldn't normally happen -- hardware indicated completed but
	 * descriptor is still in PEND or IDLE.
	 */
	case HWZRAM_IDLE:
	case HWZRAM_PEND:
		pr_err("%s: descriptor 0x%x pend or idle 0x%x: ", hwz->name,
		       fifo_index, cmpl->status);
		{
			int i;
			uint32_t *p =  (uint32_t*)(hwz->fifo +
						  (fifo_index * hwz->descriptor_size));
			for (i = 0; i < (hwz->descriptor_size/sizeof(uint32_t)); i++) {
				pr_cont("%08X ", p[i]);
			}
			pr_cont("\n");
		}
		break;
	};

	/* do the callback */
	cmpl->callback(cmpl);

	/* set the descriptor back to IDLE */
	desc->u1.s1.status = HWZRAM_IDLE;
	if (desc1)
		desc1->u2.status.status = HWZRAM_IDLE;
	return 0;
}

static void process_completions(struct hwzram_impl *hwz, uint16_t start,
				uint16_t end)
{
	uint16_t i;

	pr_devel("%s process_completion from 0x%x to 0x%x\n", hwz->name,
		start, end);

	/* mask off color bits */
	start &= hwz->fifo_index_mask;
	end &= hwz->fifo_index_mask;

	for (i = start; i != end; i = ((i + 1) & hwz->fifo_index_mask)) {
		struct hwzram_impl_completion *cmpl = hwz->completions[i];
		process_completed_descriptor(hwz, i, cmpl);
		hwz->completions[i] = NULL;
	}
}

static void update_complete_index(struct hwzram_impl *hwz)
{
	uint16_t new_complete_index = hwzram_read_register(hwz,
							   ZRAM_CDESC_CTRL) &
		ZRAM_CDESC_CTRL_COMPLETE_IDX_MASK;

	if (new_complete_index != hwz->complete_index) {
		process_completions(hwz, hwz->complete_index, new_complete_index);
		hwz->complete_index = new_complete_index;
	}
}

static bool fifo_full(struct hwzram_impl *hwz, uint16_t new_write_index)
{
	uint16_t diff = (new_write_index - hwz->complete_index) &
		hwz->fifo_color_mask;

	if (diff >= hwz->fifo_size) {
		update_complete_index(hwz);
		diff = (new_write_index - hwz->complete_index) &
			hwz->fifo_color_mask;
		if (diff >= hwz->fifo_size)
			return true;
	}

	return false;
}

int hwzram_impl_compress_page(struct hwzram_impl *hwz, struct page *page,
	struct hwzram_impl_completion *completion)
{
	uint16_t new_write_index;
	unsigned long flags;
	int ret;
	unsigned int desc_size = hwz->descriptor_size;
	void *p;
	dma_addr_t dma_src;

	pr_devel("[%s] %s: starting desc 0x%x for page at 0x%llx\n",
		 current->comm, hwz->name, hwz->write_index,
		 (u64)page_to_phys(page));
	mutex_lock(&hwz->cached_bufs_lock);
	refill_cached_bufs(hwz, hwz->cached_bufs);

	spin_lock_irqsave(&hwz->fifo_lock, flags);

	new_write_index = (hwz->write_index + 1) &
		hwz->fifo_color_mask;

	if (fifo_full(hwz, new_write_index)) {
		pr_devel("%s: stalling new_write %u complete %u\n",
			 hwz->name, new_write_index,
			 hwz->complete_index);
		hwz->stats.fifo_full_stalls++;
		spin_unlock_irqrestore(&hwz->fifo_lock, flags);
		return -EBUSY;
	}

	p = hwz->fifo + (desc_size *
			 (hwz->write_index & hwz->fifo_index_mask));
	hwz->completions[hwz->write_index & hwz->fifo_index_mask] = completion;

	/* map source for dma and flush if needed */
	if (hwzram_cache_flush_src(hwz, page, &dma_src)) {
		spin_unlock_irqrestore(&hwz->fifo_lock, flags);
		mutex_unlock(&hwz->cached_bufs_lock);
		pr_err("%s: unable to map source buffer\n",
		       hwz->name);

		return -ENOMEM;
	}
	completion->src_copy = dma_src;

	if (!hwz->descriptor_type)
		ret = setup_desc_0(hwz, dma_src, p, hwz->cached_bufs);
	else
		ret = setup_desc_1(hwz, dma_src, p, hwz->cached_bufs);

	if (ret) {
		spin_unlock_irqrestore(&hwz->fifo_lock, flags);
		mutex_unlock(&hwz->cached_bufs_lock);
		pr_err("%s: not enough memory to submit descriptor\n",
		       hwz->name);

		return -ENOMEM;
	}

	if (!hwz->fifo_fixed &&
	    (hwz->need_cache_flush || hwzram_force_non_coherent)) {
		/*
		 * TODO(sonnyrao) handle > 4k fifo and only flush what is
		 * required
		 */
		dma_sync_single_for_device(hwz->dev,
					   hwz->fifo_dma_addr,
					   UNCOMPRESSED_BLOCK_SIZE,
					   DMA_TO_DEVICE);
		flush_dcache_page(page);
	}

	/* write barrier to force writes to be visible everywhere */
	wmb();
	hwzram_write_register(hwz, ZRAM_CDESC_WRIDX, new_write_index);

	pr_devel("%s: desc 0x%x submitted\n", hwz->name, hwz->write_index);
	hwz->write_index = new_write_index;
	hwz->stats.compr_total_commands++;

	hwzram_impl_rearm_timer(hwz);

	spin_unlock_irqrestore(&hwz->fifo_lock, flags);
	mutex_unlock(&hwz->cached_bufs_lock);

	return 0;
}

int hwzram_impl_decompress_page_atomic(struct hwzram_impl *hwz,
				       struct page *page,
				       uint16_t compr_size,
				       phys_addr_t *bufs,
				       unsigned int num_bufs)
{
	unsigned int status, index, i, ret = 0;
	unsigned long flags;
	uint64_t csize_data, dest_data;
	unsigned long timeout = jiffies + 100;
	dma_addr_t daddr = 0;
	phys_addr_t dma_bufs[HWZRAM_MAX_BUFFERS_USED];
	phys_addr_t page_phys = page_to_phys(page);

	preempt_disable();
	index = smp_processor_id() % hwz->decompr_cmd_count;

	pr_devel("%s: cpu %u cmd set [%u] size 0x%x num_bufs %u dest %pa\n",
		 __func__, smp_processor_id(), index, compr_size, num_bufs,
		 &page_phys);

	if (!num_bufs) {
		preempt_enable();
		return 0;
	}

	memcpy(dma_bufs, bufs, sizeof(phys_addr_t) * HWZRAM_MAX_BUFFERS_USED);

	csize_data = compr_size << ZRAM_DCMD_CSIZE_SIZE_SHIFT;
	dest_data = page_to_phys(page);

	if (hwzram_non_coherent(hwz)) {
		daddr = dest_data = dma_map_page(hwz->dev, page, 0,
						 UNCOMPRESSED_BLOCK_SIZE,
						 DMA_FROM_DEVICE);
		if (dma_mapping_error(hwz->dev, daddr)) {
			pr_err("%s: error mapping page 0x%llx for "
			       "decompression\n",
			       hwz->name, dest_data);
			preempt_enable();
			return -ENOMEM;
		}
	}

	dest_data |= ((uint64_t)HWZRAM_DCMD_PEND) << ZRAM_DCMD_DEST_STATUS_SHIFT;

	spin_lock_irqsave(&hwz->decompr_locks[index], flags);

	hwzram_write_register(hwz, ZRAM_DCMD_CSIZE(index), csize_data);

	for (i = 0; i < num_bufs; i++) {
		unsigned int size = ENCODED_ADDR_TO_SIZE(dma_bufs[i]);
		uint64_t encoded_size = ffs(size) - ZRAM_MIN_SIZE_SHIFT;
		uint64_t addr = ENCODED_ADDR_TO_PHYS(dma_bufs[i]);
		uint64_t data;

		BUG_ON(encoded_size <= 0);

		if (hwzram_non_coherent(hwz)) {
			void *dest = phys_to_virt(addr);
			addr = dma_map_single(hwz->dev, dest, size,
					      DMA_TO_DEVICE);
			if (dma_mapping_error(hwz->dev, addr)) {
				pr_err("%s: error mapping buffer 0x%llx for "
				       "decompression\n",
				       hwz->name, addr);
				ret = -ENOMEM;
				goto out_dma_unmap;
			}
			dma_bufs[i] = PHYS_ADDR_TO_ENCODED(addr, size);
			pr_devel("%s: [%u] dest %p dma_bufs[%u] = %pad (%u)\n",
				hwz->name, index, dest, i, &dma_bufs[i],
				size);
		}
		data = addr | encoded_size << ZRAM_DCMD_BUF_SIZE_SHIFT;
		pr_devel("%s [%u] buf %u data = 0x%llx\n", hwz->name, index, i,
			 data);
		hwzram_write_register(hwz, ZRAM_DCMD_BUF0(index) + (0x8 * i),
				      data);
	}
	hwzram_write_register(hwz, ZRAM_DCMD_DEST(index), dest_data);

	do {
		cpu_relax();
		if (time_after(jiffies, timeout)) {
			pr_err("%s: timeout waiting for dcmd %u\n",
			       __func__, index);
			ret = -1;
			break;
		}

		dest_data = hwzram_read_register(hwz, ZRAM_DCMD_DEST(index));
		status = ZRAM_DCMD_DEST_STATUS(dest_data);
	} while(status == HWZRAM_DCMD_PEND);

	pr_devel("%s: [%u] status = %u\n",
		 hwz->name, index, status);

	if (status != HWZRAM_DCMD_DECOMPRESSED) {
		pr_err("%s: bad status 0x%x\n", hwz->name, status);
		ret = -1;
		hwzram_impl_dump_regs(hwz);
	}

	if (!ret &&
	    (hwz->need_cache_invalidate || hwzram_force_non_coherent)) {
		dma_sync_single_range_for_cpu(hwz->dev,
					      daddr, 0,
					      UNCOMPRESSED_BLOCK_SIZE,
					      DMA_FROM_DEVICE);
	}

out_dma_unmap:
	spin_unlock_irqrestore(&hwz->decompr_locks[index], flags);
	preempt_enable();

	if (hwzram_non_coherent(hwz)) {
		for (i = 0; i < num_bufs; i++) {
			dma_unmap_single(hwz->dev,
					 ENCODED_ADDR_TO_PHYS(dma_bufs[i]),
					 ENCODED_ADDR_TO_SIZE(dma_bufs[i]),
					 DMA_TO_DEVICE);
		}
	}

	if (daddr) {
		dma_unmap_page(hwz->dev, daddr, UNCOMPRESSED_BLOCK_SIZE,
			DMA_FROM_DEVICE);
	}

	atomic64_inc(&hwz->stats.total_decompr_commands);
	return ret;
}

int hwzram_cache_invl_buf(struct hwzram_impl *hwz, phys_addr_t paddr,
			  size_t size)
{
	dma_addr_t daddr = dma_map_single(hwz->dev,
					  phys_to_virt(paddr),
					  UNCOMPRESSED_BLOCK_SIZE,
					  DMA_FROM_DEVICE);
	if (dma_mapping_error(hwz->dev, daddr)) {
		pr_err("%s: error mapping buffer %pap for copy\n",
		       __func__, &paddr);
		return -ENOMEM;
	}
	dma_sync_single_range_for_cpu(hwz->dev,
					 daddr, 0,
					 UNCOMPRESSED_BLOCK_SIZE,
					 DMA_FROM_DEVICE);
	dma_unmap_single(hwz->dev, daddr, UNCOMPRESSED_BLOCK_SIZE,
				 DMA_FROM_DEVICE);
	return 0;
}

/* TODO !!! support multiple buffer copy */
int hwzram_impl_copy_buf(struct hwzram_impl *hwz, struct page *page,
			 phys_addr_t *bufs, unsigned int buf_count)
{
	void *dest_map, *src_map;
	phys_addr_t paddr;
	unsigned int i, size, offset, copied_size = 0;
	int ret = 0;

	/* right now we assume the kernel is using 4KiB pages */
	BUILD_BUG_ON(PAGE_SHIFT != UNCOMPRESSED_BLOCK_SIZE_LOG2);

	dest_map = kmap_atomic(page);
	if (!dest_map) {
		pr_err("%s: kmap_atomic() failed for dest\n", __func__);
		return -ENOMEM;
	}

	for (i = 0; i < buf_count; i++) {
		if (!bufs[i])
			continue;

		paddr = ENCODED_ADDR_TO_PHYS(bufs[i]);
		size = ENCODED_ADDR_TO_SIZE(bufs[i]);
		offset = paddr & (PAGE_SIZE - 1);

		if (hwz->need_cache_invalidate || hwzram_force_non_coherent) {
			if (hwzram_cache_invl_buf(hwz, paddr, size)) {
				pr_err("%s: unable to invalidate %pap (%u)\n",
				       hwz->name, &paddr, size);
				ret = -ENOMEM;
				goto out;
			}
		}

		src_map = kmap_atomic(pfn_to_page(paddr >> PAGE_SHIFT));
		if (!src_map) {
			pr_err("%s: kmap_atomic() failed for src\n", __func__);
			kunmap_atomic(dest_map);
			return -ENOMEM;
		}

		memcpy(dest_map + copied_size, src_map + offset, size);
		copied_size += size;
		kunmap_atomic(src_map);
	}

	if (copied_size != UNCOMPRESSED_BLOCK_SIZE) {
		pr_err("%s: %s unexpected total size %u vs %u\n",
		       hwz->name, __func__, size,
			UNCOMPRESSED_BLOCK_SIZE);
		ret = -EINVAL;
	}

out:
	kunmap_atomic(dest_map);

	return ret;
}

module_param(hwzram_force_non_coherent, bool, 0644);
module_param(hwzram_force_4B_reg_access, bool, 0644);
module_param(hwzram_force_timer, bool, 0644);

MODULE_AUTHOR("Sonny Rao");
MODULE_DESCRIPTION("Hardware Memory compression accelerator");

