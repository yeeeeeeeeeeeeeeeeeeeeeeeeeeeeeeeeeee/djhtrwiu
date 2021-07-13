// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <drm/drm_fourcc.h>
#include <linux/clk.h>
#include <linux/component.h>
#include <linux/of_device.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/soc/mediatek/mtk-cmdq.h>

#include "mtk_drm_crtc.h"
#include "mtk_drm_ddp_comp.h"
#include "mtk_drm_drv.h"
#include "mtk_ethdr.h"

#define MIX_EN		0xc
#define MIX_RST		0x14
#define MIX_ROI_SIZE	0x18
#define MIX_DATAPATH_CON	0x1c
#define MIX_ROI_BGCLR	0x20
#define MIX_SRC_CON	0x24
#define MIX_L0_CON	0x28
#define MIX_L0_SRC_SIZE	0x30
#define MIX_L0_OFFSET	0x34
#define MIX_L1_CON	0x40
#define MIX_L1_SRC_SIZE	0x48
#define MIX_L1_OFFSET	0x4c
#define MIX_L2_CON	0x58
#define MIX_L2_SRC_SIZE	0x60
#define MIX_L2_OFFSET	0x64
#define MIX_L3_CON	0x70
#define MIX_L3_SRC_SIZE	0x78
#define MIX_L3_OFFSET	0x7c
#define MIX_FUNC_DCM0	0x120
#define MIX_FUNC_DCM1	0x124

#define HDR_VDO_FE_0804_HDR_DM_FE	0x804
#define HDR_VDO_FE_081C_HDR_DM_FE	0x81c
#define HDR_VDO_FE_09EC_HDR_DM_FE	0x9ec
#define HDR_VDO_FE_0618_HDR_TOP_FE	0x618
#define HDR_VDO_FE_061C_HDR_TOP_FE	0x61c
#define HDR_VDO_FE_06D0_HDR_TOP_FE	0x6d0
#define HDR_VDO_FE_0634_HDR_TOP_FE	0x634

#define HDR_GFX_FE_0100_GFX_DV_WP	0x100
#define HDR_GFX_FE_012C_GFX_DV_WP	0x12c
#define HDR_GFX_FE_0134_GFX_DV_WP	0x134
#define HDR_GFX_FE_0138_GFX_DV_WP	0x138
#define HDR_GFX_FE_013C_GFX_DV_WP	0x13c
#define HDR_GFX_FE_0140_GFX_DV_WP	0x140
#define HDR_GFX_FE_0144_GFX_DV_WP	0x144
#define HDR_GFX_FE_0148_GFX_DV_WP	0x148
#define HDR_GFX_FE_014C_GFX_DV_WP	0x14c
#define HDR_GFX_FE_0150_GFX_DV_WP	0x150
#define HDR_GFX_FE_0154_GFX_DV_WP	0x154
#define HDR_GFX_FE_0204_GFX_HDR_FE	0x204
#define HDR_GFX_FE_021C_GFX_HDR_FE	0x21c
#define HDR_GFX_FE_03EC_GFX_HDR_FE	0x3ec

#define HDR_VDO_BE_0204_VDO_DM_BE	0x204
#define HDR_VDO_BE_0320_VDO_DM_BE	0x320
#define HDR_VDO_BE_03C8_VDO_DM_BE	0x3c8

#define VDO1_CONFIG_SW0_RST_B 0x1d0
#define VDO1_CONFIG_SW1_RST_B 0x1d4
	#define HDR_ASYNC_RESET_BIT (BIT(19) | BIT(20) | BIT(21) | BIT(22) | BIT(23))
#define VDO1_CONFIG_HDR_BE_ASYNC_CFG_WD 0xe70
#define VDO1_CONFIG_HDR_TOP_CFG 0xd00
	#define HDR_ALPHA_SEL_MIXER_IN1 BIT(20)
	#define HDR_ALPHA_SEL_MIXER_IN2 BIT(21)
	#define HDR_ALPHA_SEL_MIXER_IN3 BIT(22)
	#define HDR_ALPHA_SEL_MIXER_IN4 BIT(23)
