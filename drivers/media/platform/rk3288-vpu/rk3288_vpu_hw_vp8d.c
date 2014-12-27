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
#include "rk3288_vpu_regs.h"
#include "rk3288_vpu_common.h"
#include "vpu/rk_vdpu_regs.h"

/*
 * probs table with packed
 */
struct vp8_prob_tbl_packed {
	u8 prob_mb_skip_false;
	u8 prob_intra;
	u8 prob_ref_last;
	u8 prob_ref_golden;
	u8 prob_segment[3];
	u8 packed0;

	u8 prob_luma_16x16_pred_mode[4];
	u8 prob_chroma_pred_mode[3];
	u8 packed1;

	/* mv prob */
	u8 prob_mv_context[2][19];
	u8 packed2[2];

	/* coeff probs */
	u8 prob_coeffs[4][8][3][11];
	u8 packed3[96];
};

#define DEC_8190_ALIGN_MASK	0x07U
#define CLIP3(l, h, v)		((v) < (l) ? (l) : ((v) > (h) ? (h) : (v)))

#define TAP(i, j)		HWIF_PRED_BC_TAP_ ## i ## _ ## j
static const u32 vp8_tap_reg_id[8][4] = {
	{TAP(0, 0), TAP(0, 1), TAP(0, 2), TAP(0, 3)},
	{TAP(1, 0), TAP(1, 1), TAP(1, 2), TAP(1, 3)},
	{TAP(2, 0), TAP(2, 1), TAP(2, 2), TAP(2, 3)},
	{TAP(3, 0), TAP(3, 1), TAP(3, 2), TAP(3, 3)},
	{TAP(4, 0), TAP(4, 1), TAP(4, 2), TAP(4, 3)},
	{TAP(5, 0), TAP(5, 1), TAP(5, 2), TAP(5, 3)},
	{TAP(6, 0), TAP(6, 1), TAP(6, 2), TAP(6, 3)},
	{TAP(7, 0), TAP(7, 1), TAP(7, 2), TAP(7, 3)}
};

static const u32 vp8_filt_ref_adj_id[4] = {
	HWIF_FILT_REF_ADJ_0,
	HWIF_FILT_REF_ADJ_1,
	HWIF_FILT_REF_ADJ_2,
	HWIF_FILT_REF_ADJ_3,
};

static const u32 vp8_filt_mb_adj_id[4] = {
	HWIF_FILT_MB_ADJ_0,
	HWIF_FILT_MB_ADJ_1,
	HWIF_FILT_MB_ADJ_2,
	HWIF_FILT_MB_ADJ_3,
};

static const u32 vp8_filt_level_id[4] = {
	HWIF_FILT_LEVEL_0,
	HWIF_FILT_LEVEL_1,
	HWIF_FILT_LEVEL_2,
	HWIF_FILT_LEVEL_3,
};

static const u32 vp8_quant_id[4] = {
	HWIF_QUANT_0,
	HWIF_QUANT_1,
	HWIF_QUANT_2,
	HWIF_QUANT_3,
};

#define BASE(i)			HWIF_DCT_STRM ## i ## _BASE
static const u32 vp8_dct_base_id[] = {
	HWIF_VP6HWPART2_BASE,
	BASE(1), BASE(2), BASE(3), BASE(4), BASE(5), BASE(6), BASE(7)
};

#define OFFSET(i)		HWIF_DCT ## i ## _START_BIT
static const u32 vp8_dct_start_bit[] = {
	HWIF_STRM_START_BIT,
	OFFSET(1), OFFSET(2), OFFSET(3), OFFSET(4),
	OFFSET(5), OFFSET(6), OFFSET(7)
};

static const u32 vp8_mc_filter[8][6] = {
	{0, 0, 128, 0, 0, 0},
	{0, -6, 123, 12, -1, 0},
	{2, -11, 108, 36, -8, 1},
	{0, -9, 93, 50, -6, 0},
	{3, -16, 77, 77, -16, 3},
	{0, -6, 50, 93, -9, 0},
	{1, -8, 36, 108, -11, 2},
	{0, -1, 12, 123, -6, 0}
};

struct vp8_reg {
	u32 reg;
	u32 val;
};

