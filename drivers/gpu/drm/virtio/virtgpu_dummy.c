// SPDX-License-Identifier: GPL-2.0-only
/*
 *  Dummy Virtio GPU Driver
 *  Copyright (C) 2020 Google, Inc.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 */

#include <linux/debugfs.h>
#include <linux/dev_printk.h>
#include <linux/device.h>
#include <linux/device/bus.h>
#include <linux/kernel.h>
#include <linux/kstrtox.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/printk.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <linux/virtio.h>
#include <linux/virtio_ids.h>
#include <linux/virtio_config.h>
#include <linux/virtio_ring.h>
#include <linux/virtio_gpu.h>

#include "virtgpu_drv.h"

static int virtgpu_dummy_width = 1024;
static int virtgpu_dummy_height = 768;
static int virtgpu_dummy_max_outputs = 1;

MODULE_LICENSE("GPL and additional rights");
MODULE_PARM_DESC(width, "Dummy VGA width");
module_param_named(width, virtgpu_dummy_width, int, 0400);
MODULE_PARM_DESC(height, "Dummy VGA height");
module_param_named(height, virtgpu_dummy_height, int, 0400);
MODULE_PARM_DESC(max_outputs, "Maximum number of outputs");
module_param_named(max_outputs, virtgpu_dummy_max_outputs, int, 0400);

#define to_virtgpu_dummy_device(_vdev) \
	container_of(_vdev, struct dummy_gpu, vdev)

#define dummy_config_attr(field)				\
static ssize_t									\
field##_show(struct device *dev, struct device_attribute *attr, char *buf) \
{										\
	return sprintf(buf, "0x0000\n");	\
}										\
static DEVICE_ATTR_RO(field)

dummy_config_attr(vendor);
dummy_config_attr(device);
dummy_config_attr(subsystem_vendor);
dummy_config_attr(subsystem_device);

static struct attribute *dummy_dev_attrs[] = {
	&dev_attr_vendor.attr,
	&dev_attr_device.attr,
	&dev_attr_subsystem_vendor.attr,
	&dev_attr_subsystem_device.attr,
	NULL,
};

static const struct attribute_group dummy_dev_group = {
	.attrs = dummy_dev_attrs,
};

static struct platform_device dummy_platform_dev = {
	.name = "dummy-platform-dev",
	.id = 0,
};

struct dummy_output {
	bool enabled;

	struct dentry *debugfs_enabled;
};

static struct dummy_gpu {
	struct virtio_device vdev;

	struct dentry *debugfs;
	struct dentry *debugfs_outputs;
	struct dentry *debugfs_output_dir[VIRTIO_GPU_MAX_SCANOUTS];

	struct dummy_output outputs[VIRTIO_GPU_MAX_SCANOUTS];

	unsigned char status;
	bool is_registered;
	bool display_config_updated;
} dummy;

static u64 dummy_get_features(struct virtio_device *vdev)
{
	return 1ULL << VIRTIO_F_VERSION_1;
}

static int dummy_finalize_features(struct virtio_device *vdev)
{
	return 0;
}

static void dummy_get(struct virtio_device *vdev, unsigned int offset,
			void *buf, unsigned int len)
{
	static struct virtio_gpu_config config = { };

	config.num_scanouts = virtgpu_dummy_max_outputs;
	if (dummy.display_config_updated)
		config.events_read |= VIRTIO_GPU_EVENT_DISPLAY;
	if (WARN_ON(offset + len > sizeof(config)))
		return;
	memcpy(buf, (char *)&config + offset, len);
}

static void dummy_set(struct virtio_device *vdev, unsigned int offset,
			const void *buf, unsigned int len)
{
	static struct virtio_gpu_config config = { };

	if (WARN_ON(offset + len > sizeof(config)))
		return;

	memcpy((char *)&config + offset, buf, len);

	if (config.events_clear | VIRTIO_GPU_EVENT_DISPLAY)
		dummy.display_config_updated = false;
}

static u8 dummy_get_status(struct virtio_device *vdev)
{
	struct dummy_gpu *gpu = container_of(vdev, struct dummy_gpu, vdev);

	return gpu->status;
}

static void dummy_set_status(struct virtio_device *vdev, u8 status)
{
	struct dummy_gpu *gpu = container_of(vdev, struct dummy_gpu, vdev);

	if (WARN_ON(!status))
		return;
	gpu->status = status;
}

