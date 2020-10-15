// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2014 MediaTek Inc.
 * Author: James Liao <jamesjj.liao@mediatek.com>
 */

#include <linux/clk-provider.h>
#include <linux/device.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/soc/mediatek/mtk-mmsys.h>

#include "../../gpu/drm/mediatek/mtk_drm_ddp.h"
#include "../../gpu/drm/mediatek/mtk_drm_ddp_comp.h"

#define DISP_REG_CONFIG_DISP_OVL0_MOUT_EN	0x040
#define DISP_REG_CONFIG_DISP_OVL1_MOUT_EN	0x044
#define DISP_REG_CONFIG_DISP_OD_MOUT_EN		0x048
#define DISP_REG_CONFIG_DISP_GAMMA_MOUT_EN	0x04c
#define DISP_REG_CONFIG_DISP_UFOE_MOUT_EN	0x050
#define DISP_REG_CONFIG_DISP_COLOR0_SEL_IN	0x084
#define DISP_REG_CONFIG_DISP_COLOR1_SEL_IN	0x088
#define DISP_REG_CONFIG_DSIE_SEL_IN		0x0a4
#define DISP_REG_CONFIG_DSIO_SEL_IN		0x0a8
#define DISP_REG_CONFIG_DPI_SEL_IN		0x0ac
#define DISP_REG_CONFIG_DISP_RDMA2_SOUT		0x0b8
#define DISP_REG_CONFIG_DISP_RDMA0_SOUT_EN	0x0c4
#define DISP_REG_CONFIG_DISP_RDMA1_SOUT_EN	0x0c8
#define DISP_REG_CONFIG_MMSYS_CG_CON0		0x100

#define DISP_REG_CONFIG_DISP_OVL_MOUT_EN	0x030
#define DISP_REG_CONFIG_OUT_SEL			0x04c
#define DISP_REG_CONFIG_DSI_SEL			0x050
#define DISP_REG_CONFIG_DPI_SEL			0x064

#define MT8183_DISP_OVL0_MOUT_EN		0xf00
#define MT8183_DISP_OVL0_2L_MOUT_EN		0xf04
#define MT8183_DISP_OVL1_2L_MOUT_EN		0xf08
#define MT8183_DISP_DITHER0_MOUT_EN		0xf0c
#define MT8183_DISP_PATH0_SEL_IN		0xf24
#define MT8183_DISP_DSI0_SEL_IN			0xf2c
#define MT8183_DISP_DPI0_SEL_IN			0xf30
#define MT8183_DISP_RDMA0_SOUT_SEL_IN		0xf50
#define MT8183_DISP_RDMA1_SOUT_SEL_IN		0xf54

#define OVL0_2L_MOUT_EN_DISP_PATH0			BIT(0)
#define OVL1_2L_MOUT_EN_RDMA1				BIT(4)
#define DITHER0_MOUT_IN_DSI0				BIT(0)
#define DISP_PATH0_SEL_IN_OVL0_2L			0x1
#define DSI0_SEL_IN_RDMA0				0x1
#define MT8183_DSI0_SEL_IN_RDMA1			0x3
#define MT8183_DPI0_SEL_IN_RDMA0			0x1
#define MT8183_DPI0_SEL_IN_RDMA1			0x2
#define MT8183_RDMA0_SOUT_COLOR0			0x1
#define MT8183_RDMA1_SOUT_DSI0				0x1