struct vp8_reg vp8_init_regs[] = {
	{HWIF_DEC_TIMEOUT_E, 1},
	{HWIF_DEC_STRSWAP32_E, 1},
	{HWIF_DEC_STRENDIAN_E, 1},
	{HWIF_DEC_INSWAP32_E, 1},
	{HWIF_DEC_CLK_GATE_E, 1},
	{HWIF_DEC_IN_ENDIAN, 1},
	{HWIF_DEC_OUT_ENDIAN, 1},
	{HWIF_DEC_OUTSWAP32_E, 1},
	{HWIF_DEC_MAX_BURST, 16},
	/* fix decode mode for vp8 */
	{HWIF_DEC_MODE, 10},
};

/* init vpu hw register */
static void rk3288_vp8d_reg_init(struct rk_vdpu_regs *regs,
			struct rk3288_vpu_ctx *ctx)
{
	int i;

	memset(regs->regs_base, 0, regs->regs_size * 4);

	for (i = 0; i < ARRAY_SIZE(vp8_init_regs); i++)
		rk_vdpu_regs_write(regs, vp8_init_regs[i].reg, vp8_init_regs[i].val);
}

static void rk3288_vp8d_prob_update(struct rk3288_vpu_ctx *ctx)
{
	u8 *dst;
	u32 i, j, k;
	const struct v4l2_ctrl_vp8_frame_hdr *hdr = ctx->run.vp8d.frame_hdr;

	/* first probs */
	dst = (u8 *)ctx->hw.vp8d.prob_tbl_vir;

	dst[0] = hdr->prob_skip_false;
	dst[1] = hdr->prob_intra;
	dst[2] = hdr->prob_last;
	dst[3] = hdr->prob_gf;
	dst[4] = hdr->sgmnt_hdr.segment_probs[0];
	dst[5] = hdr->sgmnt_hdr.segment_probs[1];
	dst[6] = hdr->sgmnt_hdr.segment_probs[2];
	dst[7] = 0;

	dst += 8;
	dst[0] = hdr->entropy_hdr.y_mode_probs[0];
	dst[1] = hdr->entropy_hdr.y_mode_probs[1];
	dst[2] = hdr->entropy_hdr.y_mode_probs[2];
	dst[3] = hdr->entropy_hdr.y_mode_probs[3];
	dst[4] = hdr->entropy_hdr.uv_mode_probs[0];
	dst[5] = hdr->entropy_hdr.uv_mode_probs[1];
	dst[6] = hdr->entropy_hdr.uv_mode_probs[2];
	dst[7] = 0;		/*unused */

	/* mv probs */
	dst += 8;
	dst[0] = hdr->entropy_hdr.mv_probs[0][0];	/* is short */
	dst[1] = hdr->entropy_hdr.mv_probs[1][0];
	dst[2] = hdr->entropy_hdr.mv_probs[0][1];	/* sign */
	dst[3] = hdr->entropy_hdr.mv_probs[1][1];
	dst[4] = hdr->entropy_hdr.mv_probs[0][8 + 9];
	dst[5] = hdr->entropy_hdr.mv_probs[0][9 + 9];
	dst[6] = hdr->entropy_hdr.mv_probs[1][8 + 9];
	dst[7] = hdr->entropy_hdr.mv_probs[1][9 + 9];
	dst += 8;
	for (i = 0; i < 2; ++i) {
		for (j = 0; j < 8; j += 4) {
			dst[0] = hdr->entropy_hdr.mv_probs[i][j + 9 + 0];
			dst[1] = hdr->entropy_hdr.mv_probs[i][j + 9 + 1];
			dst[2] = hdr->entropy_hdr.mv_probs[i][j + 9 + 2];
			dst[3] = hdr->entropy_hdr.mv_probs[i][j + 9 + 3];
			dst += 4;
		}
	}
	for (i = 0; i < 2; ++i) {
		dst[0] = hdr->entropy_hdr.mv_probs[i][0 + 2];
		dst[1] = hdr->entropy_hdr.mv_probs[i][1 + 2];
		dst[2] = hdr->entropy_hdr.mv_probs[i][2 + 2];
		dst[3] = hdr->entropy_hdr.mv_probs[i][3 + 2];
		dst[4] = hdr->entropy_hdr.mv_probs[i][4 + 2];
		dst[5] = hdr->entropy_hdr.mv_probs[i][5 + 2];
		dst[6] = hdr->entropy_hdr.mv_probs[i][6 + 2];
		dst[7] = 0;	/*unused */
		dst += 8;
	}

	/* coeff probs (header part) */
	dst = (u8 *)ctx->hw.vp8d.prob_tbl_vir;
	dst += (8 * 7);
	for (i = 0; i < 4; ++i) {
		for (j = 0; j < 8; ++j) {
			for (k = 0; k < 3; ++k) {
				dst[0] = hdr->entropy_hdr.coeff_probs[i][j][k][0];
				dst[1] = hdr->entropy_hdr.coeff_probs[i][j][k][1];
				dst[2] = hdr->entropy_hdr.coeff_probs[i][j][k][2];
				dst[3] = hdr->entropy_hdr.coeff_probs[i][j][k][3];
				dst += 4;
			}
		}
	}

	/* coeff probs (footer part) */
	dst = (u8 *)ctx->hw.vp8d.prob_tbl_vir;
	dst += (8 * 55);
	for (i = 0; i < 4; ++i) {
		for (j = 0; j < 8; ++j) {
			for (k = 0; k < 3; ++k) {
				dst[0] = hdr->entropy_hdr.coeff_probs[i][j][k][4];
				dst[1] = hdr->entropy_hdr.coeff_probs[i][j][k][5];
				dst[2] = hdr->entropy_hdr.coeff_probs[i][j][k][6];
				dst[3] = hdr->entropy_hdr.coeff_probs[i][j][k][7];
				dst[4] = hdr->entropy_hdr.coeff_probs[i][j][k][8];
				dst[5] = hdr->entropy_hdr.coeff_probs[i][j][k][9];
				dst[6] = hdr->entropy_hdr.coeff_probs[i][j][k][10];
				dst[7] = 0;	/*unused */
				dst += 8;
			}
		}
	}
}

