// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Ping-Hsun Wu <ping-hsun.wu@mediatek.com>
 */

#include <linux/clk.h>
#include <linux/of_platform.h>
#include <linux/of_address.h>
#include <linux/pm_runtime.h>
#include "mtk-mdp3-comp.h"
#include "mtk-mdp3-core.h"
#include "mtk-mdp3-regs.h"

#include "mdp-platform.h"
#include "mmsys_config.h"
#include "mdp_reg_rdma.h"
#include "mdp_reg_rsz.h"
#include "mdp_reg_fg.h"
#include "mdp_reg_wrot.h"
#include "mdp_reg_aal.h"
#include "mdp_reg_tdshp.h"
#include "mdp_reg_hdr.h"
#include "mdp_reg_color.h"
#include "mdp_reg_ovl.h"
#include "mdp_reg_pad.h"
#include "isp_reg.h"
#include "mmsys_mutex.h"

//Roy Define
//p.Cflags = append(p.Cflags, "-DDYN_CONTRAST_VERSION=2")
#define DYN_CONTRAST_VERSION        (2)


static s64 get_comp_flag(const struct mdp_comp_ctx *ctx)
{
#if RDMA0_RSZ1_SRAM_SHARING
	if (ctx->comp->id == MDP_RDMA0)
		return (1 << MDP_RDMA0) | (1 << MDP_SCL1);
#endif
	return 1 << ctx->comp->id;
}

static int init_rdma(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;
#if 0//RDMA0_RSZ1_SRAM_SHARING
	struct mdp_comp *prz1 = ctx->comp->mdp_dev->comp[MDP_SCL1];

	/* Disable RSZ1 */
	if (ctx->comp->id == MDP_RDMA0 && prz1)
		MM_REG_WRITE(cmd, subsys_id, prz1->reg_base, PRZ_ENABLE,
			     0x00000000, 0x00000001);
#endif

	/* Reset RDMA */
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_RESET, 0x00000001,
		     0x00000001);
	MM_REG_POLL(cmd, subsys_id, base, MDP_RDMA_MON_STA_1, 0x00000100,
		    0x00000100);
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_RESET, 0x00000000,
		     0x00000001);
	return 0;
}

static int config_rdma_frame(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd,
			     const struct v4l2_rect *compose)
{
	const struct mdp_rdma_data *rdma = &ctx->param->rdma;
	u32 width = ctx->input->buffer.format.width;
	u32 height = ctx->input->buffer.format.height;
	u32 colorformat = ctx->input->buffer.format.colorformat;
	bool block10bit = MDP_COLOR_IS_10BIT_PACKED(colorformat);
	bool en_ufo = MDP_COLOR_IS_UFP(colorformat);
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;
#ifdef MDP_RDMA_COMP_CON
    u32 writeMask = 0;
#endif

#if RDMA_SUPPORT_10BIT
	if (block10bit) {
		MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_RESV_DUMMY_0,
			     0x00000007, 0x00000007);
    }
	else {
		MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_RESV_DUMMY_0,
			     0x00000000, 0x00000007);
    }
#endif

	/* Setup smi control */
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_GMCIF_CON,
		     (1 <<  0) +
		     (7 <<  4) + //burst type to 8
		     (1 << 16),  //enable pre-ultra
		     0x00030071);

	/* Setup source frame info */
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_SRC_CON, rdma->src_ctrl,
//#ifndef MDP_VERSION_6885
//                                            0x03C8FE0F);
//#else
                                            0x038CFE0F);
//#endif

#if RDMA_SUPPORT_10BIT
	if (en_ufo) {
		/* Setup source buffer base */
		MM_REG_WRITE(cmd, subsys_id,
			     base, MDP_RDMA_UFO_DEC_LENGTH_BASE_Y,
			     rdma->ufo_dec_y, 0xFFFFFFFF);
		MM_REG_WRITE(cmd, subsys_id,
			     base, MDP_RDMA_UFO_DEC_LENGTH_BASE_C,
			     rdma->ufo_dec_c, 0xFFFFFFFF);
		/* Set 10bit source frame pitch */
		if (block10bit)
			MM_REG_WRITE(cmd, subsys_id,
				     base, MDP_RDMA_MF_BKGD_SIZE_IN_PXL,
				     rdma->mf_bkgd_in_pxl, 0x001FFFFF);
	}
#endif
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_CON, rdma->control,
		     0x00001130);

#ifdef MDP_RDMA_COMP_CON
#if HW_SUPPORT_EXTEND_UFO_FORMAT
    writeMask |= 0xB0000000;
#endif

#ifdef DMA_SUPPORT_HYFBC
    if (MDP_COLOR_IS_HYFBC_COMPRESS(colorformat))
    {
		/* Setup source buffer base */
		MM_REG_WRITE(cmd, subsys_id, base,
			MDP_RDMA_UFO_DEC_LENGTH_BASE_Y, rdma->ufo_dec_y, 0xFFFFFFFF);
		MM_REG_WRITE(cmd, subsys_id, base,
			MDP_RDMA_UFO_DEC_LENGTH_BASE_C, rdma->ufo_dec_c, 0xFFFFFFFF);

		MM_REG_WRITE(cmd, subsys_id, base,
		    MDP_RDMA_MF_BKGD_SIZE_IN_PXL,   ((width + 31) >> 5) << 5, 0x001FFFFF);
		MM_REG_WRITE(cmd, subsys_id, base,
		    MDP_RDMA_MF_BKGD_H_SIZE_IN_PXL, ((height + 7) >> 3) << 3, 0x001FFFFF);
    }
#endif
#ifdef DMA_SUPPORT_AFBC
    writeMask |= 0x0603000;
    if (MDP_COLOR_IS_COMPRESS(colorformat))
    {
		MM_REG_WRITE(cmd, subsys_id, base,
            MDP_RDMA_MF_BKGD_SIZE_IN_PXL,   ((width + 31) >> 5) << 5, 0x001FFFFF);
		MM_REG_WRITE(cmd, subsys_id, base,
            MDP_RDMA_MF_BKGD_H_SIZE_IN_PXL, ((height + 7) >> 3) << 3, 0x001FFFFF);
    }
#endif
    /* Setup Compression Control */
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_COMP_CON, rdma->comp_ctrl, writeMask);
#endif // MDP_RDMA_COMP_CON

	/* Setup source buffer base */
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_SRC_BASE_0, rdma->iova[0],
		     0xFFFFFFFF);
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_SRC_BASE_1, rdma->iova[1],
		     0xFFFFFFFF);
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_SRC_BASE_2, rdma->iova[2],
		     0xFFFFFFFF);

	/* Setup source buffer end */
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_SRC_END_0,
		     rdma->iova_end[0], 0xFFFFFFFF);
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_SRC_END_1,
		     rdma->iova_end[1], 0xFFFFFFFF);
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_SRC_END_2,
		     rdma->iova_end[2], 0xFFFFFFFF);
	/* Setup source frame pitch */
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_MF_BKGD_SIZE_IN_BYTE,
		     rdma->mf_bkgd, 0x001FFFFF);
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_SF_BKGD_SIZE_IN_BYTE,
		     rdma->sf_bkgd, 0x001FFFFF);
	/* Setup color transform */
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_TRANSFORM_0,
		     rdma->transform, 0x0F110000);

#if ESL_SETTING
    MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_DMABUF_CON_0,
        rdma->dmabuf_con0, 0x0FFF00FF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_ULTRA_TH_HIGH_CON_0,
        rdma->ultra_th_high_con0, 0x3FFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_ULTRA_TH_LOW_CON_0,
        rdma->ultra_th_low_con0, 0x3FFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_DMABUF_CON_1,
        rdma->dmabuf_con1, 0x0F7F007F);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_ULTRA_TH_HIGH_CON_1,
        rdma->ultra_th_high_con1, 0x3FFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_ULTRA_TH_LOW_CON_1,
        rdma->ultra_th_low_con1, 0x3FFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_DMABUF_CON_2,
        rdma->dmabuf_con2, 0x0F3F003F);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_ULTRA_TH_HIGH_CON_2,
        rdma->ultra_th_high_con2, 0x3FFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_ULTRA_TH_LOW_CON_2,
        rdma->ultra_th_low_con2, 0x3FFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_DMABUF_CON_3,
        rdma->dmabuf_con3, 0x0F3F003F);
#else
    MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_DMAULTRA_CON_0,
        0x08080808, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_DMAULTRA_CON_1,
        0x04040404, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_DMAULTRA_CON_2,
        0x04040404, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_DMABUF_CON_0,
        (7 << 24) + 0x24, 0x700007
    MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_DMABUF_CON_1,
        (3 << 24) + 0x13, 0x700003
    MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_DMABUF_CON_2,
        (3 << 24) + 0x13, 0x700001
#endif
	return 0;
}

static int config_rdma_subfrm(struct mdp_comp_ctx *ctx,
			      struct mdp_cmd *cmd, u32 index)
{
	const struct mdp_rdma_subfrm *subfrm = &ctx->param->rdma.subfrms[index];
	const struct img_comp_subfrm *csf = &ctx->param->subfrms[index];
	u32 colorformat = ctx->input->buffer.format.colorformat;
	bool block10bit = MDP_COLOR_IS_10BIT_PACKED(colorformat);
	bool en_ufo = MDP_COLOR_IS_UFP(colorformat);
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

	/* Enable RDMA */
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_EN, 0x00000001,
		     0x00000001);

    if (MDP_COLOR_IS_COMPRESS(colorformat) ||
        MDP_COLOR_IS_HYFBC_COMPRESS(colorformat))
    {
    	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_SRC_OFFSET_WP,
			subfrm->in_tile_xleft, 0xFFFFFFFF);
    	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_SRC_OFFSET_HP,
			subfrm->in_tile_ytop, 0xFFFFFFFF);
    }

	/* Set Y pixel offset */
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_SRC_OFFSET_0,
		     subfrm->offset[0], 0xFFFFFFFF);
#if RDMA_SUPPORT_10BIT
	/* Set 10bit UFO mode */
	if (block10bit && en_ufo) {
		MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_SRC_OFFSET_0_P,
			subfrm->offset_0_p, 0xFFFFFFFF);
	}
#endif
	/* Set U pixel offset */
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_SRC_OFFSET_1,
			subfrm->offset[1], 0xFFFFFFFF);
	/* Set V pixel offset */
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_SRC_OFFSET_2,
			subfrm->offset[2], 0xFFFFFFFF);
	/* Set source size */
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_MF_SRC_SIZE,
			subfrm->src, 0x1FFF1FFF);
	/* Set target size */
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_MF_CLIP_SIZE,
			subfrm->clip, 0x1FFF1FFF);
	/* Set crop offset */
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_MF_OFFSET_1,
			subfrm->clip_ofst, 0x003F001F);

#if RDMA_UPSAMPLE_REPEAT_ONLY
	if ((csf->in.right - csf->in.left + 1) > 320)
		MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_RESV_DUMMY_0,
			0x00000004, 0x00000004);
#endif

	return 0;
}