#define VDO1_CONFIG_MIXER_IN1_ALPHA 0xd30
#define VDO1_CONFIG_MIXER_IN2_ALPHA 0xd34
#define VDO1_CONFIG_MIXER_IN3_ALPHA 0xd38
#define VDO1_CONFIG_MIXER_IN4_ALPHA 0xd3c
#define VDO1_CONFIG_MIXER_IN4_PAD   0xd4c

#define	MIXER_ALPHA_AEN		BIT(8)
#define	MIXER_ALPHA		0xff
#define ETHDR_CLK_NUM		13

enum mtk_ethdr_comp_id {
	ETHDR_MIXER,
	ETHDR_VDO_FE0,
	ETHDR_VDO_FE1,
	ETHDR_GFX_FE0,
	ETHDR_GFX_FE1,
	ETHDR_VDO_BE,
	ETHDR_ADL_DS,
	ETHDR_ID_MAX
};

struct mtk_ethdr_comp {
	struct device *dev;
	void __iomem *regs;
	struct cmdq_client_reg cmdq_base;
};

struct mtk_ethdr {
	void __iomem *top_regs;
	struct cmdq_client_reg top_cmdq_base;
	struct mtk_ethdr_comp ethdr_comp[ETHDR_ID_MAX];
	struct clk_bulk_data ethdr_clk[ETHDR_CLK_NUM];
};

static const char * const ethdr_comp_str[] = {
	"ETHDR_MIXER",
	"ETHDR_VDO_FE0",
	"ETHDR_VDO_FE1",
	"ETHDR_GFX_FE0",
	"ETHDR_GFX_FE1",
	"ETHDR_VDO_BE",
	"ETHDR_ADL_DS",
	"ETHDR_ID_MAX"
};

static const char * const ethdr_clk_str[] = {
	"ethdr_top",
	"mixer",
	"vdo_fe0",
	"vdo_fe1",
	"gfx_fe0",
	"gfx_fe1",
	"vdo_be",
	"adl_ds",
	"vdo_fe0_async",
	"vdo_fe1_async",
	"gfx_fe0_async",
	"gfx_fe1_async",
	"vdo_be_async",
};

static const unsigned int alpha_source_sel[] = {
	HDR_ALPHA_SEL_MIXER_IN1,
	HDR_ALPHA_SEL_MIXER_IN2,
	HDR_ALPHA_SEL_MIXER_IN3,
	HDR_ALPHA_SEL_MIXER_IN4,
};

void mtk_ethdr_layer_on(struct device *dev, unsigned int idx,
			struct cmdq_pkt *cmdq_pkt)
{
	struct mtk_ethdr *priv = dev_get_drvdata(dev);
	struct mtk_ethdr_comp *mixer = &priv->ethdr_comp[ETHDR_MIXER];

	dev_dbg(dev, "%s+ idx:%d", __func__, idx);

	if (idx < 4)
		mtk_ddp_write_mask(cmdq_pkt, BIT(idx), &mixer->cmdq_base,
				   mixer->regs, MIX_SRC_CON, BIT(idx));
}

void mtk_ethdr_layer_off(struct device *dev, unsigned int idx,
			 struct cmdq_pkt *cmdq_pkt)
{
	struct mtk_ethdr *priv = dev_get_drvdata(dev);
	struct mtk_ethdr_comp *mixer = &priv->ethdr_comp[ETHDR_MIXER];

	dev_dbg(dev, "%s+ idx:%d", __func__, idx);

	switch (idx) {
	case 0:
		mtk_ddp_write_mask(cmdq_pkt, 0, &mixer->cmdq_base,
				   mixer->regs, MIX_L0_SRC_SIZE, ~0);
		break;
	case 1:
		mtk_ddp_write_mask(cmdq_pkt, 0, &mixer->cmdq_base,
				   mixer->regs, MIX_L1_SRC_SIZE, ~0);
		break;
	case 2:
		mtk_ddp_write_mask(cmdq_pkt, 0, &mixer->cmdq_base,
				   mixer->regs, MIX_L2_SRC_SIZE, ~0);
		break;
	case 3:
		mtk_ddp_write_mask(cmdq_pkt, 0, &mixer->cmdq_base,
				   mixer->regs, MIX_L3_SRC_SIZE, ~0);
		break;
	default:
		dev_dbg(dev, "%s Wrong layer ID\n", __func__);
		break;
	}
}

