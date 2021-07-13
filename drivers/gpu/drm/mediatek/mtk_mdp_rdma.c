// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <drm/drm_fourcc.h>
#include "mtk_drm_drv.h"
#include "mtk_mdp_reg_rdma.h"
#include "mtk_mdp_rdma.h"

#define RDMA_INPUT_SWAP		BIT(14)
#define RDMA_INPUT_10BIT	BIT(18)
#define IRQ_INT_EN_ALL	\
	(REG_FLD_MASK(FLD_UNDERRUN_INT_EN) |\
	 REG_FLD_MASK(FLD_REG_UPDATE_INT_EN) |\
	 REG_FLD_MASK(FLD_FRAME_COMPLETE_INT_EN))

static unsigned int rdma_get_y_pitch(unsigned int fmt, unsigned int width)
{
	switch (fmt) {
	default:
	case DRM_FORMAT_RGB565:
	case DRM_FORMAT_BGR565:
		return 2 * width;
	case DRM_FORMAT_RGB888:
	case DRM_FORMAT_BGR888:
		return 3 * width;
	case DRM_FORMAT_RGBX8888:
	case DRM_FORMAT_RGBA8888:
	case DRM_FORMAT_BGRX8888:
	case DRM_FORMAT_BGRA8888:
	case DRM_FORMAT_XRGB8888:
	case DRM_FORMAT_ARGB8888:
	case DRM_FORMAT_XBGR8888:
	case DRM_FORMAT_ABGR8888:
	case DRM_FORMAT_ARGB2101010:
	case DRM_FORMAT_ABGR2101010:
	case DRM_FORMAT_RGBA1010102:
	case DRM_FORMAT_BGRA1010102:
		return 4 * width;
	case DRM_FORMAT_UYVY:
	case DRM_FORMAT_YUYV:
		return 2 * width;
	case DRM_FORMAT_NV12:
	case DRM_FORMAT_NV21:
		return 1 * width;
	}
}

static unsigned int rdma_get_uv_pitch(unsigned int fmt, unsigned int width)
{
	switch (fmt) {
	default:
		return 0;
	case DRM_FORMAT_NV12:
	case DRM_FORMAT_NV21:
		return 4 * width;
	}
}

static unsigned int rdma_get_block_h(unsigned int mode)
{
	switch (mode) {
	default:
		return 0;
	case RDMA_BLOCK_8x8:
	case RDMA_BLOCK_16x8:
	case RDMA_BLOCK_32x8:
		return 8;
	case RDMA_BLOCK_8x16:
	case RDMA_BLOCK_16x16:
	case RDMA_BLOCK_32x16:
		return 16;
	case RDMA_BLOCK_8x32:
	case RDMA_BLOCK_16x32:
	case RDMA_BLOCK_32x32:
		return 32;
	}
}

static unsigned int rdma_get_horizontal_shift_uv(unsigned int fmt)
{
	switch (fmt) {
	default:
		return 0;
	case DRM_FORMAT_NV12:
	case DRM_FORMAT_NV21:
		return 1;
	}
}

static unsigned int rdma_get_vertical_shift_uv(unsigned int fmt)
{
	switch (fmt) {
	default:
		return 0;
	case DRM_FORMAT_NV12:
	case DRM_FORMAT_NV21:
		return 1;
	}
}

static unsigned int rdma_get_bits_per_pixel_y(unsigned int fmt)
{
	switch (fmt) {
	default:
	case DRM_FORMAT_RGB565:
	case DRM_FORMAT_BGR565:
		return 16;
	case DRM_FORMAT_RGB888:
	case DRM_FORMAT_BGR888:
		return 24;
	case DRM_FORMAT_RGBX8888:
	case DRM_FORMAT_RGBA8888:
	case DRM_FORMAT_BGRX8888:
	case DRM_FORMAT_BGRA8888:
	case DRM_FORMAT_XRGB8888:
	case DRM_FORMAT_ARGB8888:
	case DRM_FORMAT_XBGR8888:
	case DRM_FORMAT_ABGR8888:
		return 32;
	case DRM_FORMAT_UYVY:
	case DRM_FORMAT_YUYV:
		return 16;
	case DRM_FORMAT_NV12:
	case DRM_FORMAT_NV21:
		return 8;
	}
}