#define MT8192_MMSYS_OVL_MOUT_EN		0xf04
#define DISP_OVL0_GO_BLEND				BIT(0)
#define DISP_OVL0_GO_BG					BIT(1)
#define DISP_OVL0_2L_GO_BLEND				BIT(2)
#define DISP_OVL0_2L_GO_BG				BIT(3)
#define MT8192_DISP_OVL0_2L_MOUT_EN		0xf18
#define MT8192_DISP_OVL0_MOUT_EN		0xf1c
#define OVL0_MOUT_EN_DISP_RDMA0				BIT(0)
#define MT8192_DISP_RDMA0_SEL_IN		0xf2c
#define MT8192_RDMA0_SEL_IN_OVL0_2L			0x3
#define MT8192_DISP_RDMA0_SOUT_SEL		0xf30
#define MT8192_DISP_CCORR0_SOUT_SEL		0xf34
#define MT8192_CCORR0_SOUT_AAL0				0x1
#define MT8192_DISP_AAL0_SEL_IN			0xf38
#define MT8192_AAL0_SEL_IN_CCORR0			0x1
#define MT8192_DISP_DITHER0_MOUT_EN		0xf3c
#define MT8192_DITHER0_MOUT_DSI0			BIT(0)
#define MT8192_DISP_DSI0_SEL_IN			0xf40
#define MT8192_DSI0_SEL_IN_DITHER0			0x1
#define MT8192_DISP_OVL2_2L_MOUT_EN		0xf4c
#define MT8192_OVL2_2L_MOUT_RDMA4			BIT(0)

#define OVL0_MOUT_EN_COLOR0		0x1
#define OD_MOUT_EN_RDMA0		0x1
#define OD1_MOUT_EN_RDMA1		BIT(16)
#define UFOE_MOUT_EN_DSI0		0x1
#define COLOR0_SEL_IN_OVL0		0x1
#define OVL1_MOUT_EN_COLOR1		0x1
#define GAMMA_MOUT_EN_RDMA1		0x1
#define RDMA0_SOUT_DPI0			0x2
#define RDMA0_SOUT_DPI1			0x3
#define RDMA0_SOUT_DSI1			0x1
#define RDMA0_SOUT_DSI2			0x4
#define RDMA0_SOUT_DSI3			0x5
#define RDMA1_SOUT_DPI0			0x2
#define RDMA1_SOUT_DPI1			0x3
#define RDMA1_SOUT_DSI1			0x1
#define RDMA1_SOUT_DSI2			0x4
#define RDMA1_SOUT_DSI3			0x5
#define RDMA2_SOUT_DPI0			0x2
#define RDMA2_SOUT_DPI1			0x3
#define RDMA2_SOUT_DSI1			0x1
#define RDMA2_SOUT_DSI2			0x4
#define RDMA2_SOUT_DSI3			0x5
#define DPI0_SEL_IN_RDMA1		0x1
#define DPI0_SEL_IN_RDMA2		0x3
#define DPI1_SEL_IN_RDMA1		(0x1 << 8)
#define DPI1_SEL_IN_RDMA2		(0x3 << 8)
#define DSI0_SEL_IN_RDMA1		0x1
#define DSI0_SEL_IN_RDMA2		0x4
#define DSI1_SEL_IN_RDMA1		0x1
#define DSI1_SEL_IN_RDMA2		0x4
#define DSI2_SEL_IN_RDMA1		(0x1 << 16)
#define DSI2_SEL_IN_RDMA2		(0x4 << 16)
#define DSI3_SEL_IN_RDMA1		(0x1 << 16)
#define DSI3_SEL_IN_RDMA2		(0x4 << 16)
#define COLOR1_SEL_IN_OVL1		0x1

#define OVL_MOUT_EN_RDMA		0x1
#define BLS_TO_DSI_RDMA1_TO_DPI1	0x8
#define BLS_TO_DPI_RDMA1_TO_DSI		0x2
#define DSI_SEL_IN_BLS			0x0
#define DPI_SEL_IN_BLS			0x0
#define DSI_SEL_IN_RDMA			0x1

#define OVL0_MOUT_EN_OVL0_2L		BIT(4)

struct mtk_mmsys_reg_data {
	u32 ovl0_mout_en;
	u32 ovl0_mout_en_ovl0_2l;
	u32 ovl0_2l_mout_en;
	u32 ovl0_2l_mout_en_rdma0;
	u32 ovl2_2l_mout_en;
	u32 ovl2_2l_mout_en_rdma4;
	u32 rdma0_sel_in;
	u32 rdma0_sel_in_ovl0_2l;
	u32 rdma0_sout_sel_in;
	u32 rdma0_sout_color0;
	u32 ccorr0_sout_sel;
	u32 ccorr0_sout_aal0;
	u32 aal0_sel_in;
	u32 aal0_sel_in_ccorr0;
	u32 dither0_mout_en;
	u32 dither0_mout_dsi0;
	u32 rdma1_sout_sel_in;
	u32 rdma1_sout_dpi0;
	u32 rdma1_sout_dsi0;
	u32 dpi0_sel_in;
	u32 dpi0_sel_in_rdma1;
	u32 dsi0_sel_in;
	u32 dsi0_sel_in_rdma0;
	u32 dsi0_sel_in_dither0;
	u32 dsi0_sel_in_rdma1;
	u32 mmsys_ovl_con;
};