void mtk_ethdr_layer_config(struct device *dev, unsigned int idx,
			    struct mtk_plane_state *state,
			    struct cmdq_pkt *cmdq_pkt)
{
	struct mtk_ethdr *priv = dev_get_drvdata(dev);
	struct mtk_ethdr_comp *mixer = &priv->ethdr_comp[ETHDR_MIXER];
	struct mtk_plane_pending_state *pending = &state->pending;
	unsigned int src_size = (pending->height << 16) | pending->width;
	unsigned int offset = (pending->y << 16) | pending->x;
	unsigned int alpha_con = 0;
	unsigned int fmt = 0;

	fmt = state->pending.format;

	if (state->base.fb && state->base.fb->format->has_alpha) {
		alpha_con = MIXER_ALPHA_AEN | MIXER_ALPHA;
		mtk_ddp_write_mask(cmdq_pkt, 0, &priv->top_cmdq_base, priv->top_regs,
				   VDO1_CONFIG_HDR_TOP_CFG, alpha_source_sel[idx]);
	} else {
		mtk_ddp_write_mask(cmdq_pkt, ~0, &priv->top_cmdq_base, priv->top_regs,
				   VDO1_CONFIG_HDR_TOP_CFG, alpha_source_sel[idx]);
	}

	switch (idx) {
	case 0:
		mtk_ddp_write_mask(cmdq_pkt, src_size, &mixer->cmdq_base,
				   mixer->regs, MIX_L0_SRC_SIZE, ~0);
		mtk_ddp_write_mask(cmdq_pkt, offset, &mixer->cmdq_base,
				   mixer->regs, MIX_L0_OFFSET, ~0);
		mtk_ddp_write_mask(cmdq_pkt, alpha_con, &mixer->cmdq_base,
				   mixer->regs, MIX_L0_CON, 0x1ff);
		break;
	case 1:
		mtk_ddp_write_mask(cmdq_pkt, src_size, &mixer->cmdq_base,
				   mixer->regs, MIX_L1_SRC_SIZE, ~0);
		mtk_ddp_write_mask(cmdq_pkt, offset, &mixer->cmdq_base,
				   mixer->regs, MIX_L1_OFFSET, ~0);
		mtk_ddp_write_mask(cmdq_pkt, alpha_con, &mixer->cmdq_base,
				   mixer->regs, MIX_L1_CON, 0x1ff);
		break;
	case 2:
		mtk_ddp_write_mask(cmdq_pkt, src_size, &mixer->cmdq_base,
				   mixer->regs, MIX_L2_SRC_SIZE, ~0);
		mtk_ddp_write_mask(cmdq_pkt, offset, &mixer->cmdq_base,
				   mixer->regs, MIX_L2_OFFSET, ~0);
		mtk_ddp_write_mask(cmdq_pkt, alpha_con, &mixer->cmdq_base,
				   mixer->regs, MIX_L2_CON, 0x1ff);
		break;
	case 3:
		mtk_ddp_write_mask(cmdq_pkt, src_size, &mixer->cmdq_base,
				   mixer->regs, MIX_L3_SRC_SIZE, ~0);
		mtk_ddp_write_mask(cmdq_pkt, offset, &mixer->cmdq_base,
				   mixer->regs, MIX_L3_OFFSET, ~0);
		mtk_ddp_write_mask(cmdq_pkt, alpha_con, &mixer->cmdq_base,
				   mixer->regs, MIX_L3_CON, 0x1ff);
		break;
	default:
		dev_dbg(dev, "%s Wrong layer ID\n", __func__);
		break;
	}
}

