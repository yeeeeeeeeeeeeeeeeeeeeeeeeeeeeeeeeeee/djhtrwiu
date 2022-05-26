/* SPDX-License-Identifier: GPL-2.0 */

#ifndef __RESET_MT2701_H__
#define __RESET_MT2701_H__

#include <linux/reset/reset-mediatek-sysclk.h>

#if defined(CONFIG_COMMON_CLK_MT2701_ETHSYS)
static u16 mt2701_eth_rst_ofs[] = { 0x34, };
static const struct mtk_clk_rst_desc mt2701_eth_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2701_eth_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2701_eth_rst_ofs),
};
#endif

#if defined(CONFIG_COMMON_CLK_MT2701_G3DSYS)
static u16 mt2701_g3d_rst_ofs[] = { 0xc, };
static const struct mtk_clk_rst_desc mt2701_g3d_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2701_g3d_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2701_g3d_rst_ofs),
};
#endif

#if defined(CONFIG_COMMON_CLK_MT2701_HIFSYS)
static u16 mt2701_hif_rst_ofs[] = { 0x34, };
static const struct mtk_clk_rst_desc mt2701_hif_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2701_hif_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2701_hif_rst_ofs),
};
#endif

static u16 mt2701_infrasys_rst_ofs[] = { 0x30, 0x34, };
static u16 mt2701_pericfg_rst_ofs[] = { 0x0, 0x4, };
static const struct mtk_clk_rst_desc mt2701_infrasys_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2701_infrasys_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2701_infrasys_rst_ofs),
};
static const struct mtk_clk_rst_desc mt2701_pericfg_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2701_pericfg_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2701_pericfg_rst_ofs),
};

#endif