struct mtk_mmsys_driver_data {
	const char *clk_driver;
	const struct mtk_mmsys_reg_data *reg_data;
};

struct mtk_mmsys_private_data {
	void __iomem *config_regs;
	const struct mtk_mmsys_driver_data *data;
};

const struct mtk_mmsys_reg_data mt8173_mmsys_reg_data = {
	.ovl0_mout_en = DISP_REG_CONFIG_DISP_OVL0_MOUT_EN,
	.rdma1_sout_sel_in = DISP_REG_CONFIG_DISP_RDMA1_SOUT_EN,
	.rdma1_sout_dpi0 = RDMA1_SOUT_DPI0,
	.dpi0_sel_in = DISP_REG_CONFIG_DPI_SEL_IN,
	.dpi0_sel_in_rdma1 = DPI0_SEL_IN_RDMA1,
	.dsi0_sel_in = DISP_REG_CONFIG_DSIE_SEL_IN,
	.dsi0_sel_in_rdma1 = DSI0_SEL_IN_RDMA1,
};

const struct mtk_mmsys_reg_data mt8183_mmsys_reg_data = {
	.ovl0_mout_en = MT8183_DISP_OVL0_MOUT_EN,
	.ovl0_mout_en_ovl0_2l = OVL0_MOUT_EN_OVL0_2L,
	.ovl0_2l_mout_en = MT8183_DISP_OVL0_2L_MOUT_EN,
	.ovl0_2l_mout_en_rdma0 = OVL0_2L_MOUT_EN_DISP_PATH0,
	.rdma0_sel_in = MT8183_DISP_PATH0_SEL_IN,
	.rdma0_sel_in_ovl0_2l = DISP_PATH0_SEL_IN_OVL0_2L,
	.rdma0_sout_sel_in = MT8183_DISP_RDMA0_SOUT_SEL_IN,
	.rdma0_sout_color0 = MT8183_RDMA0_SOUT_COLOR0,
	.dither0_mout_en = MT8183_DISP_DITHER0_MOUT_EN,
	.dither0_mout_dsi0 = DITHER0_MOUT_IN_DSI0,
	.rdma1_sout_sel_in = MT8183_DISP_RDMA1_SOUT_SEL_IN,
	.rdma1_sout_dsi0 = MT8183_RDMA1_SOUT_DSI0,
	.dpi0_sel_in = MT8183_DISP_DPI0_SEL_IN,
	.dpi0_sel_in_rdma1 = MT8183_DPI0_SEL_IN_RDMA1,
	.dsi0_sel_in = MT8183_DISP_DSI0_SEL_IN,
	.dsi0_sel_in_rdma0 = DSI0_SEL_IN_RDMA0,
	.dsi0_sel_in_rdma1 = MT8183_DSI0_SEL_IN_RDMA1,
};

