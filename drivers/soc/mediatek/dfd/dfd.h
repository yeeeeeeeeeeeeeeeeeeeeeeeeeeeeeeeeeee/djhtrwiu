/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __DFD_H__
#define __DFD_H__

#define DFD_SMC_MAGIC_SETUP (0x99716150)
#define DFD_CACHE_DUMP_ENABLE	1
#define DFD_PARITY_ERR_TRIGGER	2
#define DFD_EXTENDED_DUMP	1

struct dfd_drv {
	u64 base_addr;
	u32 base_addr_msb;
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

#endif
