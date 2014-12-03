/*
 * Rockchip RK3288 VPU codec vp8 decode driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Zhichao Yu <zhichao.yu@rock-chips.com>
 *
 * Copyright (C) 2014 Google, Inc.
 *	Tomasz Figa <tfiga@chromium.org>
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include "rk3288_vpu_hw.h"
#include "rk3288_vpu_hw_vp8d.h"
#include "vpu/rk_vdpu_regs.h"

#define DEC_8190_ALIGN_MASK         0x07U
#define CLIP3(l, h, v)		((v) < (l) ? (l) : ((v) > (h) ? (h) : (v)))

#define TAP(i, j)	HWIF_PRED_BC_TAP_ ## i ## _ ## j

static const u32 _tap_reg_id[8][4] = {
	{TAP(0, 0), TAP(0, 1), TAP(0, 2), TAP(0, 3)},
	{TAP(1, 0), TAP(1, 1), TAP(1, 2), TAP(1, 3)},
	{TAP(2, 0), TAP(2, 1), TAP(2, 2), TAP(2, 3)},
	{TAP(3, 0), TAP(3, 1), TAP(3, 2), TAP(3, 3)},
	{TAP(4, 0), TAP(4, 1), TAP(4, 2), TAP(4, 3)},
	{TAP(5, 0), TAP(5, 1), TAP(5, 2), TAP(5, 3)},
	{TAP(6, 0), TAP(6, 1), TAP(6, 2), TAP(6, 3)},
	{TAP(7, 0), TAP(7, 1), TAP(7, 2), TAP(7, 3)}
};

static const u32 mc_filter[8][6] = {
	{0, 0, 128, 0, 0, 0},
	{0, -6, 123, 12, -1, 0},
	{2, -11, 108, 36, -8, 1},
	{0, -9, 93, 50, -6, 0},
	{3, -16, 77, 77, -16, 3},
	{0, -6, 50, 93, -9, 0},
	{1, -8, 36, 108, -11, 2},
	{0, -1, 12, 123, -6, 0}
};

#define BASE(i)			HWIF_DCT_STRM ## i ## _BASE
static const u32 _dct_base_id[] = {
	HWIF_VP6HWPART2_BASE,
	BASE(1), BASE(2), BASE(3), BASE(4), BASE(5), BASE(6), BASE(7)
};

#define OFFSET(i)		HWIF_DCT ## i ## _START_BIT
static const u32 _dct_start_bit[] = {
	HWIF_STRM_START_BIT,
	OFFSET(1), OFFSET(2), OFFSET(3), OFFSET(4),
	OFFSET(5), OFFSET(6), OFFSET(7)
};

extern void rk3288_vpu_encode(struct rk3288_vpu_dev *vpu, const u32 *regs);

/* init vpu hw register */
static void rk3288_vp8_reg_init(struct rk_vdpu_regs *regs, struct rk3288_vpu_ctx *ctx)
{
	rk_vdpu_regs_write(regs, HWIF_DEC_AXI_RD_ID, 0);
	rk_vdpu_regs_write(regs, HWIF_DEC_TIMEOUT_E, 1);
	rk_vdpu_regs_write(regs, HWIF_DEC_STRSWAP32_E, 1);
	rk_vdpu_regs_write(regs, HWIF_DEC_STRENDIAN_E, 1);
	rk_vdpu_regs_write(regs, HWIF_DEC_INSWAP32_E, 1);
	rk_vdpu_regs_write(regs, HWIF_DEC_OUTSWAP32_E, 1);

	rk_vdpu_regs_write(regs, HWIF_DEC_CLK_GATE_E, 1);
	rk_vdpu_regs_write(regs, HWIF_DEC_IN_ENDIAN, 1);
	rk_vdpu_regs_write(regs, HWIF_DEC_OUT_ENDIAN, 1);

	rk_vdpu_regs_write(regs, HWIF_DEC_OUT_TILED_E, 0);
	rk_vdpu_regs_write(regs, HWIF_DEC_MAX_BURST, 16);
	rk_vdpu_regs_write(regs, HWIF_DEC_SCMD_DIS, 0);
	rk_vdpu_regs_write(regs, HWIF_DEC_ADV_PRE_DIS, 0);
	rk_vdpu_regs_write(regs, HWIF_DEC_LATENCY, 0);
	rk_vdpu_regs_write(regs, HWIF_DEC_DATA_DISC_E, 0);

	rk_vdpu_regs_write(regs, HWIF_DEC_IRQ, 0);
	rk_vdpu_regs_write(regs, HWIF_DEC_AXI_WR_ID, 0);

	/* fix decode mode for vp8 */
	rk_vdpu_regs_write(regs, HWIF_DEC_MODE, 10);
}

