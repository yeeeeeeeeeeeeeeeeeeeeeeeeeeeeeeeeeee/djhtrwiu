/* SPDX-License-Identifier: GPL-2.0 */

#ifndef __RESET_MT7629_H__
#define __RESET_MT7629_H__

#include <linux/reset/reset-mediatek-sysclk.h>

#if defined(CONFIG_COMMON_CLK_MT7629_ETHSYS)
static u16 mt7629_eth_rst_ofs[] = { 0x34, };
static const struct mtk_clk_rst_desc mt7629_eth_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt7629_eth_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt7629_eth_rst_ofs),
};
#endif

#if defined(CONFIG_COMMON_CLK_MT7629_HIFSYS)
static u16 mt7629_hif_rst_ofs[] = { 0x34, };
static const struct mtk_clk_rst_desc mt7629_hif_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt7629_hif_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt7629_hif_rst_ofs),
};
#endif

#endif