const struct mtk_mmsys_reg_data mt8192_mmsys_reg_data = {
	.ovl0_mout_en = MT8192_DISP_OVL0_MOUT_EN,
	.ovl0_2l_mout_en = MT8192_DISP_OVL0_2L_MOUT_EN,
	.ovl0_2l_mout_en_rdma0 = OVL0_MOUT_EN_DISP_RDMA0,
	.ovl2_2l_mout_en = MT8192_DISP_OVL2_2L_MOUT_EN,
	.ovl2_2l_mout_en_rdma4 = MT8192_OVL2_2L_MOUT_RDMA4,
	.rdma0_sel_in = MT8192_DISP_RDMA0_SEL_IN,
	.rdma0_sel_in_ovl0_2l = MT8192_RDMA0_SEL_IN_OVL0_2L,
	.rdma0_sout_sel_in = MT8192_DISP_RDMA0_SOUT_SEL,
	.rdma0_sout_color0 = MT8183_RDMA0_SOUT_COLOR0,
	.ccorr0_sout_sel = MT8192_DISP_CCORR0_SOUT_SEL,
	.ccorr0_sout_aal0 = MT8192_CCORR0_SOUT_AAL0,
	.aal0_sel_in = MT8192_DISP_AAL0_SEL_IN,
	.aal0_sel_in_ccorr0 = MT8192_AAL0_SEL_IN_CCORR0,
	.dither0_mout_en = MT8192_DISP_DITHER0_MOUT_EN,
	.dither0_mout_dsi0 = DITHER0_MOUT_IN_DSI0,
	.rdma1_sout_sel_in = MT8183_DISP_RDMA1_SOUT_SEL_IN,
	.rdma1_sout_dsi0 = MT8183_RDMA1_SOUT_DSI0,
	.dpi0_sel_in = MT8183_DISP_DPI0_SEL_IN,
	.dpi0_sel_in_rdma1 = MT8183_DPI0_SEL_IN_RDMA1,
	.dsi0_sel_in = MT8192_DISP_DSI0_SEL_IN,
	.dsi0_sel_in_dither0 = MT8192_DSI0_SEL_IN_DITHER0,
	.mmsys_ovl_con = MT8192_MMSYS_OVL_MOUT_EN,
};

static const struct mtk_mmsys_driver_data mt8173_mmsys_driver_data = {
	.clk_driver = "clk-mt8173-mm",
	.reg_data = &mt8173_mmsys_reg_data,
};

static const struct mtk_mmsys_driver_data mt8183_mmsys_driver_data = {
	.clk_driver = "clk-mt8183-mm",
	.reg_data = &mt8183_mmsys_reg_data,
};

static const struct mtk_mmsys_driver_data mt8192_mmsys_driver_data = {
	.clk_driver = "clk-mt8192-mm",
	.reg_data = &mt8192_mmsys_reg_data,
};

static unsigned int mtk_mmsys_ddp_mout_en(const struct mtk_mmsys_reg_data *data,
					  enum mtk_ddp_comp_id cur,
					  enum mtk_ddp_comp_id next,
					  unsigned int *addr)
	{
	unsigned int value;

	if (cur == DDP_COMPONENT_OVL0 && next == DDP_COMPONENT_COLOR0) {
		*addr = data->ovl0_mout_en;
		value = OVL0_MOUT_EN_COLOR0;
	} else if (cur == DDP_COMPONENT_OVL0 && next == DDP_COMPONENT_RDMA0) {
		*addr = data->ovl0_mout_en;
		value = OVL_MOUT_EN_RDMA;
	} else if (cur == DDP_COMPONENT_OD0 && next == DDP_COMPONENT_RDMA0) {
		*addr = DISP_REG_CONFIG_DISP_OD_MOUT_EN;
		value = OD_MOUT_EN_RDMA0;
	} else if (cur == DDP_COMPONENT_UFOE && next == DDP_COMPONENT_DSI0) {
		*addr = DISP_REG_CONFIG_DISP_UFOE_MOUT_EN;
		value = UFOE_MOUT_EN_DSI0;
	} else if (cur == DDP_COMPONENT_OVL1 && next == DDP_COMPONENT_COLOR1) {
		*addr = DISP_REG_CONFIG_DISP_OVL1_MOUT_EN;
		value = OVL1_MOUT_EN_COLOR1;
	} else if (cur == DDP_COMPONENT_GAMMA && next == DDP_COMPONENT_RDMA1) {
		*addr = DISP_REG_CONFIG_DISP_GAMMA_MOUT_EN;
		value = GAMMA_MOUT_EN_RDMA1;
	} else if (cur == DDP_COMPONENT_OD1 && next == DDP_COMPONENT_RDMA1) {
		*addr = DISP_REG_CONFIG_DISP_OD_MOUT_EN;
		value = OD1_MOUT_EN_RDMA1;
	} else if (cur == DDP_COMPONENT_OVL0 && next == DDP_COMPONENT_OVL_2L0) {
		*addr = data->ovl0_mout_en;
		value = data->ovl0_mout_en_ovl0_2l;
	} else if (cur == DDP_COMPONENT_OVL_2L0 &&
		   next == DDP_COMPONENT_RDMA0) {
		*addr = data->ovl0_2l_mout_en;
		value = data->ovl0_2l_mout_en_rdma0;
	} else if (cur == DDP_COMPONENT_OVL_2L1 &&
		   next == DDP_COMPONENT_RDMA1) {
		*addr = MT8183_DISP_OVL1_2L_MOUT_EN;
		value = OVL1_2L_MOUT_EN_RDMA1;
	} else if (cur == DDP_COMPONENT_DITHER && next == DDP_COMPONENT_DSI0) {
		*addr = data->dither0_mout_en;
		value = data->dither0_mout_dsi0;
	} else if (cur == DDP_COMPONENT_OVL_2L2 &&
		   next == DDP_COMPONENT_RDMA4) {
		*addr = data->ovl2_2l_mout_en;
		value = data->ovl2_2l_mout_en_rdma4;
	} else {
		value = 0;
	}

	return value;
}