/*
 * Config loop filters
 */
static void rk3288_vp8d_cfg_lf(struct rk_vdpu_regs *regs,
			struct rk3288_vpu_ctx *ctx)
{
	int i;
	const struct v4l2_ctrl_vp8_frame_hdr *hdr = ctx->run.vp8d.frame_hdr;

	u8 segment_enabled = (hdr->sgmnt_hdr.flags & V4L2_VP8_SEGMNT_HDR_FLAG_ENABLED) ? 1 : 0;
	u8 adj_enabled = (hdr->lf_hdr.flags & V4L2_VP8_LF_HDR_ADJ_ENABLE) ? 1 : 0;

	/* set loop filter */
	rk_vdpu_regs_write(regs, HWIF_FILT_TYPE, hdr->lf_hdr.type);
	rk_vdpu_regs_write(regs, HWIF_FILT_SHARPNESS, hdr->lf_hdr.sharpness_level);
	if (!segment_enabled) {
		rk_vdpu_regs_write(regs, HWIF_FILT_LEVEL_0, hdr->lf_hdr.level);
	} else if (hdr->sgmnt_hdr.segment_feature_mode) {
		/* absolute mode */
		for (i = 0; i < 4; i++)
			rk_vdpu_regs_write(regs, vp8_filt_level_id[i], hdr->sgmnt_hdr.lf_update[i]);
	} else {
		/* delta mode */
		for (i = 0; i < 4; i++)
			rk_vdpu_regs_write(regs, vp8_filt_level_id[i], CLIP3(0, 63,
				hdr->lf_hdr.level + hdr->sgmnt_hdr.lf_update[i]));
	}

	if (adj_enabled) {
		for (i = 0; i < 4; i++) {
			rk_vdpu_regs_write(regs, vp8_filt_ref_adj_id[i], hdr->lf_hdr.ref_frm_delta_magnitude[i]);
			rk_vdpu_regs_write(regs, vp8_filt_mb_adj_id[i], hdr->lf_hdr.mb_mode_delta_magnitude[i]);
		}
	} else {
		for (i = 0; i < 4; i++) {
			rk_vdpu_regs_write(regs, vp8_filt_ref_adj_id[i], 0);
			rk_vdpu_regs_write(regs, vp8_filt_mb_adj_id[i], 0);
		}
	}
}

/*
 * set quantization parameters
 */
