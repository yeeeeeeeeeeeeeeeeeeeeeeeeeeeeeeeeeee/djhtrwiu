// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/kconfig.h>
#include <linux/mfd/core.h>
#include <linux/module.h>
#include <linux/mod_devicetable.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/slab.h>

struct apusys_core_dev {
	struct device *dev;
};

static const struct mfd_cell mt8192_apusys_cell[] = {
	{ .name = "apusys_power_remote", },
	{ .name = "apusys", },
	{ .name = "reviser_remote_ex", },
	{ .name = "mtk_mdla", }
};

struct apusys_chips {
	const struct mfd_cell *cells;
	int cell_size;
};

static const struct apusys_chips mt8192_core = {
	.cells = mt8192_apusys_cell,
	.cell_size = ARRAY_SIZE(mt8192_apusys_cell),
};

static int apusys_core_probe(struct platform_device *pdev)
{
	int ret = -ENOMEM;
	struct device *dev = &pdev->dev;
	struct apusys_core_dev *apusys_core;
	const struct apusys_chips *apusys_chip;

	apusys_chip = of_device_get_match_data(dev);
	if (!apusys_chip)
		return -ENODEV;

	apusys_core = devm_kzalloc(dev, sizeof(*apusys_core), GFP_KERNEL);
	if (!apusys_core)
		return -ENOMEM;

	apusys_core->dev = dev;
	platform_set_drvdata(pdev, apusys_core);

	ret = devm_mfd_add_devices(dev, PLATFORM_DEVID_NONE,
				   apusys_chip->cells,
				   apusys_chip->cell_size,
				   NULL, 0, NULL);
	if (ret)
		dev_err(dev, "Failed to create subdevices\n");

	return 0;
}

static int apusys_core_remove(struct platform_device *pdev)
{
	struct apusys_core_dev *apusys_core = dev_get_drvdata(&pdev->dev);

	mfd_remove_devices(apusys_core->dev);
	return 0;
}

static const struct platform_device_id apusys_core_id[] = {
	{ "mtk-apusys-core", 0 },
	{},
};
MODULE_DEVICE_TABLE(platform, apusys_core_id);

static const struct of_device_id apusys_core_of_match[] = {
	{
		.compatible = "mediatek,mt8192-apusys-core",
		.data = &mt8192_core,
	}, {
		/* sentinel */
	},
};
MODULE_DEVICE_TABLE(of, apusys_core_of_match);

static struct platform_driver apusys_core_drv = {
	.probe = apusys_core_probe,
	.remove = apusys_core_remove,
	.driver = {
		.name = "mtk-apusys-core",
		.of_match_table = of_match_ptr(apusys_core_of_match),
	},
	.id_table = apusys_core_id,
};

module_platform_driver(apusys_core_drv);

MODULE_AUTHOR("Flora Fu <flora.fu@mediatek.com>");
MODULE_DESCRIPTION("MediaTek APUSYS MFD Driver");
MODULE_LICENSE("GPL v2");