static int wait_rdma_event(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    switch (ctx->comp->alias_id)
    {
        case 0:
            MM_REG_WAIT(cmd, RDMA0_FRAME_DONE);
            break;
        case 1:
            MM_REG_WAIT(cmd, RDMA1_FRAME_DONE);
            break;
        case 2:
            MM_REG_WAIT(cmd, RDMA2_FRAME_DONE);
            break;
        case 3:
            MM_REG_WAIT(cmd, RDMA3_FRAME_DONE);
            break;
        default:
    		pr_err("Invalid Engine!\n");
    }

	/* Disable RDMA */
	MM_REG_WRITE(cmd, subsys_id, base, MDP_RDMA_EN, 0x00000000,
		     0x00000001);
	return 0;
}

static const struct mdp_comp_ops rdma_ops = {
	.get_comp_flag = get_comp_flag,
	.init_comp = init_rdma,
	.config_frame = config_rdma_frame,
	.config_subfrm = config_rdma_subfrm,
	/* .reconfig_frame = reconfig_rdma_frame, */
	/* .reconfig_subfrms = reconfig_rdma_subfrms, */
	.wait_comp_event = wait_rdma_event,
	.advance_subfrm = NULL,
	.post_process = NULL,
};

static int init_split(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
	return 0;
}

static int config_split_frame(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd,
			    const struct v4l2_rect *compose)
{
	return 0;
}

static int config_split_subfrm(struct mdp_comp_ctx *ctx,
			      struct mdp_cmd *cmd, u32 index)
{
	return 0;
}

static const struct mdp_comp_ops split_ops = {
	.get_comp_flag = get_comp_flag,
	.init_comp = init_split,
	.config_frame = config_split_frame,
	.config_subfrm = config_split_subfrm,
	/* .reconfig_frame = NULL, */
	/* .reconfig_subfrms = NULL, */
	.wait_comp_event = NULL,
	.advance_subfrm = NULL,
	.post_process = NULL,
};

static int init_stitch(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
	return 0;
}

static int config_stitch_frame(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd,
			    const struct v4l2_rect *compose)
{
	return 0;
}

static int config_stitch_subfrm(struct mdp_comp_ctx *ctx,
			      struct mdp_cmd *cmd, u32 index)
{
	return 0;
}

static const struct mdp_comp_ops stitch_ops = {
	.get_comp_flag = get_comp_flag,
	.init_comp = init_stitch,
	.config_frame = config_stitch_frame,
	.config_subfrm = config_stitch_subfrm,
	/* .reconfig_frame = NULL, */
	/* .reconfig_subfrms = NULL, */
	.wait_comp_event = NULL,
	.advance_subfrm = NULL,
	.post_process = NULL,
};

static int init_fg(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

	MM_REG_WRITE_MASK(cmd, subsys_id, base, MDP_FG_TRIGGER, (0x00000001<<2),
		     0x00000004);
	MM_REG_WRITE_MASK(cmd, subsys_id, base, MDP_FG_TRIGGER, 0x00000000,
		     0x00000004);

	return 0;
}

static int config_fg_frame(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd,
			    const struct v4l2_rect *compose)
{
	const struct mdp_fg_data *fg = &ctx->param->fg;
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    MM_REG_WRITE_MASK(cmd, subsys_id, base, MDP_FG_FG_CTRL_0, fg->ctrl_0, 0x1);
    MM_REG_WRITE_MASK(cmd, subsys_id, base, MDP_FG_FG_CK_EN, fg->ck_en, 0x7);
	return 0;
}

static int config_fg_subfrm(struct mdp_comp_ctx *ctx,
			      struct mdp_cmd *cmd, u32 index)
{
	const struct mdp_fg_subfrm *subfrm = &ctx->param->fg.subfrms[index];
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    MM_REG_WRITE(cmd, subsys_id, base, MDP_FG_TILE_INFO_0, subfrm->info_0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_FG_TILE_INFO_1, subfrm->info_1, 0xFFFFFFFF);

	return 0;
}

static const struct mdp_comp_ops fg_ops = {
	.get_comp_flag = get_comp_flag,
	.init_comp = init_fg,
	.config_frame = config_fg_frame,
	.config_subfrm = config_fg_subfrm,
	/* .reconfig_frame = NULL, */
	/* .reconfig_subfrms = NULL, */
	.wait_comp_event = NULL,
	.advance_subfrm = NULL,
	.post_process = NULL,
};

static int init_rsz(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

	phys_addr_t vpp1_base = ctx->comp->vpp1_base;
	u16 vpp1_id = ctx->comp->vpp1_subsys_id;

	/* Reset RSZ */
	MM_REG_WRITE(cmd, subsys_id, base, PRZ_ENABLE, 0x00010000,
		     0x00010000);
	MM_REG_WRITE(cmd, subsys_id, base, PRZ_ENABLE, 0x00000000,
		     0x00010000);
	/* Enable RSZ */
	MM_REG_WRITE(cmd, subsys_id, base, PRZ_ENABLE, 0x00000001,
		     0x00000001);

#if 1 // VPPSYS1 CONFIG RSZ DCM
	MM_REG_WRITE_MASK(cmd, vpp1_id, vpp1_base, VPPSYS1_HW_DCM_1ST_DIS0, 1 << 25, 1 << 25);
	MM_REG_WRITE_MASK(cmd, vpp1_id, vpp1_base, VPPSYS1_HW_DCM_1ST_DIS1, 1 << 4 | 1 << 5, 1 << 4 | 1 << 5);
	MM_REG_WRITE_MASK(cmd, vpp1_id, vpp1_base, VPPSYS1_HW_DCM_2ND_DIS0, 1 << 25, 1 << 25);
	MM_REG_WRITE_MASK(cmd, vpp1_id, vpp1_base, VPPSYS1_HW_DCM_2ND_DIS1, 1 << 4 | 1 << 5, 1 << 4 | 1 << 5);
#endif

	return 0;
}

static int config_rsz_frame(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd,
			    const struct v4l2_rect *compose)
{
	const struct mdp_rsz_data *rsz = &ctx->param->rsz;
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

#ifdef RSZ_ETC_CONTROL
		MM_REG_WRITE(cmd, subsys_id, base, RSZ_ETC_CONTROL, 0x0, 0xFFFFFFFF);
#endif

	if (ctx->param->frame.bypass) {
		/* Disable RSZ */
		MM_REG_WRITE(cmd, subsys_id, base, PRZ_ENABLE, 0x00000000,
			     0x00000001);

		return 0;
	}

	MM_REG_WRITE(cmd, subsys_id, base, PRZ_CONTROL_1,
			rsz->control1, 0x03FFFDF3);
	MM_REG_WRITE(cmd, subsys_id, base, PRZ_CONTROL_2,
			rsz->control2, 0x0FFFC290);
	MM_REG_WRITE(cmd, subsys_id, base, PRZ_HORIZONTAL_COEFF_STEP,
			rsz->coeff_step_x, 0x007FFFFF);
	MM_REG_WRITE(cmd, subsys_id, base, PRZ_VERTICAL_COEFF_STEP,
			rsz->coeff_step_y, 0x007FFFFF);

	return 0;
}

static int config_rsz_subfrm(struct mdp_comp_ctx *ctx,
			     struct mdp_cmd *cmd, u32 index)
{
	const struct mdp_rsz_subfrm *subfrm = &ctx->param->rsz.subfrms[index];
	const struct img_comp_subfrm *csf = &ctx->param->subfrms[index];
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

	phys_addr_t aux_base = ctx->comp->aux_base;
	u16 aux_id = ctx->comp->aux_subsys_id;

	phys_addr_t vpp1_base = ctx->comp->vpp1_base;
	u16 vpp1_id = ctx->comp->vpp1_subsys_id;

	MM_REG_WRITE(cmd, subsys_id, base, PRZ_LUMA_HORIZONTAL_INTEGER_OFFSET,
		     csf->luma.left, 0x0000FFFF);
	MM_REG_WRITE(cmd, subsys_id, base, PRZ_LUMA_HORIZONTAL_SUBPIXEL_OFFSET,
		     csf->luma.left_subpix, 0x001FFFFF);
	MM_REG_WRITE(cmd, subsys_id, base, PRZ_LUMA_VERTICAL_INTEGER_OFFSET,
		     csf->luma.top, 0x0000FFFF);
	MM_REG_WRITE(cmd, subsys_id, base, PRZ_LUMA_VERTICAL_SUBPIXEL_OFFSET,
		     csf->luma.top_subpix, 0x001FFFFF);
	MM_REG_WRITE(cmd, subsys_id, base, PRZ_CHROMA_HORIZONTAL_INTEGER_OFFSET,
		     csf->chroma.left, 0x0000FFFF);
	MM_REG_WRITE(cmd, subsys_id, base, PRZ_CHROMA_HORIZONTAL_SUBPIXEL_OFFSET,
		     csf->chroma.left_subpix, 0x001FFFFF);

	MM_REG_WRITE(cmd, subsys_id, base, PRZ_OUTPUT_IMAGE,
             subfrm->clip, 0xFFFFFFFF);


	MM_REG_WRITE(cmd, subsys_id, base, PRZ_CONTROL_2, subfrm->control2,
		     0x00003800);
	MM_REG_WRITE(cmd, subsys_id, base, PRZ_INPUT_IMAGE, subfrm->src,
		     0xFFFFFFFF);

#if RSZ_DISABLE_DCM_SMALL_TILE
	if ((csf->in.right - csf->in.left + 1) <= 16)
		MM_REG_WRITE(cmd, subsys_id, base, PRZ_CONTROL_1, 1 << 27,
			     1 << 27);
#endif

#if 1 //def MDP_VERSION_8195
#include "mdp_reg_merge.h"
	if(ctx->comp->id == MDP_COMP_RSZ2) {
		MM_REG_WRITE_MASK(cmd, vpp1_id, vpp1_base, SVPP2_BUF_BF_RSZ_SWITCH,
			subfrm->rsz_switch, 0xFFFFFFFF);
	}
	else if(ctx->comp->id == MDP_COMP_RSZ3) {
		MM_REG_WRITE_MASK(cmd, vpp1_id, vpp1_base, SVPP3_BUF_BF_RSZ_SWITCH,
			subfrm->rsz_switch, 0xFFFFFFFF);
	}
	else {
		goto subfrm_done;
	}

	MM_REG_WRITE(cmd, aux_id, aux_base, VPP_MERGE_CFG_0,
		subfrm->merge_cfg, 0xFFFFFFFF);
	MM_REG_WRITE(cmd, aux_id, aux_base, VPP_MERGE_CFG_4,
		subfrm->merge_cfg, 0xFFFFFFFF);
	MM_REG_WRITE(cmd, aux_id, aux_base, VPP_MERGE_CFG_24,
		subfrm->merge_cfg, 0xFFFFFFFF);
	MM_REG_WRITE(cmd, aux_id, aux_base, VPP_MERGE_CFG_25,
		subfrm->merge_cfg, 0xFFFFFFFF);

	MM_REG_WRITE(cmd, aux_id, aux_base, VPP_MERGE_CFG_12,
		0x1, 0xFFFFFFFF); // bypass mode
	MM_REG_WRITE(cmd, aux_id, aux_base, VPP_MERGE_ENABLE,
		0x1, 0xFFFFFFFF);
#endif

subfrm_done:
	return 0;
}

static int advance_rsz_subfrm(struct mdp_comp_ctx *ctx,
			      struct mdp_cmd *cmd, u32 index)
{
#if RSZ_DISABLE_DCM_SMALL_TILE
	const struct img_comp_subfrm *csf = &ctx->param->subfrms[index];
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

