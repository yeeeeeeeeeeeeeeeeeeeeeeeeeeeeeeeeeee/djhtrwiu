// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2013 - Virtual Open Systems
 * Author: Antonios Motakis <a.motakis@virtualopensystems.com>
 */

#define dev_fmt(fmt)	"VFIO: " fmt

#include <linux/device.h>
#include <linux/acpi.h>
#include <linux/circ_buf.h>
#include <linux/eventfd.h>
#include <linux/iommu.h>
#include <linux/gpio/consumer.h>
#include <linux/gpio/driver.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/nospec.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>
#include <linux/types.h>
#include <linux/uaccess.h>
#include <linux/vfio.h>
#include <linux/vhost_types.h>
#include <linux/virtio_vfio.h>

#include <uapi/linux/virtio_ids.h>

#include "vfio_platform_private.h"

#define DRIVER_VERSION  "0.10"
#define DRIVER_AUTHOR   "Antonios Motakis <a.motakis@virtualopensystems.com>"
#define DRIVER_DESC     "VFIO platform base module"

#define VFIO_PLATFORM_IS_ACPI(vdev) ((vdev)->acpihid != NULL)

static LIST_HEAD(reset_list);
static DEFINE_MUTEX(driver_lock);

static vfio_platform_reset_fn_t vfio_platform_lookup_reset(const char *compat,
					struct module **module)
{
	struct vfio_platform_reset_node *iter;
	vfio_platform_reset_fn_t reset_fn = NULL;

	mutex_lock(&driver_lock);
	list_for_each_entry(iter, &reset_list, link) {
		if (!strcmp(iter->compat, compat) &&
			try_module_get(iter->owner)) {
			*module = iter->owner;
			reset_fn = iter->of_reset;
			break;
		}
	}
	mutex_unlock(&driver_lock);
	return reset_fn;
}

static int vfio_platform_acpi_probe(struct vfio_platform_device *vdev,
				    struct device *dev)
{
	struct acpi_device *adev;

	if (acpi_disabled)
		return -ENOENT;

	adev = ACPI_COMPANION(dev);
	if (!adev) {
		dev_err(dev, "ACPI companion device not found for %s\n",
			vdev->name);
		return -ENODEV;
	}

#ifdef CONFIG_ACPI
	vdev->acpihid = acpi_device_hid(adev);
#endif
	return WARN_ON(!vdev->acpihid) ? -EINVAL : 0;
}

static int vfio_platform_acpi_call_reset(struct vfio_platform_device *vdev,
				  const char **extra_dbg)
{
#ifdef CONFIG_ACPI
	struct acpi_buffer buffer = { ACPI_ALLOCATE_BUFFER, NULL };
	struct device *dev = vdev->device;
	acpi_handle handle = ACPI_HANDLE(dev);
	acpi_status acpi_ret;

	acpi_ret = acpi_evaluate_object(handle, "_RST", NULL, &buffer);
	if (ACPI_FAILURE(acpi_ret)) {
		if (extra_dbg)
			*extra_dbg = acpi_format_exception(acpi_ret);
		return -EINVAL;
	}

	return 0;
#else
	return -ENOENT;
#endif
}

static bool vfio_platform_acpi_has_reset(struct vfio_platform_device *vdev)
{
#ifdef CONFIG_ACPI
	struct device *dev = vdev->device;
	acpi_handle handle = ACPI_HANDLE(dev);

	return acpi_has_method(handle, "_RST");
#else
	return false;
#endif
}

static bool vfio_platform_has_reset(struct vfio_platform_device *vdev)
{
	if (VFIO_PLATFORM_IS_ACPI(vdev))
		return vfio_platform_acpi_has_reset(vdev);

	return vdev->of_reset ? true : false;
}

static int vfio_platform_get_reset(struct vfio_platform_device *vdev)
{
	if (VFIO_PLATFORM_IS_ACPI(vdev))
		return vfio_platform_acpi_has_reset(vdev) ? 0 : -ENOENT;

	vdev->of_reset = vfio_platform_lookup_reset(vdev->compat,
						    &vdev->reset_module);
	if (!vdev->of_reset) {
		request_module("vfio-reset:%s", vdev->compat);
		vdev->of_reset = vfio_platform_lookup_reset(vdev->compat,
							&vdev->reset_module);
	}

	return vdev->of_reset ? 0 : -ENOENT;
}

static void vfio_platform_put_reset(struct vfio_platform_device *vdev)
{
	if (VFIO_PLATFORM_IS_ACPI(vdev))
		return;

	if (vdev->of_reset)
		module_put(vdev->reset_module);
}

static int vfio_platform_regions_init(struct vfio_platform_device *vdev)
{
	int cnt = 0, i;

	while (vdev->get_resource(vdev, cnt))
		cnt++;

	vdev->regions = kcalloc(cnt, sizeof(struct vfio_platform_region),
				GFP_KERNEL);
	if (!vdev->regions)
		return -ENOMEM;

	for (i = 0; i < cnt;  i++) {
		struct resource *res =
			vdev->get_resource(vdev, i);

		if (!res)
			goto err;

		vdev->regions[i].addr = res->start;
		vdev->regions[i].size = resource_size(res);
		vdev->regions[i].flags = 0;

		switch (resource_type(res)) {
		case IORESOURCE_MEM:
			vdev->regions[i].type = VFIO_PLATFORM_REGION_TYPE_MMIO;
			vdev->regions[i].flags |= VFIO_REGION_INFO_FLAG_READ;
			if (!(res->flags & IORESOURCE_READONLY))
				vdev->regions[i].flags |=
					VFIO_REGION_INFO_FLAG_WRITE;

			/*
			 * Only regions addressed with PAGE granularity may be
			 * MMAPed securely.
			 */
			if (!(vdev->regions[i].addr & ~PAGE_MASK) &&
					!(vdev->regions[i].size & ~PAGE_MASK))
				vdev->regions[i].flags |=
					VFIO_REGION_INFO_FLAG_MMAP;

			break;
		case IORESOURCE_IO:
			vdev->regions[i].type = VFIO_PLATFORM_REGION_TYPE_PIO;
			break;
		default:
			goto err;
		}
	}

	vdev->num_regions = cnt;

	return 0;
err:
	kfree(vdev->regions);
	return -EINVAL;
}

