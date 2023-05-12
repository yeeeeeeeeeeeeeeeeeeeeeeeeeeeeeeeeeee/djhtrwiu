// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2023 MediaTek Inc.
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/pm_runtime.h>
#include <linux/nvmem-consumer.h>
#include <linux/device.h>
#include <linux/debugfs.h>
#include <linux/seq_file.h>
#include <linux/string.h>
#include <linux/sys_soc.h>
#include "mtk-socinfo.h"


static int get_soc_data (char* soc_data, struct efuse_data **efuse_data_infop, 			\
						struct name_data **name_data_infop, unsigned int *efuse_segment_countp, unsigned int *efuse_data_countp)
{
	int status = 0;
	if (strcmp(soc_data, "mt8186") == 0) {
		*efuse_data_infop = &(mtk_mt8186_efuse_data_info[0][0]);
		*name_data_infop = mtk_mt8186_name_data_info;
		*efuse_segment_countp = MT8186_LAST_INDEX;
		*efuse_data_countp = mtk_mt8186_EFUSE_DATA_COUNT;
	}
	else if (strcmp(soc_data, "mt8188") == 0) {
		*efuse_data_infop = &(mtk_mt8188_efuse_data_info[0][0]);
		*name_data_infop = mtk_mt8188_name_data_info;
		*efuse_segment_countp = MT8188_LAST_INDEX;
		*efuse_data_countp = mtk_mt8188_EFUSE_DATA_COUNT;
	}
	else if (strcmp(soc_data, "mt8195") == 0) {
		*efuse_data_infop = &(mtk_mt8195_efuse_data_info[0][0]);
		*name_data_infop = mtk_mt8195_name_data_info;
		*efuse_segment_countp = MT8195_LAST_INDEX;
		*efuse_data_countp = mtk_mt8195_EFUSE_DATA_COUNT;
	}
	else if (strcmp(soc_data, "mt8192") == 0) {
		*efuse_data_infop = &(mtk_mt8192_efuse_data_info[0][0]);
		*name_data_infop = mtk_mt8192_name_data_info;
		*efuse_segment_countp = MT8192_LAST_INDEX;
		*efuse_data_countp = mtk_mt8192_EFUSE_DATA_COUNT;
	}
	else {
		status = -1;
	}
	return status;
}

#if IS_ENABLED(MTK_SOCINFO_DEBUG)
// cat /sys/kernel/debug/mtk-socinfo/socinfo
static int mtk_socinfo_socinfo_debug_show(struct seq_file *m, void *p)
{
// mtk_socinfop related
	struct mtk_socinfo *mtk_socinfop = (struct mtk_socinfo *)m->private;

	seq_printf(m, "SOC Manufacturer:   %s\n", soc_manufacturer);
	seq_printf(m, "SOC Name:           %s\n", mtk_socinfop->name_data->soc_name);
	seq_printf(m, "SOC segment Name:   %s\n", mtk_socinfop->name_data->soc_segment_name);
	seq_printf(m, "Marketing Name:     %s\n", mtk_socinfop->name_data->marketing_name);

	return 0;
}
DEBUG_FOPS_RO(socinfo);


static int mtk_socinfo_create_debug_cmds(struct mtk_socinfo *mtk_socinfop)
{
	struct dentry *mtk_socinfo_dir,  *file_entry;
	const char *d = "/sys/kernel/debug/mtk-socinfo";

	struct mtk_socinfo_dentry {
		const char *name;
		const struct file_operations *fops;
	};

	struct mtk_socinfo_dentry mtk_socinfo_entries[] = {
		MTK_SOCINFO_DENTRY_DATA(socinfo),
	};

	mtk_socinfo_dir = debugfs_create_dir("mtk-socinfo", NULL);
	if (IS_ERR(mtk_socinfo_dir)) {
		dev_err(mtk_socinfop->dev, "%s Cannot create %s\n", MODULE_NAME, d);
		return 0;
	}

	file_entry = debugfs_create_file(mtk_socinfo_entries[0].name, 0664,
						mtk_socinfo_dir, mtk_socinfop,
						mtk_socinfo_entries[0].fops);
	if (IS_ERR(file_entry)) {
			dev_err(mtk_socinfop->dev, "%s Cannot create %s/%s\n", MODULE_NAME, d, mtk_socinfo_entries[0].name);
		return PTR_ERR(file_entry);
	}
	return 0;
}
#endif

// cat /sys/devices/socX/
static int mtk_socinfo_create_socinfo_node(struct mtk_socinfo *mtk_socinfop)
{
	struct soc_device_attribute *attrs;
	struct soc_device *soc_dev;
	static char machine[30] = {0};
	const char *d = "/sys/devices/soc1/";


	attrs = devm_kzalloc(mtk_socinfop->dev, sizeof(*attrs), GFP_KERNEL);
	if (!attrs) {
		dev_err(mtk_socinfop->dev, "%s Cannot create %s, soc_device_attribute failed\n", MODULE_NAME, d);
		return -ENODEV;
	}

	sprintf(machine, "%s (%s)", mtk_socinfop->name_data->marketing_name, mtk_socinfop->name_data->soc_name);
	attrs->family = soc_manufacturer;
	attrs->machine = machine;

	soc_dev = soc_device_register(attrs);
	if (IS_ERR(soc_dev)) {
		dev_err(mtk_socinfop->dev, "%s Cannot create %s, soc_device_register failed\n", MODULE_NAME, d);
		return PTR_ERR(soc_dev);
	}

	pr_info("%s %s SoC detected.\n", MODULE_NAME, attrs->machine);
	return 0;
}