	if ((csf->in.right - csf->in.left + 1) <= 16)
		MM_REG_WRITE(cmd, subsys_id, base, PRZ_CONTROL_1, 0, 1 << 27);
#endif
	return 0;
}

static const struct mdp_comp_ops rsz_ops = {
	.get_comp_flag = get_comp_flag,
	.init_comp = init_rsz,
	.config_frame = config_rsz_frame,
	.config_subfrm = config_rsz_subfrm,
	/* .reconfig_frame = NULL, */
	/* .reconfig_subfrms = NULL, */
	.wait_comp_event = NULL,
	.advance_subfrm = advance_rsz_subfrm,
	.post_process = NULL,
};

static int init_aal(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

	// Always set MDP_AAL enable to 1
    MM_REG_WRITE(cmd, subsys_id, base, MDP_AAL_EN, 0x1, 0x1);

	return 0;
}

static int config_aal_frame(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd,
			    const struct v4l2_rect *compose)
{
	const struct mdp_aal_data *aal = &ctx->param->aal;
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    MM_REG_WRITE(cmd, subsys_id, base, MDP_AAL_CFG_MAIN, aal->cfg_main, 0x80);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_AAL_CFG, aal->cfg, 0x1);

	return 0;
}

static int config_aal_subfrm(struct mdp_comp_ctx *ctx,
			      struct mdp_cmd *cmd, u32 index)
{
	const struct mdp_aal_subfrm *subfrm = &ctx->param->aal.subfrms[index];
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    MM_REG_WRITE(cmd, subsys_id, base, MDP_AAL_SIZE, subfrm->src, MDP_AAL_SIZE_MASK);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_AAL_OUTPUT_OFFSET, subfrm->clip_ofst, 0x00FF00FF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_AAL_OUTPUT_SIZE, subfrm->clip, MDP_AAL_OUTPUT_SIZE_MASK);

	return 0;
}

static const struct mdp_comp_ops aal_ops = {
	.get_comp_flag = get_comp_flag,
	.init_comp = init_aal,
	.config_frame = config_aal_frame,
	.config_subfrm = config_aal_subfrm,
	/* .reconfig_frame = NULL, */
	/* .reconfig_subfrms = NULL, */
	.wait_comp_event = NULL,
	.advance_subfrm = NULL,
	.post_process = NULL,
};

static int init_hdr(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

	// Always set MDP_HDR enable to 1
    MM_REG_WRITE(cmd, subsys_id, base, MDP_HDR_TOP, 1, 0x1);

	return 0;
}

static int config_hdr_frame(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd,
			    const struct v4l2_rect *compose)
{
	const struct mdp_hdr_data *hdr = &ctx->param->hdr;
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    MM_REG_WRITE(cmd, subsys_id, base, MDP_HDR_TOP, hdr->top, 0x30000000);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_HDR_RELAY, hdr->relay, 0x1);

	return 0;
}

static int config_hdr_subfrm(struct mdp_comp_ctx *ctx,
			      struct mdp_cmd *cmd, u32 index)
{
	const struct mdp_hdr_subfrm *subfrm = &ctx->param->hdr.subfrms[index];
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    MM_REG_WRITE(cmd, subsys_id, base, MDP_HDR_TILE_POS, subfrm->win_size, MDP_HDR_TILE_POS_MASK);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_HDR_SIZE_0, subfrm->src, 0x1FFF1FFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_HDR_SIZE_1, subfrm->clip_ofst0, 0x1FFF1FFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_HDR_SIZE_2, subfrm->clip_ofst1, 0x1FFF1FFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_HDR_HIST_CTRL_0, subfrm->hist_ctrl_0, 0x00003FFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_HDR_HIST_CTRL_1, subfrm->hist_ctrl_1, 0x00003FFF);

    MM_REG_WRITE(cmd, subsys_id, base, MDP_HDR_TOP, subfrm->hdr_top, 0x00000060);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_HDR_HIST_ADDR, subfrm->hist_addr, 0x00000200); //enable hist_clr_en

	return 0;
}

static const struct mdp_comp_ops hdr_ops = {
	.get_comp_flag = get_comp_flag,
	.init_comp = init_hdr,
	.config_frame = config_hdr_frame,
	.config_subfrm = config_hdr_subfrm,
	/* .reconfig_frame = NULL, */
	/* .reconfig_subfrms = NULL, */
	.wait_comp_event = NULL,
	.advance_subfrm = NULL,
	.post_process = NULL,
};

void resetLumaHist(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    // reset LUMA HIST
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_HIST_INIT_00, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_HIST_INIT_01, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_HIST_INIT_02, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_HIST_INIT_03, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_HIST_INIT_04, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_HIST_INIT_05, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_HIST_INIT_06, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_HIST_INIT_07, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_HIST_INIT_08, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_HIST_INIT_09, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_HIST_INIT_10, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_HIST_INIT_11, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_HIST_INIT_12, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_HIST_INIT_13, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_HIST_INIT_14, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_HIST_INIT_15, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_HIST_INIT_16, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_LUMA_SUM_INIT, 0, 0xFFFFFFFF);
#ifdef TDSHP_1_1
    MM_REG_WRITE(cmd, subsys_id, base, MDP_DC_TWO_D_W1_RESULT_INIT, 0, 0xFFFFFFFF);
#endif

#if DYN_CONTRAST_VERSION == 2
    MM_REG_WRITE(cmd, subsys_id, base, MDP_CONTOUR_HIST_INIT_00, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_CONTOUR_HIST_INIT_01, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_CONTOUR_HIST_INIT_02, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_CONTOUR_HIST_INIT_03, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_CONTOUR_HIST_INIT_04, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_CONTOUR_HIST_INIT_05, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_CONTOUR_HIST_INIT_06, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_CONTOUR_HIST_INIT_07, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_CONTOUR_HIST_INIT_08, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_CONTOUR_HIST_INIT_09, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_CONTOUR_HIST_INIT_10, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_CONTOUR_HIST_INIT_11, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_CONTOUR_HIST_INIT_12, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_CONTOUR_HIST_INIT_13, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_CONTOUR_HIST_INIT_14, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_CONTOUR_HIST_INIT_15, 0, 0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_CONTOUR_HIST_INIT_16, 0, 0xFFFFFFFF);
#endif
}

static int init_tdshp(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    MM_REG_WRITE(cmd, subsys_id, base, MDP_TDSHP_CTRL, 0x00000001,
            0x00000001);

    // Enable fifo
    MM_REG_WRITE(cmd, subsys_id, base, MDP_TDSHP_CFG, 0x00000002,
            0x00000002);

    resetLumaHist(ctx, cmd);

	return 0;
}

static int config_tdshp_frame(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd,
			    const struct v4l2_rect *compose)
{
	const struct mdp_tdshp_data *tdshp = &ctx->param->tdshp;
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    MM_REG_WRITE(cmd, subsys_id, base, MDP_TDSHP_CFG, tdshp->cfg, 0x00000001);

	return 0;
}

static int config_tdshp_subfrm(struct mdp_comp_ctx *ctx,
			      struct mdp_cmd *cmd, u32 index)
{
	const struct mdp_tdshp_subfrm *subfrm = &ctx->param->tdshp.subfrms[index];
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    MM_REG_WRITE(cmd, subsys_id, base, MDP_TDSHP_INPUT_SIZE, subfrm->src,
        MDP_TDSHP_INPUT_SIZE_MASK);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_TDSHP_OUTPUT_OFFSET, subfrm->clip_ofst,
        0x00FF00FF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_TDSHP_OUTPUT_SIZE, subfrm->clip,
        MDP_TDSHP_OUTPUT_SIZE_MASK);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_HIST_CFG_00, subfrm->hist_cfg_0,
        0xFFFFFFFF);
    MM_REG_WRITE(cmd, subsys_id, base, MDP_HIST_CFG_01, subfrm->hist_cfg_1,
        0xFFFFFFFF);

	return 0;
}

static const struct mdp_comp_ops tdshp_ops = {
	.get_comp_flag = get_comp_flag,
	.init_comp = init_tdshp,
	.config_frame = config_tdshp_frame,
	.config_subfrm = config_tdshp_subfrm,
	/* .reconfig_frame = NULL, */
	/* .reconfig_subfrms = NULL, */
	.wait_comp_event = NULL,
	.advance_subfrm = NULL,
	.post_process = NULL,
};

static int init_color(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    if (1)//(m_mdpColor)
    {
        MM_REG_WRITE(cmd, subsys_id, base, DISP_COLOR_START, 0x1, 0x3);
        MM_REG_WRITE(cmd, subsys_id, base, DISP_COLOR_WIN_X_MAIN, 0xFFFF0000, 0xFFFFFFFF);
        MM_REG_WRITE(cmd, subsys_id, base, DISP_COLOR_WIN_Y_MAIN, 0xFFFF0000, 0xFFFFFFFF);

        // R2Y/Y2R are disabled in MDP
        MM_REG_WRITE(cmd, subsys_id, base, DISP_COLOR_CM1_EN, 0x0, 0x1);
        MM_REG_WRITE(cmd, subsys_id, base, DISP_COLOR_CM2_EN, 0x0, 0x1);

        //enable interrupt
        MM_REG_WRITE(cmd, subsys_id, base, DISP_COLOR_INTEN, 0x00000007, 0x00000007);

        //Set 10bit->8bit Rounding
        MM_REG_WRITE(cmd, subsys_id, base, DISP_COLOR_OUT_SEL, 0x333, 0x333);
    }

	return 0;
}

static int config_color_frame(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd,
			    const struct v4l2_rect *compose)
{
	const struct mdp_color_data *color = &ctx->param->color;
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    MM_REG_WRITE(cmd, subsys_id, base, DISP_COLOR_START, color->start, DISP_COLOR_START_MASK);

	return 0;
}

static int config_color_subfrm(struct mdp_comp_ctx *ctx,
			      struct mdp_cmd *cmd, u32 index)
{
	const struct mdp_color_subfrm *subfrm = &ctx->param->color.subfrms[index];
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    MM_REG_WRITE(cmd, subsys_id, base, DISP_COLOR_INTERNAL_IP_WIDTH, subfrm->in_hsize,
        0x00003FFF);
    MM_REG_WRITE(cmd, subsys_id, base, DISP_COLOR_INTERNAL_IP_HEIGHT, subfrm->in_vsize,
        0x00003FFF);

	return 0;
}

static const struct mdp_comp_ops color_ops = {
	.get_comp_flag = get_comp_flag,
	.init_comp = init_color,
	.config_frame = config_color_frame,
	.config_subfrm = config_color_subfrm,
	/* .reconfig_frame = NULL, */
	/* .reconfig_subfrms = NULL, */
	.wait_comp_event = NULL,
	.advance_subfrm = NULL,
	.post_process = NULL,
};

static int init_ovl(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    MM_REG_WRITE(cmd, subsys_id, base, OVL_EN, 0x1,
        OVL_EN_MASK);

    //Relay Mode
    MM_REG_WRITE(cmd, subsys_id, base, OVL_SRC_CON, 0x200,
        OVL_SRC_CON_MASK);

    //Connect OVL, enable smi_id mode
    MM_REG_WRITE(cmd, subsys_id, base, OVL_DATAPATH_CON, 0x1,
        OVL_DATAPATH_CON_MASK);

	return 0;
}