static void vfio_platform_regions_cleanup(struct vfio_platform_device *vdev)
{
	int i;

	for (i = 0; i < vdev->num_regions; i++)
		iounmap(vdev->regions[i].ioaddr);

	vdev->num_regions = 0;
	kfree(vdev->regions);

	for (i = 0; i < vdev->num_ext_regions; i++)
		vdev->ext_region[i].ops->release(vdev, &vdev->ext_region[i]);

	vdev->num_regions = 0;
	kfree(vdev->ext_region);
	vdev->ext_region = NULL; /* don't krealloc a freed pointer */
}

static int vfio_platform_call_reset(struct vfio_platform_device *vdev,
				    const char **extra_dbg)
{
	if (VFIO_PLATFORM_IS_ACPI(vdev)) {
		dev_info(vdev->device, "reset\n");
		return vfio_platform_acpi_call_reset(vdev, extra_dbg);
	} else if (vdev->of_reset) {
		dev_info(vdev->device, "reset\n");
		return vdev->of_reset(vdev);
	}

	dev_warn(vdev->device, "no reset function found!\n");
	return -EINVAL;
}

static int vfio_platform_register_dev_region(struct vfio_platform_device *vdev,
				 unsigned int type, unsigned int subtype,
				 const struct vfio_platform_regops *ops,
				 size_t size, u32 flags, void *data)
{
	struct vfio_platform_ext_region *region;

	region = krealloc(vdev->ext_region,
			  (vdev->num_ext_regions + 1) * sizeof(*region),
			  GFP_KERNEL);
	if (!region)
		return -ENOMEM;

	vdev->ext_region = region;
	vdev->ext_region[vdev->num_ext_regions].type = type;
	vdev->ext_region[vdev->num_ext_regions].subtype = subtype;
	vdev->ext_region[vdev->num_ext_regions].ops = ops;
	vdev->ext_region[vdev->num_ext_regions].size = size;
	vdev->ext_region[vdev->num_ext_regions].flags = flags;
	vdev->ext_region[vdev->num_ext_regions].data = data;

	vdev->num_ext_regions++;

	return 0;
}

size_t vfio_platform_dma_fault_rw(struct vfio_platform_device *vdev,
				  char __user *buf, size_t count, loff_t *ppos,
				  bool iswrite)
{
	unsigned int i = VFIO_PLATFORM_OFFSET_TO_INDEX(*ppos) - vdev->num_regions;
	loff_t pos = *ppos & VFIO_PLATFORM_OFFSET_MASK;
	void *base = vdev->ext_region[i].data;
	int ret = -EFAULT;

	if (pos >= vdev->ext_region[i].size)
		return -EINVAL;

	count = min(count, (size_t)(vdev->ext_region[i].size - pos));

	mutex_lock(&vdev->fault_queue_lock);

	if (iswrite) {
		struct vfio_region_dma_fault *header =
			(struct vfio_region_dma_fault *)base;
		u32 new_tail;

		if (pos != 0 || count != 4) {
			ret = -EINVAL;
			goto unlock;
		}

		if (copy_from_user((void *)&new_tail, buf, count))
			goto unlock;

		if (new_tail > header->nb_entries) {
			ret = -EINVAL;
			goto unlock;
		}
		header->tail = new_tail;
	} else {
		if (copy_to_user(buf, base + pos, count))
			goto unlock;
	}
	*ppos += count;
	ret = count;
unlock:
	mutex_unlock(&vdev->fault_queue_lock);
	return ret;
}

static void vfio_platform_dma_fault_release(struct vfio_platform_device *vdev,
					    struct vfio_platform_ext_region *region)
{
	kfree(vdev->fault_pages);
}

static int vfio_platform_dma_fault_mmap(struct vfio_platform_device *vdev,
					struct vfio_platform_ext_region *region,
					struct vm_area_struct *vma)
{
	u64 phys_len, req_len, pgoff, req_start;
	unsigned long long addr;
	unsigned int ret;

	phys_len = region->size;

	req_len = vma->vm_end - vma->vm_start;
	pgoff = vma->vm_pgoff &
		((1U << (VFIO_PLATFORM_OFFSET_SHIFT - PAGE_SHIFT)) - 1);
	req_start = pgoff << PAGE_SHIFT;

	/* only the second page of the producer fault region is mmappable */
	if (req_start < PAGE_SIZE)
		return -EINVAL;

	if (req_start + req_len > phys_len)
		return -EINVAL;

	addr = virt_to_phys(vdev->fault_pages);
	vma->vm_private_data = vdev;
	vma->vm_pgoff = (addr >> PAGE_SHIFT) + pgoff;

	ret = remap_pfn_range(vma, vma->vm_start, vma->vm_pgoff,
			      req_len, vma->vm_page_prot);
	return ret;
}