static unsigned int rdma_get_bits_per_pixel_uv(unsigned int fmt)
{
	switch (fmt) {
	default:
		return 0;
	case DRM_FORMAT_NV12:
	case DRM_FORMAT_NV21:
		return 16;
	}
}

static bool with_alpha(uint32_t format)
{
	const struct drm_format_info *fmt_info = drm_format_info(format);

	return fmt_info->has_alpha;
}

static unsigned int rdma_fmt_convert(unsigned int fmt)
{
	switch (fmt) {
	default:
	case DRM_FORMAT_RGB565:
		return RDMA_INPUT_FORMAT_RGB565;
	case DRM_FORMAT_BGR565:
		return RDMA_INPUT_FORMAT_RGB565 | RDMA_INPUT_SWAP;
	case DRM_FORMAT_RGB888:
		return RDMA_INPUT_FORMAT_RGB888;
	case DRM_FORMAT_BGR888:
		return RDMA_INPUT_FORMAT_RGB888 | RDMA_INPUT_SWAP;
	case DRM_FORMAT_RGBX8888:
	case DRM_FORMAT_RGBA8888:
		return RDMA_INPUT_FORMAT_ARGB8888;
	case DRM_FORMAT_BGRX8888:
	case DRM_FORMAT_BGRA8888:
		return RDMA_INPUT_FORMAT_ARGB8888 | RDMA_INPUT_SWAP;
	case DRM_FORMAT_XRGB8888:
	case DRM_FORMAT_ARGB8888:
		return RDMA_INPUT_FORMAT_RGBA8888;
	case DRM_FORMAT_XBGR8888:
	case DRM_FORMAT_ABGR8888:
		return RDMA_INPUT_FORMAT_RGBA8888 | RDMA_INPUT_SWAP;
	case DRM_FORMAT_ABGR2101010:
		return RDMA_INPUT_FORMAT_RGBA8888 | RDMA_INPUT_SWAP |
				RDMA_INPUT_10BIT;
	case DRM_FORMAT_ARGB2101010:
		return RDMA_INPUT_FORMAT_RGBA8888 | RDMA_INPUT_10BIT;
	case DRM_FORMAT_RGBA1010102:
		return RDMA_INPUT_FORMAT_ARGB8888 | RDMA_INPUT_SWAP |
				RDMA_INPUT_10BIT;
	case DRM_FORMAT_BGRA1010102:
		return RDMA_INPUT_FORMAT_ARGB8888 | RDMA_INPUT_10BIT;
	case DRM_FORMAT_UYVY:
		return RDMA_INPUT_FORMAT_UYVY;
	case DRM_FORMAT_YUYV:
		return RDMA_INPUT_FORMAT_YUY2;
	}
}

void mtk_mdp_rdma_start(void __iomem *base, struct cmdq_pkt *cmdq_pkt,
			struct cmdq_client_reg *cmdq_base)
{
	unsigned int inten = IRQ_INT_EN_ALL;

	mtk_ddp_write_mask(cmdq_pkt, inten, cmdq_base, base,
			   MDP_RDMA_INTERRUPT_ENABLE, IRQ_INT_EN_ALL);
	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_ROT_ENABLE, 1), cmdq_base,
			   base, MDP_RDMA_EN, REG_FLD_MASK(FLD_ROT_ENABLE));
}

void mtk_mdp_rdma_stop(void __iomem *base, struct cmdq_pkt *cmdq_pkt,
		       struct cmdq_client_reg *cmdq_base)
{
	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_ROT_ENABLE, 0), cmdq_base,
			   base, MDP_RDMA_EN, REG_FLD_MASK(FLD_ROT_ENABLE));
	mtk_ddp_write_mask(cmdq_pkt, 0, cmdq_base, base,
			   MDP_RDMA_INTERRUPT_ENABLE, IRQ_INT_EN_ALL);
	mtk_ddp_write_mask(cmdq_pkt, 0, cmdq_base, base,
			   MDP_RDMA_INTERRUPT_STATUS, IRQ_INT_EN_ALL);
	mtk_ddp_write_mask(cmdq_pkt, 1, cmdq_base, base, MDP_RDMA_RESET, ~0);
	mtk_ddp_write_mask(cmdq_pkt, 0, cmdq_base, base, MDP_RDMA_RESET, ~0);
}

