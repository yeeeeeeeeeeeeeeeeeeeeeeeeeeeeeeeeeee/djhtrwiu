/*
 * Copyright (c) 2020 MediaTek Inc.
 * Author: JB Tsai <jb.tsai@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/platform_device.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/cdev.h>

#include "dma_buf_driver.h"
#include "dma_buf_dbgfs.h"
#include "dma_buf_core.h"

static ssize_t show_dma_buf_test(struct device *dev,
				   struct device_attribute *attr, char *buf)
{
	int count = 0;
	struct dbuf_alloc alloc_buf = {0};
	struct dbuf_free free_buf = {0};

	alloc_buf.type = DBUF_TYPE_ALLOC;
	alloc_buf.req_size = 0x100;
	alloc_buf.exp_flag = 1;

	dbuf_alloc(&alloc_buf);
	count += scnprintf(buf + count, 2*PAGE_SIZE - count,
			 "alloc buf handle=%x buf_size=%x iova_addr=%x iova_size=%x exp_fd=%x\n",
			 alloc_buf.handle,
			 alloc_buf.buf_size,
			 alloc_buf.iova_addr,
			 alloc_buf.iova_size,
			 alloc_buf.exp_fd);

	free_buf.handle = alloc_buf.handle;
	dbuf_free(&free_buf);
	return count;
}

static ssize_t set_dma_buf_test(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)
{
	unsigned int core = 0;
	int ret = 0;

	ret = kstrtouint(buf, 10, &core);
	if (ret) {
		dev_notice(dev, "input parameter is worng\n");
		return count;
	}

	return count;
}


DEVICE_ATTR(dma_buf_test, 0644, show_dma_buf_test,
	    set_dma_buf_test);

static struct attribute *dma_buf_sysfs_entries[] = {
	&dev_attr_dma_buf_test.attr,
	NULL,
};

static const struct attribute_group dma_buf_attr_group = {
	.attrs = dma_buf_sysfs_entries,
};

int dma_buf_create_sysfs(struct device *dev)
{
	int ret;

	ret = sysfs_create_group(&dev->kobj, &dma_buf_attr_group);
	if (ret)
		dev_notice(dev, "create sysfs group error, %d\n", ret);

	return ret;
}

void dma_buf_remove_sysfs(struct device *dev)
{
	sysfs_remove_group(&dev->kobj, &dma_buf_attr_group);
}