static int mtk_mmsys_ovl_mout_en(const struct mtk_mmsys_reg_data *data,
				 enum mtk_ddp_comp_id cur,
				 enum mtk_ddp_comp_id next,
				 unsigned int *addr)
{
	int value = -1;

	*addr = data->mmsys_ovl_con;
	if (!*addr)
		return value;

	if (cur == DDP_COMPONENT_OVL0 && next == DDP_COMPONENT_OVL_2L0)
		value = DISP_OVL0_GO_BG;
	else if (cur == DDP_COMPONENT_OVL_2L0 && next == DDP_COMPONENT_OVL0)
		value = DISP_OVL0_2L_GO_BG;
	else if (cur == DDP_COMPONENT_OVL0)
		value = DISP_OVL0_GO_BLEND;
	else if (cur == DDP_COMPONENT_OVL_2L0)
		value = DISP_OVL0_2L_GO_BLEND;
	else
		value = -1;

	return value;
}

static unsigned int mtk_mmsys_ddp_sel_in(const struct mtk_mmsys_reg_data *data,
					 enum mtk_ddp_comp_id cur,
					 enum mtk_ddp_comp_id next,
					 unsigned int *addr)
{
	unsigned int value;

	if (cur == DDP_COMPONENT_OVL0 && next == DDP_COMPONENT_COLOR0) {
		*addr = DISP_REG_CONFIG_DISP_COLOR0_SEL_IN;
		value = COLOR0_SEL_IN_OVL0;
	} else if (cur == DDP_COMPONENT_RDMA1 && next == DDP_COMPONENT_DPI0) {
		*addr = data->dpi0_sel_in;
		value = data->dpi0_sel_in_rdma1;
	} else if (cur == DDP_COMPONENT_RDMA1 && next == DDP_COMPONENT_DPI1) {
		*addr = DISP_REG_CONFIG_DPI_SEL_IN;
		value = DPI1_SEL_IN_RDMA1;
	} else if (cur == DDP_COMPONENT_RDMA1 && next == DDP_COMPONENT_DSI0) {
		*addr = data->dsi0_sel_in;
		value = data->dsi0_sel_in_rdma1;
	} else if (cur == DDP_COMPONENT_RDMA1 && next == DDP_COMPONENT_DSI1) {
		*addr = DISP_REG_CONFIG_DSIO_SEL_IN;
		value = DSI1_SEL_IN_RDMA1;
	} else if (cur == DDP_COMPONENT_RDMA1 && next == DDP_COMPONENT_DSI2) {
		*addr = DISP_REG_CONFIG_DSIE_SEL_IN;
		value = DSI2_SEL_IN_RDMA1;
	} else if (cur == DDP_COMPONENT_RDMA1 && next == DDP_COMPONENT_DSI3) {
		*addr = DISP_REG_CONFIG_DSIO_SEL_IN;
		value = DSI3_SEL_IN_RDMA1;
	} else if (cur == DDP_COMPONENT_RDMA2 && next == DDP_COMPONENT_DPI0) {
		*addr = DISP_REG_CONFIG_DPI_SEL_IN;
		value = DPI0_SEL_IN_RDMA2;
	} else if (cur == DDP_COMPONENT_RDMA2 && next == DDP_COMPONENT_DPI1) {
		*addr = DISP_REG_CONFIG_DPI_SEL_IN;
		value = DPI1_SEL_IN_RDMA2;
	} else if (cur == DDP_COMPONENT_RDMA2 && next == DDP_COMPONENT_DSI0) {
		*addr = DISP_REG_CONFIG_DSIE_SEL_IN;
		value = DSI0_SEL_IN_RDMA2;
	} else if (cur == DDP_COMPONENT_RDMA2 && next == DDP_COMPONENT_DSI1) {
		*addr = DISP_REG_CONFIG_DSIO_SEL_IN;
		value = DSI1_SEL_IN_RDMA2;
	} else if (cur == DDP_COMPONENT_RDMA2 && next == DDP_COMPONENT_DSI2) {
		*addr = DISP_REG_CONFIG_DSIE_SEL_IN;
		value = DSI2_SEL_IN_RDMA2;
	} else if (cur == DDP_COMPONENT_RDMA2 && next == DDP_COMPONENT_DSI3) {
		*addr = DISP_REG_CONFIG_DSIE_SEL_IN;
		value = DSI3_SEL_IN_RDMA2;
	} else if (cur == DDP_COMPONENT_OVL1 && next == DDP_COMPONENT_COLOR1) {
		*addr = DISP_REG_CONFIG_DISP_COLOR1_SEL_IN;
		value = COLOR1_SEL_IN_OVL1;
	} else if (cur == DDP_COMPONENT_BLS && next == DDP_COMPONENT_DSI0) {
		*addr = DISP_REG_CONFIG_DSI_SEL;
		value = DSI_SEL_IN_BLS;
	} else if (cur == DDP_COMPONENT_OVL_2L0 &&
		   next == DDP_COMPONENT_RDMA0) {
		*addr = data->rdma0_sel_in;
		value = data->rdma0_sel_in_ovl0_2l;
	} else if (cur == DDP_COMPONENT_RDMA0 && next == DDP_COMPONENT_DSI0) {
		*addr = data->dsi0_sel_in;
		value = data->dsi0_sel_in_rdma0;
	} else if (cur == DDP_COMPONENT_CCORR && next == DDP_COMPONENT_AAL0) {
		*addr = data->aal0_sel_in;
		value = data->aal0_sel_in_ccorr0;
	} else if (cur == DDP_COMPONENT_DITHER && next == DDP_COMPONENT_DSI0) {
		*addr = data->dsi0_sel_in;
		value = data->dsi0_sel_in_dither0;
	} else {
		value = 0;
	}

	return value;
}


