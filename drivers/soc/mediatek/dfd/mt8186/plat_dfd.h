/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __PLAT_DFD_H__
#define __PLAT_DFD_H__

const struct plt_cfg_dfd cfg_dfd = {
	.nr_header_row = 0,
	.buffer_addr = 0xC600000,
	.buffer_length = 0xc5000,
	.large_buffer_length = 0x800000,
	.plat_sram_flag1 = 0,
	.plat_sram_flag2 = 0,
	.dfd_disable_devinfo_index = 25,
	.dfd_disable_bit = 12,
	.chip_id_offset = 0x18,
	.chip_id = {'8', '1', '8', '6', 0, 0, 0, 0},
};

#endif
