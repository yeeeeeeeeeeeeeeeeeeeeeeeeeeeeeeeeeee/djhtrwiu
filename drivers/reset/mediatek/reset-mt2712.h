/* SPDX-License-Identifier: GPL-2.0 */

#ifndef __RESET_MT2712_H__
#define __RESET_MT2712_H__

#include <linux/reset/reset-mediatek-sysclk.h>

static u16 mt2712_infrasys_rst_ofs[] = { 0x30, 0x34, };
static u16 mt2712_pericfg_rst_ofs[] = { 0x0, 0x4, };
static const struct mtk_clk_rst_desc mt2712_infrasys_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2712_infrasys_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2712_infrasys_rst_ofs),
};
static const struct mtk_clk_rst_desc mt2712_pericfg_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2712_pericfg_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2712_pericfg_rst_ofs),
};

#endif