void process_cmd(struct vring_desc *desc, int idx)
{
	// FIXME, use chain to get resp buffer addr
	char *buf = __va(desc[idx].addr);
	struct virtio_gpu_vbuffer *vbuf =
		(struct virtio_gpu_vbuffer *)(buf - sizeof(*vbuf));
	struct virtio_gpu_ctrl_hdr *cmd_p = (struct virtio_gpu_ctrl_hdr *)buf;
	struct virtio_gpu_resp_display_info *resp;
	int i;

	if (WARN_ON(vbuf->buf != buf))
		return;
	resp = (struct virtio_gpu_resp_display_info *)vbuf->resp_buf;
	if (cmd_p->flags & cpu_to_le32(VIRTIO_GPU_FLAG_FENCE)) {
		if (WARN_ON(vbuf->resp_size < sizeof(resp->hdr)))
			return;
		resp->hdr.flags |= cpu_to_le32(VIRTIO_GPU_FLAG_FENCE);
		resp->hdr.fence_id = cmd_p->fence_id;
	}
	if (cmd_p->type != cpu_to_le32(VIRTIO_GPU_CMD_GET_DISPLAY_INFO))
		return;
	if (WARN_ON(vbuf->resp_size != sizeof(*resp)))
		return;
	for (i = 0; i < virtgpu_dummy_max_outputs; i++) {
		if (dummy.outputs[i].enabled) {
			resp->pmodes[i].r.width = virtgpu_dummy_width;
			resp->pmodes[i].r.height = virtgpu_dummy_height;
			resp->pmodes[i].enabled = 1;
		} else {
			resp->pmodes[i].enabled = 0;
		}
	}
}

static int vring_offset;

static spinlock_t process_lock;

static bool dummy_notify(struct virtqueue *vq)
{
	struct vring *r = (struct vring *)((int *)vq + vring_offset);
	int idx, used;

	spin_lock(&process_lock);
	while (r->used->idx != r->avail->idx) {
		idx = virtio16_to_cpu(vq->vdev, r->used->idx);
		used = idx & (r->num - 1);
		r->used->ring[used].id = r->avail->ring[used];
		process_cmd(r->desc,
				virtio16_to_cpu(vq->vdev, r->avail->ring[used]));
		r->used->idx = cpu_to_virtio16(vq->vdev, ++idx);
	}
	spin_unlock(&process_lock);
	vq->callback(vq);
	return true;
}

const int confirm_num = 3;

// Check pr_warn in drivers/virtio/virtio_ring.c to get the correct
// offset for the kernel.
const int possible_offset[] = { 20 };

// Just try to guess struct vring location in struct vring_virtqueue;
// We use vring->num as the signal.
static int probe_vring_offset(struct virtio_device *vdev)
{
	struct virtqueue *vq;
	struct vring *vr;
	int offset = sizeof(*vq)/sizeof(int);
	int test_num, num;
	int hit_count = 0;
	int i;

	for (i = 0; i < ARRAY_SIZE(possible_offset); ++i) {
		offset = possible_offset[i];
		for (hit_count = 0; hit_count < confirm_num; ++hit_count) {
			test_num = 2 << hit_count;
			vq = vring_create_virtqueue(0, test_num,
							SMP_CACHE_BYTES,
							vdev, true, false, false,
							NULL, NULL, NULL);
			if (!vq) {
				pr_err("Can't create virtqueue\n");
				return -ENOMEM;
			}
			vr = (struct vring *)((int *)vq + offset);
			num = vr->num;
			vring_del_virtqueue(vq);
			if (num != test_num)
				break;
			if (hit_count == confirm_num - 1) {
				pr_info("vring offset should be %d\n", offset);
				vring_offset = offset;
				return 0;
			}

		}
	}
	pr_err("Please update possible_offset\n");
	return -EINVAL;
}

static int dummy_find_vqs(struct virtio_device *vdev, unsigned int nvqs,
				struct virtqueue *vqs[],
				vq_callback_t *callbacks[],
				const char *const names[],
				const bool *ctx, struct irq_affinity *desc)
{
	int i, j;

	if (probe_vring_offset(vdev))
		return -ENOMEM;

	for (i = 0; i < nvqs; ++i) {
		vqs[i] = vring_create_virtqueue(i, 256, SMP_CACHE_BYTES, vdev,
						true, false, false,
						dummy_notify, callbacks[i],
						names[i]);
		if (!vqs[i])
			goto err;
	}
	return 0;
err:
	for (j = 0; j < i; ++j) {
		vring_del_virtqueue(vqs[j]);
		vqs[j] = NULL;
	}
	return -ENOMEM;
}

static void dummy_del_vq(struct virtqueue *vq)
{
	vring_del_virtqueue(vq);
}

static void dummy_del_vqs(struct virtio_device *vdev)
{
	struct virtqueue *vq, *n;

	list_for_each_entry_safe(vq, n, &vdev->vqs, list)
		dummy_del_vq(vq);
}

static ssize_t dummy_set_output_enabled(size_t index, bool enabled)
{
	if (index < 0 || index >= virtgpu_dummy_max_outputs)
		return -EINVAL;

	dev_info(&dummy.vdev.dev, "Set output %lu enabled to %d", index, enabled);

	dummy.outputs[index].enabled = enabled;
	dummy.display_config_updated = true;
	virtio_config_changed(&dummy.vdev);

	return 0;
}

static void dummy_reset(struct virtio_device *vdev)
{
	dummy.status = 0;
}