static int vfio_platform_dma_fault_add_capability(struct vfio_platform_device *vdev,
						  struct vfio_platform_ext_region *region,
						  struct vfio_info_cap *caps)
{
	struct vfio_region_info_cap_sparse_mmap *sparse = NULL;
	struct vfio_region_info_cap_fault cap = {
		.header.id = VFIO_REGION_INFO_CAP_DMA_FAULT,
		.header.version = 1,
		.version = 1,
	};
	size_t size = sizeof(*sparse) + sizeof(*sparse->areas);
	int ret;

	ret = vfio_info_add_capability(caps, &cap.header, sizeof(cap));
	if (ret)
		return ret;

	sparse = kzalloc(size, GFP_KERNEL);
	if (!sparse)
		return -ENOMEM;

	sparse->header.id = VFIO_REGION_INFO_CAP_SPARSE_MMAP;
	sparse->header.version = 1;
	sparse->nr_areas = 1;
	sparse->areas[0].offset = PAGE_SIZE;
	sparse->areas[0].size = region->size - PAGE_SIZE;

	ret = vfio_info_add_capability(caps, &sparse->header, size);
	if (ret)
		kfree(sparse);

	return ret;
}

static const struct vfio_platform_regops vfio_platform_dma_fault_regops = {
	.rw		= vfio_platform_dma_fault_rw,
	.release	= vfio_platform_dma_fault_release,
	.mmap		= vfio_platform_dma_fault_mmap,
	.add_capability = vfio_platform_dma_fault_add_capability,
};

int vfio_platform_iommu_dev_fault_handler(struct iommu_fault *fault, void *data)
{
	struct vfio_platform_device *vdev = (struct vfio_platform_device *)data;
	struct vfio_region_dma_fault *reg =
		(struct vfio_region_dma_fault *)vdev->fault_pages;
	int head, tail, size, ext_irq_index;
	struct iommu_fault *new;
	int ret = 0;

	if (WARN_ON(!reg))
		return -ENOENT;

	new = (struct iommu_fault *)(vdev->fault_pages + reg->offset +
				     reg->head * reg->entry_size);

	if (fault->type != IOMMU_FAULT_DMA_UNRECOV)
		return -ENOENT;

	mutex_lock(&vdev->fault_queue_lock);

	head = reg->head;
	tail = reg->tail;
	size = reg->nb_entries;

	if (CIRC_SPACE(head, tail, size) < 1) {
		ret = -ENOSPC;
		goto unlock;
	}

	*new = *fault;
	reg->head = (head + 1) % size;
unlock:
	mutex_unlock(&vdev->fault_queue_lock);
	if (ret)
		return ret;

	ext_irq_index = vfio_platform_get_ext_irq_index(vdev, VFIO_IRQ_TYPE_NESTED,
						   VFIO_IRQ_SUBTYPE_DMA_FAULT);
	if (ext_irq_index < 0)
		return -EINVAL;

	mutex_lock(&vdev->igate);
	if (vdev->ext_irqs[ext_irq_index].trigger)
		eventfd_signal(vdev->ext_irqs[ext_irq_index].trigger, 1);
	mutex_unlock(&vdev->igate);
	return 0;
}

#define DMA_FAULT_RING_LENGTH 512

__maybe_unused
static int vfio_platform_dma_fault_init(struct vfio_platform_device *vdev)
{
	struct vfio_region_dma_fault *header;
	struct iommu_domain *domain;
	size_t size;
	bool nested;
	int ret;

	/* noiommu group has not domain initialized */
	domain = iommu_get_domain_for_dev(vdev->device);
	if (!domain) {
		dev_err(vdev->device, "%s NOIOMMU group, skipping...\n", __func__);
		return 0;
	}

	ret = iommu_domain_get_attr(domain, DOMAIN_ATTR_NESTING, &nested);
	if (ret || !nested)
		return ret;

	dev_err(vdev->device, "%s NESTED domain detected\n", __func__);

	mutex_init(&vdev->fault_queue_lock);

	/*
	 * We provision 1 page for the header and space for
	 * DMA_FAULT_RING_LENGTH fault records in the ring buffer.
	 */
	size = ALIGN(sizeof(struct iommu_fault) *
		     DMA_FAULT_RING_LENGTH, PAGE_SIZE) + PAGE_SIZE;

	vdev->fault_pages = kzalloc(size, GFP_KERNEL);
	if (!vdev->fault_pages)
		return -ENOMEM;

	ret = vfio_platform_register_dev_region(vdev,
		VFIO_REGION_TYPE_NESTED,
		VFIO_REGION_SUBTYPE_NESTED_DMA_FAULT,
		&vfio_platform_dma_fault_regops, size,
		VFIO_REGION_INFO_FLAG_READ | VFIO_REGION_INFO_FLAG_WRITE |
		VFIO_REGION_INFO_FLAG_MMAP,
		vdev->fault_pages);
	if (ret)
		goto out;

	header = (struct vfio_region_dma_fault *)vdev->fault_pages;
	header->entry_size = sizeof(struct iommu_fault);
	header->nb_entries = DMA_FAULT_RING_LENGTH;
	header->offset = PAGE_SIZE;

	ret = iommu_register_device_fault_handler(vdev->device,
					vfio_platform_iommu_dev_fault_handler,
					vdev);
	if (ret)
		goto out;

	ret = vfio_platform_register_irq(vdev, VFIO_IRQ_TYPE_NESTED,
				    VFIO_IRQ_SUBTYPE_DMA_FAULT,
				    VFIO_IRQ_INFO_EVENTFD);
	if (ret)
		goto out;

	return 0;
out:
	kfree(vdev->fault_pages);
	return ret;
}