static void rk3288_vp8d_cfg_qp(struct rk_vdpu_regs *regs,
			struct rk3288_vpu_ctx *ctx)
{
	int i;
	const struct v4l2_ctrl_vp8_frame_hdr *hdr = ctx->run.vp8d.frame_hdr;
	u8 segment_enabled = (hdr->sgmnt_hdr.flags & V4L2_VP8_SEGMNT_HDR_FLAG_ENABLED) ? 1 : 0;

	if (!segment_enabled) {
		rk_vdpu_regs_write(regs, HWIF_QUANT_0, hdr->quant_hdr.y_ac_qi);
	} else if (hdr->sgmnt_hdr.segment_feature_mode){
		/* absolute mode */
		for (i = 0; i < 4; i++)
			rk_vdpu_regs_write(regs, vp8_quant_id[i], hdr->sgmnt_hdr.quant_update[i]);
	} else {
		/* delta mode */
		for (i = 0; i < 4; i++)
			rk_vdpu_regs_write(regs, vp8_quant_id[i], CLIP3(0, 127,
					hdr->quant_hdr.y_ac_qi + hdr->sgmnt_hdr.quant_update[i]));
	}
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_0, hdr->quant_hdr.y_dc_delta);
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_0, hdr->quant_hdr.y2_dc_delta);
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_0, hdr->quant_hdr.y2_ac_delta);
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_0, hdr->quant_hdr.uv_dc_delta);
	rk_vdpu_regs_write(regs, HWIF_QUANT_DELTA_0, hdr->quant_hdr.uv_ac_delta);
}

/*
 * Config mb control and dct partition regs
 */
static void rk3288_vp8d_cfg_partitions(struct rk_vdpu_regs *regs,
			struct rk3288_vpu_ctx *ctx)
{
	u32 i;
	u32 mb_size;
	u32 mb_offset_byte = 0;
	u32 mb_offset_bits = 0;
	u32 mb_start_bits = 0;
	u32 count = 0;
	u32 extra_bytes_packed = 0;
	u32 dct_part_total_len = 0;
	u32 dct_part_offset = 0;
	u32 dct_size_part_size = 0;
	dma_addr_t src_dma;
	const struct v4l2_ctrl_vp8_frame_hdr *hdr = ctx->run.vp8d.frame_hdr;

	src_dma = vb2_dma_contig_plane_dma_addr(ctx->run.src->b, 0);

	/* key frame has extra 7 bytes after frame tag */
	if (!hdr->key_frame)
		extra_bytes_packed += 7;

	/* set control partition info */
	mb_offset_bits = hdr->first_part_offset * 8 + hdr->macroblock_offset + 8;
	mb_offset_byte = mb_offset_bits / 8;
	mb_start_bits = mb_offset_bits - (mb_offset_byte & (~DEC_8190_ALIGN_MASK)) * 8;
	mb_size = hdr->first_part_size - (mb_offset_byte - hdr->first_part_offset)
				+ (mb_offset_byte & DEC_8190_ALIGN_MASK);
	rk_vdpu_regs_write(regs, HWIF_BITPL_CTRL_BASE,
				(mb_offset_byte & (~DEC_8190_ALIGN_MASK)) + src_dma);
	rk_vdpu_regs_write(regs, HWIF_STRM1_START_BIT, mb_start_bits);
	rk_vdpu_regs_write(regs, HWIF_STREAM1_LEN, mb_size);

	/* set dct partitions info */
	dct_size_part_size = (hdr->num_dct_parts - 1) * 3;

	/* number of dct partitions */
	rk_vdpu_regs_write(regs, HWIF_COEFFS_PART_AM, (hdr->num_dct_parts - 1));

	/* dct partition length */
	dct_part_offset = hdr->first_part_offset + hdr->first_part_size;
	for (i = 0; i < hdr->num_dct_parts; i++)
		dct_part_total_len += hdr->dct_part_sizes[i];
	dct_part_total_len += dct_size_part_size;
	dct_part_total_len += (dct_part_offset & DEC_8190_ALIGN_MASK);
	rk_vdpu_regs_write(regs, HWIF_STREAM_LEN, dct_part_total_len);