int rk3288_vpu_vp8d_init(struct rk3288_vpu_ctx *ctx)
{
	struct rk3288_vpu_dev *vpu = ctx->dev;
	struct rk_vdpu_regs  regs_st;
	struct rk_vdpu_regs *regs = &regs_st;
	size_t width = ctx->src_fmt.width;
	size_t height = ctx->src_fmt.height;
	u32 mb_width, mb_height;

	/* init register file */
	regs->regs_base = ctx->reg_params;
	regs->regs_size = (RK3288_REG_PARAMS_SIZE / 4);
	regs->regs_log  = 0;

	/*
	 * segment map table size calculation:
	 * segment_map_size = round_up((round_up(mb_width * mb_height, 4) >> 2), 64)
	 */
	mb_width = (width + 15) >> 4;
	mb_height = (height + 15) >> 4;
	ctx->hw.vp8d.segment_map_size = ((((mb_width * mb_height + 3) >> 2) + 63) >> 6) * 64;

	/*
	 * In context init the dma buffer for segment map must be allocated.
	 * And the data in segment map buffer must be set to all zero.
	 */
	ctx->hw.vp8d.segment_map_vir = dma_alloc_coherent(vpu->dev,
			ctx->hw.vp8d.segment_map_size, &ctx->hw.vp8d.segment_map_dma, GFP_KERNEL);
	memset(ctx->hw.vp8d.segment_map_vir, 0, ctx->hw.vp8d.segment_map_size);

	/*
	 * Allocate probability table buffer,
	 * total 1208 bytes, 4K page is far enough.
	 */
	ctx->hw.vp8d.segment_map_size = VP8_PROB_TABLE_SIZE;
	ctx->hw.vp8d.prob_table_vir = dma_alloc_coherent(vpu->dev,
			ctx->hw.vp8d.prob_table_size, &ctx->hw.vp8d.prob_table_dma, GFP_KERNEL);

	/* set probability table buffer address */
	rk_vdpu_regs_write(regs, HWIF_VP6HWPROBTBL_BASE, ctx->hw.vp8d.prob_table_dma);

	/* init vpu register */
	rk3288_vp8_reg_init(regs, ctx);
	return 0;
}

void rk3288_vpu_vp8d_exit(struct rk3288_vpu_ctx *ctx)
{
	struct rk3288_vpu_dev *vpu = ctx->dev;

	dma_free_coherent(vpu->dev, ctx->hw.vp8d.segment_map_size,
			ctx->hw.vp8d.segment_map_vir, ctx->hw.vp8d.segment_map_dma);

	dma_free_coherent(vpu->dev, ctx->hw.vp8d.prob_table_size,
			ctx->hw.vp8d.prob_table_vir, ctx->hw.vp8d.prob_table_dma);
}

/*
 * Config loop filters
 */