void mtk_ethdr_config(struct device *dev, unsigned int w,
		      unsigned int h, unsigned int vrefresh,
		      unsigned int bpc, struct cmdq_pkt *cmdq_pkt)
{
	struct mtk_ethdr *priv = dev_get_drvdata(dev);
	struct mtk_ethdr_comp *mixer = &priv->ethdr_comp[ETHDR_MIXER];

	dev_dbg(dev, "%s-w:%d, h:%d\n", __func__, w, h);
	mtk_ddp_write_mask(cmdq_pkt, (h << 16) | (w / 2), &priv->top_cmdq_base,
			   priv->top_regs, VDO1_CONFIG_HDR_BE_ASYNC_CFG_WD, ~0);
	mtk_ddp_write_mask(cmdq_pkt, 0, &priv->top_cmdq_base,
			   priv->top_regs, VDO1_CONFIG_MIXER_IN4_PAD, ~0);
	mtk_ddp_write_mask(cmdq_pkt, (h << 16 | w), &mixer->cmdq_base,
			   mixer->regs, MIX_ROI_SIZE, ~0);
	mtk_ddp_write_mask(cmdq_pkt, 0x01000100, &priv->top_cmdq_base,
			   priv->top_regs, VDO1_CONFIG_MIXER_IN1_ALPHA, ~0);
	mtk_ddp_write_mask(cmdq_pkt, 0x01000100, &priv->top_cmdq_base,
			   priv->top_regs, VDO1_CONFIG_MIXER_IN2_ALPHA, ~0);
	mtk_ddp_write_mask(cmdq_pkt, 0x01000100, &priv->top_cmdq_base,
			   priv->top_regs, VDO1_CONFIG_MIXER_IN3_ALPHA, ~0);
	mtk_ddp_write_mask(cmdq_pkt, 0x01000100, &priv->top_cmdq_base,
			   priv->top_regs, VDO1_CONFIG_MIXER_IN4_ALPHA, ~0);
}