void mtk_mdp_rdma_fifo_config(void __iomem *base, struct cmdq_pkt *cmdq_pkt,
			      struct cmdq_client_reg *cmdq_base,
			      const struct mtk_mdp_rdma_fifo *fifo)
{
	int reg;
	int reg_val;
	int reg_mask;

	reg = MDP_RDMA_GMCIF_CON;
	reg_val = REG_FLD_VAL(FLD_RD_REQ_TYPE, fifo->read_request_type) |
		  REG_FLD_VAL(FLD_COMMAND_DIV, fifo->command_div) |
		  REG_FLD_VAL(FLD_EXT_PREULTRA_EN, fifo->ext_preutra_en) |
		  REG_FLD_VAL(FLD_ULTRA_EN, fifo->ultra_en) |
		  REG_FLD_VAL(PRE_ULTRA_EN, fifo->pre_ultra_en) |
		  REG_FLD_VAL(FLD_EXT_ULTRA_EN, fifo->ext_ultra_en);
	reg_mask = REG_FLD_MASK(FLD_RD_REQ_TYPE) |
		   REG_FLD_MASK(FLD_COMMAND_DIV) |
		   REG_FLD_MASK(FLD_EXT_PREULTRA_EN) |
		   REG_FLD_MASK(FLD_ULTRA_EN) |
		   REG_FLD_MASK(PRE_ULTRA_EN) |
		   REG_FLD_MASK(FLD_EXT_ULTRA_EN);
	mtk_ddp_write_mask(cmdq_pkt, reg_val, cmdq_base, base, reg, reg_mask);

	reg = MDP_RDMA_DMA_CON_0;
	reg_val = REG_FLD_VAL(FLD_EXTRD_ARB_MAX, fifo->extrd_arb_max_0) |
		  REG_FLD_VAL(FLD_BUF_RESV_SIZE, fifo->buf_resv_size_0) |
		  REG_FLD_VAL(FLD_ISSUE_REQ_TH, fifo->issue_req_th_0);
	reg_mask = REG_FLD_MASK(FLD_EXTRD_ARB_MAX) |
		   REG_FLD_MASK(FLD_BUF_RESV_SIZE) |
		   REG_FLD_MASK(FLD_ISSUE_REQ_TH);
	mtk_ddp_write_mask(cmdq_pkt, reg_val, cmdq_base, base, reg, reg_mask);

	reg = MDP_RDMA_UTRA_H_CON_0;
	reg_val = REG_FLD_VAL(FLD_PREUTRA_H_OFS_0, fifo->ultra_h_con_0);
	reg_mask = REG_FLD_MASK(FLD_PREUTRA_H_OFS_0);
	mtk_ddp_write_mask(cmdq_pkt, reg_val, cmdq_base, base, reg, reg_mask);

	reg = MDP_RDMA_UTRA_L_CON_0;
	reg_val = REG_FLD_VAL(FLD_PREUTRA_L_OFS_0, fifo->ultra_l_con_0);
	reg_mask = REG_FLD_MASK(FLD_PREUTRA_L_OFS_0);
	mtk_ddp_write_mask(cmdq_pkt, reg_val, cmdq_base, base, reg, reg_mask);

	reg = MDP_RDMA_DMABUF_CON_1;
	reg_val = REG_FLD_VAL(FLD_EXTRD_ARB_MAX_1, 0) |
		  REG_FLD_VAL(FLD_BUF_RESV_SIZE_1, 0) |
		  REG_FLD_VAL(FLD_ISSUE_REQ_TH_1, 0);
	reg_mask = REG_FLD_MASK(FLD_EXTRD_ARB_MAX_1) |
		   REG_FLD_MASK(FLD_BUF_RESV_SIZE_1) |
		   REG_FLD_MASK(FLD_ISSUE_REQ_TH_1);
	mtk_ddp_write_mask(cmdq_pkt, reg_val, cmdq_base, base, reg, reg_mask);

	reg = MDP_RDMA_ULTRA_TH_HIGH_CON_1;
	reg_val = REG_FLD_VAL(FLD_PRE_ULTRA_TH_HIGH_OFS_1, 0);
	reg_mask = REG_FLD_MASK(FLD_PRE_ULTRA_TH_HIGH_OFS_1);
	mtk_ddp_write_mask(cmdq_pkt, reg_val, cmdq_base, base, reg, reg_mask);

	reg = MDP_RDMA_ULTRA_TH_LOW_CON_1;
	reg_val = REG_FLD_VAL(FLD_PRE_ULTRA_TH_LOW_OFS_1, 0);
	reg_mask = REG_FLD_MASK(FLD_PRE_ULTRA_TH_LOW_OFS_1);
	mtk_ddp_write_mask(cmdq_pkt, reg_val, cmdq_base, base, reg, reg_mask);

	reg = MDP_RDMA_DMABUF_CON_2;
	reg_val = REG_FLD_VAL(FLD_EXTRD_ARB_MAX_2, 0) |
		  REG_FLD_VAL(FLD_BUF_RESV_SIZE_2, 0) |
		  REG_FLD_VAL(FLD_ISSUE_REQ_TH_2, 0);
	reg_mask = REG_FLD_MASK(FLD_EXTRD_ARB_MAX_2) |
		   REG_FLD_MASK(FLD_BUF_RESV_SIZE_2) |
		   REG_FLD_MASK(FLD_ISSUE_REQ_TH_2);
	mtk_ddp_write_mask(cmdq_pkt, reg_val, cmdq_base, base, reg, reg_mask);

	reg = MDP_RDMA_UTRA_H_CON_2;
	reg_val = REG_FLD_VAL(FLD_PRE_ULTRA_TH_HIGH_OFS_2, 0);
	reg_mask = REG_FLD_MASK(FLD_PRE_ULTRA_TH_HIGH_OFS_2);
	mtk_ddp_write_mask(cmdq_pkt, reg_val, cmdq_base, base, reg, reg_mask);

	reg = MDP_RDMA_ULTRA_TH_LOW_CON_2;
	reg_val = REG_FLD_VAL(FLD_PRE_ULTRA_TH_LOW_OFS_2, 0);
	reg_mask = REG_FLD_MASK(FLD_PRE_ULTRA_TH_LOW_OFS_2);
	mtk_ddp_write_mask(cmdq_pkt, reg_val, cmdq_base, base, reg, reg_mask);

	reg = MDP_RDMA_DMABUF_CON_3;
	reg_val = REG_FLD_VAL(FLD_EXTRD_ARB_MAX_3, 0) |
		  REG_FLD_VAL(FLD_BUF_RESV_SIZE_3, 0) |
		  REG_FLD_VAL(FLD_ISSUE_REQ_TH_3, 0);
	reg_mask = REG_FLD_MASK(FLD_EXTRD_ARB_MAX_3) |
		   REG_FLD_MASK(FLD_BUF_RESV_SIZE_3) |
		   REG_FLD_MASK(FLD_ISSUE_REQ_TH_3);
	mtk_ddp_write_mask(cmdq_pkt, reg_val, cmdq_base, base, reg, reg_mask);

	reg = MDP_RDMA_UTRA_H_CON_3;
	reg_val = REG_FLD_VAL(FLD_PRE_ULTRA_TH_HIGH_OFS_3, 0);
	reg_mask = REG_FLD_MASK(FLD_PRE_ULTRA_TH_HIGH_OFS_3);
	mtk_ddp_write_mask(cmdq_pkt, reg_val, cmdq_base, base, reg, reg_mask);

	reg = MDP_RDMA_ULTRA_TH_LOW_CON_3;
	reg_val = REG_FLD_VAL(FLD_PRE_ULTRA_TH_LOW_OFS_3, 0);
	reg_mask = REG_FLD_MASK(FLD_PRE_ULTRA_TH_LOW_OFS_3);
	mtk_ddp_write_mask(cmdq_pkt, reg_val, cmdq_base, base, reg, reg_mask);
}