static void rk3288_vp8d_cfg_lf(struct rk_vdpu_regs *regs, struct rk3288_vpu_ctx *ctx)
{
	/* set loop filter */
	rk_vdpu_regs_write(regs, HWIF_FILT_TYPE, ctx->hw.vp8d.loop_filter_type);
	rk_vdpu_regs_write(regs, HWIF_FILT_SHARPNESS, ctx->hw.vp8d.loop_filter_sharpness);
	if (!ctx->hw.vp8d.segmentation_enabled) {
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_0, ctx->hw.vp8d.loop_filter_level);
	} else if (ctx->hw.vp8d.segment_filter_mode) {
		/* absolute mode */
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_0, ctx->hw.vp8d.segment_filter[0]);
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_1, ctx->hw.vp8d.segment_filter[1]);
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_2, ctx->hw.vp8d.segment_filter[2]);
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_3, ctx->hw.vp8d.segment_filter[3]);
	} else {
		/* delta mode */
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_0, CLIP3(0, 63,
				ctx->hw.vp8d.loop_filter_level + ctx->hw.vp8d.segment_filter[0]));
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_1, CLIP3(0, 63,
				ctx->hw.vp8d.loop_filter_level + ctx->hw.vp8d.segment_filter[1]));
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_2, CLIP3(0, 63,
				ctx->hw.vp8d.loop_filter_level + ctx->hw.vp8d.segment_filter[2]));
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_3, CLIP3(0, 63,
				ctx->hw.vp8d.loop_filter_level + ctx->hw.vp8d.segment_filter[3]));
	}

	if (ctx->hw.vp8d.mode_ref_lf_enabled) {
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_0, ctx->hw.vp8d.mb_ref_lf_delta[0]);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_1, ctx->hw.vp8d.mb_ref_lf_delta[1]);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_2, ctx->hw.vp8d.mb_ref_lf_delta[2]);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_3, ctx->hw.vp8d.mb_ref_lf_delta[3]);

		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_0, ctx->hw.vp8d.mb_mode_lf_delta[0]);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_1, ctx->hw.vp8d.mb_mode_lf_delta[1]);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_2, ctx->hw.vp8d.mb_mode_lf_delta[2]);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_3, ctx->hw.vp8d.mb_mode_lf_delta[3]);
	} else {
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_0, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_1, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_2, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_REF_ADJ_3, 0);

		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_0, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_1, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_2, 0);
		rk_vdpu_regs_write(regs, HWIF_FILT_MB_ADJ_3, 0);
	}
}

/*
 * set quantization parameters
 */
static void rk3288_vp8d_cfg_qp(struct rk_vdpu_regs *regs, struct rk3288_vpu_ctx *ctx)
{
	if (!ctx->hw.vp8d.segmentation_enabled) {
		rk_vdpu_regs_write(regs, HWIF_QUANT_0, ctx->hw.vp8d.qp_y_ac);
	} else if (ctx->hw.vp8d.segment_filter_mode){
		/* absolute mode */
		rk_vdpu_regs_write(regs, HWIF_QUANT_0, ctx->hw.vp8d.segment_qp[0]);
		rk_vdpu_regs_write(regs, HWIF_QUANT_1, ctx->hw.vp8d.segment_qp[1]);
		rk_vdpu_regs_write(regs, HWIF_QUANT_2, ctx->hw.vp8d.segment_qp[2]);
		rk_vdpu_regs_write(regs, HWIF_QUANT_3, ctx->hw.vp8d.segment_qp[3]);
	} else {
		/* delta mode */
		rk_vdpu_regs_write(regs, HWIF_QUANT_0, CLIP3(0, 127,
				ctx->hw.vp8d.qp_y_ac + ctx->hw.vp8d.segment_qp[0]));
		rk_vdpu_regs_write(regs, HWIF_QUANT_1, CLIP3(0, 127,
				ctx->hw.vp8d.qp_y_ac + ctx->hw.vp8d.segment_qp[1]));
		rk_vdpu_regs_write(regs, HWIF_QUANT_2, CLIP3(0, 127,
				ctx->hw.vp8d.qp_y_ac + ctx->hw.vp8d.segment_qp[2]));
		rk_vdpu_regs_write(regs, HWIF_QUANT_3, CLIP3(0, 127,
				ctx->hw.vp8d.qp_y_ac + ctx->hw.vp8d.segment_qp[3]));
	}
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_0, ctx->hw.vp8d.qp_y_dc);
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_1, ctx->hw.vp8d.qp_y2_dc);
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_2, ctx->hw.vp8d.qp_y2_ac);
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_3, ctx->hw.vp8d.qp_ch_dc);
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_4, ctx->hw.vp8d.qp_ch_ac);
}

