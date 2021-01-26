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

#include <linux/module.h>
#include <linux/of_platform.h>

#include "dma_buf_dbgfs.h"
#include "dma_buf_driver.h"
#include "dma_buf_core.h"
#include "apusys_core.h"

#define DMA_BUF_DEV_NAME		"dma_buf"

static int dma_buf_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;

	dma_buf_create_sysfs(dev);
	dbuf_init(dev);
	pr_notice("dma_buf probe done\n");

	return 0;
}

static int dma_buf_remove(struct platform_device *pdev)
{
	dma_buf_remove_sysfs(&pdev->dev);
	dbuf_deinit();

	return 0;
}


static const struct of_device_id dma_buf_of_ids[] = {
	{.compatible = "mediatek,apu_dma_buf",},
	{}
};

static struct platform_driver dma_buf_driver = {
	.probe = dma_buf_probe,
	.remove = dma_buf_remove,
	.driver = {
		   .name = DMA_BUF_DEV_NAME,
		   .owner = THIS_MODULE,
		   .of_match_table = dma_buf_of_ids,
	}
};

int dma_buf_init(struct apusys_core_info *info)
{
	int ret = 0;

	ret = platform_driver_register(&dma_buf_driver);
	if (ret != 0) {
		pr_notice("failed to register dma_buf driver");
	}

	return ret;
}

void dma_buf_exit(void)
{
	platform_driver_unregister(&dma_buf_driver);
}

MODULE_LICENSE("GPL");