static unsigned int mtk_mmsys_ddp_sout_sel(const struct mtk_mmsys_reg_data *data,
					   enum mtk_ddp_comp_id cur,
					   enum mtk_ddp_comp_id next,
					   unsigned int *addr)
{
	unsigned int value;

	if (cur == DDP_COMPONENT_BLS && next == DDP_COMPONENT_DSI0) {
		*addr = DISP_REG_CONFIG_OUT_SEL;
		value = BLS_TO_DSI_RDMA1_TO_DPI1;
	} else if (cur == DDP_COMPONENT_BLS && next == DDP_COMPONENT_DPI0) {
		*addr = DISP_REG_CONFIG_OUT_SEL;
		value = BLS_TO_DPI_RDMA1_TO_DSI;
	} else if (cur == DDP_COMPONENT_RDMA0 && next == DDP_COMPONENT_DPI0) {
		*addr = DISP_REG_CONFIG_DISP_RDMA0_SOUT_EN;
		value = RDMA0_SOUT_DPI0;
	} else if (cur == DDP_COMPONENT_RDMA0 && next == DDP_COMPONENT_DPI1) {
		*addr = DISP_REG_CONFIG_DISP_RDMA0_SOUT_EN;
		value = RDMA0_SOUT_DPI1;
	} else if (cur == DDP_COMPONENT_RDMA0 && next == DDP_COMPONENT_DSI1) {
		*addr = DISP_REG_CONFIG_DISP_RDMA0_SOUT_EN;
		value = RDMA0_SOUT_DSI1;
	} else if (cur == DDP_COMPONENT_RDMA0 && next == DDP_COMPONENT_DSI2) {
		*addr = DISP_REG_CONFIG_DISP_RDMA0_SOUT_EN;
		value = RDMA0_SOUT_DSI2;
	} else if (cur == DDP_COMPONENT_RDMA0 && next == DDP_COMPONENT_DSI3) {
		*addr = DISP_REG_CONFIG_DISP_RDMA0_SOUT_EN;
		value = RDMA0_SOUT_DSI3;
	} else if (cur == DDP_COMPONENT_RDMA1 && next == DDP_COMPONENT_DSI1) {
		*addr = DISP_REG_CONFIG_DISP_RDMA1_SOUT_EN;
		value = RDMA1_SOUT_DSI1;
	} else if (cur == DDP_COMPONENT_RDMA1 && next == DDP_COMPONENT_DSI2) {
		*addr = DISP_REG_CONFIG_DISP_RDMA1_SOUT_EN;
		value = RDMA1_SOUT_DSI2;
	} else if (cur == DDP_COMPONENT_RDMA1 && next == DDP_COMPONENT_DSI3) {
		*addr = DISP_REG_CONFIG_DISP_RDMA1_SOUT_EN;
		value = RDMA1_SOUT_DSI3;
	} else if (cur == DDP_COMPONENT_RDMA1 && next == DDP_COMPONENT_DPI0) {
		*addr = data->rdma1_sout_sel_in;
		value = data->rdma1_sout_dpi0;
	} else if (cur == DDP_COMPONENT_RDMA1 && next == DDP_COMPONENT_DPI1) {
		*addr = DISP_REG_CONFIG_DISP_RDMA1_SOUT_EN;
		value = RDMA1_SOUT_DPI1;
	} else if (cur == DDP_COMPONENT_RDMA2 && next == DDP_COMPONENT_DPI0) {
		*addr = DISP_REG_CONFIG_DISP_RDMA2_SOUT;
		value = RDMA2_SOUT_DPI0;
	} else if (cur == DDP_COMPONENT_RDMA2 && next == DDP_COMPONENT_DPI1) {
		*addr = DISP_REG_CONFIG_DISP_RDMA2_SOUT;
		value = RDMA2_SOUT_DPI1;
	} else if (cur == DDP_COMPONENT_RDMA2 && next == DDP_COMPONENT_DSI1) {
		*addr = DISP_REG_CONFIG_DISP_RDMA2_SOUT;
		value = RDMA2_SOUT_DSI1;
	} else if (cur == DDP_COMPONENT_RDMA2 && next == DDP_COMPONENT_DSI2) {
		*addr = DISP_REG_CONFIG_DISP_RDMA2_SOUT;
		value = RDMA2_SOUT_DSI2;
	} else if (cur == DDP_COMPONENT_RDMA2 && next == DDP_COMPONENT_DSI3) {
		*addr = DISP_REG_CONFIG_DISP_RDMA2_SOUT;
		value = RDMA2_SOUT_DSI3;
	} else if (cur == DDP_COMPONENT_RDMA0 && next == DDP_COMPONENT_COLOR0) {
		*addr = data->rdma0_sout_sel_in;
		value = data->rdma0_sout_color0;
	} else if (cur == DDP_COMPONENT_RDMA1 && next == DDP_COMPONENT_DSI0) {
		*addr = data->rdma1_sout_sel_in;
		value = data->rdma1_sout_dsi0;
	} else if (cur == DDP_COMPONENT_CCORR && next == DDP_COMPONENT_AAL0) {
		*addr = data->ccorr0_sout_sel;
		value = data->ccorr0_sout_aal0;
	} else {
		value = 0;
	}

	return value;
}


