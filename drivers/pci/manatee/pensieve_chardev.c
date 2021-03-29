// SPDX-License-Identifier: GPL-2.0+
/*
 * Character device API via which user space sends memory over to the host.
 *
 * Copyright (C) 2021 Google, Inc.
 *
 * Author: Abhishek Bhardwaj <abhishekbh@chromium.org>
 */

#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/idr.h>
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/fs.h>

#include "pensieve_log.h"
#include "pensieve_user.h"

/* Data sent to the host in response to a |PENSIEVE_IOCTL_SEND_MEMORY|. */
struct pensieve_ioctl_send_memory_data {
	uint64_t guest_phys_addr;
	uint64_t size;
	uint64_t id;
};

int pensieve_open(struct inode *inode, struct file *file)
{
	file->private_data = get_driver_data();
	return 0;
}

int pensieve_release(struct inode *inode, struct file *file)
{
	return 0;
}

static void write_data_to_bar(u8 __iomem *hwmem,
			      struct pensieve_ioctl_send_memory_data *data)
{
	uint32_t debug_id = 0;

	writeq(data->guest_phys_addr, hwmem);
	hwmem += sizeof(data->guest_phys_addr);
	writeq(data->size, hwmem);
	hwmem += sizeof(data->size);

	/* This barrier ensures that the last write ("doorbell") happens at the
	 * end, indicating the device that the data is complete.
	 */
	wmb();
	pr_info("Writeq id\n");
	writeq(data->id, hwmem);

	// The read here ensures the data written is settled in the device.
	debug_id = readq(hwmem);
	pr_info("Wrote id=%lu read id=%lu\n", data->id, debug_id);
}

static long handle_ioctl_send(struct pensieve_driver_priv *driver_priv,
			      void *arg)
{
	void *kernel_addr = NULL;
	int ret = -1;
	struct pensieve_ioctl_send_memory buf = { 0 };
	struct pensieve_ioctl_send_memory_data data = { 0 };
	bool lock_acquired = false;

	pr_info("XXX: A\n");
	if (copy_from_user(&buf, arg, sizeof(buf))) {
		pr_err("Failed to copy send ioctl data\n");
		ret = -EFAULT;
		goto err;
	}
	pr_info("addr: 0x%llx size: %llu\n", buf.guest_addr, buf.size);

	kernel_addr = kmalloc(buf.size, GFP_KERNEL);
	if (!kernel_addr) {
		ret = -ENOMEM;
		goto err;
	}

	pr_info("XXX: B\n");
	if (copy_from_user(kernel_addr, (void *)buf.guest_addr, buf.size)) {
		pr_err("Failed to copy user memory into kernel memory\n");
		ret = -EFAULT;
		goto err;
	}

	pr_info("XXX: C\n");
	ret = mutex_lock_interruptible(&driver_priv->lock);
	if (ret) {
		pr_err("Failed to acquire mutex: %d\n", ret);
		goto err;
	}
	lock_acquired = true;

	pr_info("XXX: D\n");
	data.id = driver_priv->next_mem_id;
	++driver_priv->next_mem_id;
	data.guest_phys_addr = virt_to_phys(kernel_addr);
	data.size = buf.size;
	pr_info("Kernel VA: 0x%llx Kernel PA: 0x%llx kernel PA Raw: %llu ID:%d\n",
		kernel_addr, data.guest_phys_addr, data.guest_phys_addr,
		data.id);
	// This function ensures the data is written and settled in the bar.
	write_data_to_bar(driver_priv->hwmem, &data);
	ret = 0;
	pr_info("XXX: E\n");

err:
	pr_info("XXX: G\n");
	// Regardless of success or error the kernel buffer needs to be freed.
	// In the success case the device has a copy of the memory and in the
	// error case no reason to keep the buffer around.
	kfree(kernel_addr);
	if (lock_acquired) {
		pr_info("XXX: H\n");
		mutex_unlock(&driver_priv->lock);
	}

	pr_info("XXX: I\n");
	return ret;
}

long pensieve_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct pensieve_driver_priv *driver_priv = file->private_data;

	switch (cmd) {
	case PENSIEVE_IOCTL_SEND_MEMORY: {
		return handle_ioctl_send(driver_priv, (void __user *)arg);
	}

	default:
		return -EINVAL;
	};

	return 0;
}

ssize_t pensieve_read(struct file *file, char __user *buf, size_t count,
		      loff_t *offset)
{
	return -EIO;
}

ssize_t pensieve_write(struct file *file, const char __user *buf, size_t count,
		       loff_t *offset)
{
	return -EIO;
}