static int config_ovl_frame(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd,
			    const struct v4l2_rect *compose)
{
	const struct mdp_ovl_data *ovl = &ctx->param->ovl;
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    //Layer0 for PQ-direct-in
    MM_REG_WRITE(cmd, subsys_id, base, OVL_L0_CON, ovl->L0_con, 0x30000000);
    //Enable Layer0
    MM_REG_WRITE(cmd, subsys_id, base, OVL_SRC_CON, ovl->src_con, 0x1);

	return 0;
}

static int config_ovl_subfrm(struct mdp_comp_ctx *ctx,
			      struct mdp_cmd *cmd, u32 index)
{
	const struct mdp_ovl_subfrm *subfrm = &ctx->param->ovl.subfrms[index];
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    //Setup Layer0 source size
    MM_REG_WRITE(cmd, subsys_id, base, OVL_L0_SRC_SIZE, subfrm->L0_src_size, OVL_L0_SRC_SIZE_MASK);
    //Setup ROI size (output size)
    MM_REG_WRITE(cmd, subsys_id, base, OVL_ROI_SIZE, subfrm->roi_size, OVL_ROI_SIZE_MASK);

	return 0;
}

static const struct mdp_comp_ops ovl_ops = {
	.get_comp_flag = get_comp_flag,
	.init_comp = init_ovl,
	.config_frame = config_ovl_frame,
	.config_subfrm = config_ovl_subfrm,
	/* .reconfig_frame = NULL, */
	/* .reconfig_subfrms = NULL, */
	.wait_comp_event = NULL,
	.advance_subfrm = NULL,
	.post_process = NULL,
};

static int init_pad(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    MM_REG_WRITE(cmd, subsys_id, base, VPP_PADDING0_PADDING_CON, 0x2,
        VPP_PADDING0_PADDING_CON_MASK);
    //Clear padding area
    MM_REG_WRITE(cmd, subsys_id, base, VPP_PADDING0_W_PADDING_SIZE, 0x0,
    VPP_PADDING0_W_PADDING_SIZE_MASK);
    MM_REG_WRITE(cmd, subsys_id, base, VPP_PADDING0_H_PADDING_SIZE, 0x0,
        VPP_PADDING0_H_PADDING_SIZE_MASK);

	return 0;
}

static int config_pad_frame(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd,
			    const struct v4l2_rect *compose)
{
	return 0;
}

static int config_pad_subfrm(struct mdp_comp_ctx *ctx,
			      struct mdp_cmd *cmd, u32 index)
{
	const struct mdp_pad_subfrm *subfrm = &ctx->param->pad.subfrms[index];
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    MM_REG_WRITE(cmd, subsys_id, base, VPP_PADDING0_PADDING_PIC_SIZE, subfrm->pic_size,
        VPP_PADDING0_PADDING_CON_MASK);

	return 0;
}

static const struct mdp_comp_ops pad_ops = {
	.get_comp_flag = get_comp_flag,
	.init_comp = init_pad,
	.config_frame = config_pad_frame,
	.config_subfrm = config_pad_subfrm,
	/* .reconfig_frame = NULL, */
	/* .reconfig_subfrms = NULL, */
	.wait_comp_event = NULL,
	.advance_subfrm = NULL,
	.post_process = NULL,
};

static int init_tcc(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
	return 0;
}

static int config_tcc_frame(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd,
			    const struct v4l2_rect *compose)
{
	return 0;
}

static int config_tcc_subfrm(struct mdp_comp_ctx *ctx,
			      struct mdp_cmd *cmd, u32 index)
{
	return 0;
}

static const struct mdp_comp_ops tcc_ops = {
	.get_comp_flag = get_comp_flag,
	.init_comp = init_tcc,
	.config_frame = config_tcc_frame,
	.config_subfrm = config_tcc_subfrm,
	/* .reconfig_frame = NULL, */
	/* .reconfig_subfrms = NULL, */
	.wait_comp_event = NULL,
	.advance_subfrm = NULL,
	.post_process = NULL,
};

static int init_wrot(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

	phys_addr_t vpp0_base = ctx->comp->vpp0_base;
	u16 vpp0_id = ctx->comp->vpp0_subsys_id;

#if WROT_FILTER_CONSTRAINT
	/* Wait WROT SRAM shared to DISP RDMA */
	if (ctx->comp->alias_id == 0)
		pr_err("Do not support WROT0_SRAM_READY event\n");
	else
		pr_err("Do not support WROT1_SRAM_READY event\n");
#endif

	// Enable DCM (VPP02VPP1_RELAY)
	MM_REG_WRITE_MASK(cmd, vpp0_id, vpp0_base, VPPSYS0_HW_DCM_1ST_DIS0, 0x0, 0x4000);

	/* Reset WROT */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_SOFT_RST, 0x01, 0x00000001);
	MM_REG_POLL(cmd, subsys_id, base, VIDO_SOFT_RST_STAT, 0x01, 0x00000001);
	/* Reset setting */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_CTRL, 0x0, 0xFFFFFFFF);
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_SOFT_RST, 0x00, 0x00000001);
	MM_REG_POLL(cmd, subsys_id, base, VIDO_SOFT_RST_STAT, 0x00, 0x00000001);
	return 0;
}

static int config_wrot_frame(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd,
			     const struct v4l2_rect *compose)
{
	u32 colorformat=0;
	phys_addr_t base = 0, vpp0_base = 0, vpp1_base = 0;
	u16 subsys_id = 0, vpp0_id = 0, vpp1_id;
	bool comp=0, comp_10bit=0;
	const struct mdp_wrot_data *wrot = &ctx->param->wrot;
	colorformat = ctx->outputs[0]->buffer.format.colorformat;

	base = ctx->comp->reg_base;
	subsys_id = ctx->comp->subsys_id;
	vpp0_base = ctx->comp->vpp0_base;
	vpp0_id = ctx->comp->vpp0_subsys_id;
	vpp1_base = ctx->comp->vpp1_base;
	vpp1_id = ctx->comp->vpp1_subsys_id;

	comp = MDP_COLOR_IS_COMPRESS(colorformat);
	comp_10bit = (comp && MDP_COLOR_IS_UFP(colorformat));

	/* Write frame base address */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_BASE_ADDR, wrot->iova[0],
			0xFFFFFFFF);
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_BASE_ADDR_C, wrot->iova[1],
			0xFFFFFFFF);
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_BASE_ADDR_V, wrot->iova[2],
			0xFFFFFFFF);

#ifdef DMA_SUPPORT_AFBC
	if (comp)
	{
		MM_REG_WRITE(cmd, subsys_id, base, VIDO_FRAME_SIZE, wrot->framesize, 0xFFFFFFFF);
		MM_REG_WRITE(cmd, subsys_id, base, VIDO_AFBC_YUVTRANS, wrot->afbc_yuvtrans, 0x1);
	}
#endif

	/* Write frame related registers */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_CTRL, wrot->control,
		     0xF131510F);

#ifdef HW_SUPPORT_10BIT_PATH
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_SCAN_10BIT, wrot->scan_10bit, 0x0000000F);
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_PENDING_ZERO, wrot->pending_zero, 0x04000000);
//#ifdef MDP_VERSION_6885
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_CTRL_2, wrot->bit_number, 0x00000007);
//#endif
#endif // HW_SUPPORT_10BIT_PATH

#ifdef DMA_SUPPORT_AFBC
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_PVRIC,  wrot->pvric, 0x03);
#endif


	/* Write pre-ultra threshold */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_DMA_PREULTRA, wrot->pre_ultra,
			0x00FFFFFF);
	/* Write frame Y pitch */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_STRIDE, wrot->stride[0],
			0x0000FFFF);
	/* Write frame UV pitch */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_STRIDE_C, wrot->stride[1],
			0x0000FFFF);
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_STRIDE_V, wrot->stride[2],
			0x0000FFFF);
	/* Write matrix control */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_MAT_CTRL, wrot->mat_ctrl,
			0x000000F3);

	/* Set the fixed ALPHA as 0xFF */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_DITHER, 0xFF000000,
			0xFF000000);
	/* Set VIDO_EOL_SEL */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_RSV_1, 0x80000000,
			0x80000000);
	/* Set VIDO_FIFO_TEST */
	if (wrot->fifo_test != 0)
		MM_REG_WRITE(cmd, subsys_id, base, VIDO_FIFO_TEST,
			     wrot->fifo_test, 0x00000FFF);

	/* Filter enable */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_MAIN_BUF_SIZE, wrot->filter,
		     0x00000077);

    /* Turn off WROT dma dcm */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_ROT_EN, (0x1 << 23) +
                                                    (0x1 << 20), 0x00900000);
	if(wrot->vpp02vpp1)
	{
		// Disable DCM (VPP02VPP1_RELAY)
		MM_REG_WRITE_MASK(cmd, vpp0_id, vpp0_base, VPPSYS0_HW_DCM_1ST_DIS0, 0x4000, 0xFFFFFFFF);
		// Set default size
		MM_REG_WRITE_MASK(cmd, vpp1_id, vpp1_base, VPP0_DL_IRELAY_WR, 0x0, 0xFFFFFFFF);
	}

	return 0;
}

static int config_wrot_subfrm(struct mdp_comp_ctx *ctx,
			      struct mdp_cmd *cmd, u32 index)
{
	const struct mdp_wrot_subfrm *subfrm = &ctx->param->wrot.subfrms[index];
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

	/* Write Y pixel offset */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_OFST_ADDR,
		     subfrm->offset[0], 0x0FFFFFFF);
	/* Write U pixel offset */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_OFST_ADDR_C,
		     subfrm->offset[1], 0x0FFFFFFF);
	/* Write V pixel offset */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_OFST_ADDR_V,
		     subfrm->offset[2], 0x0FFFFFFF);
	/* Write source size */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_IN_SIZE, subfrm->src,
		     0xFFFFFFFF);
	/* Write target size */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_TAR_SIZE, subfrm->clip,
		     0xFFFFFFFF);
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_CROP_OFST, subfrm->clip_ofst,
		     0xFFFFFFFF);

	MM_REG_WRITE(cmd, subsys_id, base, VIDO_MAIN_BUF_SIZE,
		     subfrm->main_buf, 0xFFFF7F00);

    // Set wrot interrupt bit for debug, this bit will clear to 0 after wrot done.
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_INT, 0x1, VIDO_INT_MASK);

	/* Enable WROT */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_ROT_EN, 0x01, 0x00000001);

	return 0;
}

static int wait_wrot_event(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

    switch (ctx->comp->alias_id)
    {
        case 0:
            MM_REG_WAIT(cmd, WROT0_FRAME_DONE);
            break;
        case 1:
            MM_REG_WAIT(cmd, WROT1_FRAME_DONE);
            break;
        case 2:
            MM_REG_WAIT(cmd, WROT2_FRAME_DONE);
            break;
        case 3:
            MM_REG_WAIT(cmd, WROT3_FRAME_DONE);
            break;
        default:
    		pr_err("Invalid Engine!\n");
    }

#if WROT_FILTER_CONSTRAINT
	/* Filter disable */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_MAIN_BUF_SIZE,
			(0 << 4) +
			(0 << 0), 0x00000077);
#endif
	/* Disable WROT */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_ROT_EN, 0x00, 0x00000001);

	return 0;
}