	/* dct partitions base address */
	for (i = 0; i < hdr->num_dct_parts; i++) {
		u32 byte_offset = dct_part_offset + dct_size_part_size + count;
		u32 base_addr = byte_offset + src_dma;

		rk_vdpu_regs_write(regs, vp8_dct_base_id[i], base_addr & (~DEC_8190_ALIGN_MASK));
		rk_vdpu_regs_write(regs, vp8_dct_start_bit[i], (byte_offset & DEC_8190_ALIGN_MASK) * 8);

		count += hdr->dct_part_sizes[i];
	}
}

static void rk3288_dump_probs(struct rk3288_vpu_ctx *ctx)
{
	int i;
	u8 *probs_base = ctx->hw.vp8d.prob_tbl_vir;

	printk("Probs:\n");
	for (i = 0; i < sizeof(struct vp8_prob_tbl_packed); i++) {
		printk("0x%x ", probs_base[i]);
		if (i % 5 == 0)
			printk("\n");
	}
	printk("\n");
}

/* dump hw params for debug */
static void rk3288_vp8d_dump_hdr(struct rk3288_vpu_ctx *ctx)
{
#ifdef DEBUG
	int i;
	int dct_total_len = 0;
	const struct v4l2_ctrl_vp8_frame_hdr *hdr = ctx->run.vp8d.frame_hdr;

	vpu_debug(2, "Frame tag: key_frame=0x%02x, version=0x%02x\n",
				!hdr->key_frame, hdr->version);

	vpu_debug(2, "Picture size: w=%d, h=%d\n", hdr->width, hdr->height);

	/* bool decoder info */
	vpu_debug(2, "Bool decoder: range=0x%x, value=0x%x, count=0x%x\n",
				hdr->bool_dec_range, hdr->bool_dec_value, hdr->bool_dec_count);

	/* control partition info */
	vpu_debug(2, "Control Part: offset=0x%x, size=0x%x\n",
				hdr->first_part_offset, hdr->first_part_size);
	vpu_debug(2, "Macroblock Data: bits_offset=0x%x\n", hdr->macroblock_offset);

	/* dct partition info */
	for (i = 0; i < hdr->num_dct_parts; i++) {
		dct_total_len += hdr->dct_part_sizes[i];
		vpu_debug(2, "Dct Part%d Size: 0x%x\n", i, hdr->dct_part_sizes[i]);
	}
	dct_total_len += (hdr->num_dct_parts - 1) * 3;
	vpu_debug(2, "Dct Part Total Length: 0x%x\n", dct_total_len);

	//rk3288_dump_probs(ctx);
#endif
}

int rk3288_vpu_vp8d_init(struct rk3288_vpu_ctx *ctx)
{
	int ret = 0;
	struct rk3288_vpu_dev *vpu = ctx->dev;
	struct rk_vdpu_regs  regs_st;
	struct rk_vdpu_regs *regs = &regs_st;
	size_t width = ctx->dst_fmt.width;
	size_t height = ctx->dst_fmt.height;
	u32 mb_width, mb_height;

	/* init register file */
	regs->regs_base = (u32 *)vpu->dec_base;
	regs->regs_size = REG_NUM_9190_DEC;
	regs->regs_log  = 0;

	/*
	 * segment map table size calculation:
	 * segment_map_size = round_up((round_up(mb_width * mb_height, 4) >> 2), 64)
	 */
	mb_width = (width + 15) >> 4;
	mb_height = (height + 15) >> 4;
	ctx->hw.vp8d.segment_map_size =
			round_up(DIV_ROUND_UP(mb_width * mb_height, 4), 64);

	/*
	 * In context init the dma buffer for segment map must be allocated.
	 * And the data in segment map buffer must be set to all zero.
	 */
	ctx->hw.vp8d.segment_map_vir = dma_alloc_coherent(vpu->dev,
			ctx->hw.vp8d.segment_map_size,
			&ctx->hw.vp8d.segment_map_dma, GFP_KERNEL);
	if (!ctx->hw.vp8d.segment_map_vir) {
		vpu_err("allocate segment map mem failed\n");
		ret = -ENOMEM;
		goto segment_map_failed;
	}
	memset(ctx->hw.vp8d.segment_map_vir, 0, ctx->hw.vp8d.segment_map_size);

	/*
	 * Allocate probability table buffer,
	 * total 1208 bytes, 4K page is far enough.
	 */
	ctx->hw.vp8d.prob_tbl_vir = dma_alloc_coherent(vpu->dev,
			sizeof(struct vp8_prob_tbl_packed), &ctx->hw.vp8d.prob_tbl_dma, GFP_KERNEL);
	if (!ctx->hw.vp8d.prob_tbl_vir) {
		vpu_err("allocate prob table mem failed\n");
		ret = -ENOMEM;
		goto prob_table_failed;
	}

	/* init vpu register */
	rk3288_vp8d_reg_init(regs, ctx);

	/* set probability table buffer address */
	rk_vdpu_regs_write(regs, HWIF_VP6HWPROBTBL_BASE, ctx->hw.vp8d.prob_tbl_dma);
	return ret;

prob_table_failed:
	dma_free_coherent(vpu->dev, ctx->hw.vp8d.segment_map_size,
			ctx->hw.vp8d.segment_map_vir, ctx->hw.vp8d.segment_map_dma);
segment_map_failed:
	return ret;
}

