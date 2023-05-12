/* SPDX-License-Identifier: GPL-2.0
 *
 * Copyright (c) 2023 MediaTek Inc.
 */

#ifndef __MTK_SOCINFO_H__
#define __MTK_SOCINFO_H__

#define MODULE_NAME	 "[mtk-socinfo]"


#define DEBUG_FOPS_RO(name)						\
	static int mtk_socinfo_##name##_debug_open(struct inode *inode,		\
					   struct file *filp)		\
	{								\
		return single_open(filp, mtk_socinfo_##name##_debug_show,	\
				   inode->i_private);			\
	}								\
	static const struct file_operations mtk_socinfo_##name##_debug_fops = {	\
		.owner = THIS_MODULE,					\
		.open = mtk_socinfo_##name##_debug_open,			\
		.read = seq_read,					\
		.llseek = seq_lseek,					\
		.release = single_release,				\
	}

#define MTK_SOCINFO_DENTRY_DATA(name)	{__stringify(name), &mtk_socinfo_##name##_debug_fops}

const char *soc_manufacturer = "MediaTek";

struct mtk_socinfo {
	struct device *dev;
	struct name_data *name_data;
	struct efuse_data *efuse_data;
	char *soc_data;
};

struct efuse_data {
	char *nvmem_cell_name;
	u32 efuse_data;
};

struct name_data {
	char *soc_name;
	char *soc_segment_name;
	char *marketing_name;	
};

struct name_data dummy_name_info = {.soc_name = "No Name", .soc_segment_name = "No Name", .marketing_name = "No Name"};

/* begin 8186 info */
enum mt8186_mtk_socinfo_index {
	INDEX_MT8186_1 = 0,
	INDEX_MT8186_2,
	MT8186_LAST_INDEX
};

#define mtk_mt8186_EFUSE_DATA_COUNT 1
static struct efuse_data mtk_mt8186_efuse_data_info[][mtk_mt8186_EFUSE_DATA_COUNT] = {
	[INDEX_MT8186_1] = {{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81861001}},
	[INDEX_MT8186_2] = {{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81862001}},
};

static struct name_data mtk_mt8186_name_data_info[] = {
	[INDEX_MT8186_1] = {.soc_name = "MT8186", .soc_segment_name = "MT8186GV/AZA", .marketing_name = "Kompanio 520"},
	[INDEX_MT8186_2] = {.soc_name = "MT8186T", .soc_segment_name = "MT8186TV/AZA", .marketing_name = "Kompanio 528"},
};
/* end 8186 info */

/* begin 8188 info */
enum mt8188_mtk_socinfo_index {
	INDEX_MT8188_1 = 0,
	INDEX_MT8188_2,
	MT8188_LAST_INDEX
};

#define mtk_mt8188_EFUSE_DATA_COUNT 2
static struct efuse_data mtk_mt8188_efuse_data_info[][mtk_mt8188_EFUSE_DATA_COUNT] = {
	[INDEX_MT8188_1] = {{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81880000},
						{.nvmem_cell_name = "socinfo-data2", .efuse_data = 0x00000010}},
	[INDEX_MT8188_2] = {{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81880000},
						{.nvmem_cell_name = "socinfo-data2", .efuse_data = 0x00000011}},
};

static struct name_data mtk_mt8188_name_data_info[] = {
	[INDEX_MT8188_1] = {.soc_name = "MT8188", .soc_segment_name = "MT8188GV/AZA", .marketing_name = "Kompanio 830"},
	[INDEX_MT8188_2] = {.soc_name = "MT8188", .soc_segment_name = "MT8188GV/HZA", .marketing_name = "Kompanio 830"},
};
/* end 8188 info */

/* begin 8195 info */
enum mt8195_mtk_socinfo_index {
	INDEX_MT8195_1 = 0,
	INDEX_MT8195_2,
	INDEX_MT8195_3,
	INDEX_MT8195_4,
	MT8195_LAST_INDEX
};

#define mtk_mt8195_EFUSE_DATA_COUNT 1
static struct efuse_data mtk_mt8195_efuse_data_info[][mtk_mt8195_EFUSE_DATA_COUNT] = {
	[INDEX_MT8195_1] = {{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81950300}},
	[INDEX_MT8195_2] = {{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81950304}},
	[INDEX_MT8195_3] = {{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81950400}},
	[INDEX_MT8195_4] = {{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81950404}},
};

static struct name_data mtk_mt8195_name_data_info[] = {
	[INDEX_MT8195_1] = {.soc_name = "MT8195", .soc_segment_name = "MT8195GV/EZA", .marketing_name = "Kompanio 1200"},
	[INDEX_MT8195_2] = {.soc_name = "MT8195", .soc_segment_name = "MT8195GV/EHZA", .marketing_name = "Kompanio 1200"},
	[INDEX_MT8195_3] = {.soc_name = "MT8195T", .soc_segment_name = "MT8195TV/EZA", .marketing_name = "Kompanio 1380"},
	[INDEX_MT8195_4] = {.soc_name = "MT8195T", .soc_segment_name = "MT8195TV/EHZA", .marketing_name = "Kompanio 1380"},
};
/* end 8195 info */

/* begin 8192 info */
enum mt8192_mtk_socinfo_index {
	INDEX_MT8192_1 = 0,
	INDEX_MT8192_2,
	MT8192_LAST_INDEX
};

#define mtk_mt8192_EFUSE_DATA_COUNT 2
static struct efuse_data mtk_mt8192_efuse_data_info[][mtk_mt8192_EFUSE_DATA_COUNT] = {
	[INDEX_MT8192_1] = {{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x00001100},
						{.nvmem_cell_name = "socinfo-data2", .efuse_data = 0x00040080}},
	[INDEX_MT8192_2] = {{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x00000100},
						{.nvmem_cell_name = "socinfo-data2", .efuse_data = 0x000400C0}},
};

static struct name_data mtk_mt8192_name_data_info[] = {
	[INDEX_MT8192_1] = {.soc_name = "MT8192", .soc_segment_name = "MT8192V/AZA", .marketing_name = "Kompanio 820"},
	[INDEX_MT8192_2] = {.soc_name = "MT8192T", .soc_segment_name = "MT8192V/ATZA", .marketing_name = "Kompanio 828"},
};
/* end 8192 info */

#endif /* __MTK_SOCINFO_H__ */
