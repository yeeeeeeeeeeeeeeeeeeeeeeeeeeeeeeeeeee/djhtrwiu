/* SPDX-License-Identifier: GPL-2.0 */

#ifndef __RESET_MT8186_H__
#define __RESET_MT8186_H__

#include <dt-bindings/reset/mt8186-resets.h>
#include <linux/reset/reset-mediatek-sysclk.h>

static u16 mt8186_infra_ao_idx_map[] = {
	[MT8186_INFRA_THERMAL_CTRL_RST] = 0 * RST_NR_PER_BANK + 0,
	[MT8186_INFRA_PTP_CTRL_RST] = 1 * RST_NR_PER_BANK + 0,
};

static u16 mt8186_infra_ao_rst_ofs[] = {
	INFRA_RST0_SET_OFFSET,
	INFRA_RST1_SET_OFFSET,
	INFRA_RST2_SET_OFFSET,
	INFRA_RST3_SET_OFFSET,
};

static struct mtk_clk_rst_desc mt8186_rst_desc = {
	.version = MTK_RST_SET_CLR,
	.rst_bank_ofs = mt8186_infra_ao_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt8186_infra_ao_rst_ofs),
	.rst_idx_map = mt8186_infra_ao_idx_map,
	.rst_idx_map_nr = ARRAY_SIZE(mt8186_infra_ao_idx_map),
};

#endif