static void vfio_platform_release(void *device_data)
{
	struct vfio_platform_device *vdev = device_data;

	mutex_lock(&driver_lock);

	if (!(--vdev->refcnt)) {
		const char *extra_dbg = NULL;
		int ret;

		ret = vfio_platform_call_reset(vdev, &extra_dbg);
		if (ret && vdev->reset_required) {
			dev_warn(vdev->device, "reset driver is required and reset call failed in release (%d) %s\n",
				 ret, extra_dbg ? extra_dbg : "");
			WARN_ON(1);
		}

		vfio_platform_pinctrl_cleanup(vdev);
		vfio_platform_phy_cleanup(vdev);
		vfio_platform_intercon_cleanup(vdev);
		vfio_platform_regulator_cleanup(vdev);
		vfio_platform_clk_cleanup(vdev);
		pm_runtime_put(vdev->device);
		vfio_platform_regions_cleanup(vdev);
		vfio_platform_irq_cleanup(vdev);
	}

	mutex_unlock(&driver_lock);

	module_put(vdev->parent_module);
}

static int vfio_platform_open(void *device_data)
{
	struct vfio_platform_device *vdev = device_data;
	int ret;

	if (!try_module_get(vdev->parent_module))
		return -ENODEV;

	mutex_lock(&driver_lock);

	if (!vdev->refcnt) {
		const char *extra_dbg = NULL;

		ret = vfio_platform_regions_init(vdev);
		if (ret)
			goto err_reg;

		ret = vfio_platform_irq_init(vdev);
		if (ret)
			goto err_irq;

		ret = pm_runtime_get_sync(vdev->device);
		if (ret < 0)
			goto err_rst;

		ret = vfio_platform_clk_init(vdev);
		if (ret < 0)
			goto err_rst;

		ret = vfio_platform_regulator_init(vdev);
		if (ret < 0)
			goto err_rst;

		ret = vfio_platform_intercon_init(vdev);
		if (ret < 0)
			goto err_rst;

		ret = vfio_platform_phy_init(vdev);
		if (ret < 0)
			goto err_rst;

		ret = vfio_platform_pinctrl_init(vdev);
				if (ret < 0)
					goto err_rst;

		ret = vfio_platform_dma_fault_init(vdev);
		if (ret)
			goto err_rst;

		ret = vfio_platform_call_reset(vdev, &extra_dbg);
		if (ret && vdev->reset_required) {
			dev_warn(vdev->device, "reset driver is required and reset call failed in open (%d) %s\n",
				 ret, extra_dbg ? extra_dbg : "");
			goto err_rst;
		}
	}

	vdev->refcnt++;

	mutex_unlock(&driver_lock);
	return 0;

err_rst:
	pm_runtime_put(vdev->device);
	vfio_platform_irq_cleanup(vdev);
err_irq:
	vfio_platform_regions_cleanup(vdev);
err_reg:
	mutex_unlock(&driver_lock);
	module_put(THIS_MODULE);
	return ret;
}