void mtk_mmsys_ddp_connect(struct device *dev,
			   enum mtk_ddp_comp_id cur,
			   enum mtk_ddp_comp_id next)
{
	struct mtk_mmsys_private_data *mmsys_priv = dev_get_drvdata(dev);
	const struct mtk_mmsys_reg_data *reg_data = mmsys_priv->data->reg_data;
	void __iomem *config_regs = mmsys_priv->config_regs;
	unsigned int addr, reg;
	int value;

	value = mtk_mmsys_ddp_mout_en(reg_data, cur, next, &addr);
	if (value) {
		reg = readl_relaxed(config_regs + addr) | value;
		writel_relaxed(reg, config_regs + addr);
	}

	value = mtk_mmsys_ddp_sout_sel(reg_data, cur, next, &addr);
	if (value)
		writel_relaxed(value, config_regs + addr);

	value = mtk_mmsys_ddp_sel_in(reg_data, cur, next, &addr);
	if (value) {
		reg = readl_relaxed(config_regs + addr) | value;
		writel_relaxed(reg, config_regs + addr);
	}

	value = mtk_mmsys_ovl_mout_en(reg_data, cur, next, &addr);
	if (value >= 0) {
		reg = readl_relaxed(config_regs + addr) | value;
		writel_relaxed(reg, config_regs + addr);
	}
}
EXPORT_SYMBOL_GPL(mtk_mmsys_ddp_connect);