static const struct mdp_comp_ops wrot_ops = {
	.get_comp_flag = get_comp_flag,
	.init_comp = init_wrot,
	.config_frame = config_wrot_frame,
	.config_subfrm = config_wrot_subfrm,
	/* .reconfig_frame = reconfig_wrot_frame, */
	/* .reconfig_subfrms = reconfig_wrot_subfrms, */
	.wait_comp_event = wait_wrot_event,
	.advance_subfrm = NULL,
	.post_process = NULL,
};

static int init_isp(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
#if 0
	const struct isp_data *isp = &ctx->param->isp;
	phys_addr_t mmsys = ctx->comp->mdp_dev->mmsys.reg_base;
	u16 subsys_id = ctx->comp->mdp_dev->mmsys.subsys_id;
    // Roy

	/* Direct link */
	if (isp->dl_flags & (1 << MDP_CAMIN)) {
		mdp_dbg(2, "SW_RST ASYNC");
		/* Reset MDP_DL_ASYNC_TX */
		/* Bit  3: MDP_DL_ASYNC_TX / MDP_RELAY */
		MM_REG_WRITE(cmd, subsys_id, mmsys, MMSYS_SW0_RST_B, 0x0,
			     0x00000008);
		MM_REG_WRITE(cmd, subsys_id, mmsys, MMSYS_SW0_RST_B, 1 << 3,
			     0x00000008);
		/* Reset MDP_DL_ASYNC_RX */
		/* Bit  10: MDP_DL_ASYNC_RX */
		MM_REG_WRITE(cmd, subsys_id, mmsys, MMSYS_SW1_RST_B, 0x0,
			     0x00000400);
		MM_REG_WRITE(cmd, subsys_id, mmsys, MMSYS_SW1_RST_B, 1 << 10,
			     0x00000400);

		/* Enable sof mode */
		//MM_REG_WRITE(cmd, subsys_id, mmsys, ISP_RELAY_CFG_WD, 0 << 31,
		//	     0x80000000);
	}

	if (isp->dl_flags & (1 << MDP_CAMIN2)) {
		mdp_dbg(2, "SW_RST ASYNC2");
		/* Reset MDP_DL_ASYNC2_TX */
		/* Bit  4: MDP_DL_ASYNC2_TX / MDP_RELAY2 */
		MM_REG_WRITE(cmd, subsys_id, mmsys, MMSYS_SW0_RST_B, 0x0,
			     0x00000010);
		MM_REG_WRITE(cmd, subsys_id, mmsys, MMSYS_SW0_RST_B, 1 << 4,
			     0x00000010);
		/* Reset MDP_DL_ASYNC2_RX */
		/* Bit  11: MDP_DL_ASYNC2_RX */
		MM_REG_WRITE(cmd, subsys_id, mmsys, MMSYS_SW1_RST_B, 0x0,
			     0x00000800);
		MM_REG_WRITE(cmd, subsys_id, mmsys, MMSYS_SW1_RST_B, 1 << 11,
			     0x00000800);

		/* Enable sof mode */
		//MM_REG_WRITE(cmd, subsys_id, mmsys, IPU_RELAY_CFG_WD, 0 << 31,
		//	     0x80000000);
	}
#endif
	return 0;
}

static int config_isp_frame(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd,
			    const struct v4l2_rect *compose)
{
	const struct isp_data *isp = &ctx->param->isp;
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

	/* DIP_X_SMX1I_BASE_ADDR, DIP_X_SMX1O_BASE_ADDR */
	MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2890, isp->smxi_iova[0],
			  0xFFFFFFFF);
	MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x27D0, isp->smxi_iova[0],
			  0xFFFFFFFF);
	/* DIP_X_SMX2I_BASE_ADDR, DIP_X_SMX2O_BASE_ADDR */
	MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x28C0, isp->smxi_iova[1],
			  0xFFFFFFFF);
	MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2800, isp->smxi_iova[1],
			  0xFFFFFFFF);
	/* DIP_X_SMX3I_BASE_ADDR, DIP_X_SMX3O_BASE_ADDR */
	MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x28F0, isp->smxi_iova[2],
			  0xFFFFFFFF);
	MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2830, isp->smxi_iova[2],
			  0xFFFFFFFF);
	/* DIP_X_SMX4I_BASE_ADDR, DIP_X_SMX4O_BASE_ADDR */
	MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2920, isp->smxi_iova[3],
			  0xFFFFFFFF);
	MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2860, isp->smxi_iova[3],
			  0xFFFFFFFF);

	switch (isp->cq_idx) {
	case ISP_DRV_DIP_CQ_THRE0:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2208,
				  isp->cq_iova, 0xFFFFFFFF);
		break;
	case ISP_DRV_DIP_CQ_THRE1:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2214,
				  isp->cq_iova, 0xFFFFFFFF);
		break;
	case ISP_DRV_DIP_CQ_THRE2:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2220,
				  isp->cq_iova, 0xFFFFFFFF);
		break;
	case ISP_DRV_DIP_CQ_THRE3:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x222C,
				  isp->cq_iova, 0xFFFFFFFF);
		break;
	case ISP_DRV_DIP_CQ_THRE4:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2238,
				  isp->cq_iova, 0xFFFFFFFF);
		break;
	case ISP_DRV_DIP_CQ_THRE5:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2244,
				  isp->cq_iova, 0xFFFFFFFF);
		break;
	case ISP_DRV_DIP_CQ_THRE6:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2250,
				  isp->cq_iova, 0xFFFFFFFF);
		break;
	case ISP_DRV_DIP_CQ_THRE7:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x225C,
				  isp->cq_iova, 0xFFFFFFFF);
		break;
	case ISP_DRV_DIP_CQ_THRE8:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2268,
				  isp->cq_iova, 0xFFFFFFFF);
		break;
	case ISP_DRV_DIP_CQ_THRE9:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2274,
				  isp->cq_iova, 0xFFFFFFFF);
		break;
	case ISP_DRV_DIP_CQ_THRE10:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2280,
				  isp->cq_iova, 0xFFFFFFFF);
		break;
	case ISP_DRV_DIP_CQ_THRE11:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x228C,
				  isp->cq_iova, 0xFFFFFFFF);
		break;
	case ISP_DRV_DIP_CQ_THRE12:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2298,
				  isp->cq_iova, 0xFFFFFFFF);
		break;
	case ISP_DRV_DIP_CQ_THRE13:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x22A4,
				  isp->cq_iova, 0xFFFFFFFF);
		break;
	case ISP_DRV_DIP_CQ_THRE14:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x22B0,
				  isp->cq_iova, 0xFFFFFFFF);
		break;
	/* From CQ15 to CQ18, these do not connect to GCE */
	default:
		mdp_err("Do not support this cq (%d)", isp->cq_idx);
		return -EINVAL;
	}

	return 0;
}

static int config_isp_subfrm(struct mdp_comp_ctx *ctx,
			     struct mdp_cmd *cmd, u32 index)
{
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

	MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2304,
			  ctx->param->isp.tpipe_iova[index], 0xFFFFFFFF);
	return 0;
}

static int wait_isp_event(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd)
{
	const struct isp_data *isp = &ctx->param->isp;
	phys_addr_t base = ctx->comp->reg_base;
	u16 subsys_id = ctx->comp->subsys_id;

	/* MDP_DL_SEL: select MDP_CROP */
	if (isp->dl_flags & (1 << MDP_CAMIN))
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x0030, 0x00000000,
				  0x00000200);
	/* MDP2_DL_SEL: select MDP_CROP2 */
	if (isp->dl_flags & (1 << MDP_CAMIN2))
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x0030, 0x00000000,
				  0x00000C00);

	switch (isp->cq_idx) {
	case ISP_DRV_DIP_CQ_THRE0:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2000, 0x0001,
				  0x00000001);
		//MM_REG_WAIT(cmd, ISP_P2_0_DONE);
		break;
	case ISP_DRV_DIP_CQ_THRE1:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2000, 0x0002,
				  0x00000002);
		//MM_REG_WAIT(cmd, ISP_P2_1_DONE);
		break;
	case ISP_DRV_DIP_CQ_THRE2:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2000, 0x0004,
				  0x00000004);
		//MM_REG_WAIT(cmd, ISP_P2_2_DONE);
		break;
	case ISP_DRV_DIP_CQ_THRE3:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2000, 0x0008,
				  0x00000008);
		//MM_REG_WAIT(cmd, ISP_P2_3_DONE);
		break;
	case ISP_DRV_DIP_CQ_THRE4:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2000, 0x0010,
				  0x00000010);
		//MM_REG_WAIT(cmd, ISP_P2_4_DONE);
		break;
	case ISP_DRV_DIP_CQ_THRE5:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2000, 0x0020,
				  0x00000020);
		//MM_REG_WAIT(cmd, ISP_P2_5_DONE);
		break;
	case ISP_DRV_DIP_CQ_THRE6:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2000, 0x0040,
				  0x00000040);
		///MM_REG_WAIT(cmd, ISP_P2_6_DONE);
		break;
	case ISP_DRV_DIP_CQ_THRE7:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2000, 0x0080,
				  0x00000080);
		//MM_REG_WAIT(cmd, ISP_P2_7_DONE);
		break;
	case ISP_DRV_DIP_CQ_THRE8:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2000, 0x0100,
				  0x00000100);
		//MM_REG_WAIT(cmd, ISP_P2_8_DONE);
		break;
	case ISP_DRV_DIP_CQ_THRE9:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2000, 0x0200,
				  0x00000200);
		//MM_REG_WAIT(cmd, ISP_P2_9_DONE);
		break;
	case ISP_DRV_DIP_CQ_THRE10:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2000, 0x0400,
				  0x00000400);
		//MM_REG_WAIT(cmd, ISP_P2_10_DONE);
		break;
	case ISP_DRV_DIP_CQ_THRE11:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2000, 0x0800,
				  0x00000800);
		//MM_REG_WAIT(cmd, ISP_P2_11_DONE);
		break;
	case ISP_DRV_DIP_CQ_THRE12:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2000, 0x1000,
				  0x00001000);
		//MM_REG_WAIT(cmd, ISP_P2_12_DONE);
		break;
	case ISP_DRV_DIP_CQ_THRE13:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2000, 0x2000,
				  0x00002000);
		//MM_REG_WAIT(cmd, ISP_P2_13_DONE);
		break;
	case ISP_DRV_DIP_CQ_THRE14:
		MM_REG_WRITE_MASK(cmd, subsys_id, base, 0x2000, 0x4000,
				  0x00004000);
		//MM_REG_WAIT(cmd, ISP_P2_14_DONE);
		break;
	/* From CQ15 to CQ18, these do not connect to GCE */
	default:
		mdp_err("Do not support this cq (%d)", isp->cq_idx);
		return -EINVAL;
	}

	return 0;
}

static const struct mdp_comp_ops imgi_ops = {
	.get_comp_flag = get_comp_flag,
	.init_comp = init_isp,
	.config_frame = config_isp_frame,
	.config_subfrm = config_isp_subfrm,
	/* .reconfig_frame = reconfig_isp_frame, */
	/* .reconfig_subfrms = reconfig_isp_subfrms, */
	.wait_comp_event = wait_isp_event,
	.advance_subfrm = NULL,
	.post_process = NULL,
};

static int config_camin_subfrm(struct mdp_comp_ctx *ctx,
			       struct mdp_cmd *cmd, u32 index)
{
	const struct img_comp_subfrm *csf = &ctx->param->subfrms[index];
	//phys_addr_t base = ctx->comp->reg_base;
	//u8 subsys_id = ctx->comp->subsys_id;
	u32 isp_dl_w, isp_dl_h;