void rk3288_vpu_vp8d_exit(struct rk3288_vpu_ctx *ctx)
{
	struct rk3288_vpu_dev *vpu = ctx->dev;

	dma_free_coherent(vpu->dev, ctx->hw.vp8d.segment_map_size,
			ctx->hw.vp8d.segment_map_vir, ctx->hw.vp8d.segment_map_dma);

	dma_free_coherent(vpu->dev, sizeof(struct vp8_prob_tbl_packed),
			ctx->hw.vp8d.prob_tbl_vir, ctx->hw.vp8d.prob_tbl_dma);
}

void rk3288_vpu_vp8d_run(struct rk3288_vpu_ctx *ctx)
{
	const struct v4l2_ctrl_vp8_frame_hdr *hdr = ctx->run.vp8d.frame_hdr;
	struct rk_vdpu_regs  regs_st;
	struct rk_vdpu_regs *regs = &regs_st;
	struct rk3288_vpu_dev *vpu = ctx->dev;
	struct vb2_buffer *buf;
	size_t width = ctx->dst_fmt.width;
	size_t height = ctx->dst_fmt.height;
	u32 mb_width, mb_height;
	dma_addr_t dst_dma;

	u8 segment_enabled = (hdr->sgmnt_hdr.flags & V4L2_VP8_SEGMNT_HDR_FLAG_ENABLED) ? 1 : 0;
	u8 segment_map_update = (hdr->sgmnt_hdr.flags & V4L2_VP8_SEGMNT_HDR_FLAG_UPDATE_MAP) ? 1 : 0;
	u8 skip_coeff_mode = (hdr->flags & V4L2_VP8_FRAME_HDR_FLAG_MB_NO_SKIP_COEFF) ? 1 : 0;

	rk3288_vp8d_dump_hdr(ctx);

	/* init register file */
	regs->regs_base = (u32 *)vpu->dec_base;
	regs->regs_size = REG_NUM_9190_DEC;
	regs->regs_log  = 0;

	/* reset segment_map buffer */
	if (!hdr->key_frame && ctx->hw.vp8d.segment_map_vir)
		memset(ctx->hw.vp8d.segment_map_vir, 0, ctx->hw.vp8d.segment_map_size);

	rk3288_vp8d_prob_update(ctx);

	rk3288_vpu_power_on(vpu);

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
	dst_dma = vb2_dma_contig_plane_dma_addr(ctx->run.dst->b, 0);
	rk_vdpu_regs_write(regs, HWIF_DEC_OUT_BASE, dst_dma);

	/* set reference frame address */
	if (hdr->last_frame == VIDEO_MAX_FRAME)
		buf = ctx->run.dst->b;
	else
		buf = ctx->dst_bufs[hdr->last_frame].b;
	if (!hdr->key_frame)
		rk_vdpu_regs_write(regs, HWIF_REFER0_BASE, dst_dma);
	else
		rk_vdpu_regs_write(regs, HWIF_REFER0_BASE, vb2_dma_contig_plane_dma_addr(buf, 0));

	/* set golden reference frame buffer address */
	if (hdr->golden_frame == VIDEO_MAX_FRAME)
		buf = ctx->run.dst->b;
	else
		buf = ctx->dst_bufs[hdr->golden_frame].b;
	rk_vdpu_regs_write(regs, HWIF_REFER4_BASE, vb2_dma_contig_plane_dma_addr(buf, 0));
	rk_vdpu_regs_write(regs, HWIF_GREF_SIGN_BIAS, hdr->sign_bias_golden);

	/* set alternate reference frame buffer address */
	if (hdr->alt_frame == VIDEO_MAX_FRAME)
		buf = ctx->run.dst->b;
	else
		buf = ctx->dst_bufs[hdr->alt_frame].b;
	rk_vdpu_regs_write(regs, HWIF_REFER5_BASE, vb2_dma_contig_plane_dma_addr(buf, 0));
	rk_vdpu_regs_write(regs, HWIF_AREF_SIGN_BIAS, hdr->sign_bias_alternate);

	rk_vdpu_regs_write(regs, HWIF_PIC_INTER_E, hdr->key_frame);
	rk_vdpu_regs_write(regs, HWIF_SKIP_MODE, !skip_coeff_mode);

	/* config loop filters */
	rk3288_vp8d_cfg_lf(regs, ctx);

	rk_vdpu_regs_write(regs, HWIF_SEGMENT_E, segment_enabled);
	rk_vdpu_regs_write(regs, HWIF_SEGMENT_UPD_E, segment_map_update);
	rk_vdpu_regs_write(regs, HWIF_FILTERING_DIS, (hdr->lf_hdr.level == 0));

	/* full pell chroma mvs for VP8 version 3 */
	rk_vdpu_regs_write(regs, HWIF_CH_MV_RES, (hdr->version != 3));
	rk_vdpu_regs_write(regs, HWIF_BILIN_MC_E, (hdr->version & 0x3));

	/* first bool decoder status */
	rk_vdpu_regs_write(regs, HWIF_BOOLEAN_VALUE, hdr->bool_dec_value & (0xFFU));
	rk_vdpu_regs_write(regs, HWIF_BOOLEAN_RANGE, hdr->bool_dec_range & (0xFFU));

	/* set quantization parameters */
	rk3288_vp8d_cfg_qp(regs, ctx);

	/*
	 * prediction filter taps
	 * normal 6-tap filters
	 */
	if ((hdr->version & 0x03) == 0) {
		int i, j;

		for (i = 0; i < 8; i++) {
			for (j = 0; j < 4; j++)
				rk_vdpu_regs_write(regs, vp8_tap_reg_id[i][j], vp8_mc_filter[i][j + 1]);
			if (i == 2) {
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_2_M1, vp8_mc_filter[i][0]);
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_2_4, vp8_mc_filter[i][5]);
			} else if (i == 4) {
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_4_M1, vp8_mc_filter[i][0]);
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_4_4, vp8_mc_filter[i][5]);
			} else if (i == 6) {
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_6_M1, vp8_mc_filter[i][0]);
				rk_vdpu_regs_write(regs, HWIF_PRED_TAP_6_4, vp8_mc_filter[i][5]);
			}
		}
	}

	/* config mb control and dct partition regs */
	rk3288_vp8d_cfg_partitions(regs, ctx);

