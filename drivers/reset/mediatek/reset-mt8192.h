/* SPDX-License-Identifier: GPL-2.0 */

#ifndef __RESET_MT8192_H__
#define __RESET_MT8192_H__

#include <dt-bindings/reset/mt8192-resets.h>
#include <linux/reset/reset-mediatek-sysclk.h>

static u16 mt8192_infra_ao_idx_map[] = {
	[MT8192_INFRA_RST0_THERM_CTRL_SWRST] = 0 * RST_NR_PER_BANK + 0,
	[MT8192_INFRA_RST2_PEXTP_PHY_SWRST] = 2 * RST_NR_PER_BANK + 15,
	[MT8192_INFRA_RST3_THERM_CTRL_PTP_SWRST] = 3 * RST_NR_PER_BANK + 5,
	[MT8192_INFRA_RST4_PCIE_TOP_SWRST] = 4 * RST_NR_PER_BANK + 1,
	[MT8192_INFRA_RST4_THERM_CTRL_MCU_SWRST] = 4 * RST_NR_PER_BANK + 12,
};

static u16 mt8192_infra_ao_rst_ofs[] = {
	INFRA_RST0_SET_OFFSET,
	INFRA_RST1_SET_OFFSET,
	INFRA_RST2_SET_OFFSET,
	INFRA_RST3_SET_OFFSET,
	INFRA_RST4_SET_OFFSET,
};

static struct mtk_clk_rst_desc mt8192_rst_desc = {
	.version = MTK_RST_SET_CLR,
	.rst_bank_ofs = mt8192_infra_ao_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt8192_infra_ao_rst_ofs),
	.rst_idx_map = mt8192_infra_ao_idx_map,
	.rst_idx_map_nr = ARRAY_SIZE(mt8192_infra_ao_idx_map),
};

#endif