static long vfio_platform_ioctl(void *device_data,
				unsigned int cmd, unsigned long arg)
{
	struct vfio_platform_device *vdev = device_data;
	unsigned long minsz;

	if (cmd == VFIO_DEVICE_GET_INFO) {
		struct vfio_device_info info;

		minsz = offsetofend(struct vfio_device_info, num_pm);

		if (copy_from_user(&info, (void __user *)arg, minsz))
			return -EFAULT;

		if (info.argsz < minsz) {
			dev_err(vdev->device, "info.argsz %d < minsz %d",
					info.argsz, minsz);
			return -EINVAL;
		}

		if (vfio_platform_has_reset(vdev))
			vdev->flags |= VFIO_DEVICE_FLAGS_RESET;
		info.flags = vdev->flags;
		info.num_regions = vdev->num_regions;
		info.num_irqs = vdev->num_irqs;
		info.num_clks = vdev->clk_res.num_clks;
		info.num_pm = vdev->clk_res.num_pm;
		info.num_regulators = vdev->regulator_res.num_regulators;
		info.num_interconnects = vdev->intercon_res.num_intercon;
		info.num_phys = vdev->phy_res.num_phy;
		info.num_pctrl_states = vdev->pinctrl_res.num_pinctrl;
		info.num_gpio = vdev->pinctrl_res.num_gpio_func;
		info.num_ext_irqs = vdev->num_ext_irqs;
		info.num_ext_regions = vdev->num_ext_regions;

		return copy_to_user((void __user *)arg, &info, minsz) ?
			-EFAULT : 0;

	} else if (cmd == VFIO_DEVICE_GET_REGION_INFO) {
		struct vfio_region_info info;

		minsz = offsetofend(struct vfio_region_info, offset);

		if (copy_from_user(&info, (void __user *)arg, minsz))
			return -EFAULT;

		if (info.argsz < minsz)
			return -EINVAL;

		if (info.index < vdev->num_regions) {
			/* map offset to the physical address  */
			info.offset = VFIO_PLATFORM_INDEX_TO_OFFSET(info.index);
			info.size = vdev->regions[info.index].size;
			info.flags = vdev->regions[info.index].flags;

			return copy_to_user((void __user *)arg, &info, minsz) ?
				-EFAULT : 0;
		} else {
			struct vfio_info_cap caps = { .buf = NULL, .size = 0 };
			struct vfio_region_info_cap_type cap_type = {
					.header.id = VFIO_REGION_INFO_CAP_TYPE,
					.header.version = 1 };
			int ret, i;

			if (info.index >=
				vdev->num_ext_regions + vdev->num_regions)
				return -EINVAL;
			info.index = array_index_nospec(info.index,
							vdev->num_ext_regions +
							vdev->num_regions);

			i = info.index - vdev->num_regions;

			info.offset = VFIO_PLATFORM_INDEX_TO_OFFSET(info.index);
			info.size = vdev->ext_region[i].size;
			info.flags = vdev->ext_region[i].flags;

			cap_type.type = vdev->ext_region[i].type;
			cap_type.subtype = vdev->ext_region[i].subtype;

			ret = vfio_info_add_capability(&caps, &cap_type.header,
						       sizeof(cap_type));
			if (ret)
				return ret;

			if (vdev->ext_region[i].ops->add_capability) {
				ret = vdev->ext_region[i].ops->add_capability(vdev,
						&vdev->ext_region[i], &caps);
				if (ret)
					return ret;
			}

			if (caps.size) {
				info.flags |= VFIO_REGION_INFO_FLAG_CAPS;
				if (info.argsz < sizeof(info) + caps.size) {
					info.argsz = sizeof(info) + caps.size;
					info.cap_offset = 0;
				} else {
					vfio_info_cap_shift(&caps, sizeof(info));
					if (copy_to_user((void __user *)arg +
							  sizeof(info), caps.buf,
							  caps.size)) {
						kfree(caps.buf);
						return -EFAULT;
					}
					info.cap_offset = sizeof(info);
				}

				kfree(caps.buf);
			}

			return copy_to_user((void __user *)arg, &info, minsz) ?
				-EFAULT : 0;
		}


	} else if (cmd == VFIO_DEVICE_GET_IRQ_INFO) {
		struct vfio_irq_info info;
		unsigned long capsz;

		minsz = offsetofend(struct vfio_irq_info, count);

		/* For backward compatibility, cannot require this */
		capsz = offsetofend(struct vfio_irq_info, cap_offset);

		if (copy_from_user(&info, (void __user *)arg, minsz))
			return -EFAULT;

		if (info.argsz < minsz ||
			info.index >= vdev->num_irqs + vdev->num_ext_irqs)
			return -EINVAL;

		if (info.argsz >= capsz)
			minsz = capsz;


		if (info.index < vdev->num_irqs) {
			info.flags = vdev->irqs[info.index].flags;
			info.count = vdev->irqs[info.index].count;

			return copy_to_user((void __user *)arg, &info, minsz) ?
				-EFAULT : 0;
		} else {
			struct vfio_info_cap caps = { .buf = NULL, .size = 0 };
			struct vfio_irq_info_cap_type cap_type = {
				.header.id = VFIO_IRQ_INFO_CAP_TYPE,
				.header.version = 1 };
			int ret, i;

			info.index = array_index_nospec(info.index,
							vdev->num_irqs  +
							vdev->num_ext_irqs);

			i = info.index - vdev->num_irqs;

			info.flags = vdev->ext_irqs[i].flags;
			cap_type.type = vdev->ext_irqs[i].type;
			cap_type.subtype = vdev->ext_irqs[i].subtype;

			ret = vfio_info_add_capability(&caps,
					&cap_type.header,
					sizeof(cap_type));
			if (ret)
				return ret;

			info.count = 1;
			if (caps.size) {
				info.flags |= VFIO_IRQ_INFO_FLAG_CAPS;
				if (info.argsz < sizeof(info) + caps.size) {
					info.argsz = sizeof(info) + caps.size;
					info.cap_offset = 0;
				} else {
					vfio_info_cap_shift(&caps, sizeof(info));
					if (copy_to_user((void __user *)arg +
							  sizeof(info), caps.buf,
							  caps.size)) {
						kfree(caps.buf);
						return -EFAULT;
					}
					info.cap_offset = sizeof(info);
				}

				kfree(caps.buf);
			}

			ret = copy_to_user((void __user *)arg, &info, minsz) ?
					-EFAULT : 0;
			return ret;
		}


	} else if (cmd == VFIO_DEVICE_SET_IRQS) {
		struct vfio_irq_set hdr;
		u8 *data = NULL;
		int ret = 0;
		size_t data_size = 0;

		minsz = offsetofend(struct vfio_irq_set, count);

		if (copy_from_user(&hdr, (void __user *)arg, minsz))
			return -EFAULT;

		ret = vfio_set_irqs_validate_and_prepare(&hdr, 1,
					 vdev->num_irqs + vdev->num_ext_irqs,
					 &data_size);
		if (ret)
			return ret;

		if (data_size) {
			data = memdup_user((void __user *)(arg + minsz),
					    data_size);
			if (IS_ERR(data))
				return PTR_ERR(data);
		}

		mutex_lock(&vdev->igate);

		ret = vfio_platform_set_irqs_ioctl(vdev, hdr.flags, hdr.index,
						   hdr.start, hdr.count, data);
		mutex_unlock(&vdev->igate);
		kfree(data);

		return ret;

	} else if (cmd == VFIO_DEVICE_GET_REGULATOR_INFO) {
		struct vfio_regulator_info info;
		const char *supply;
		size_t sz;

		minsz = offsetofend(struct vfio_regulator_info, index);
		if (info.argsz < minsz)
			return -EINVAL;

		if (copy_from_user(&info, (void __user *)arg, minsz))
			return -EFAULT;

		if (info.index >= vdev->regulator_res.num_regulators)
			return -EINVAL;


		supply = vdev->regulator_res.regulator_bulk[info.index].supply;
		sz = strlen(supply);
		if ((info.argsz - minsz) < sz) {
			info.argsz = minsz + sz;
			return copy_to_user((void __user *)arg, &info, minsz) ?
						-EFAULT : -ENOSPC;
		}

		return copy_to_user((void __user *)(arg + minsz), supply, sz) ?
				-EFAULT : 0;

	} else if (cmd == VFIO_DEVICE_GET_GPIO_INFO) {
		struct vfio_gpio_info info;
		const void __user *usr_data;
		const char *func_name;
		size_t sz;

		minsz = offsetofend(struct vfio_gpio_info, pin_num);
		if (copy_from_user(&info, (void __user *)arg, minsz))
			return -EFAULT;

		if ((info.argsz < minsz) ||
		    (info.index >= vdev->pinctrl_res.num_gpio_func))
			return -EINVAL;

		func_name = vdev->pinctrl_res.gpio_bulk[info.index].func;
		sz = strlen(func_name);
		if (info.len < sz) {
			info.len = sz;
			return copy_to_user((void __user *)arg, &info, minsz) ?
						-EFAULT : -ENOSPC;
		}

		info.pin_num = vdev->pinctrl_res.gpio_bulk[info.index].ndescs;
		if (copy_to_user((void __user *)arg, &info, minsz))
			return -EFAULT;

		usr_data = (const void __user *)(uintptr_t)info.usr_data;
		return copy_to_user((void __user *)usr_data, func_name, sz) ?
			-EFAULT : 0;
	} else if (cmd == VFIO_DEVICE_GET_GPIO_FUNC_INFO) {
		struct vfio_gpio_func_info info;
		struct gpio_desc *desc;
		struct gpio_chip *gc;

		minsz = offsetofend(struct vfio_gpio_func_info, flags);
		if (copy_from_user(&info, (void __user *)arg, minsz))
			return -EFAULT;

		if ((info.argsz < minsz) ||
		    (info.index >= vdev->pinctrl_res.num_gpio_func) ||
		    (info.pin_idx >= vdev->pinctrl_res.gpio_bulk[info.index].ndescs))
			return -EINVAL;

		info.flags = 0;
		desc = vdev->pinctrl_res.gpio_bulk[info.index].desc[info.pin_idx];
		gc = gpiod_to_chip(desc);
		if (!gc)
			return -EINVAL;

		if (gpiochip_line_is_active_low(gc, gpio_chip_hwgpio(desc)))
			info.flags |= VFIO_GPIO_ACTIVE_LOW;

		if (gpiochip_line_is_open_source(gc, gpio_chip_hwgpio(desc)))
			info.flags |= VFIO_GPIO_OPEN_SOURCE;

		if (gpiochip_line_is_open_drain(gc, gpio_chip_hwgpio(desc)))
			info.flags |= VFIO_GPIO_OPEN_DRAIN;

		if (!gpiochip_line_is_persistent(gc, gpio_chip_hwgpio(desc)))
			info.flags |= VFIO_GPIO_TRANSITORY;

		if (gpiochip_line_is_pull_up(gc, gpio_chip_hwgpio(desc)))
			info.flags |= VFIO_GPIO_PULL_UP;

		if (gpiochip_line_is_pull_down(gc, gpio_chip_hwgpio(desc)))
			info.flags |= VFIO_GPIO_PULL_DOWN;

		return copy_to_user((void __user *)arg, &info, minsz);
	} else if (cmd == VFIO_DEVICE_RESET) {
		return vfio_platform_call_reset(vdev, NULL);
	}

	return -ENOTTY;
}