#ifdef DEBUG_REGS
#define VPU_REG_EN_DEC                 1
#define VPU_REG_DEC_GATE               2
#define VPU_REG_DEC_GATE_BIT           BIT(10)
	{
		int p, r;
		u32 *debug_regs = (u32 *) vpu->dec_base;

#define dec_base real_dec_base
		vpu_debug(3, "rk3288_vpu_decode, these regs will be set to hw:\n");
		for (p = 0; p < REG_NUM_9190_DEC; p++) {
			vpu_debug(3, "MARK: set reg[%03d]: %08x\n", p, debug_regs[p]);
		}
		vpu_debug(3, "\n");

		/* sizeof(u32) = 0x4 */
		for (p = REG_NUM_9190_DEC - 1, r = (REG_NUM_9190_DEC - 1)*0x4;
				p > VPU_REG_DEC_GATE; --p, r -= 0x4)
			writel_relaxed(debug_regs[p], vpu->dec_base + r);

		wmb();

		writel_relaxed(debug_regs[VPU_REG_DEC_GATE] | VPU_REG_DEC_GATE_BIT,
				vpu->dec_base + VPU_REG_DEC_GATE*0x4);

#endif
	}

	schedule_delayed_work(&vpu->watchdog_work, msecs_to_jiffies(2000));

	writel(VDPU_REG_INTERRUPT_DEC_E, vpu->dec_base + VDPU_REG_INTERRUPT);
}