void mtk_mmsys_ddp_disconnect(struct device *dev,
			      enum mtk_ddp_comp_id cur,
			      enum mtk_ddp_comp_id next)
{
	struct mtk_mmsys_private_data *mmsys_priv = dev_get_drvdata(dev);
	const struct mtk_mmsys_reg_data *reg_data = mmsys_priv->data->reg_data;
	void __iomem *config_regs = mmsys_priv->config_regs;
	unsigned int addr, value, reg;

	value = mtk_mmsys_ddp_mout_en(reg_data, cur, next, &addr);
	if (value) {
		reg = readl_relaxed(config_regs + addr) & ~value;
		writel_relaxed(reg, config_regs + addr);
	}

	value = mtk_mmsys_ddp_sel_in(reg_data, cur, next, &addr);
	if (value) {
		reg = readl_relaxed(config_regs + addr) & ~value;
		writel_relaxed(reg, config_regs + addr);
	}
}
EXPORT_SYMBOL_GPL(mtk_mmsys_ddp_disconnect);

static int mtk_mmsys_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct platform_device *clks;
	struct platform_device *drm;
	struct mtk_mmsys_private_data *mmsys_priv;
	struct resource *mem;
	int ret;

	mmsys_priv = devm_kzalloc(dev, sizeof(*mmsys_priv), GFP_KERNEL);
	if (!mmsys_priv)
		return -ENOMEM;

	mem = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	mmsys_priv->config_regs = devm_ioremap_resource(dev, mem);
	if (IS_ERR(mmsys_priv->config_regs)) {
		ret = PTR_ERR(mmsys_priv->config_regs);
		dev_err(dev, "Failed to ioremap mmsys-config resource: %d\n",
			ret);
		return ret;
	}

	mmsys_priv->data = of_device_get_match_data(&pdev->dev);
	platform_set_drvdata(pdev, mmsys_priv);

	clks = platform_device_register_data(&pdev->dev,
					     mmsys_priv->data->clk_driver,
					     PLATFORM_DEVID_AUTO, NULL, 0);
	if (IS_ERR(clks))
		return PTR_ERR(clks);

	drm = platform_device_register_data(&pdev->dev, "mediatek-drm",
					    PLATFORM_DEVID_AUTO, NULL, 0);
	if (IS_ERR(drm))
		return PTR_ERR(drm);

	return 0;
}

static const struct of_device_id of_match_mtk_mmsys[] = {
	{
		.compatible = "mediatek,mt8173-mmsys",
		.data = &mt8173_mmsys_driver_data,
	},
	{
		.compatible = "mediatek,mt8183-mmsys",
		.data = &mt8183_mmsys_driver_data,
	},
	{
		.compatible = "mediatek,mt8192-mmsys",
		.data = &mt8192_mmsys_driver_data,
	},
	{ }
};

static struct platform_driver mtk_mmsys_drv = {
	.driver = {
		.name = "mtk-mmsys",
		.of_match_table = of_match_mtk_mmsys,
	},
	.probe = mtk_mmsys_probe,
};

builtin_platform_driver(mtk_mmsys_drv);
