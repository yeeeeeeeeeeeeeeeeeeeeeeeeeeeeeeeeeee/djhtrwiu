/*
 * Copyright (C) 2016 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See http://www.gnu.org/licenses/gpl-2.0.html for more details.
 */

#ifndef __DFD_H__
#define __DFD_H__

#define DFD_SMC_MAGIC_SETUP (0x99716150)
#define DFD_CACHE_DUMP_ENABLE	1
#define DFD_PARITY_ERR_TRIGGER	2

struct dfd_drv {
	unsigned long base_addr;
	unsigned int base_addr_msb;
	unsigned long chain_length;
	unsigned long rg_dfd_timeout;
	unsigned int enabled;
	unsigned int cachedump_en;
	unsigned int mem_reserve;
	unsigned int l2c_trigger;
};

struct plt_cfg_dfd {
	unsigned int version;
	unsigned int sw_version;
	unsigned int nr_header_row;
	unsigned long long buffer_addr;
	unsigned long buffer_length;
	unsigned long large_buffer_length;
	unsigned long plat_sram_flag1;
	unsigned long plat_sram_flag2;
	unsigned long dfd_bypass_efuse_check;
	long dfd_disable_devinfo_index;
	long dfd_disable_bit;
	unsigned long chip_id_offset;
	char chip_id[8];
};

extern unsigned int check_dfd_support(void);
extern unsigned int dfd_infra_base(void);
extern unsigned int dfd_ap_addr_offset(void);
extern int mtk_dbgtop_dfd_count_en(int value);
extern int mtk_dbgtop_dfd_therm1_dis(int value);
extern int mtk_dbgtop_dfd_therm2_dis(int value);
extern int mtk_dbgtop_dfd_timeout(int value_abnormal, int value_normal);

#ifdef CONFIG_ARM64
#define MTK_SIP_SMC_AARCH_BIT                   0x40000000
#else
#define MTK_SIP_SMC_AARCH_BIT                   0x00000000
#endif
#define MTK_SIP_KERNEL_DFD \
        (0x82000205 | MTK_SIP_SMC_AARCH_BIT)


#endif
