/* SPDX-License-Identifier: GPL-2.0 */

#ifndef __RESET_MT8183_H__
#define __RESET_MT8183_H__

#include <linux/reset/reset-mediatek-sysclk.h>

static u16 mt8183_infra_ao_rst_ofs[] = {
	INFRA_RST0_SET_OFFSET,
	INFRA_RST1_SET_OFFSET,
	INFRA_RST2_SET_OFFSET,
	INFRA_RST3_SET_OFFSET,
};

static struct mtk_clk_rst_desc mt8183_rst_desc = {
	.version = MTK_RST_SET_CLR,
	.rst_bank_ofs = mt8183_infra_ao_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt8183_infra_ao_rst_ofs),
};

#endif