	isp_dl_w = csf->in.right - csf->in.left + 1;
	isp_dl_h = csf->in.bottom - csf->in.top + 1;

	/* Config for direct link */
	if (ctx->comp->alias_id == 0) {
/*#ifdef MDP_ASYNC_CFG_WD
		MM_REG_WRITE(cmd, subsys_id, base, MDP_ASYNC_CFG_WD,
			     (isp_dl_h << 16) + isp_dl_w, 0x3FFF3FFF);
#endif
#ifdef ISP_RELAY_CFG_WD
		MM_REG_WRITE(cmd, subsys_id, base, ISP_RELAY_CFG_WD,
			     (isp_dl_h << 16) + isp_dl_w, 0x3FFF3FFF);
#endif
	} else {
#ifdef MDP_ASYNC_IPU_CFG_WD
		MM_REG_WRITE(cmd, subsys_id, base, MDP_ASYNC_IPU_CFG_WD,
			     (isp_dl_h << 16) + isp_dl_w, 0x3FFF3FFF);
#endif
#ifdef IPU_RELAY_CFG_WD
		MM_REG_WRITE(cmd, subsys_id, base, IPU_RELAY_CFG_WD,
			     (isp_dl_h << 16) + isp_dl_w, 0x3FFF3FFF);
#endif*/
	}

	return 0;
}

static const struct mdp_comp_ops camin_ops = {
	.get_comp_flag = get_comp_flag,
	.init_comp = NULL,
	.config_frame = NULL,
	.config_subfrm = config_camin_subfrm,
	/* .reconfig_frame = NULL, */
	/* .reconfig_subfrms = NULL, */
	.wait_comp_event = NULL,
	.advance_subfrm = NULL,
	.post_process = NULL,
};

static const struct mdp_comp_ops *mdp_comp_ops[MDP_COMP_TYPE_COUNT] = {
    [MDP_COMP_TYPE_IMGI]    = NULL,
    [MDP_COMP_TYPE_WPEI]    = &camin_ops,
    [MDP_COMP_TYPE_SPLIT]   = &split_ops,
    [MDP_COMP_TYPE_STITCH]  = &stitch_ops,
    [MDP_COMP_TYPE_RDMA]    = &rdma_ops,
    [MDP_COMP_TYPE_FG]      = &fg_ops,
    [MDP_COMP_TYPE_HDR]     = &hdr_ops,
    [MDP_COMP_TYPE_AAL]     = &aal_ops,
    [MDP_COMP_TYPE_RSZ]     = &rsz_ops,
    [MDP_COMP_TYPE_TDSHP]   = &tdshp_ops,
    [MDP_COMP_TYPE_COLOR]   = &color_ops,
    [MDP_COMP_TYPE_DRE]     = NULL,
    [MDP_COMP_TYPE_CCORR]   = NULL,
    [MDP_COMP_TYPE_OVL]     = &ovl_ops,
    [MDP_COMP_TYPE_PAD]     = &pad_ops,
    [MDP_COMP_TYPE_TCC]     = &tcc_ops,
    [MDP_COMP_TYPE_WROT]    = &wrot_ops,
    [MDP_COMP_TYPE_MERGE]   = NULL,
    [MDP_COMP_TYPE_WDMA]    = NULL,
    [MDP_COMP_TYPE_PATH]    = NULL,
    [MDP_COMP_TYPE_EXTO]    = NULL,
    [MDP_COMP_TYPE_DL_PATH] = NULL,
    [MDP_COMP_TYPE_DUMMY]   = NULL,
};
/*
struct mdp_comp_match {
	enum mdp_comp_type	type;
	u32			alias_id;
};

static const struct mdp_comp_match mdp_comp_matches[MDP_MAX_COMP_COUNT] = {
	[MDP_COMP_WPEI] =	{ MDP_COMP_TYPE_WPEI, 0 },
	[MDP_COMP_WPEO] =	{ MDP_COMP_TYPE_EXTO, 2 },
	[MDP_COMP_WPEI2] =	{ MDP_COMP_TYPE_WPEI, 1 },
	[MDP_COMP_WPEO2] =	{ MDP_COMP_TYPE_EXTO, 3 },
	[MDP_COMP_CAMIN] =	{ MDP_COMP_TYPE_DL_PATH, 0 },
	[MDP_COMP_CAMIN2] =	{ MDP_COMP_TYPE_DL_PATH, 1 },
	[MDP_COMP_SPLIT] =	{ MDP_COMP_TYPE_SPLIT, 0 },
	[MDP_COMP_SPLIT2] =	{ MDP_COMP_TYPE_SPLIT, 1 },
	[MDP_COMP_RDMA0] =	{ MDP_COMP_TYPE_RDMA, 0 },
	[MDP_COMP_RDMA1] =	{ MDP_COMP_TYPE_RDMA, 1 },
	[MDP_COMP_RDMA2] =	{ MDP_COMP_TYPE_RDMA, 2 },
	[MDP_COMP_RDMA3] =	{ MDP_COMP_TYPE_RDMA, 3 },
	[MDP_COMP_STITCH] =	{ MDP_COMP_TYPE_STITCH, 0 },
	[MDP_COMP_FG0] =	{ MDP_COMP_TYPE_FG, 0 },
	[MDP_COMP_FG1] =	{ MDP_COMP_TYPE_FG, 1 },
	[MDP_COMP_FG2] =	{ MDP_COMP_TYPE_FG, 2 },
	[MDP_COMP_FG3] =	{ MDP_COMP_TYPE_FG, 3 },
	[MDP_COMP_HDR0] =	{ MDP_COMP_TYPE_HDR, 0 },
	[MDP_COMP_HDR1] =	{ MDP_COMP_TYPE_HDR, 1 },
	[MDP_COMP_HDR2] =	{ MDP_COMP_TYPE_HDR, 2 },
	[MDP_COMP_HDR3] =	{ MDP_COMP_TYPE_HDR, 3 },
	[MDP_COMP_AAL0] =	{ MDP_COMP_TYPE_AAL, 0 },
	[MDP_COMP_AAL1] =	{ MDP_COMP_TYPE_AAL, 1 },
	[MDP_COMP_AAL2] =	{ MDP_COMP_TYPE_AAL, 2 },
	[MDP_COMP_AAL3] =	{ MDP_COMP_TYPE_AAL, 3 },
	[MDP_COMP_RSZ0] =	{ MDP_COMP_TYPE_RSZ, 0 },
	[MDP_COMP_RSZ1] =	{ MDP_COMP_TYPE_RSZ, 1 },
	[MDP_COMP_RSZ2] =	{ MDP_COMP_TYPE_RSZ, 2 },
	[MDP_COMP_RSZ3] =	{ MDP_COMP_TYPE_RSZ, 3 },
	[MDP_COMP_TDSHP0] =	{ MDP_COMP_TYPE_TDSHP, 0 },
	[MDP_COMP_TDSHP1] =	{ MDP_COMP_TYPE_TDSHP, 1 },
	[MDP_COMP_TDSHP2] =	{ MDP_COMP_TYPE_TDSHP, 2 },
	[MDP_COMP_TDSHP3] =	{ MDP_COMP_TYPE_TDSHP, 3 },
	[MDP_COMP_COLOR0] =	{ MDP_COMP_TYPE_COLOR, 0 },
	[MDP_COMP_COLOR1] =	{ MDP_COMP_TYPE_COLOR, 1 },
	[MDP_COMP_COLOR2] =	{ MDP_COMP_TYPE_COLOR, 2 },
	[MDP_COMP_COLOR3] =	{ MDP_COMP_TYPE_COLOR, 3 },
	[MDP_COMP_OVL0] =	{ MDP_COMP_TYPE_OVL, 0 },
	[MDP_COMP_OVL1] =	{ MDP_COMP_TYPE_OVL, 1 },
	[MDP_COMP_PAD0] =	{ MDP_COMP_TYPE_PAD, 0 },
	[MDP_COMP_PAD1] =	{ MDP_COMP_TYPE_PAD, 1 },
	[MDP_COMP_PAD2] =	{ MDP_COMP_TYPE_PAD, 2 },
	[MDP_COMP_PAD3] =	{ MDP_COMP_TYPE_PAD, 3 },
	[MDP_COMP_TCC0] =	{ MDP_COMP_TYPE_TCC, 0 },
	[MDP_COMP_TCC1] =	{ MDP_COMP_TYPE_TCC, 1 },
	[MDP_COMP_WROT0] =	{ MDP_COMP_TYPE_WROT, 0 },
	[MDP_COMP_WROT1] =	{ MDP_COMP_TYPE_WROT, 1 },
	[MDP_COMP_WROT2] =	{ MDP_COMP_TYPE_WROT, 2 },
	[MDP_COMP_WROT3] =	{ MDP_COMP_TYPE_WROT, 3 },
	[MDP_COMP_PQ0_SOUT] =		{ MDP_COMP_TYPE_DUMMY, 0 },
	[MDP_COMP_PQ1_SOUT] =		{ MDP_COMP_TYPE_DUMMY, 1 },
	[MDP_COMP_TO_WARP0MOUT] =	{ MDP_COMP_TYPE_DUMMY, 2 },
	[MDP_COMP_TO_WARP1MOUT] =	{ MDP_COMP_TYPE_DUMMY, 3 },
	[MDP_COMP_TO_SVPP2MOUT] =	{ MDP_COMP_TYPE_DUMMY, 4 },
	[MDP_COMP_TO_SVPP3MOUT] =	{ MDP_COMP_TYPE_DUMMY, 5 },
	[MDP_COMP_VPP0_SOUT] =		{ MDP_COMP_TYPE_DUMMY, 6 },
	[MDP_COMP_VPP1_SOUT] =		{ MDP_COMP_TYPE_DUMMY, 7 },

};
*/
static const char * const gce_event_names[MDP_MAX_EVENT_COUNT] = {
    [RDMA0_SOF]         = "RDMA0_SOF",
    [RDMA0_FRAME_DONE]  = "RDMA0_FRAME_DONE",
    [WROT0_SOF]         = "WROT0_SOF",
    [WROT0_FRAME_DONE]  = "WROT0_FRAME_DONE",
    [RDMA1_SOF]         = "RDMA1_SOF",
    [RDMA2_SOF]         = "RDMA2_SOF",
    [RDMA3_SOF]         = "RDMA3_SOF",
    [WROT1_SOF]         = "WROT1_SOF",
    [WROT2_SOF]         = "WROT2_SOF",
    [WROT3_SOF]         = "WROT3_SOF",
    [RDMA1_FRAME_DONE]  = "RDMA1_FRAME_DONE",
    [RDMA2_FRAME_DONE]  = "RDMA2_FRAME_DONE",
    [RDMA3_FRAME_DONE]  = "RDMA3_FRAME_DONE",
    [WROT1_FRAME_DONE]  = "WROT1_FRAME_DONE",
    [WROT2_FRAME_DONE]  = "WROT2_FRAME_DONE",
    [WROT3_FRAME_DONE]  = "WROT3_FRAME_DONE",
};