/*
 * Config mb control and dct partition regs
 */
static void rk3288_vp8d_cfg_partitions(struct rk_vdpu_regs *regs, struct rk3288_vpu_ctx *ctx)
{
	u32 i, tmp;
	u32 hw_bit_pos;
	u32 tmp_addr;
	u32 tmp2;
	u32 byte_offset;
	u32 extra_bytes_packed = 0;
	u32 strm_bus_address = ctx->hw.vp8d.stream_buf_dma;
	u32 frame_tag_size = ctx->hw.vp8d.vp_version >= 1 ? 3 : 4;

	tmp = (ctx->hw.vp8d.stream_start_bit_pos) * 8 + (8 - ctx->hw.vp8d.stream_count);

	if (frame_tag_size == 4)
		tmp += 8;

	if (ctx->keyframe)
		extra_bytes_packed += 7;

	/* align the base */
	tmp += extra_bytes_packed * 8;
	tmp_addr = tmp / 8;
	hw_bit_pos = (tmp_addr & DEC_8190_ALIGN_MASK) * 8;
	tmp_addr &= (~DEC_8190_ALIGN_MASK);

	hw_bit_pos += tmp & 0x7;

	byte_offset = tmp_addr;
	tmp_addr += strm_bus_address;

	/* control partition */
	rk_vdpu_regs_write(regs, HWIF_VP6HWPART1_BASE, tmp_addr);
	rk_vdpu_regs_write(regs, HWIF_STRM1_START_BIT, hw_bit_pos);

	/* calculate dct partition length here instead */
	tmp = ctx->hw.vp8d.stream_end_pos +
			frame_tag_size - ctx->hw.vp8d.dct_partition_offsets[0];
	tmp += (ctx->hw.vp8d.nbr_dct_partitions - 1) * 3;
	tmp2 = extra_bytes_packed + ctx->hw.vp8d.dct_partition_offsets[0];
	tmp += (tmp2 & 0x7);
	rk_vdpu_regs_write(regs, HWIF_STREAM_LEN, tmp);

	/* control partition length */
	tmp = ctx->hw.vp8d.offset_to_dct_parts +
			frame_tag_size - (byte_offset - extra_bytes_packed);
	rk_vdpu_regs_write(regs, HWIF_STREAM1_LEN, tmp);

	/* number of dct partitions */
	rk_vdpu_regs_write(regs, HWIF_COEFFS_PART_AM, (ctx->hw.vp8d.nbr_dct_partitions - 1));

	/* base addresses and bit offsets of dct partitions */
	for (i = 0; i < ctx->hw.vp8d.nbr_dct_partitions; i++) {
		tmp_addr = strm_bus_address + extra_bytes_packed +
				ctx->hw.vp8d.dct_partition_offsets[i];
		byte_offset = tmp_addr & 0x7;
		rk_vdpu_regs_write(regs, _dct_base_id[i], tmp_addr & 0xFFFFFFF8);
		rk_vdpu_regs_write(regs, _dct_start_bit[i], byte_offset * 8);
	}
}