static ssize_t vfio_platform_read_mmio(struct vfio_platform_region *reg,
				       char __user *buf, size_t count,
				       loff_t off)
{
	unsigned int done = 0;

	if (!reg->ioaddr) {
		reg->ioaddr =
			ioremap_nocache(reg->addr, reg->size);

		if (!reg->ioaddr)
			return -ENOMEM;
	}

	while (count) {
		size_t filled;

		if (count >= 4 && !(off % 4)) {
			u32 val;

			val = ioread32(reg->ioaddr + off);
			if (copy_to_user(buf, &val, 4))
				goto err;

			filled = 4;
		} else if (count >= 2 && !(off % 2)) {
			u16 val;

			val = ioread16(reg->ioaddr + off);
			if (copy_to_user(buf, &val, 2))
				goto err;

			filled = 2;
		} else {
			u8 val;

			val = ioread8(reg->ioaddr + off);
			if (copy_to_user(buf, &val, 1))
				goto err;

			filled = 1;
		}


		count -= filled;
		done += filled;
		off += filled;
		buf += filled;
	}

	return done;
err:
	return -EFAULT;
}

static ssize_t vfio_platform_read(void *device_data, char __user *buf,
				  size_t count, loff_t *ppos)
{
	struct vfio_platform_device *vdev = device_data;
	unsigned int index = VFIO_PLATFORM_OFFSET_TO_INDEX(*ppos);
	loff_t off = *ppos & VFIO_PLATFORM_OFFSET_MASK;

	if (index >= vdev->num_regions)
		return -EINVAL;

	if (!(vdev->regions[index].flags & VFIO_REGION_INFO_FLAG_READ))
		return -EINVAL;

	if (vdev->regions[index].type & VFIO_PLATFORM_REGION_TYPE_MMIO)
		return vfio_platform_read_mmio(&vdev->regions[index],
							buf, count, off);
	else if (vdev->regions[index].type & VFIO_PLATFORM_REGION_TYPE_PIO)
		return -EINVAL; /* not implemented */

	return -EINVAL;
}

static ssize_t vfio_platform_write_mmio(struct vfio_platform_region *reg,
					const char __user *buf, size_t count,
					loff_t off)
{
	unsigned int done = 0;

	if (!reg->ioaddr) {
		reg->ioaddr =
			ioremap_nocache(reg->addr, reg->size);

		if (!reg->ioaddr)
			return -ENOMEM;
	}

	while (count) {
		size_t filled;

		if (count >= 4 && !(off % 4)) {
			u32 val;

			if (copy_from_user(&val, buf, 4))
				goto err;
			iowrite32(val, reg->ioaddr + off);

			filled = 4;
		} else if (count >= 2 && !(off % 2)) {
			u16 val;

			if (copy_from_user(&val, buf, 2))
				goto err;
			iowrite16(val, reg->ioaddr + off);

			filled = 2;
		} else {
			u8 val;

			if (copy_from_user(&val, buf, 1))
				goto err;
			iowrite8(val, reg->ioaddr + off);

			filled = 1;
		}

		count -= filled;
		done += filled;
		off += filled;
		buf += filled;
	}

	return done;
err:
	return -EFAULT;
}