static const struct of_device_id mdp_comp_dt_ids[] = {
	{
		.compatible = "mediatek,mt8195-mdp-rdma",
		.data = (void *)MDP_COMP_TYPE_RDMA,
	},  {
	    .compatible = "mediatek,mt8195-mdp-stitch",
		.data = (void *)MDP_COMP_TYPE_STITCH,
	},{
		.compatible = "mediatek,mt8195-mdp-fg",
		.data = (void *)MDP_COMP_TYPE_FG,
	}, {
	    .compatible = "mediatek,mt8195-mdp-hdr",
		.data = (void *)MDP_COMP_TYPE_HDR,
	}, {
	    .compatible = "mediatek,mt8195-mdp-aal",
		.data = (void *)MDP_COMP_TYPE_AAL,
	}, {
		.compatible = "mediatek,mt8195-mdp-rsz",
		.data = (void *)MDP_COMP_TYPE_RSZ,
	},  {
		.compatible = "mediatek,mt8195-mdp-merge",
		.data = (void *)MDP_COMP_TYPE_MERGE,
	}, {
		.compatible = "mediatek,mt8195-mdp-tdshp",
		.data = (void *)MDP_COMP_TYPE_TDSHP,
	}, {
		.compatible = "mediatek,mt8195-mdp-color",
		.data = (void *)MDP_COMP_TYPE_COLOR,
	},{
		.compatible = "mediatek,mt8195-mdp-ovl",
		.data = (void *)MDP_COMP_TYPE_OVL,
	}, {
		.compatible = "mediatek,mt8195-mdp-pad",
		.data = (void *)MDP_COMP_TYPE_PAD,
	}, {
		.compatible = "mediatek,mt8195-mdp-tcc",
		.data = (void *)MDP_COMP_TYPE_TCC,
	}, {
		.compatible = "mediatek,mt8195-mdp-wrot",
		.data = (void *)MDP_COMP_TYPE_WROT,
	}, {
		.compatible = "mediatek,mt8195-mdp-dl",
		.data = (void *)MDP_COMP_TYPE_DL_PATH,
	},
	{}
};

static int mdp_comp_get_id(struct device *dev, struct device_node *node,
			   enum mdp_comp_type type)
{
	u32 alias_id;
	int i, ret;

	ret = of_property_read_u32(node, "mediatek,mdp-id", &alias_id);
	if (ret)
		return ret;

	for (i = 0; i < ARRAY_SIZE(mdp_comp_matches); i++)
		if (mdp_comp_matches[i].type == type &&
		    mdp_comp_matches[i].alias_id == alias_id)
			return i;

	dev_err(dev, "Failed to get id. type: %d, alias: %d\n", type, alias_id);
	return -EINVAL;
}

void mdp_comp_clock_on(struct device *dev, struct mdp_comp *comp)
{
	int i, err;

	if (comp->comp_dev) {
		err = pm_runtime_resume_and_get(comp->comp_dev);
		if (err < 0)
			dev_err(dev,
				"Failed to get larb, err %d. type:%d id:%d\n",
				err, comp->type, comp->id);
	}

	for (i = 0; i < ARRAY_SIZE(comp->clks); i++) {
		if (IS_ERR(comp->clks[i]))
			break;
		err = clk_prepare_enable(comp->clks[i]);
		if (err)
			dev_err(dev,
				"Failed to enable clock %d, err %d. type:%d id:%d\n",
				i, err, comp->type, comp->id);
	}
}

void mdp_comp_clock_off(struct device *dev, struct mdp_comp *comp)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(comp->clks); i++) {
		if (IS_ERR(comp->clks[i]))
			break;
		clk_disable_unprepare(comp->clks[i]);
	}

	if (comp->comp_dev)
		pm_runtime_put(comp->comp_dev);
}

static int mdp_get_subsys_id(struct device *dev, struct device_node *node,
			     struct mdp_comp *comp)
{
	struct platform_device *comp_pdev;
	struct cmdq_client_reg  *cmdq_reg;
	int ret = 0;

	if (!dev || !node || !comp)
		return -EINVAL;

	comp_pdev = of_find_device_by_node(node);

	if (!comp_pdev) {
		dev_err(dev, "get comp_pdev fail! comp id=%d type=%d\n",
			comp->id, comp->type);
		return -ENODEV;
	}

	cmdq_reg = kzalloc(sizeof(*cmdq_reg), GFP_KERNEL);
	if (!cmdq_reg)
		return -ENOMEM;

	ret = cmdq_dev_get_client_reg(&comp_pdev->dev, cmdq_reg, 0);
	if (ret != 0) {
		dev_err(&comp_pdev->dev,
			"cmdq_dev_get_subsys fail!\n");
		kfree(cmdq_reg);
		return -EINVAL;
	}

	comp->subsys_id = cmdq_reg->subsys;
	dev_err(&comp_pdev->dev, "subsys id=%d\n", cmdq_reg->subsys);

	kfree(cmdq_reg);

	return 0;
}

static void __mdp_comp_init(struct mdp_dev *mdp, struct device_node *node,
			    struct mdp_comp *comp)
{
	struct resource res;
	phys_addr_t base;
	int i;

	if (of_address_to_resource(node, 0, &res) < 0)
		base = 0L;
	else
		base = 0L | res.start;

	comp->mdp_dev = mdp;
	/* comp->dev_node = of_node_get(node); */
	comp->regs = of_iomap(node, 0);
	comp->reg_base = base;
    for (i = 0; i < ARRAY_SIZE(comp->clks); i++) {
        comp->clks[i] = of_clk_get(node, i);
        if (IS_ERR(comp->clks[i]))
            break;
    }
}

static int mdp_mm_init(struct mdp_dev *mdp,
		       struct mdp_comp *comp, const char *ref_name)
{
	struct device_node *node;
	struct device *dev = &mdp->pdev->dev;

	node = of_parse_phandle(dev->of_node, ref_name, 0);
	if (!node) {
		dev_err(dev, "Failed to parse dt %s\n", ref_name);
		return -EINVAL;
	}

	__mdp_comp_init(mdp, node, comp);
	mdp_get_subsys_id(dev, node, comp);
	of_node_put(node);
	if (!comp->reg_base) {
		dev_err(dev, "Failed to init %s base\n", ref_name);
		return -EINVAL;
	}
	return 0;
}

static int mdp_comp_init(struct device *dev, struct mdp_dev *mdp,
			 struct device_node *node, struct mdp_comp *comp,
			 enum mdp_comp_id id)
{
	struct platform_device *pdev;
	int i;

	if (id < 0 || id >= MDP_MAX_COMP_COUNT) {
		dev_err(dev, "Invalid component id %d\n", id);
		return -EINVAL;
	}

	__mdp_comp_init(mdp, node, comp);
	comp->type = mdp_comp_matches[id].type;
	comp->id = id;
	comp->alias_id = mdp_comp_matches[id].alias_id;
	comp->ops = mdp_comp_ops[comp->type];

	for (i = 0; i < ARRAY_SIZE(comp->clks); i++) {
		comp->clks[i] = of_clk_get(node, i);
		if (IS_ERR(comp->clks[i]))
			break;
	}

	mdp_get_subsys_id(dev, node, comp);

	/* Only DMA capable components need the pm control */
	comp->comp_dev = NULL;
	if (comp->type != MDP_COMP_TYPE_RDMA &&
	    comp->type != MDP_COMP_TYPE_WROT &&
		comp->type != MDP_COMP_TYPE_WDMA)
		return 0;

	pdev = of_find_device_by_node(node);
	if (!pdev) {
		dev_warn(dev, "can't find platform device of node:%s\n",
			 node->name);
		return -ENODEV;
	}

	comp->comp_dev = &pdev->dev;
	pm_runtime_enable(comp->comp_dev);


	return 0;
}

static void mdp_comp_deinit(struct mdp_comp *comp)
{
	iounmap(comp->regs);
	/* of_node_put(comp->dev_node); */
}

void mdp_component_deinit(struct mdp_dev *mdp)
{
	int i;

	mdp_comp_deinit(&mdp->mmsys);
	mdp_comp_deinit(&mdp->mm_mutex);
	for (i = 0; i < ARRAY_SIZE(mdp->comp); i++) {
		if (mdp->comp[i]) {
			mdp_comp_deinit(mdp->comp[i]);
			kfree(mdp->comp[i]);
		}
	}
}

int mdp_component_init(struct mdp_dev *mdp)
{
	struct device *dev = &mdp->pdev->dev;
	struct device_node *node, *parent;
	int i, ret;

	for (i = RDMA0_SOF; i < MDP_MAX_EVENT_COUNT; i++) {
		s32 event_id;

		if (!dev)
			return -EINVAL;
		if (of_property_read_u32_index(dev->of_node,
					       "mediatek,gce-events",
					       i, &event_id)) {
			dev_err(dev, "can't parse gce-events property");

			return -ENODEV;
		}
		mdp->event[i] = (event_id < 0) ? -i : event_id;
		dev_info(dev, "Get event %s id:%d\n",
			 gce_event_names[i], mdp->event[i]);
	}

	ret = mdp_mm_init(mdp, &mdp->mmsys, "mediatek,mmsys");
	if (ret)
		goto err_init_mm;
	ret = mdp_mm_init(mdp, &mdp->vppsys, "mediatek,mmsys2");
	if (ret)
		goto err_init_mm;

	ret = mdp_mm_init(mdp, &mdp->mm_mutex, "mediatek,mm-mutex");
	if (ret)
		goto err_init_mm;
	ret = mdp_mm_init(mdp, &mdp->vpp_mutex, "mediatek,mm-mutex2");
	if (ret)
		goto err_init_mm;

	parent = dev->of_node->parent;
	/* Iterate over sibling MDP function blocks */
	for_each_child_of_node(parent, node) {
		const struct of_device_id *of_id;
		enum mdp_comp_type type;
		int id;
		struct mdp_comp *comp;

		of_id = of_match_node(mdp_comp_dt_ids, node);
		if (!of_id)
			continue;

		if (!of_device_is_available(node)) {
			dev_info(dev, "Skipping disabled component %pOF\n",
				 node);
			continue;
		}

		type = (enum mdp_comp_type)of_id->data;
		id = mdp_comp_get_id(dev, node, type);
		if (id < 0) {
			dev_warn(dev, "Skipping unknown component %pOF\n",
				 node);
			continue;
		}

		comp = devm_kzalloc(dev, sizeof(*comp), GFP_KERNEL);
		if (!comp) {
			ret = -ENOMEM;
			goto err_init_comps;
		}
		mdp->comp[id] = comp;

		ret = mdp_comp_init(dev, mdp, node, comp, id);
		if (ret)
			goto err_init_comps;

		/* Assign VPPSYS base addr and subsys id */
		comp->aux_base = 0;
		comp->aux_subsys_id = 0;
		comp->vpp0_base = mdp->mmsys.reg_base;
		comp->vpp0_subsys_id = mdp->mmsys.subsys_id;
		comp->vpp1_base = mdp->vppsys.reg_base;
		comp->vpp1_subsys_id = mdp->vppsys.subsys_id;

		dev_info(dev, "%s type:%d alias:%d id:%d base:%#x regs:%p\n",
			 of_id->compatible, type, comp->alias_id, id,
			(u32)comp->reg_base, comp->regs);
	}
	/* Assign aux base addr and subsys id for specific engine */
	mdp->comp[MDP_COMP_RSZ2]->aux_base = mdp->comp[MDP_COMP_MERGE2]->reg_base;
	mdp->comp[MDP_COMP_RSZ2]->aux_subsys_id = mdp->comp[MDP_COMP_MERGE2]->subsys_id;

	mdp->comp[MDP_COMP_RSZ3]->aux_base = mdp->comp[MDP_COMP_MERGE3]->reg_base;
	mdp->comp[MDP_COMP_RSZ3]->aux_subsys_id = mdp->comp[MDP_COMP_MERGE3]->subsys_id;

	return 0;

err_init_comps:
	mdp_component_deinit(mdp);
err_init_mm:
	return ret;
}