static void dummy_release_dev(struct device *d)
{
}

static const struct virtio_config_ops dummy_vq_ops = {
	.get_features = dummy_get_features,
	.finalize_features = dummy_finalize_features,
	.get = dummy_get,
	.set = dummy_set,
	.get_status = dummy_get_status,
	.set_status = dummy_set_status,
	.reset = dummy_reset,
	.find_vqs = dummy_find_vqs,
	.del_vqs = dummy_del_vqs,
};

static ssize_t output_file_read(struct file *filp, char __user *buffer,
					size_t size, loff_t *pos)
{
	size_t index = (size_t) filp->f_inode->i_private;
	char kbuf[16];
	ssize_t ret = 0;

	if (*pos)
		return 0;

	if (index >= virtgpu_dummy_max_outputs)
		return -EINVAL;

	ret = snprintf(kbuf, ARRAY_SIZE(kbuf), "%d\n", dummy.outputs[index].enabled);
	if (copy_to_user(buffer, kbuf, ret))
		return -EFAULT;

	*pos += ret;
	return ret;
}

static ssize_t output_file_write(struct file *filp, const char __user *buffer,
				size_t size, loff_t *pos)
{
	size_t index = (size_t) filp->f_inode->i_private;
	char kbuf[16];
	ssize_t ret;
	int value;

	if (index >= virtgpu_dummy_max_outputs)
		return -EINVAL;

	if (*pos)
		return 0;

	if (size > ARRAY_SIZE(kbuf))
		return -EINVAL;

	if (copy_from_user(kbuf, buffer, size))
		return -EFAULT;

	ret = kstrtoint(kbuf, 0, &value);
	if (ret)
		return ret;

	if (value == 0)
		ret = dummy_set_output_enabled(index, false);
	else if (value == 1)
		ret = dummy_set_output_enabled(index, true);
	else
		return -EINVAL;

	if (ret)
		return ret;

	*pos += size;
	return size;
}

static const struct file_operations debugfs_output_file_operations = {
	.read = output_file_read,
	.write = output_file_write,
};

static int __init virtio_gpu_dummy_init(void)
{
	int ret;
	char name[4];
	size_t i;

	/*
	 * Make libdrm happy to have virtio-gpu parent device connected to platform
	 * virtual bus.
	 */
	ret = platform_device_register(&dummy_platform_dev);
	if (ret) {
		pr_err("Failed to register dummy-platform-dev: %d", ret);
		return ret;
	}

	/* Make libdrm happy to work around some checks for sysfs files. */
	ret = device_add_group(&dummy_platform_dev.dev, &dummy_dev_group);
	if (ret) {
		pr_err("Failed to add attrs");
		platform_device_unregister(&dummy_platform_dev);
		return ret;
	}

	if (!dummy_platform_dev.dev.release)
		dummy_platform_dev.dev.release = dummy_release_dev;

	dummy.vdev.dev.parent = &dummy_platform_dev.dev;
	dummy.vdev.id.device = VIRTIO_ID_GPU;
	dummy.vdev.config = &dummy_vq_ops;
	dummy.vdev.dev.release = dummy_release_dev;
	dummy.outputs[0].enabled = true;
	for (i = 1; i < virtgpu_dummy_max_outputs; i++)
		dummy.outputs[i].enabled = false;

	spin_lock_init(&process_lock);

	ret = register_virtio_device(&dummy.vdev);
	if (ret) {
		pr_err("Failed to register virtio device: %d", ret);
		device_remove_group(&dummy_platform_dev.dev, &dummy_dev_group);
		platform_device_unregister(&dummy_platform_dev);
		return ret;
	}
	dummy.is_registered = true;

	// Setup debugfs for hot plugging/unplugging outputs
	dummy.debugfs = debugfs_create_dir("virtgpu-dummy", NULL);
	dummy.debugfs_outputs = debugfs_create_dir("outputs", dummy.debugfs);
	for (i = 0; i < virtgpu_dummy_max_outputs; i++) {
		snprintf(name, ARRAY_SIZE(name), "%lu", i);
		dummy.debugfs_output_dir[i] =
			debugfs_create_dir(name, dummy.debugfs_outputs);
		dummy.outputs[i].debugfs_enabled =
			debugfs_create_file("enabled",
								0600,
								dummy.debugfs_output_dir[i],
								(void *) i,
								&debugfs_output_file_operations);
	}

	return 0;
}

static void virtio_gpu_dummy_exit(void)
{
	if (!dummy.is_registered)
		return;

	dummy.is_registered = false;

	debugfs_remove(dummy.debugfs);
	unregister_virtio_device(&dummy.vdev);
	device_remove_group(&dummy_platform_dev.dev, &dummy_dev_group);
	platform_device_unregister(&dummy_platform_dev);
}

module_init(virtio_gpu_dummy_init);
module_exit(virtio_gpu_dummy_exit);