static ssize_t vfio_platform_write(void *device_data, const char __user *buf,
				   size_t count, loff_t *ppos)
{
	struct vfio_platform_device *vdev = device_data;
	unsigned int index = VFIO_PLATFORM_OFFSET_TO_INDEX(*ppos);
	loff_t off = *ppos & VFIO_PLATFORM_OFFSET_MASK;

	if (index >= vdev->num_regions)
		return -EINVAL;

	if (!(vdev->regions[index].flags & VFIO_REGION_INFO_FLAG_WRITE))
		return -EINVAL;

	if (vdev->regions[index].type & VFIO_PLATFORM_REGION_TYPE_MMIO)
		return vfio_platform_write_mmio(&vdev->regions[index],
							buf, count, off);
	else if (vdev->regions[index].type & VFIO_PLATFORM_REGION_TYPE_PIO)
		return -EINVAL; /* not implemented */

	return -EINVAL;
}

static int vfio_platform_mmap_mmio(struct vfio_platform_region region,
				   struct vm_area_struct *vma)
{
	u64 req_len, pgoff, req_start;

	req_len = vma->vm_end - vma->vm_start;
	pgoff = vma->vm_pgoff &
		((1U << (VFIO_PLATFORM_OFFSET_SHIFT - PAGE_SHIFT)) - 1);
	req_start = pgoff << PAGE_SHIFT;

	if (region.size < PAGE_SIZE || req_start + req_len > region.size)
		return -EINVAL;

	vma->vm_page_prot = pgprot_noncached(vma->vm_page_prot);
	vma->vm_pgoff = (region.addr >> PAGE_SHIFT) + pgoff;

	return remap_pfn_range(vma, vma->vm_start, vma->vm_pgoff,
			       req_len, vma->vm_page_prot);
}

static int vfio_platform_mmap(void *device_data, struct vm_area_struct *vma)
{
	struct vfio_platform_device *vdev = device_data;
	unsigned int index;

	index = vma->vm_pgoff >> (VFIO_PLATFORM_OFFSET_SHIFT - PAGE_SHIFT);

	if (vma->vm_end < vma->vm_start)
		return -EINVAL;
	if (!(vma->vm_flags & VM_SHARED))
		return -EINVAL;
	if (index >= vdev->num_regions + vdev->num_ext_regions)
		return -EINVAL;

	if (index >= vdev->num_regions &&
	    index < vdev->num_regions + vdev->num_ext_regions) {
		int regnum = index - vdev->num_regions;
		struct vfio_platform_ext_region *region = vdev->ext_region + regnum;

		if (region && region->ops && region->ops->mmap &&
		    (region->flags & VFIO_REGION_INFO_FLAG_MMAP))
			return region->ops->mmap(vdev, region, vma);
		return -EINVAL;
	}

	if (vma->vm_start & ~PAGE_MASK)
		return -EINVAL;
	if (vma->vm_end & ~PAGE_MASK)
		return -EINVAL;

	if (!(vdev->regions[index].flags & VFIO_REGION_INFO_FLAG_MMAP))
		return -EINVAL;

	if (!(vdev->regions[index].flags & VFIO_REGION_INFO_FLAG_READ)
			&& (vma->vm_flags & VM_READ))
		return -EINVAL;

	if (!(vdev->regions[index].flags & VFIO_REGION_INFO_FLAG_WRITE)
			&& (vma->vm_flags & VM_WRITE))
		return -EINVAL;

	vma->vm_private_data = vdev;

	if (vdev->regions[index].type & VFIO_PLATFORM_REGION_TYPE_MMIO)
		return vfio_platform_mmap_mmio(vdev->regions[index], vma);

	else if (vdev->regions[index].type & VFIO_PLATFORM_REGION_TYPE_PIO)
		return -EINVAL; /* not implemented */

	return -EINVAL;
}

static int vfio_platform_vhost_req(void *device_data,
				   struct vfio_vhost_req *req)
{
	struct vfio_platform_device *vdev = device_data;
	struct virtio_vfio_req_hdr *req_hdr =
				(struct virtio_vfio_req_hdr *)req->vq_req;
	struct virtio_vfio_resp_status *resp;

	switch (req_hdr->dev_type) {
	case VIRTIO_ID_CLK:
	case VIRTIO_ID_PM:
		return vfio_platform_clk_handle_req(req_hdr->dev_type, vdev, req);
	case VIRTIO_ID_REGULATOR:
		return vfio_platform_regulator_handle_req(vdev, req);
	case VIRTIO_ID_INTERCONNECT:
		return vfio_platform_intercon_handle_req(vdev, req);
	case VIRTIO_ID_PHY:
		return vfio_platform_phy_handle_req(vdev, req);
	case VIRTIO_ID_PINCTRL:
		return vfio_platform_pinctrl_handle_req(vdev, req);
	default:
		dev_err(vdev->device, "unsupported device type\n");

		/* Skip buffer space */
		resp = (struct virtio_vfio_resp_status *)(req->vq_resp +
				req_hdr->resp_len - sizeof(*resp));
		resp->status = VIRTIO_VFIO_S_UNSUPP;
		return -ENOSYS;
	}
}