int mdp_comp_ctx_init(struct mdp_dev *mdp, struct mdp_comp_ctx *ctx,
		      const struct img_compparam *param,
	const struct img_ipi_frameparam *frame)
{
	int i;

	if (param->type < 0 || param->type >= MDP_MAX_COMP_COUNT) {
		mdp_err("Invalid component id %d", param->type);
		return -EINVAL;
	}

	ctx->comp = mdp->comp[param->type];
	if (!ctx->comp) {
		mdp_err("Uninit component id %d", param->type);
		return -EINVAL;
	}

	ctx->param = param;
	ctx->input = &frame->inputs[param->input];
	for (i = 0; i < param->num_outputs; i++)
		ctx->outputs[i] = &frame->outputs[param->outputs[i]];

	return 0;
}

int mdp_hyfbc_patch(struct mdp_dev *mdp, struct mdp_cmd *cmd,
		struct hyfbcPatchStruct *hyfbc, enum mdp_comp_id wrot)
{
#define is_wrot(id) \
    (mdp_comp_matches[id].type == MDP_COMP_TYPE_WROT)
#define is_wrot0(id) \
    (mdp_comp_matches[id].type == MDP_COMP_TYPE_WROT) && \
    (mdp_comp_matches[id].alias_id == 0)

#define byte2pixel(byte) (byte/2)

	phys_addr_t base = mdp->comp[wrot]->reg_base;
	u16 subsys_id = mdp->comp[wrot]->subsys_id;

	phys_addr_t vpp0_base = mdp->mmsys.reg_base;
	u16 vpp0_id = mdp->mmsys.subsys_id;

	phys_addr_t vpp1_base = mdp->vppsys.reg_base;
	u16 vpp1_id = mdp->vppsys.subsys_id;

	phys_addr_t vpp0_mutex = mdp->mm_mutex.reg_base;
	u16 vpp0_mutex_id = mdp->mm_mutex.subsys_id;

	phys_addr_t vpp1_mutex = mdp->vpp_mutex.reg_base;
	u16 vpp1_mutex_id = mdp->vpp_mutex.subsys_id;

	u32 offset = hyfbc->width_in_mb * hyfbc->byte_per_mb;
	u32 mutex_id;
	u32 mutex2_id;

	if(!is_wrot(wrot))
	{
		mdp_err("Invalid wrot id %d",wrot);
		return -EINVAL;
	}

	mdp_dbg(2, "10b(%d), size_mb(%d, %d), stride(%d, %d), byte(%d), addr(0x%x)\n",
		hyfbc->is10b,
		hyfbc->width_in_mb,
		hyfbc->height_in_mb,
		hyfbc->w_stride_in_mb,
		hyfbc->h_stride_in_mb,
		hyfbc->byte_per_mb,
		hyfbc->pa_base);

	// Enable DCM (VPP02VPP1_RELAY)
	MM_REG_WRITE_MASK(cmd, vpp0_id, vpp0_base, VPPSYS0_HW_DCM_1ST_DIS0, 0x0, 0x4000);

	/* Reset WROT */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_SOFT_RST, 0x01, 0x00000001);
	MM_REG_POLL(cmd, subsys_id, base, VIDO_SOFT_RST_STAT, 0x01, 0x00000001);
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_SOFT_RST, 0x00, 0x00000001);
	MM_REG_POLL(cmd, subsys_id, base, VIDO_SOFT_RST_STAT, 0x00, 0x00000001);

	/* Write frame base address */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_BASE_ADDR, (hyfbc->pa_base + offset),
			0xFFFFFFFF);
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_BASE_ADDR_C, 0x0,
			0xFFFFFFFF);
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_BASE_ADDR_V, 0x0,
			0xFFFFFFFF);

	/* Write frame related registers */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_CTRL, 0x5020,
			0xF131512F);
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_BKGD,
			((hyfbc->is10b)? 0xC8E438 : 0x18f4f8), 0xFFFFFFFF);

	MM_REG_WRITE(cmd, subsys_id, base, VIDO_SCAN_10BIT, 0x0, 0x0000000F);
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_PENDING_ZERO, 0x0, 0x04000000);
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_CTRL_2, 0x0, 0x00000007);

	MM_REG_WRITE(cmd, subsys_id, base, VIDO_PVRIC,  0x0, 0x03);
	/* Write pre-ultra threshold */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_DMA_PREULTRA, 0x8804c,
			0x00FFFFFF);
	/* Write frame Y pitch */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_STRIDE,
			(hyfbc->w_stride_in_mb * hyfbc->byte_per_mb), 0x0000FFFF);
	/* Write frame UV pitch */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_STRIDE_C, 0x0,
			0x0000FFFF);
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_STRIDE_V, 0x0,
			0x0000FFFF);
	/* Write matrix control */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_MAT_CTRL, 0x60,
			0x000000F3);

	/* Set the fixed ALPHA as 0xFF */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_DITHER, 0xFF000000,
			0xFF000000);
	/* Set VIDO_EOL_SEL */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_RSV_1, 0x80000000,
			0x80000000);
	/* Set VIDO_FIFO_TEST */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_FIFO_TEST,
		     0x200, 0x00000FFF);

	/* Filter enable */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_MAIN_BUF_SIZE, 0x0,
		     0x00000077);

	/* Turn off WROT dma dcm */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_ROT_EN, (0x1 << 23) +
                                                    (0x1 << 20), 0x00900000);

	/* Set mutex modules */
	switch(wrot)
	{
		case MDP_COMP_WROT0:
			mutex_id = 2;
			MM_REG_WRITE(cmd, vpp0_mutex_id, vpp0_mutex, MM_MUTEX_MOD,
				     0x800, 0x0FFFFFFF);
			MM_REG_WRITE(cmd, vpp0_mutex_id, vpp0_mutex, MM_MUTEX_MOD1,
				     0x0, 0x0FFFFFFF);
			MM_REG_WRITE(cmd, vpp0_mutex_id, vpp0_mutex, MM_MUTEX_SOF,
				     0x0, 0x00000007);
			break;
		case MDP_COMP_WROT1:
			mutex2_id = 1;
			MM_REG_WRITE(cmd, vpp1_mutex_id, vpp1_mutex, VPP_MUTEX_MOD,
				     0x80000000, 0x0FFFFFFF);
			MM_REG_WRITE(cmd, vpp1_mutex_id, vpp1_mutex, VPP_MUTEX_MOD1,
				     0x0, 0x0FFFFFFF);
			MM_REG_WRITE(cmd, vpp1_mutex_id, vpp1_mutex, VPP_MUTEX_SOF,
				     0x0, 0x00000007);
			break;
		case MDP_COMP_WROT2:
			mutex2_id = 2;
			MM_REG_WRITE(cmd, vpp1_mutex_id, vpp1_mutex, VPP_MUTEX_MOD,
				     0x0, 0x0FFFFFFF);
			MM_REG_WRITE(cmd, vpp1_mutex_id, vpp1_mutex, VPP_MUTEX_MOD1,
				     0x1, 0x0FFFFFFF);
			MM_REG_WRITE(cmd, vpp1_mutex_id, vpp1_mutex, VPP_MUTEX_SOF,
				     0x0, 0x00000007);
			break;
		case MDP_COMP_WROT3:
			mutex2_id = 3;
			MM_REG_WRITE(cmd, vpp1_mutex_id, vpp1_mutex, VPP_MUTEX_MOD,
				     0x0, 0x0FFFFFFF);
			MM_REG_WRITE(cmd, vpp1_mutex_id, vpp1_mutex, VPP_MUTEX_MOD1,
				     0x2, 0x0FFFFFFF);
			MM_REG_WRITE(cmd, vpp1_mutex_id, vpp1_mutex, VPP_MUTEX_SOF,
				     0x0, 0x00000007);
			break;
		default:
			break;
	}

	/* Write Y pixel offset */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_OFST_ADDR,
		     0x0, 0x0FFFFFFF);
	/* Write U pixel offset */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_OFST_ADDR_C,
		     0x0, 0x0FFFFFFF);
	/* Write V pixel offset */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_OFST_ADDR_V,
		     0x0, 0x0FFFFFFF);
	/* Write source size */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_IN_SIZE,
		(hyfbc->height_in_mb << 16) | byte2pixel(hyfbc->byte_per_mb), 0xFFFFFFFF);
	/* Write target size */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_TAR_SIZE,
		(hyfbc->height_in_mb << 16) | byte2pixel(hyfbc->byte_per_mb), 0xFFFFFFFF);
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_CROP_OFST, 0x0,
		0xFFFFFFFF);

	MM_REG_WRITE(cmd, subsys_id, base, VIDO_MAIN_BUF_SIZE,
		((byte2pixel(hyfbc->byte_per_mb) << 16) | 0x400), 0xFFFF7F00);

	// Set wrot interrupt bit for debug, this bit will clear to 0 after wrot done.
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_INT, 0x1, VIDO_INT_MASK);

	/* Enable WROT */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_ROT_EN, 0x01, 0x00000001);

	switch(wrot)
	{
		case MDP_COMP_WROT0:
			MM_REG_CLEAR(cmd, WROT0_SOF);
			MM_REG_WRITE(cmd, vpp0_mutex_id, vpp0_mutex, MM_MUTEX_EN, 0x1,
				     0x00000001);
			MM_REG_WAIT(cmd, WROT0_SOF);
		    MM_REG_WAIT(cmd, WROT0_FRAME_DONE);
			break;
		case MDP_COMP_WROT1:
			MM_REG_CLEAR(cmd, WROT1_SOF);
			MM_REG_WRITE(cmd, vpp1_mutex_id, vpp1_mutex, VPP_MUTEX_EN, 0x1,
				     0x00000001);
			MM_REG_WAIT(cmd, WROT1_SOF);
		    MM_REG_WAIT(cmd, WROT1_FRAME_DONE);
			break;
		case MDP_COMP_WROT2:
			MM_REG_CLEAR(cmd, WROT2_SOF);
			MM_REG_WRITE(cmd, vpp1_mutex_id, vpp1_mutex, VPP_MUTEX_EN, 0x1,
				     0x00000001);
			MM_REG_WAIT(cmd, WROT2_SOF);
		    MM_REG_WAIT(cmd, WROT2_FRAME_DONE);
			break;
		case MDP_COMP_WROT3:
			MM_REG_CLEAR(cmd, WROT3_SOF);
			MM_REG_WRITE(cmd, vpp1_mutex_id, vpp1_mutex, VPP_MUTEX_EN, 0x1,
				     0x00000001);
			MM_REG_WAIT(cmd, WROT3_SOF);
		    MM_REG_WAIT(cmd, WROT3_FRAME_DONE);
			break;
		default:
			break;
	}

	/* Disable WROT */
	MM_REG_WRITE(cmd, subsys_id, base, VIDO_ROT_EN, 0x00, 0x00000001);

	return 0;
}