void rk3288_vpu_vp8d_run(struct rk3288_vpu_ctx *ctx)
{
	struct rk_vdpu_regs  regs_st;
	struct rk_vdpu_regs *regs = &regs_st;
	struct rk3288_vpu_dev *vpu = ctx->dev;
	size_t width = ctx->src_fmt.width;
	size_t height = ctx->src_fmt.height;
	u32 mb_width, mb_height;

	/* init register file */
	regs->regs_base = ctx->reg_params;
	regs->regs_size = (RK3288_REG_PARAMS_SIZE / 4);
	regs->regs_log  = 0;

	/* set segment map address */
	rk_vdpu_regs_write(regs, HWIF_SEGMENT_BASE, ctx->hw.vp8d.segment_map_dma);

	/* set frame dimensions */
	mb_width = (width + 15) >> 4;
	mb_height = (height + 15) >> 4;
	rk_vdpu_regs_write(regs, HWIF_PIC_MB_WIDTH, mb_width & 0x1FF);
	rk_vdpu_regs_write(regs, HWIF_PIC_MB_HEIGHT_P, mb_height & 0xFF);
	rk_vdpu_regs_write(regs, HWIF_PIC_MB_W_EXT, mb_width >> 9);
	rk_vdpu_regs_write(regs, HWIF_PIC_MB_H_EXT, mb_height >> 8);
	rk_vdpu_regs_write(regs, HWIF_DEC_OUT_DIS, 0);

	/* set output frame buffer address */
	rk_vdpu_regs_write(regs, HWIF_DEC_OUT_BASE, ctx->dst_buf);

	/* set reference frame address */
	if (ctx->keyframe) {
		u32 uv_base = ctx->dst_buf + ((mb_width * mb_height) << 8);
		rk_vdpu_regs_write(regs, HWIF_REFER0_BASE, uv_base);
	} else {
		rk_vdpu_regs_write(regs, HWIF_REFER0_BASE, ctx->hw.vp8d.ref_buf_dma);
	}

	/* set golden reference frame buffer address */
	rk_vdpu_regs_write(regs, HWIF_REFER4_BASE, ctx->hw.vp8d.golden_buf_dma);
	rk_vdpu_regs_write(regs, HWIF_GREF_SIGN_BIAS, ctx->hw.vp8d.ref_sign_bias[0]);

	/* set alternate reference frame buffer address */
	rk_vdpu_regs_write(regs, HWIF_REFER5_BASE, ctx->hw.vp8d.alternate_buf_dma);
	rk_vdpu_regs_write(regs, HWIF_GREF_SIGN_BIAS, ctx->hw.vp8d.ref_sign_bias[1]);

	rk_vdpu_regs_write(regs, HWIF_PIC_INTER_E, !ctx->keyframe);
	rk_vdpu_regs_write(regs, HWIF_SKIP_MODE, !ctx->hw.vp8d.coeff_skip_mode);

	/* config loop filters */
	rk3288_vp8d_cfg_lf(regs, ctx);

	rk_vdpu_regs_write(regs, HWIF_SEGMENT_E, ctx->hw.vp8d.segmentation_enabled);
	rk_vdpu_regs_write(regs, HWIF_SEGMENT_UPD_E, ctx->hw.vp8d.segmentation_map_update);
	rk_vdpu_regs_write(regs, HWIF_FILTERING_DIS, ctx->hw.vp8d.segmentation_map_update);

	/* full pell chroma mvs for VP8 version 3 */
	rk_vdpu_regs_write(regs, HWIF_CH_MV_RES, (ctx->hw.vp8d.vp_version != 3));
	rk_vdpu_regs_write(regs, HWIF_BILIN_MC_E, (ctx->hw.vp8d.vp_version & 0x3));

	/* first bool decoder status */
	rk_vdpu_regs_write(regs, HWIF_BOOLEAN_VALUE, (ctx->hw.vp8d.bool_value >> 24) & (0xFFU));
	rk_vdpu_regs_write(regs, HWIF_BOOLEAN_RANGE, (ctx->hw.vp8d.bool_range & (0xFFU)));

	/* set quantization parameters */
	rk3288_vp8d_cfg_qp(regs, ctx);

	/*
	 * prediction filter taps
	 * normal 6-tap filters
	 */
	if ((ctx->hw.vp8d.vp_version & 0x03) == 0) {
		int i, j;

		for (i = 0; i < 8; i++) {
			for (j = 0; i < 4; j++)
				rk_vdpu_regs_write(regs, _tap_reg_id[i][j], mc_filter[i][j + 1]);
			if (i == 2) {
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_2_M1, mc_filter[i][0]);
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_2_4, mc_filter[i][5]);
			} else if (i == 4) {
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_4_M1, mc_filter[i][0]);
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_4_4, mc_filter[i][5]);
			} else if (i == 6) {
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_6_M1, mc_filter[i][0]);
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_6_4, mc_filter[i][5]);
			}
		}
	}

	/* config mb control and dct partition regs */
	rk3288_vp8d_cfg_partitions(regs, ctx);

	/* start the hardware */
	rk3288_vpu_encode(vpu, ctx->reg_params);
}