static int vfio_platform_vhost_register(void *device_data,
					struct vfio_vhost_info *info)
{
	struct vfio_platform_device *vdev = device_data;

	switch (info->vhost_dev_type) {
	case VIRTIO_ID_CLK:
		return vfio_platform_clk_register_vhost(vdev, info->vhost,
							info->vhost_dev_index,
							info->add);
	case VIRTIO_ID_REGULATOR:
		return vfio_platform_regulator_register_vhost(vdev, info->vhost,
							info->vhost_dev_index,
							info->add);
	case VIRTIO_ID_INTERCONNECT:
		return vfio_platform_intercon_register_vhost(vdev, info->vhost,
							info->vhost_dev_index,
							info->add);
	case VIRTIO_ID_PHY:
		return vfio_platform_phy_register_vhost(vdev, info->vhost,
							info->vhost_dev_index,
							info->add);
	case VIRTIO_ID_PINCTRL:
		return vfio_platform_pinctrl_register_vhost(vdev, info->vhost,
							info->vhost_dev_index,
							info->add);
	case VIRTIO_ID_PM:
		return 0;
	default:
		dev_err(vdev->device, "unsupported device type\n");
		return -ENOSYS;
	}
}

static const struct vfio_device_ops vfio_platform_ops = {
	.name		= "vfio-platform",
	.open		= vfio_platform_open,
	.release	= vfio_platform_release,
	.ioctl		= vfio_platform_ioctl,
	.read		= vfio_platform_read,
	.write		= vfio_platform_write,
	.mmap		= vfio_platform_mmap,
	.vhost_req	= vfio_platform_vhost_req,
	.vhost_register	= vfio_platform_vhost_register,
};

static int vfio_platform_of_probe(struct vfio_platform_device *vdev,
			   struct device *dev)
{
	int ret;

	ret = device_property_read_string(dev, "compatible",
					  &vdev->compat);
	if (ret)
		dev_err(dev, "Cannot retrieve compat for %s\n", vdev->name);

	return ret;
}

/*
 * There can be two kernel build combinations. One build where
 * ACPI is not selected in Kconfig and another one with the ACPI Kconfig.
 *
 * In the first case, vfio_platform_acpi_probe will return since
 * acpi_disabled is 1. DT user will not see any kind of messages from
 * ACPI.
 *
 * In the second case, both DT and ACPI is compiled in but the system is
 * booting with any of these combinations.
 *
 * If the firmware is DT type, then acpi_disabled is 1. The ACPI probe routine
 * terminates immediately without any messages.
 *
 * If the firmware is ACPI type, then acpi_disabled is 0. All other checks are
 * valid checks. We cannot claim that this system is DT.
 */
int vfio_platform_probe_common(struct vfio_platform_device *vdev,
			       struct device *dev)
{
	struct iommu_group *group;
	int ret;

	if (!vdev)
		return -EINVAL;

	ret = vfio_platform_acpi_probe(vdev, dev);
	if (ret)
		ret = vfio_platform_of_probe(vdev, dev);

	if (ret)
		return ret;

	vdev->device = dev;

	ret = vfio_platform_get_reset(vdev);
	if (ret && vdev->reset_required) {
		dev_err(dev, "No reset function found for device %s\n",
			vdev->name);
		return ret;
	}

	ret = vdev->of_reset(vdev);
	if (ret) {
		dev_err(dev, "Reset function filed for device %s\n", vdev->name);
		return ret;
	}

	group = vfio_iommu_group_get(dev);
	if (!group) {
		dev_err(dev, "No IOMMU group for device %s\n", vdev->name);
		ret = -EINVAL;
		goto put_reset;
	}

	ret = vfio_add_group_dev(dev, &vfio_platform_ops, vdev);
	if (ret)
		goto put_iommu;

	mutex_init(&vdev->igate);

	pm_runtime_enable(vdev->device);
	return 0;

put_iommu:
	vfio_iommu_group_put(group, dev);
put_reset:
	vfio_platform_put_reset(vdev);
	return ret;
}
EXPORT_SYMBOL_GPL(vfio_platform_probe_common);

struct vfio_platform_device *vfio_platform_remove_common(struct device *dev)
{
	struct vfio_platform_device *vdev;

	vdev = vfio_del_group_dev(dev);

	if (vdev) {
		pm_runtime_disable(vdev->device);
		vfio_platform_put_reset(vdev);
		vfio_iommu_group_put(dev->iommu_group, dev);
		kfree(vdev->ext_region);
	}

	return vdev;
}
EXPORT_SYMBOL_GPL(vfio_platform_remove_common);

void __vfio_platform_register_reset(struct vfio_platform_reset_node *node)
{
	mutex_lock(&driver_lock);
	list_add(&node->link, &reset_list);
	mutex_unlock(&driver_lock);
}
EXPORT_SYMBOL_GPL(__vfio_platform_register_reset);

void vfio_platform_unregister_reset(const char *compat,
				    vfio_platform_reset_fn_t fn)
{
	struct vfio_platform_reset_node *iter, *temp;

	mutex_lock(&driver_lock);
	list_for_each_entry_safe(iter, temp, &reset_list, link) {
		if (!strcmp(iter->compat, compat) && (iter->of_reset == fn)) {
			list_del(&iter->link);
			break;
		}
	}

	mutex_unlock(&driver_lock);

}
EXPORT_SYMBOL_GPL(vfio_platform_unregister_reset);

MODULE_VERSION(DRIVER_VERSION);
MODULE_LICENSE("GPL v2");
MODULE_AUTHOR(DRIVER_AUTHOR);
MODULE_DESCRIPTION(DRIVER_DESC);