void mtk_mdp_rdma_config(void __iomem *base, struct mtk_mdp_rdma_cfg *cfg,
			 struct cmdq_pkt *cmdq_pkt,
			 struct cmdq_client_reg *cmdq_base)
{
	unsigned int src_pitch_uv = rdma_get_uv_pitch(cfg->fmt, cfg->source_width);
	unsigned int src_pitch_y = rdma_get_y_pitch(cfg->fmt, cfg->source_width);
	unsigned int h_shift_uv = rdma_get_horizontal_shift_uv(cfg->fmt);
	unsigned int v_shift_uv = rdma_get_vertical_shift_uv(cfg->fmt);
	unsigned int bpp_uv = rdma_get_bits_per_pixel_uv(cfg->fmt);
	unsigned int block_h = rdma_get_block_h(cfg->block_size);
	unsigned int bpp_y = rdma_get_bits_per_pixel_y(cfg->fmt);
	unsigned int y_start_line = 0;
	unsigned int offset_y = 0;
	unsigned int offset_u = 0;
	unsigned int offset_v = 0;

	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_UNIFORM_CONFIG, 1),
			   cmdq_base, base, MDP_RDMA_SRC_CON,
			   REG_FLD_MASK(FLD_UNIFORM_CONFIG));
	mtk_ddp_write_mask(cmdq_pkt, rdma_fmt_convert(cfg->fmt), cmdq_base,
			   base, MDP_RDMA_SRC_CON, REG_FLD_MASK(FLD_SWAP) |
			   REG_FLD_MASK(FLD_SRC_FORMAT) |
			   REG_FLD_MASK(FLD_BIT_NUMBER));

	if (!cfg->csc_enable && with_alpha(cfg->fmt))
		mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_OUTPUT_ARGB, 1),
				   cmdq_base, base, MDP_RDMA_SRC_CON,
				   REG_FLD_MASK(FLD_OUTPUT_ARGB));
	else
		mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_OUTPUT_ARGB, 0),
				   cmdq_base, base, MDP_RDMA_SRC_CON,
				   REG_FLD_MASK(FLD_OUTPUT_ARGB));

	mtk_ddp_write_mask(cmdq_pkt, cfg->addr0, cmdq_base, base,
			   MDP_RDMA_SRC_BASE_0, REG_FLD_MASK(FLD_SRC_BASE_0));
	mtk_ddp_write_mask(cmdq_pkt, cfg->addr1, cmdq_base, base,
			   MDP_RDMA_SRC_BASE_1, REG_FLD_MASK(FLD_SRC_BASE_1));
	mtk_ddp_write_mask(cmdq_pkt, cfg->addr2, cmdq_base, base,
			   MDP_RDMA_SRC_BASE_2, REG_FLD_MASK(FLD_SRC_BASE_2));

	mtk_ddp_write_mask(cmdq_pkt, src_pitch_y, cmdq_base, base,
			   MDP_RDMA_MF_BKGD_SIZE_IN_BYTE,
			   REG_FLD_MASK(FLD_MF_BKGD_WB));
	mtk_ddp_write_mask(cmdq_pkt, src_pitch_uv, cmdq_base, base,
			   MDP_RDMA_SF_BKGD_SIZE_IN_BYTE,
			   REG_FLD_MASK(FLD_SF_BKGD_WB));

	if (cfg->encode_type == RDMA_ENCODE_AFBC) {
		mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_MF_BKGD_WP, cfg->source_width),
				   cmdq_base, base, MDP_RDMA_MF_BKGD_SIZE_IN_PIXEL,
				   REG_FLD_MASK(FLD_MF_BKGD_WP));
		mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_BKGD_HP, cfg->height),
				   cmdq_base, base, MDP_RDMA_MF_BKGD_H_SIZE_IN_PIXEL,
				   REG_FLD_MASK(FLD_BKGD_HP));
		mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_AFBC_YUV_TRANSFORM, 1),
				   cmdq_base, base, MDP_RDMA_COMP_CON,
				   REG_FLD_MASK(FLD_AFBC_YUV_TRANSFORM));
		mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_UFBDC_EN, 1), cmdq_base,
				   base, MDP_RDMA_COMP_CON, REG_FLD_MASK(FLD_UFBDC_EN));
		mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_AFBC_EN, 1), cmdq_base,
				   base, MDP_RDMA_COMP_CON, REG_FLD_MASK(FLD_AFBC_EN));
	} else {
		mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_AFBC_YUV_TRANSFORM, 0),
				   cmdq_base, base, MDP_RDMA_COMP_CON,
				   REG_FLD_MASK(FLD_AFBC_YUV_TRANSFORM));
		mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_UFBDC_EN, 0), cmdq_base,
				   base, MDP_RDMA_COMP_CON, REG_FLD_MASK(FLD_UFBDC_EN));
		mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_AFBC_EN, 0), cmdq_base,
				   base, MDP_RDMA_COMP_CON, REG_FLD_MASK(FLD_AFBC_EN));
	}

	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_OUTPUT_10B, 1), cmdq_base,
			   base, MDP_RDMA_CON, REG_FLD_MASK(FLD_OUTPUT_10B));
	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_SIMPLE_MODE, 1), cmdq_base,
			   base, MDP_RDMA_CON, REG_FLD_MASK(FLD_SIMPLE_MODE));
	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_TRANS_EN, cfg->csc_enable),
			   cmdq_base, base, MDP_RDMA_TRANSFORM_0,
			   REG_FLD_MASK(FLD_TRANS_EN));
	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_INT_MATRIX_SEL, cfg->profile),
			   cmdq_base, base, MDP_RDMA_TRANSFORM_0,
			   REG_FLD_MASK(FLD_INT_MATRIX_SEL));

	if (cfg->block_size == RDMA_BLOCK_NONE) {
		y_start_line = cfg->y_top;

		offset_y  = (cfg->x_left * bpp_y >> 3) + y_start_line * src_pitch_y;
		offset_u  = ((cfg->x_left >> h_shift_uv) * bpp_uv >> 3) +
			    (y_start_line >> v_shift_uv) * src_pitch_uv;
		offset_v  = ((cfg->x_left >> h_shift_uv) * bpp_uv >> 3) +
			    (y_start_line >> v_shift_uv) * src_pitch_uv;
	} else {
		offset_y = (cfg->x_left * block_h * bpp_y >> 3) +
			   (cfg->y_top) * src_pitch_y;
		offset_u = ((cfg->x_left >> h_shift_uv) * (block_h >> v_shift_uv) *
			   bpp_uv >> 3) + (cfg->y_top) * src_pitch_uv;
		offset_v = ((cfg->x_left >> h_shift_uv) * (block_h >> v_shift_uv) *
			   bpp_uv >> 3) + (cfg->y_top) * src_pitch_uv;
	}

	if (cfg->encode_type == RDMA_ENCODE_AFBC) {
		mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_SRC_OFFSET_WP, cfg->x_left),
				   cmdq_base, base, MDP_RDMA_SRC_OFFSET_WP,
				   REG_FLD_MASK(FLD_SRC_OFFSET_WP));

		mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_SRC_OFFSET_HP, cfg->y_top),
				   cmdq_base, base, MDP_RDMA_SRC_OFFSET_HP,
				   REG_FLD_MASK(FLD_SRC_OFFSET_HP));
	}

	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_SRC_OFFSET_0, offset_y),
			   cmdq_base, base, MDP_RDMA_SRC_OFFSET_0,
			   REG_FLD_MASK(FLD_SRC_OFFSET_0));
	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_SRC_OFFSET_1, offset_u),
			   cmdq_base, base, MDP_RDMA_SRC_OFFSET_1,
			   REG_FLD_MASK(FLD_SRC_OFFSET_1));
	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_SRC_OFFSET_2, offset_v),
			   cmdq_base, base, MDP_RDMA_SRC_OFFSET_2,
			   REG_FLD_MASK(FLD_SRC_OFFSET_2));
	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_MF_SRC_W, cfg->width),
			   cmdq_base, base, MDP_RDMA_MF_SRC_SIZE,
			   REG_FLD_MASK(FLD_MF_SRC_W));
	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_MF_SRC_H, cfg->height),
			   cmdq_base, base, MDP_RDMA_MF_SRC_SIZE,
			   REG_FLD_MASK(FLD_MF_SRC_H));
	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_MF_CLIP_W, cfg->width),
			   cmdq_base, base, MDP_RDMA_MF_CLIP_SIZE,
			   REG_FLD_MASK(FLD_MF_CLIP_W));
	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_MF_CLIP_H, cfg->height),
			   cmdq_base, base, MDP_RDMA_MF_CLIP_SIZE,
			   REG_FLD_MASK(FLD_MF_CLIP_H));
	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_MF_OFFSET_W_1, 0),
			   cmdq_base, base, MDP_RDMA_MF_OFFSET_1,
			   REG_FLD_MASK(FLD_MF_OFFSET_W_1));
	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_MF_OFFSET_H_1, 0),
			   cmdq_base, base, MDP_RDMA_MF_OFFSET_1,
			   REG_FLD_MASK(FLD_MF_OFFSET_H_1));
	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_LINE_THRESHOLD, cfg->height),
			   cmdq_base, base, MDP_RDMA_TARGET_LINE,
			   REG_FLD_MASK(FLD_LINE_THRESHOLD));
	mtk_ddp_write_mask(cmdq_pkt, REG_FLD_VAL(FLD_TARGET_LINE_EN, 1),
			   cmdq_base, base, MDP_RDMA_TARGET_LINE,
			   REG_FLD_MASK(FLD_TARGET_LINE_EN));
}
