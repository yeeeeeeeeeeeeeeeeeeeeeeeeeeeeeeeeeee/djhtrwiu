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

const struct plt_cfg_dfd cfg_dfd = {
//	.version = DFD_V3_0,
//	.sw_version = DFD_SW_V3,
	.nr_header_row = 0,
	.buffer_addr = 0x0c600000,
	.buffer_length = 0x9d000,
	.large_buffer_length = 0x800000,
	.plat_sram_flag1 = 0,
	.plat_sram_flag2 = 0,
	.dfd_disable_devinfo_index = 25,
	.dfd_disable_bit = 12,
	.chip_id_offset = 0x18,
	.chip_id = {'8','1','9','5',0,0,0,0},
};