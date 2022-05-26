/* SPDX-License-Identifier: GPL-2.0 */

#ifndef __RESET_MT7622_H__
#define __RESET_MT7622_H__

#include <linux/reset/reset-mediatek-sysclk.h>

#if defined(CONFIG_COMMON_CLK_MT7622_ETHSYS)
static u16 mt7622_eth_rst_ofs[] = { 0x34, };
static const struct mtk_clk_rst_desc mt7622_eth_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt7622_eth_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt7622_eth_rst_ofs),
};
#endif

#if defined(CONFIG_COMMON_CLK_MT7622_HIFSYS)
static u16 mt7622_hif_rst_ofs[] = { 0x34, };
static const struct mtk_clk_rst_desc mt7622_hif_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt7622_hif_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt7622_hif_rst_ofs),
};
#endif

static u16 mt7622_infrasys_rst_ofs[] = { 0x30, };
static u16 mt7622_pericfg_rst_ofs[] = { 0x0, 0x4, };
static const struct mtk_clk_rst_desc mt7622_infrasys_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt7622_infrasys_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt7622_infrasys_rst_ofs),
};
static const struct mtk_clk_rst_desc mt7622_pericfg_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt7622_pericfg_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt7622_pericfg_rst_ofs),
};

#endif