static int mtk_socinfo_get_socinfo_data(struct mtk_socinfo *mtk_socinfop)
{
// soc related
	struct efuse_data *soc_efuse_data_infop = NULL;
	struct name_data *soc_name_data_infop = NULL;
	unsigned int soc_efuse_data_count = 0;
	unsigned int soc_segment_count = 0;
	int get_soc_status = 0;
// loop related
	unsigned int i = 0, j = 0;
	struct efuse_data *soc_temp_efuse_datap;
// nvmem retrieval related
	struct nvmem_cell *cell;
	size_t efuse_bytes;
	char *nvmem_cell_name = "";
	u32 *efuse_temp_bufp;
// match related
	bool match_segment = true;
	bool match_segment_index = -1;

	get_soc_status = get_soc_data(mtk_socinfop->soc_data, &soc_efuse_data_infop, &soc_name_data_infop, &soc_segment_count, &soc_efuse_data_count);
	if (get_soc_status < 0) {
		dev_err(mtk_socinfop->dev, "%s %s does not exist. Failed to get corresponding SOC info.\n", MODULE_NAME, mtk_socinfop->soc_data);
		goto out;
	}

	for (i = 0; i < soc_segment_count; i++) {
		match_segment = true;
		for (j = 0; j < soc_efuse_data_count; j++) {
			soc_temp_efuse_datap = soc_efuse_data_infop + (i * soc_efuse_data_count + j);
			nvmem_cell_name = soc_temp_efuse_datap->nvmem_cell_name;
			cell = nvmem_cell_get(mtk_socinfop->dev, nvmem_cell_name);
			if (IS_ERR_OR_NULL(cell)) {
				dev_err(mtk_socinfop->dev, "%s %s cell not found\n", MODULE_NAME, nvmem_cell_name);
				goto out;
			}
			efuse_temp_bufp = nvmem_cell_read(cell, &efuse_bytes);
			nvmem_cell_put(cell);
			if (*efuse_temp_bufp != soc_temp_efuse_datap->efuse_data) {
				match_segment = false;
				break;
			}
		}
		if (match_segment == true) {
			match_segment_index = i;
			mtk_socinfop->name_data = soc_name_data_infop + i;
		}
	}

out:
	return match_segment_index;
}


static const struct of_device_id mtk_socinfo_id_table[] = {
	{ .compatible = "mediatek,mt8186-socinfo", .data = "mt8186"},
	{ .compatible = "mediatek,mt8188-socinfo", .data = "mt8188"},
	{ .compatible = "mediatek,mt8195-socinfo", .data = "mt8195"},
	{ .compatible = "mediatek,mt8192-socinfo", .data = "mt8192"},
	{ },
};
MODULE_DEVICE_TABLE(of, mtk_socinfo_id_table);


static int mtk_socinfo_probe(struct platform_device *pdev)
{
	struct mtk_socinfo *mtk_socinfop;
	int ret = 0;


	mtk_socinfop = devm_kzalloc(&pdev->dev, sizeof(*mtk_socinfop), GFP_KERNEL);
	if (!mtk_socinfop)
		return -ENOMEM;

	mtk_socinfop->dev = &pdev->dev;
	mtk_socinfop->name_data = &dummy_name_info;
	mtk_socinfop->soc_data = (char *)of_device_get_match_data(mtk_socinfop->dev);
	if (!mtk_socinfop->soc_data) {
		dev_err(mtk_socinfop->dev, "%s %s[%d] no mtk-socinfo platform data found\n", MODULE_NAME, __func__, __LINE__);
		return -EPERM;
	}

	ret = mtk_socinfo_get_socinfo_data(mtk_socinfop);
	if (ret < 0) {
		dev_err(mtk_socinfop->dev, "%s %s[%d] failed to get socinfo data (ret = %d)\n", MODULE_NAME, __func__, __LINE__, ret);
		return ret;
	}

	ret = mtk_socinfo_create_socinfo_node(mtk_socinfop);
	if (ret != 0) {
		dev_err(mtk_socinfop->dev, "%s %s[%d] failed to create socinfo node (ret = %d)\n", MODULE_NAME, __func__, __LINE__, ret);
		return ret;
	}


#if IS_ENABLED(MTK_SOCINFO_DEBUG)
	ret = mtk_socinfo_create_debug_cmds(mtk_socinfop);
		if (ret != 0) {
		dev_err(mtk_socinfop->dev, "%s %s[%d] failed to create socinfo debug node (ret = %d)\n", MODULE_NAME, __func__, __LINE__, ret);
		return ret;
	}
#endif


	return 0;
}

static int mtk_socinfo_remove(struct platform_device *pdev)
{
	pr_info("%s mtk_socinfo_remove\n", MODULE_NAME);
	return 0;
}

static struct platform_driver mtk_socinfo = {
	.probe          = mtk_socinfo_probe,
	.remove         = mtk_socinfo_remove,
	.driver         = {
		.name   = "mtk_socinfo",
		.owner  = THIS_MODULE,
		.of_match_table = mtk_socinfo_id_table,
	},
};
module_platform_driver(mtk_socinfo);
MODULE_AUTHOR("William-TW Chen <william-tw.lin@mediatek.com>");
MODULE_DESCRIPTION("Mediatek socinfo driver");
MODULE_LICENSE("GPL");
