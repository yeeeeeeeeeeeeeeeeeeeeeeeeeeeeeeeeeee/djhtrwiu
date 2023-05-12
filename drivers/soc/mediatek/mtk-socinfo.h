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

// #define GET_SOC_EFUSE_DATA_COUNT(socname)   mtk_##socname##_EFUSE_DATA_COUNT
// #define GET_SOC_EFUSE_DATA_INFO(socname)    mtk_##socname##_efuse_data_info

#define GET_SOCINFO_DATA(socname)						\
	static int mtk_socinfo_get_##socname##_socinfo_data(struct mtk_socinfo *mtk_socinfop)		\
	{						\
		struct nvmem_cell *cell;						\
		u32 *efuse_temp_bufp;						\
		struct efuse_data efuse_data_buf[mtk_##socname##_EFUSE_DATA_COUNT] = {0};				\
		size_t efuse_bytes;							\
		unsigned int i = 0, j = 0;					\
		unsigned int mtk_##socname##_parts = sizeof(mtk_##socname##_efuse_data_info)/sizeof(mtk_##socname##_efuse_data_info[0]);\
		char *nvmem_cell_name = "";					\
		bool match_part = true;						\
		bool match_part_index = -1;					\
					\
		for (j = 0; j < mtk_##socname##_EFUSE_DATA_COUNT; j++) {					\
				nvmem_cell_name = (mtk_##socname##_efuse_data_info[0][j]).nvmem_cell_name;					\
				cell = nvmem_cell_get(mtk_socinfop->dev, nvmem_cell_name);					\
				if (IS_ERR_OR_NULL(cell)) {					\
					dev_err(mtk_socinfop->dev, "no %s cell\n", nvmem_cell_name);					\
					return true;					\
				}					\
				efuse_temp_bufp = nvmem_cell_read(cell, &efuse_bytes);					\
				efuse_data_buf[j].nvmem_cell_name = nvmem_cell_name;					\
				efuse_data_buf[j].efuse_data = *efuse_temp_bufp;					\
		}					\
		mtk_socinfop->efuse = efuse_data_buf;					\
					\
		for (i = 0; i < mtk_##socname##_parts; i++) {					\
			match_part = true;				\
			for (j = 0; j < mtk_##socname##_EFUSE_DATA_COUNT; j++) {					\
				if (efuse_data_buf[j].efuse_data != (mtk_##socname##_efuse_data_info[i][j]).efuse_data) {			\
					match_part = false;					\
					break;					\
				}					\
			}					\
			if (match_part == true) {				\
				match_part_index = i;			\
			}				\
		}					\
					\
		mtk_socinfop->efuse = efuse_data_buf;					\
		nvmem_cell_put(cell);					\
					\
		if (match_part_index >= 0) {			\
			dev_err(mtk_socinfop->dev, "Match index %d\n", match_part_index);					\
			mtk_socinfop->name = &(mtk_##socname##_name_data_info[match_part_index]);						\
		}				\
		else {			\
			dev_err(mtk_socinfop->dev, "No Matching MTK SOC\n");					\
		}				\
					\
		return 0;					\
	}


#define MTK_SOCINFO_DENTRY_DATA(name)	{__stringify(name), &mtk_socinfo_##name##_debug_fops}


struct efuse_data {
	char *nvmem_cell_name;
	u32 efuse_data;
};

struct name_data {
	char *soc_name;
	char *soc_part_name;
	char *marketing_name;	
};

struct mtk_socinfo {
	struct device *dev;
	struct name_data *name;
	struct efuse_data *efuse;
};

/* begin 8186 info */
enum mt8186_mtk_socinfo_index {
	INDEX_MT8186_1 = 0,
	INDEX_MT8186_2,
	MT8186_LAST_INDEX
};

#define mtk_mt8186_EFUSE_DATA_COUNT 1
static struct efuse_data mtk_mt8186_efuse_data_info[][mtk_mt8186_EFUSE_DATA_COUNT] = {
	[INDEX_MT8186_1] = {{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81860001}},
	[INDEX_MT8186_2] = {{.nvmem_cell_name = "socinfo-data1", .efuse_data = 0x81862001}},
};


static struct name_data mtk_mt8186_name_data_info[] = {
	[INDEX_MT8186_1] = {.soc_name = "MT8186", .soc_part_name = "MT8186GV/AZA", .marketing_name = "Kompanio 520"},
	[INDEX_MT8186_2] = {.soc_name = "MT8186T", .soc_part_name = "MT8186TV/AZA", .marketing_name = "Kompanio 528"},
};
/* end 8186 info */

#endif /* __MTK_SOCINFO_H__ */
