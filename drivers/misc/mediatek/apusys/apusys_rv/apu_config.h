/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#ifndef __APU_CONFIG_H__
#define __APU_CONFIG_H__

struct apu_ipi_config {
	u64 in_buf_da;
	u64 out_buf_da;
} __attribute__((__packed__));

struct vpu_init_info {
	uint32_t vpu_num;
	uint32_t cfg_addr;
	uint32_t cfg_size;
	uint32_t algo_info_ptr[3 * 2];
	uint32_t rst_vec[3];
	uint32_t dmem_addr[3];
	uint32_t imem_addr[3];
	uint32_t iram_addr[3];
	uint32_t cmd_addr[3];
	uint32_t log_addr[3];
	uint32_t log_size[3];
} __attribute__((__packed__));

struct apusys_chip_data {
	uint32_t s_code;
	uint32_t b_code;
	uint32_t r_code;
	uint32_t a_code;
} __attribute__((__packed__));

struct logger_init_info {
	uint32_t iova;
} __attribute__((__packed__));

struct reviser_init_info {
	uint32_t boundary;
	uint64_t dram[32];
} __attribute__ ((__packed__));


struct config {
	u32 ramdump_offset;
	u32 ramdump_type;
	u64 time_offset;
	struct apu_ipi_config ipi;
	struct vpu_init_info st_vpu_init_info;
	struct apusys_chip_data chip_data;
	struct logger_init_info st_logger_init_info;
	struct reviser_init_info reviser_init_info;
} __attribute__((__packed__));

void apu_ipi_config_remove(struct mtk_apu *apu);
int apu_ipi_config_init(struct mtk_apu *apu);

#endif /* __APU_CONFIG_H__ */