void mtk_ethdr_start(struct device *dev)
{
	struct mtk_ethdr *priv = dev_get_drvdata(dev);
	struct mtk_ethdr_comp *vdo_fe0 = &priv->ethdr_comp[ETHDR_VDO_FE0];
	struct mtk_ethdr_comp *vdo_fe1 = &priv->ethdr_comp[ETHDR_VDO_FE1];
	struct mtk_ethdr_comp *gfx_fe0 = &priv->ethdr_comp[ETHDR_GFX_FE0];
	struct mtk_ethdr_comp *gfx_fe1 = &priv->ethdr_comp[ETHDR_GFX_FE1];
	struct mtk_ethdr_comp *vdo_be = &priv->ethdr_comp[ETHDR_VDO_BE];
	struct mtk_ethdr_comp *mixer = &priv->ethdr_comp[ETHDR_MIXER];

	mtk_ddp_write_mask(NULL, 0xfd, &vdo_fe0->cmdq_base, vdo_fe0->regs,
			   HDR_VDO_FE_0804_HDR_DM_FE, ~0);
	mtk_ddp_write_mask(NULL, 0x80, &vdo_fe0->cmdq_base, vdo_fe0->regs,
			   HDR_VDO_FE_09EC_HDR_DM_FE, ~0);
	mtk_ddp_write_mask(NULL, 0x12e, &vdo_fe0->cmdq_base, vdo_fe0->regs,
			   HDR_VDO_FE_081C_HDR_DM_FE, ~0);
	mtk_ddp_write_mask(NULL, 0x0, &vdo_fe0->cmdq_base, vdo_fe0->regs,
			   HDR_VDO_FE_0618_HDR_TOP_FE, ~0);
	mtk_ddp_write_mask(NULL, 0x2, &vdo_fe0->cmdq_base, vdo_fe0->regs,
			   HDR_VDO_FE_061C_HDR_TOP_FE, ~0);
	mtk_ddp_write_mask(NULL, 0x8001, &vdo_fe0->cmdq_base, vdo_fe0->regs,
			   HDR_VDO_FE_06D0_HDR_TOP_FE, ~0);
	mtk_ddp_write_mask(NULL, 0x8000, &vdo_fe0->cmdq_base, vdo_fe0->regs,
			   HDR_VDO_FE_0634_HDR_TOP_FE, ~0);

	mtk_ddp_write_mask(NULL, 0xfd, &vdo_fe1->cmdq_base, vdo_fe1->regs,
			   HDR_VDO_FE_0804_HDR_DM_FE, ~0);
	mtk_ddp_write_mask(NULL, 0x80, &vdo_fe1->cmdq_base, vdo_fe1->regs,
			   HDR_VDO_FE_09EC_HDR_DM_FE, ~0);
	mtk_ddp_write_mask(NULL, 0x12e, &vdo_fe1->cmdq_base, vdo_fe1->regs,
			   HDR_VDO_FE_081C_HDR_DM_FE, ~0);
	mtk_ddp_write_mask(NULL, 0x0, &vdo_fe1->cmdq_base, vdo_fe1->regs,
			   HDR_VDO_FE_0618_HDR_TOP_FE, ~0);
	mtk_ddp_write_mask(NULL, 0x2, &vdo_fe1->cmdq_base, vdo_fe1->regs,
			   HDR_VDO_FE_061C_HDR_TOP_FE, ~0);
	mtk_ddp_write_mask(NULL, 0x8001, &vdo_fe1->cmdq_base, vdo_fe1->regs,
			   HDR_VDO_FE_06D0_HDR_TOP_FE, ~0);
	mtk_ddp_write_mask(NULL, 0x8000, &vdo_fe1->cmdq_base, vdo_fe1->regs,
			   HDR_VDO_FE_0634_HDR_TOP_FE, ~0);

	mtk_ddp_write_mask(NULL, 0x8001, &gfx_fe0->cmdq_base, gfx_fe0->regs,
			   HDR_GFX_FE_0100_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0xe030, &gfx_fe0->cmdq_base, gfx_fe0->regs,
			   HDR_GFX_FE_012C_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0x1c0, &gfx_fe0->cmdq_base, gfx_fe0->regs,
			   HDR_GFX_FE_0134_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0x1e69, &gfx_fe0->cmdq_base, gfx_fe0->regs,
			   HDR_GFX_FE_0138_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0x1fd7, &gfx_fe0->cmdq_base, gfx_fe0->regs,
			   HDR_GFX_FE_013C_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0xba, &gfx_fe0->cmdq_base, gfx_fe0->regs,
			   HDR_GFX_FE_0140_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0x275, &gfx_fe0->cmdq_base, gfx_fe0->regs,
			   HDR_GFX_FE_0144_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0x3f, &gfx_fe0->cmdq_base, gfx_fe0->regs,
			   HDR_GFX_FE_0148_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0x1f99, &gfx_fe0->cmdq_base, gfx_fe0->regs,
			   HDR_GFX_FE_014C_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0x1ea6, &gfx_fe0->cmdq_base, gfx_fe0->regs,
			   HDR_GFX_FE_0150_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0x1c2, &gfx_fe0->cmdq_base, gfx_fe0->regs,
			   HDR_GFX_FE_0154_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0xfd, &gfx_fe0->cmdq_base, gfx_fe0->regs,
			   HDR_GFX_FE_0204_GFX_HDR_FE, ~0);
	mtk_ddp_write_mask(NULL, 0x80, &gfx_fe0->cmdq_base, gfx_fe0->regs,
			   HDR_GFX_FE_03EC_GFX_HDR_FE, ~0);
	mtk_ddp_write_mask(NULL, 0x20, &gfx_fe0->cmdq_base, gfx_fe0->regs,
			   HDR_GFX_FE_021C_GFX_HDR_FE, ~0);

	mtk_ddp_write_mask(NULL, 0x8001, &gfx_fe1->cmdq_base, gfx_fe1->regs,
			   HDR_GFX_FE_0100_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0xe030, &gfx_fe1->cmdq_base, gfx_fe1->regs,
			   HDR_GFX_FE_012C_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0x1c0, &gfx_fe1->cmdq_base, gfx_fe1->regs,
			   HDR_GFX_FE_0134_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0x1e69, &gfx_fe1->cmdq_base, gfx_fe1->regs,
			   HDR_GFX_FE_0138_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0x1fd7, &gfx_fe1->cmdq_base, gfx_fe1->regs,
			   HDR_GFX_FE_013C_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0xba, &gfx_fe1->cmdq_base, gfx_fe1->regs,
			   HDR_GFX_FE_0140_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0x275, &gfx_fe1->cmdq_base, gfx_fe1->regs,
			   HDR_GFX_FE_0144_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0x3f, &gfx_fe1->cmdq_base, gfx_fe1->regs,
			   HDR_GFX_FE_0148_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0x1f99, &gfx_fe1->cmdq_base, gfx_fe1->regs,
			   HDR_GFX_FE_014C_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0x1ea6, &gfx_fe1->cmdq_base, gfx_fe1->regs,
			   HDR_GFX_FE_0150_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0x1c2, &gfx_fe1->cmdq_base, gfx_fe1->regs,
			   HDR_GFX_FE_0154_GFX_DV_WP, ~0);
	mtk_ddp_write_mask(NULL, 0xfd, &gfx_fe1->cmdq_base, gfx_fe1->regs,
			   HDR_GFX_FE_0204_GFX_HDR_FE, ~0);
	mtk_ddp_write_mask(NULL, 0x80, &gfx_fe1->cmdq_base, gfx_fe1->regs,
			   HDR_GFX_FE_03EC_GFX_HDR_FE, ~0);
	mtk_ddp_write_mask(NULL, 0x20, &gfx_fe1->cmdq_base, gfx_fe1->regs,
			   HDR_GFX_FE_021C_GFX_HDR_FE, ~0);

	mtk_ddp_write_mask(NULL, 0x7e, &vdo_be->cmdq_base, vdo_be->regs,
			   HDR_VDO_BE_0204_VDO_DM_BE, ~0);
	mtk_ddp_write_mask(NULL, 0x00, &vdo_be->cmdq_base, vdo_be->regs,
			   HDR_VDO_BE_0320_VDO_DM_BE, ~0);
	mtk_ddp_write_mask(NULL, 0x01, &vdo_be->cmdq_base, vdo_be->regs,
			   HDR_VDO_BE_03C8_VDO_DM_BE, ~0);

	mtk_ddp_write_mask(NULL, 0xffffffff, &mixer->cmdq_base, mixer->regs,
			   MIX_FUNC_DCM0, ~0);
	mtk_ddp_write_mask(NULL, 0xffffffff, &mixer->cmdq_base, mixer->regs,
			   MIX_FUNC_DCM1, ~0);
	mtk_ddp_write_mask(NULL, 0x00000888, &mixer->cmdq_base, mixer->regs,
			   MIX_DATAPATH_CON, ~0);
	mtk_ddp_write_mask(NULL, 0x000021ff, &mixer->cmdq_base, mixer->regs,
			   MIX_L0_CON, ~0);
	mtk_ddp_write_mask(NULL, 0x000021ff, &mixer->cmdq_base, mixer->regs,
			   MIX_L1_CON, ~0);
	mtk_ddp_write_mask(NULL, 0x000021ff, &mixer->cmdq_base, mixer->regs,
			   MIX_L2_CON, ~0);
	mtk_ddp_write_mask(NULL, 0x000021ff, &mixer->cmdq_base, mixer->regs,
			   MIX_L3_CON, ~0);
	mtk_ddp_write_mask(NULL, 0x0, &mixer->cmdq_base, mixer->regs,
			   MIX_L0_SRC_SIZE, ~0);
	mtk_ddp_write_mask(NULL, 0x0, &mixer->cmdq_base, mixer->regs,
			   MIX_L1_SRC_SIZE, ~0);
	mtk_ddp_write_mask(NULL, 0x0, &mixer->cmdq_base, mixer->regs,
			   MIX_L2_SRC_SIZE, ~0);
	mtk_ddp_write_mask(NULL, 0x0, &mixer->cmdq_base, mixer->regs,
			   MIX_L3_SRC_SIZE, ~0);
	mtk_ddp_write_mask(NULL, 0x0fa50001, &mixer->cmdq_base, mixer->regs,
			   MIX_SRC_CON, ~0);
	mtk_ddp_write_mask(NULL, 0xFF000000, &mixer->cmdq_base, mixer->regs,
			   MIX_ROI_BGCLR, ~0);
	mtk_ddp_write_mask(NULL, 0x00000001, &mixer->cmdq_base, mixer->regs,
			   MIX_EN, ~0);
}

