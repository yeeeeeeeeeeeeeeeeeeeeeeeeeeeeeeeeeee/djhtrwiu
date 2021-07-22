// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/init.h>
#include <linux/platform_device.h>
#include <linux/of_platform.h>
#include <linux/module.h>

static int apu_combo_iommu_probe(struct platform_device *pdev)
{
	dev_info(&pdev->dev, "apu_combo_iommu_probe\n");
	return 0;
}

static int apu_combo_iommu_remove(struct platform_device *pdev)
{
	dev_info(&pdev->dev, "apu_dual_iommu_remoove\n");
	return 0;
}

static const struct of_device_id apu_combo_iommu[] = {
	{ .compatible = "mediatek,apu_combo_iommu0"},
	{ .compatible = "mediatek,apu_combo_iommu1"},
	{},
};

MODULE_DEVICE_TABLE(of, apu_combo_iommu);

static struct platform_driver apu_combo_iommu_driver = {
	.probe = apu_combo_iommu_probe,
	.remove = apu_combo_iommu_remove,
	.driver = {
		.name = "apu_combo_iommu",
		.of_match_table = of_match_ptr(apu_combo_iommu),
	},
};

module_platform_driver(apu_combo_iommu_driver);

MODULE_DESCRIPTION("APU Combo IOMMU");
MODULE_LICENSE("GPL v2");