void mtk_ethdr_stop(struct device *dev)
{
	struct mtk_ethdr *priv = dev_get_drvdata(dev);
	struct mtk_ethdr_comp *mixer = &priv->ethdr_comp[ETHDR_MIXER];

	mtk_ddp_write_mask(NULL, 0, &mixer->cmdq_base, mixer->regs, MIX_EN, ~0);
	mtk_ddp_write_mask(NULL, 1, &mixer->cmdq_base, mixer->regs, MIX_RST, ~0);
	mtk_ddp_write_mask(NULL, 0, &priv->top_cmdq_base, priv->top_regs,
			   VDO1_CONFIG_SW1_RST_B, HDR_ASYNC_RESET_BIT);
	mtk_ddp_write_mask(NULL, 0, &priv->top_cmdq_base, priv->top_regs,
			   VDO1_CONFIG_SW0_RST_B, BIT(29));
	mtk_ddp_write_mask(NULL, 0, &mixer->cmdq_base, mixer->regs, MIX_RST, ~0);
	mtk_ddp_write_mask(NULL, HDR_ASYNC_RESET_BIT, &priv->top_cmdq_base,
			   priv->top_regs, VDO1_CONFIG_SW1_RST_B,
			   HDR_ASYNC_RESET_BIT);
	mtk_ddp_write_mask(NULL, BIT(29), &priv->top_cmdq_base, priv->top_regs,
			   VDO1_CONFIG_SW0_RST_B, BIT(29));
}

int mtk_ethdr_clk_enable(struct device *dev)
{
	int i, ret;
	struct mtk_ethdr *priv = dev_get_drvdata(dev);

	ret = clk_bulk_prepare_enable(ETHDR_CLK_NUM, priv->ethdr_clk);
	if (ret)
		dev_err(dev,
			"ethdr_clk prepare enable failed\n");
	return ret;
}

void mtk_ethdr_clk_disable(struct device *dev)
{
	struct mtk_ethdr *priv = dev_get_drvdata(dev);
	int i;

	clk_bulk_disable_unprepare(ETHDR_CLK_NUM, priv->ethdr_clk);
}

static int mtk_ethdr_bind(struct device *dev, struct device *master,
			  void *data)
{
	struct mtk_ethdr *priv = dev_get_drvdata(dev);
	struct drm_device *drm_dev = data;
	struct mtk_drm_private *drm_private = drm_dev->dev_private;
	struct device *mmsys_dev = drm_private->mmsys_dev;

	priv->top_regs = of_iomap(mmsys_dev->of_node, 0);
#if IS_REACHABLE(CONFIG_MTK_CMDQ)
	if (cmdq_dev_get_client_reg(mmsys_dev, &priv->top_cmdq_base, 0))
		dev_dbg(dev, "get mediatek,gce-client-reg fail!\n");
#endif
	return 0;
}

static void mtk_ethdr_unbind(struct device *dev, struct device *master, void *data)
{
}

static const struct component_ops mtk_ethdr_component_ops = {
	.bind	= mtk_ethdr_bind,
	.unbind = mtk_ethdr_unbind,
};

static int mtk_ethdr_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mtk_ethdr *priv;
	int ret;
	int i;

	dev_info(dev, "%s+\n", __func__);

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	for (i = 0; i < ETHDR_ID_MAX; i++) {
		priv->ethdr_comp[i].dev = dev;
		priv->ethdr_comp[i].regs = of_iomap(dev->of_node, i);
#if IS_REACHABLE(CONFIG_MTK_CMDQ)
		ret = cmdq_dev_get_client_reg(dev,
					      &priv->ethdr_comp[i].cmdq_base, i);
		if (ret)
			dev_dbg(dev, "get mediatek,gce-client-reg fail!\n");
#endif
		dev_info(dev, "[DRM]regs:0x%x, node:%s\n",
			 priv->ethdr_comp[i].regs, ethdr_comp_str[i]);
	}

	for (i = 0; i < ETHDR_CLK_NUM; i++)
		priv->ethdr_clk[i].id = ethdr_clk_str[i];
	ret = devm_clk_bulk_get_optional(dev, ETHDR_CLK_NUM, priv->ethdr_clk);
	if (ret)
		return ret;

	platform_set_drvdata(pdev, priv);

	ret = component_add(dev, &mtk_ethdr_component_ops);
	if (ret)
		dev_notice(dev, "Failed to add component: %d\n", ret);

	dev_info(dev, "%s-\n", __func__);

	return ret;
}

static int mtk_ethdr_remove(struct platform_device *pdev)
{
	component_del(&pdev->dev, &mtk_ethdr_component_ops);
	return 0;
}

static const struct of_device_id mtk_ethdr_driver_dt_match[] = {
	{ .compatible = "mediatek,mt8195-disp-ethdr"},
	{},
};

MODULE_DEVICE_TABLE(of, mtk_ethdr_driver_dt_match);

struct platform_driver mtk_ethdr_driver = {
	.probe = mtk_ethdr_probe,
	.remove = mtk_ethdr_remove,
	.driver = {
			.name = "mediatek-disp-ethdr",
			.owner = THIS_MODULE,
			.of_match_table = mtk_ethdr_driver_dt_match,
		},
};
