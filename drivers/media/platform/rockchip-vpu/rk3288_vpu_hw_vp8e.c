/*
 * Rockchip RK3288 VPU codec driver
 *
 * Copyright (C) 2014 Rockchip Electronics Co., Ltd.
 *	Alpha Lin <Alpha.Lin@rock-chips.com>
 *	Jeffy Chen <jeffy.chen@rock-chips.com>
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

#include "rockchip_vpu_common.h"

#include <linux/types.h>
#include <linux/sort.h>

#include "rk3288_vpu_regs.h"
#include "rockchip_vpu_hw.h"

/* Various parameters specific to VP8 encoder. */
#define VP8_CABAC_CTX_OFFSET	192
#define VP8_CABAC_CTX_SIZE	((55 + 96) << 3)
/* ((1920 * 1088 * 4 / 256 + 63) / 64 * 8) */
#define VP8_SEGMENT_MAP_SIZE	4087
#define VP8_KEY_FRAME_HDR_SIZE                  10
#define VP8_INTER_FRAME_HDR_SIZE                3

#define VP8_FRAME_TAG_KEY_FRAME_BIT             BIT(0)
#define VP8_FRAME_TAG_LENGTH_SHIFT              5
#define VP8_FRAME_TAG_LENGTH_MASK               (0x7ffff << 5)

/* threshold of MBs count to disable quarter pixel mv for encode speed */
#define MAX_MB_COUNT_TO_DISABLE_QUARTER_PIXEL_MV	3600

/* threshold of MBs count to disable multi mv in one macro block */
#define MAX_MB_COUNT_TO_DISABLE_SPLIT_MV		1584

#define QINDEX_RANGE 128

#define ABS(x)          ((x) < (0) ? -(x) : (x))
#define MAX(a, b)       ((a) > (b) ?  (a) : (b))
#define MIN(a, b)       ((a) < (b) ?  (a) : (b))

/* experimentally fitted, 24.893*exp(0.02545*qp) */
static const int32_t split_penalty[QINDEX_RANGE] = {
	24, 25, 26, 26, 27, 28, 29, 29,
	30, 31, 32, 32, 33, 34, 35, 36,
	37, 38, 39, 40, 41, 42, 43, 44,
	45, 47, 48, 49, 50, 52, 53, 54,
	56, 57, 59, 60, 62, 63, 65, 67,
	68, 70, 72, 74, 76, 78, 80, 82,
	84, 86, 88, 91, 93, 95, 98, 100,
	103, 106, 108, 111, 114, 117, 120, 123,
	126, 130, 133, 136, 140, 144, 147, 151,
	155, 159, 163, 167, 172, 176, 181, 185,
	190, 195, 200, 205, 211, 216, 222, 227,
	233, 239, 245, 252, 258, 265, 272, 279,
	286, 293, 301, 309, 317, 325, 333, 342,
	351, 360, 369, 379, 388, 398, 409, 419,
	430, 441, 453, 464, 476, 488, 501, 514,
	527, 541, 555, 569, 584, 599, 614, 630
};

static const int dc_q_lookup[QINDEX_RANGE] = {
	4,   5,   6,   7,   8,   9,   10,  10,  11,  12,
	13,  14,  15,  16,  17,  17,  18,  19,  20,  20,
	21,  21,  22,  22,  23,  23,  24,  25,  25,  26,
	27,  28,  29,  30,  31,  32,  33,  34,  35,  36,
	37,  37,  38,  39,  40,  41,  42,  43,  44,  45,
	46,  46,  47,  48,  49,  50,  51,  52,  53,  54,
	55,  56,  57,  58,  59,  60,  61,  62,  63,  64,
	65,  66,  67,  68,  69,  70,  71,  72,  73,  74,
	75,  76,  76,  77,  78,  79,  80,  81,  82,  83,
	84,  85,  86,  87,  88,  89,  91,  93,  95,  96,
	98,  100, 101, 102, 104, 106, 108, 110, 112, 114,
	116, 118, 122, 124, 126, 128, 130, 132, 134, 136,
	138, 140, 143, 145, 148, 151, 154, 157
};

static const int ac_q_lookup[QINDEX_RANGE] = {
	4,   5,   6,   7,   8,   9,   10,  11,  12,  13,
	14,  15,  16,  17,  18,  19,  20,  21,  22,  23,
	24,  25,  26,  27,  28,  29,  30,  31,  32,  33,
	34,  35,  36,  37,  38,  39,  40,  41,  42,  43,
	44,  45,  46,  47,  48,  49,  50,  51,  52,  53,
	54,  55,  56,  57,  58,  60,  62,  64,  66,  68,
	70,  72,  74,  76,  78,  80,  82,  84,  86,  88,
	90,  92,  94,  96,  98,  100, 102, 104, 106, 108,
	110, 112, 114, 116, 119, 122, 125, 128, 131, 134,
	137, 140, 143, 146, 149, 152, 155, 158, 161, 164,
	167, 170, 173, 177, 181, 185, 189, 193, 197, 201,
	205, 209, 213, 217, 221, 225, 229, 234, 239, 245,
	249, 254, 259, 264, 269, 274, 279, 284
};

static const int32_t const qrounding_factors[QINDEX_RANGE] = {
	56, 56, 56, 56, 56, 56, 56, 56, 48, 48,
	48, 48, 48, 48, 48, 48, 48, 48, 48, 48,
	48, 48, 48, 48, 48, 48, 48, 48, 48, 48,
	48, 48, 48, 48, 48, 48, 48, 48, 48, 48,
	48, 48, 48, 48, 48, 48, 48, 48, 48, 48,
	48, 48, 48, 48, 48, 48, 48, 48, 48, 48,
	48, 48, 48, 48, 48, 48, 48, 48, 48, 48,
	48, 48, 48, 48, 48, 48, 48, 48, 48, 48,
	48, 48, 48, 48, 48, 48, 48, 48, 48, 48,
	48, 48, 48, 48, 48, 48, 48, 48, 48, 48,
	48, 48, 48, 48, 48, 48, 48, 48, 48, 48,
	48, 48, 48, 48, 48, 48, 48, 48, 48, 48,
	48, 48, 48, 48, 48, 48, 48, 48
};

static const int32_t const qzbin_factors[QINDEX_RANGE] = {
	64, 64, 64, 64, 80, 80, 80, 80, 80, 80,
	80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
	80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
	80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
	80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
	80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
	80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
	80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
	80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
	80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
	80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
	80, 80, 80, 80, 80, 80, 80, 80, 80, 80,
	80, 80, 80, 80, 80, 80, 80, 80
};

static const int32_t zbin_boost[16] = {
	0,   0,  8, 10, 12, 14, 16, 20, 24, 28,
	32, 36, 40, 44, 44, 44
};

/* Intra 16x16 mode tree penalty values */
static s32 intra_16_tree_penalty[] = {
	305, 841, 914, 1082
};


/* Intra 4x4 mode tree penalty values */
static s32 intra_4_tree_penalty[] = {
	280, 622, 832, 1177, 1240, 1341, 1085, 1259, 1357, 1495
};

/* ~round((2*(2+exp((x+22)/39)) + (2+exp((x+15)/32)))/3) */
static s32 weight[QINDEX_RANGE] = {
	4,  4,  4,  4,  4,  4,  4,  4,  4,  4,
	4,  4,  4,  4,  4,  5,  5,  5,  5,  5,
	5,  5,  5,  5,  5,  5,  5,  6,  6,  6,
	6,  6,  6,  6,  6,  6,  6,  7,  7,  7,
	7,  7,  7,  7,  7,  8,  8,  8,  8,  8,
	8,  8,  9,  9,  9,  9,  9, 10, 10, 10,
	10, 11, 11, 11, 12, 12, 13, 13, 13, 13,
	14, 14, 14, 14, 15, 15, 15, 16, 16, 17,
	17, 18, 18, 19, 19, 20, 20, 20, 21, 22,
	23, 23, 24, 24, 25, 25, 26, 27, 28, 28,
	29, 30, 31, 32, 32, 33, 34, 35, 36, 37,
	38, 39, 40, 41, 42, 44, 44, 46, 47, 48,
	50, 51, 52, 54, 55, 57, 58, 61
};

struct tree {
	int32_t value;       /* Bits describe the bool tree  */
	int32_t number;      /* Number, valid bit count in above tree */
	int32_t index[9];    /* Probability table index */
};

/* Motion vector tree */
static struct tree mv_tree[] = {
	{ 0, 3, { 0, 1, 2 } },        /* mv_0 000 */
	{ 1, 3, { 0, 1, 2 } },        /* mv_1 001 */
	{ 2, 3, { 0, 1, 3 } },        /* mv_2 010 */
	{ 3, 3, { 0, 1, 3 } },        /* mv_3 011 */
	{ 4, 3, { 0, 4, 5 } },        /* mv_4 100 */
	{ 5, 3, { 0, 4, 5 } },        /* mv_5 101 */
	{ 6, 3, { 0, 4, 6 } },        /* mv_6 110 */
	{ 7, 3, { 0, 4, 6 } },        /* mv_7 111 */
};

/* If probability being zero is p, then average number of bits used to encode 0
 * is log2(1/p), to encode 1 is log2(1/(1-p)).
 *
 * For example, if the probability of being zero is 0.5
 * bin = 0 -> average bits used is log2(1/0.5)      = 1 bits/bin
 * bin = 1 -> average bits used is log2(1/(1 - 0.5) = 1 bits/bin
 *
 * For example bins probability being zero is p = 0.95
 * bin = 0 -> average bits used is log2(1/0.95)      = 0.074 bits/bin
 * bin = 1 -> average bits used is log2(1/(1 - 0.95) = 4.321 bits/bin
 *
 * The cost[p] is average number of bits used to encode 0 if the probability is
 * p / 256, scaled by a magic number 256,
 * i.e., cost[p] = round(log2(256 / p) * 256).
 */
static const s32 const vp8_prob_cost[] = {
	2048, 2048, 1792, 1642, 1536, 1454, 1386, 1329, 1280, 1236,
	1198, 1162, 1130, 1101, 1073, 1048, 1024, 1002,  980,  961,
	942,  924,  906,  890,  874,  859,  845,  831,  817,  804,
	792,  780,  768,  757,  746,  735,  724,  714,  705,  695,
	686,  676,  668,  659,  650,  642,  634,  626,  618,  611,
	603,  596,  589,  582,  575,  568,  561,  555,  548,  542,
	536,  530,  524,  518,  512,  506,  501,  495,  490,  484,
	479,  474,  468,  463,  458,  453,  449,  444,  439,  434,
	430,  425,  420,  416,  412,  407,  403,  399,  394,  390,
	386,  382,  378,  374,  370,  366,  362,  358,  355,  351,
	347,  343,  340,  336,  333,  329,  326,  322,  319,  315,
	312,  309,  305,  302,  299,  296,  292,  289,  286,  283,
	280,  277,  274,  271,  268,  265,  262,  259,  256,  253,
	250,  247,  245,  242,  239,  236,  234,  231,  228,  226,
	223,  220,  218,  215,  212,  210,  207,  205,  202,  200,
	197,  195,  193,  190,  188,  185,  183,  181,  178,  176,
	174,  171,  169,  167,  164,  162,  160,  158,  156,  153,
	151,  149,  147,  145,  143,  140,  138,  136,  134,  132,
	130,  128,  126,  124,  122,  120,  118,  116,  114,  112,
	110,  108,  106,  104,  102,  101,   99,   97,   95,   93,
	91,   89,   87,   86,   84,   82,   80,   78,   77,   75,
	73,   71,   70,   68,   66,   64,   63,   61,   59,   58,
	56,   54,   53,   51,   49,   48,   46,   44,   43,   41,
	40,   38,   36,   35,   33,   32,   30,   28,   27,   25,
	24,   22,   21,   19,   18,   16,   15,   13,   12,   10,
	9,    7,    6,    4,    3,    1
};

/* Approximate bit cost of bin at given probability prob */
#define COST_BOOL(prob, bin)	vp8_prob_cost[(bin) ? 255 - (prob) : prob]

/**
 * struct rk3288_vpu_vp8e_ctrl_buf - hardware control buffer layout
 * @ext_hdr_size:	Ext header size in bytes (written by hardware).
 * @dct_size:		DCT partition size (written by hardware).
 * @rsvd:		Reserved for hardware.
 */
struct rk3288_vpu_vp8e_ctrl_buf {
	u32 ext_hdr_size;
	u32 dct_size;
	u8 rsvd[1016];
};

/*
 * The hardware takes care only of ext hdr and dct partition. The software
 * must take care of frame header.
 *
 * Buffer layout as received from hardware:
 *   |<--gap-->|<--ext hdr-->|<-gap->|<---dct part---
 *   |<-------dct part offset------->|
 *
 * Required buffer layout:
 *   |<--hdr-->|<--ext hdr-->|<---dct part---
 */
void rk3288_vpu_vp8e_assemble_bitstream(struct rockchip_vpu_ctx *ctx,
					struct rockchip_vpu_buf *dst_buf)
{
	struct vb2_v4l2_buffer *vb2_dst = &dst_buf->b;
	size_t ext_hdr_size = dst_buf->vp8e.ext_hdr_size;
	size_t dct_size = dst_buf->vp8e.dct_size;
	size_t hdr_size = dst_buf->vp8e.hdr_size;
	size_t dst_size;
	size_t tag_size;
	void *dst;
	u32 *tag;

	dst_size = vb2_plane_size(&vb2_dst->vb2_buf, 0);
	dst = vb2_plane_vaddr(&vb2_dst->vb2_buf, 0);
	tag = dst; /* To access frame tag words. */

	if (WARN_ON(hdr_size + ext_hdr_size + dct_size > dst_size))
		return;
	if (WARN_ON(dst_buf->vp8e.dct_offset + dct_size > dst_size))
		return;

	vpu_debug(1, "%s: hdr_size = %zu, ext_hdr_size = %zu, dct_size = %zu\n",
			__func__, hdr_size, ext_hdr_size, dct_size);

	memmove(dst + hdr_size + ext_hdr_size,
		dst + dst_buf->vp8e.dct_offset, dct_size);
	memcpy(dst, dst_buf->vp8e.header, hdr_size);

	/* Patch frame tag at first 32-bit word of the frame. */
	if (vb2_dst->flags & V4L2_BUF_FLAG_KEYFRAME) {
		tag_size = VP8_KEY_FRAME_HDR_SIZE;
		tag[0] &= ~VP8_FRAME_TAG_KEY_FRAME_BIT;
	} else {
		tag_size = VP8_INTER_FRAME_HDR_SIZE;
		tag[0] |= VP8_FRAME_TAG_KEY_FRAME_BIT;
	}

	tag[0] &= ~VP8_FRAME_TAG_LENGTH_MASK;
	tag[0] |= (hdr_size + ext_hdr_size - tag_size)
						<< VP8_FRAME_TAG_LENGTH_SHIFT;

	vb2_set_plane_payload(&vb2_dst->vb2_buf, 0,
				hdr_size + ext_hdr_size + dct_size);
}

int rk3288_vpu_vp8e_init(struct rockchip_vpu_ctx *ctx)
{
	struct rockchip_vpu_dev *vpu = ctx->dev;
	size_t height = ctx->src_fmt.height;
	size_t width = ctx->src_fmt.width;
	size_t ref_buf_size;
	size_t mv_size;
	int ret;

	ret = rockchip_vpu_aux_buf_alloc(vpu, &ctx->hw.vp8e.ctrl_buf,
				sizeof(struct rk3288_vpu_vp8e_ctrl_buf));
	if (ret) {
		vpu_err("failed to allocate ctrl buffer\n");
		return ret;
	}

	mv_size = DIV_ROUND_UP(width, 16) * DIV_ROUND_UP(height, 16) / 4;
	ret = rockchip_vpu_aux_buf_alloc(vpu, &ctx->hw.vp8e.mv_buf, mv_size);
	if (ret) {
		vpu_err("failed to allocate MV buffer\n");
		goto err_ctrl_buf;
	}

	ref_buf_size = rockchip_vpu_rounded_luma_size(width, height) * 3 / 2;
	ret = rockchip_vpu_aux_buf_alloc(vpu, &ctx->hw.vp8e.ext_buf,
					2 * ref_buf_size);
	if (ret) {
		vpu_err("failed to allocate ext buffer\n");
		goto err_mv_buf;
	}

	return 0;

err_mv_buf:
	rockchip_vpu_aux_buf_free(vpu, &ctx->hw.vp8e.mv_buf);
err_ctrl_buf:
	rockchip_vpu_aux_buf_free(vpu, &ctx->hw.vp8e.ctrl_buf);

	return ret;
}

void rk3288_vpu_vp8e_exit(struct rockchip_vpu_ctx *ctx)
{
	struct rockchip_vpu_dev *vpu = ctx->dev;

	rockchip_vpu_aux_buf_free(vpu, &ctx->hw.vp8e.ext_buf);
	rockchip_vpu_aux_buf_free(vpu, &ctx->hw.vp8e.mv_buf);
	rockchip_vpu_aux_buf_free(vpu, &ctx->hw.vp8e.ctrl_buf);
}

static inline u32 enc_in_img_ctrl(struct rockchip_vpu_ctx *ctx)
{
	struct v4l2_pix_format_mplane *pix_fmt = &ctx->src_fmt;
	struct v4l2_rect *crop = &ctx->src_crop;
	unsigned bytes_per_line, overfill_r, overfill_b;

	/*
	 * The hardware needs only the value for luma plane, because
	 * values of other planes are calculated internally based on
	 * format setting.
	 */
	bytes_per_line = pix_fmt->plane_fmt[0].bytesperline;
	overfill_r = (pix_fmt->width - crop->width) / 4;
	overfill_b = pix_fmt->height - crop->height;

	return VEPU_REG_IN_IMG_CTRL_ROW_LEN(bytes_per_line)
			| VEPU_REG_IN_IMG_CTRL_OVRFLR_D4(overfill_r)
			| VEPU_REG_IN_IMG_CTRL_OVRFLB_D4(overfill_b)
			| VEPU_REG_IN_IMG_CTRL_FMT(ctx->vpu_src_fmt->enc_fmt);
}

static void rk3288_vpu_vp8e_set_buffers(struct rockchip_vpu_dev *vpu,
					struct rockchip_vpu_ctx *ctx)
{
	struct vb2_v4l2_buffer *vb2_dst = &ctx->run.dst->b;
	struct vb2_v4l2_buffer *vb2_src = &ctx->run.src->b;
	const struct rk3399_vp8e_reg_params *params =
		&ctx->run.vp8e.reg_params->rk3399_vp8e;
	dma_addr_t ref_buf_dma, rec_buf_dma;
	dma_addr_t stream_dma;
	size_t rounded_size;
	dma_addr_t dst_dma;
	u32 start_offset;
	size_t dst_size;

	vpu_debug_enter();

	rounded_size = rockchip_vpu_rounded_luma_size(ctx->src_fmt.width,
						      ctx->src_fmt.height);

	ref_buf_dma = rec_buf_dma = ctx->hw.vp8e.ext_buf.dma;
	if (ctx->hw.vp8e.ref_rec_ptr)
		ref_buf_dma += rounded_size * 3 / 2;
	else
		rec_buf_dma += rounded_size * 3 / 2;
	ctx->hw.vp8e.ref_rec_ptr ^= 1;

	if (rockchip_vpu_ctx_is_dummy_encode(ctx)) {
		dst_dma = vpu->dummy_encode_dst.dma;
		dst_size = vpu->dummy_encode_dst.size;
	} else {
		dst_dma = vb2_dma_contig_plane_dma_addr(&vb2_dst->vb2_buf, 0);
		dst_size = vb2_plane_size(&vb2_dst->vb2_buf, 0);
	}

	/*
	 * stream addr-->|
	 * align 64bits->|<-start offset->|
	 * |<---------header size-------->|<---dst buf---
	 */
	start_offset = (params->frm_hdr_size & 7) * 8;
	vepu_write_relaxed(vpu, VEPU_REG_RLC_CTRL_STR_OFFS(start_offset),
				VEPU_REG_RLC_CTRL);

	stream_dma = round_down(dst_dma + params->frm_hdr_size, 8);

	/**
	 * Userspace will pass 8 bytes aligned size(round_down) to us,
	 * so we need to plus start offset to get real header size.
	 *
	 * |<-aligned size->|<-start offset->|
	 * |<----------header size---------->|
	 */
	vpu_debug(0, "frame header size %u\n", params->frm_hdr_size);
	ctx->run.dst->vp8e.hdr_size = params->frm_hdr_size;

	if (params->is_intra)
		vb2_dst->flags |= V4L2_BUF_FLAG_KEYFRAME;
	else
		vb2_dst->flags &= ~V4L2_BUF_FLAG_KEYFRAME;

	/*
	 * We assume here that 1/10 of the buffer is enough for headers.
	 * DCT partition will be placed in remaining 9/10 of the buffer.
	 */
	ctx->run.dst->vp8e.dct_offset = round_up(dst_size / 10, 8);

	/* Destination buffer. */
	vepu_write_relaxed(vpu, stream_dma, VEPU_REG_ADDR_OUTPUT_STREAM);
	vepu_write_relaxed(vpu, dst_dma + ctx->run.dst->vp8e.dct_offset,
				VEPU_REG_ADDR_VP8_DCT_PART(0));
	vepu_write_relaxed(vpu, dst_size - ctx->run.dst->vp8e.dct_offset,
				VEPU_REG_STR_BUF_LIMIT);

	/* Auxiliary buffers. */
	vepu_write_relaxed(vpu, ctx->hw.vp8e.ctrl_buf.dma,
				VEPU_REG_ADDR_OUTPUT_CTRL);
	vepu_write_relaxed(vpu, ctx->hw.vp8e.mv_buf.dma,
				VEPU_REG_ADDR_MV_OUT);
	vepu_write_relaxed(vpu, ctx->run.priv_dst.dma,
				VEPU_REG_ADDR_VP8_PROB_CNT);
	vepu_write_relaxed(vpu, ctx->run.priv_src.dma + VP8_CABAC_CTX_OFFSET,
				VEPU_REG_ADDR_CABAC_TBL);

	memset(ctx->run.priv_src.cpu + VP8_CABAC_CTX_OFFSET +
		VP8_CABAC_CTX_SIZE, 0, VP8_SEGMENT_MAP_SIZE);
	vepu_write_relaxed(vpu, ctx->run.priv_src.dma
				+ VP8_CABAC_CTX_OFFSET + VP8_CABAC_CTX_SIZE,
				VEPU_REG_ADDR_VP8_SEG_MAP);

	/* Reference buffers. */
	vepu_write_relaxed(vpu, ref_buf_dma,
				VEPU_REG_ADDR_REF_LUMA);
	vepu_write_relaxed(vpu, ref_buf_dma + rounded_size,
				VEPU_REG_ADDR_REF_CHROMA);

	/* Reconstruction buffers. */
	vepu_write_relaxed(vpu, rec_buf_dma,
				VEPU_REG_ADDR_REC_LUMA);
	vepu_write_relaxed(vpu, rec_buf_dma + rounded_size,
				VEPU_REG_ADDR_REC_CHROMA);

	/* Source buffer. */
	if (rockchip_vpu_ctx_is_dummy_encode(ctx)) {
		vepu_write_relaxed(vpu, vpu->dummy_encode_src[PLANE_Y].dma,
					VEPU_REG_ADDR_IN_LUMA);
		vepu_write_relaxed(vpu, vpu->dummy_encode_src[PLANE_CB].dma,
					VEPU_REG_ADDR_IN_CB);
		vepu_write_relaxed(vpu, vpu->dummy_encode_src[PLANE_CR].dma,
					VEPU_REG_ADDR_IN_CR);
	} else {
		vepu_write_relaxed(vpu, vb2_dma_contig_plane_dma_addr(
					&vb2_src->vb2_buf, PLANE_Y),
					VEPU_REG_ADDR_IN_LUMA);
		vepu_write_relaxed(vpu, vb2_dma_contig_plane_dma_addr(
					&vb2_src->vb2_buf, PLANE_CB),
					VEPU_REG_ADDR_IN_CB);
		vepu_write_relaxed(vpu, vb2_dma_contig_plane_dma_addr(
					&vb2_src->vb2_buf, PLANE_CR),
					VEPU_REG_ADDR_IN_CR);
	}

	/* Source parameters. */
	vepu_write_relaxed(vpu, enc_in_img_ctrl(ctx), VEPU_REG_IN_IMG_CTRL);

	vpu_debug_leave();
}

static s32 cost_tree(struct tree *tree, const s32 *prob)
{
	s32 value = tree->value;
	s32 number = tree->number;
	s32 *index = tree->index;
	s32 bit_cost = 0;

	while (number--)
		bit_cost += COST_BOOL(prob[*index++], (value >> number) & 1);

	return bit_cost;
}

static s32 cost_mv(s32 mvd, const s32 *mv_prob)
{
	s32 i, tmp, bit_cost = 0;

	/* Luma motion vectors are doubled, see 18.1 in "VP8 Data Format and
	 * Decoding Guide".
	 */
	BUG_ON(mvd & 1);
	tmp = ABS(mvd >> 1);

	/* Short Tree */
	if (tmp < 8) {
		bit_cost += COST_BOOL(mv_prob[0], 0);
		bit_cost += cost_tree(&mv_tree[tmp], mv_prob + 2);
		if (!tmp)
			return bit_cost;

		/* Sign */
		bit_cost += COST_BOOL(mv_prob[1], mvd < 0);
		return bit_cost;
	}

	/* Long Tree */
	bit_cost += COST_BOOL(mv_prob[0], 1);

	/* Bits 0, 1, 2 */
	for (i = 0; i < 3; i++)
		bit_cost += COST_BOOL(mv_prob[9 + i], (tmp >> i) & 1);

	/* Bits 9, 8, 7, 6, 5, 4 */
	for (i = 9; i > 3; i--)
		bit_cost += COST_BOOL(mv_prob[9 + i], (tmp >> i) & 1);

	/*
	 * Bit 3: if ABS(mvd) < 8, it is coded with short tree, so if here
	 * ABS(mvd) <= 15, bit 3 must be one (because here we code values
	 * 8,...,15) and is not explicitly coded.
	 */
	if (tmp > 15)
		bit_cost += COST_BOOL(mv_prob[9 + 3], (tmp >> 3) & 1);

	/* Sign */
	bit_cost += COST_BOOL(mv_prob[1], mvd < 0);

	return bit_cost;
}

static void rk3288_vpu_vp8e_set_params(struct rockchip_vpu_dev *vpu,
				       struct rockchip_vpu_ctx *ctx)
{
	const struct rk3399_vp8e_reg_params *params =
		&ctx->run.vp8e.reg_params->rk3399_vp8e;
	int i;
	u32 reg;
	u32 mbs_in_row = (ctx->dst_fmt.width + 15) / 16;
	u32 mbs_in_col = (ctx->dst_fmt.height + 15) / 16;
	u32 deq;
	u32 tmp;
	u32 qp = params->qp;
	s32 inter_favor = 0;

	vpu_debug_enter();

	vepu_write_relaxed(vpu, 0, VEPU_REG_STR_HDR_REM_MSB);
	vepu_write_relaxed(vpu, 0, VEPU_REG_STR_HDR_REM_LSB);

	reg = 0;
	if (mbs_in_row * mbs_in_col > MAX_MB_COUNT_TO_DISABLE_QUARTER_PIXEL_MV)
		reg = VEPU_REG_ENC_CTRL2_DISABLE_QUARTER_PIXMV;
	reg |= VEPU_REG_ENC_CTRL2_INTRA16X16_MODE(qp * 1024 / 128);
	reg |= VEPU_REG_ENC_CTRL2_ENTROPY_CODING_MODE;
	vepu_write_relaxed(vpu, reg, VEPU_REG_ENC_CTRL2);

	inter_favor = 128 - params->intra_prob;
	if (inter_favor >= 0)
		inter_favor = MAX(0, qp * 2 - 40);

	reg = VEPU_REG_ENC_CTRL5_INTER_MODE(inter_favor);
	vepu_write_relaxed(vpu, reg, VEPU_REG_ENC_CTRL5);

	reg = VEPU_REG_ENC_CTRL3_MV_PENALTY_1P(60 / 2 * 32)
		| VEPU_REG_ENC_CTRL3_MV_PENALTY_1_4P(8)
		| VEPU_REG_ENC_CTRL3_MV_PENALTY_4P(64 / 2);
	if (mbs_in_row * mbs_in_col < MAX_MB_COUNT_TO_DISABLE_SPLIT_MV)
		reg |= VEPU_REG_ENC_CTRL3_MUTIMV_EN;
	vepu_write_relaxed(vpu, reg, VEPU_REG_ENC_CTRL3);

	reg = VEPU_REG_ENC_CTRL4_MV_PENALTY_16X8_8X16(
			MIN(1023, split_penalty[qp] / 2))
		| VEPU_REG_ENC_CTRL4_MV_PENALTY_8X8(
			MIN(1023, (2 * split_penalty[qp] + 40) / 4))
		| VEPU_REG_ENC_CTRL4_8X4_4X8(0x3ff);
	/* no 8x4 or 4x8 block define in vp8 */
	vepu_write_relaxed(vpu, reg, VEPU_REG_ENC_CTRL4);

	reg = VEPU_REG_MVC_CTRL_MV4X4_PENALTY(MIN(511,
					 (8 * split_penalty[qp] + 500) / 16))
		| VEPU_REG_MVC_CTRL_MV16X16_FAVOR(0);
	vepu_write_relaxed(vpu, reg, VEPU_REG_MVC_CTRL);

	/* initialize quant table for segment0 */
	deq = dc_q_lookup[qp];
	reg = VEPU_REG_VP8_SEG0_QUT_DC_Y1(MIN((1 << 16) / deq, 0x3fff));
	reg |= VEPU_REG_VP8_SEG0_ZBIN_DC_Y1(((qzbin_factors[qp] * deq) + 64) >>
					    7);
	reg |= VEPU_REG_VP8_SEG0_RND_DC_Y1((qrounding_factors[qp] * deq) >> 7);
	vepu_write_relaxed(vpu, reg, VEPU_REG_VP8_SEG0_QUANT_DC_Y1);

	deq = ac_q_lookup[qp];
	reg = VEPU_REG_VP8_SEG0_QUT_AC_Y1(MIN((1 << 16) / deq, 0x3FFF));
	reg |= VEPU_REG_VP8_SEG0_ZBIN_AC_Y1(((qzbin_factors[qp] * deq) + 64) >>
					    7);
	reg |= VEPU_REG_VP8_SEG0_RND_AC_Y1((qrounding_factors[qp] * deq) >> 7);
	vepu_write_relaxed(vpu, reg, VEPU_REG_VP8_SEG0_QUANT_AC_Y1);

	deq = dc_q_lookup[qp] * 2;
	reg = VEPU_REG_VP8_SEG0_QUT_DC_Y2(MIN((1 << 16) / deq, 0x3FFF));
	reg |= VEPU_REG_VP8_SEG0_ZBIN_DC_Y2((qzbin_factors[qp] * deq + 64) >>
					    7);
	reg |= VEPU_REG_VP8_SEG0_RND_DC_Y2((qrounding_factors[qp] * deq) >> 7);
	vepu_write_relaxed(vpu, reg, VEPU_REG_VP8_SEG0_QUANT_DC_Y2);

	deq = ac_q_lookup[qp] * 155 / 100;
	reg = VEPU_REG_VP8_SEG0_QUT_AC_Y2(MIN((1 << 16) / deq, 0x3FFF));
	reg |= VEPU_REG_VP8_SEG0_ZBIN_AC_Y2((qzbin_factors[qp] * deq + 64) >>
					    7);
	reg |= VEPU_REG_VP8_SEG0_RND_AC_Y2((qrounding_factors[qp] * deq) >> 7);
	vepu_write_relaxed(vpu, reg, VEPU_REG_VP8_SEG0_QUANT_AC_Y2);

	deq = MIN(dc_q_lookup[qp], 132);
	reg = VEPU_REG_VP8_SEG0_QUT_DC_CHR(MIN((1 << 16) / deq, 0x3FFF));
	reg |= VEPU_REG_VP8_SEG0_ZBIN_DC_CHR((qzbin_factors[qp] * deq + 64) >>
					     7);
	reg |= VEPU_REG_VP8_SEG0_RND_DC_CHR((qrounding_factors[qp] * deq) >> 7);
	vepu_write_relaxed(vpu, reg, VEPU_REG_VP8_SEG0_QUANT_DC_CHR);

	deq = ac_q_lookup[qp];
	reg = VEPU_REG_VP8_SEG0_QUT_AC_CHR(MIN((1 << 16) / deq, 0x3FFF));
	reg |= VEPU_REG_VP8_SEG0_ZBIN_AC_CHR((qzbin_factors[qp] * deq + 64) >>
					     7);
	reg |= VEPU_REG_VP8_SEG0_RND_AC_CHR((qrounding_factors[qp] * deq) >> 7);
	vepu_write_relaxed(vpu, reg, VEPU_REG_VP8_SEG0_QUANT_AC_CHR);

	reg = VEPU_REG_VP8_MV_REF_IDX1(0);
	reg |= VEPU_REG_VP8_SEG0_DQUT_DC_Y1(dc_q_lookup[qp]);
	reg |= VEPU_REG_VP8_SEG0_DQUT_AC_Y1(ac_q_lookup[qp]);
	reg |= VEPU_REG_VP8_SEG0_DQUT_DC_Y2(dc_q_lookup[qp] * 2);
	vepu_write_relaxed(vpu, reg, VEPU_REG_VP8_SEG0_QUANT_DQUT);

	reg = VEPU_REG_VP8_MV_REF_IDX2(0);
	reg |= VEPU_REG_VP8_SEG0_DQUT_DC_CHR(MIN(dc_q_lookup[qp], 132));
	reg |= VEPU_REG_VP8_SEG0_DQUT_AC_CHR(ac_q_lookup[qp]);
	reg |= VEPU_REG_VP8_SEG0_DQUT_AC_Y2(ac_q_lookup[qp] * 155 / 100);
	if (params->is_intra)
		reg |= VEPU_REG_VP8_SEGMENT_MAP_UPDATE;
	vepu_write_relaxed(vpu, reg, VEPU_REG_VP8_SEG0_QUANT_DQUT_1);
	vepu_write_relaxed(vpu, params->bool_enc_value,
		VEPU_REG_VP8_BOOL_ENC);

	reg = VEPU_REG_VP8_DCT_PARTITION_CNT(0);
	reg |= VEPU_REG_VP8_FILTER_LEVEL(params->filter_level);
	reg |= VEPU_REG_VP8_FILTER_SHARPNESS(params->filter_sharpness);
	reg |= VEPU_REG_VP8_ZERO_MV_PENALTY_FOR_REF2(0);
	reg |= VEPU_REG_VP8_BOOL_ENC_VALUE_BITS(params->bool_enc_value_bits);
	reg |= VEPU_REG_VP8_BOOL_ENC_RANGE(params->bool_enc_range);
	vepu_write_relaxed(vpu, reg, VEPU_REG_VP8_CTRL0);

	vepu_write_relaxed(vpu, 0, VEPU_REG_FIRST_ROI_AREA);
	vepu_write_relaxed(vpu, 0, VEPU_REG_SECOND_ROI_AREA);
	vepu_write_relaxed(vpu, 0, VEPU_REG_STABILIZATION_OUTPUT);
	vepu_write_relaxed(vpu, 0, VEPU_REG_RGB_YUV_COEFF(0));
	vepu_write_relaxed(vpu, 0, VEPU_REG_RGB_YUV_COEFF(1));
	//vepu_write_relaxed(vpu, 0, VEPU_REG_RGB_YUV_COEFF(2));
	vepu_write_relaxed(vpu, 0, VEPU_REG_RGB_MASK_MSB);
	vepu_write_relaxed(vpu, 0, VEPU_REG_CIR_INTRA_CTRL);
	vepu_write_relaxed(vpu, 0, VEPU_REG_INTRA_AREA_CTRL);

	/* Intra 16x16 mode */
	tmp = qp * 2 + 64;
	for (i = 0; i < 2; i++) {
		reg = VEPU_REG_VP8_INTRA_16X16_PENALTY_0
			((intra_16_tree_penalty[2 * i] * tmp) >> 8);
		reg |= VEPU_REG_VP8_INTRA_16X16_PENALTY_1
			((intra_16_tree_penalty[2 * i + 1] * tmp) >> 8);
		vepu_write_relaxed(vpu, reg,
				   VEPU_REG_VP8_INTRA_PENALTY(i));
	}

	/* Intra 4x4 mode */
	tmp = qp * 2 + 8;
	for (i = 0; i < 5; i++) {
		reg = VEPU_REG_VP8_INTRA_4X4_PENALTY_0
			((intra_4_tree_penalty[i * 2] * tmp) >> 8);
		reg |= VEPU_REG_VP8_INTRA_4x4_PENALTY_1
			((intra_4_tree_penalty[i * 2 + 1] * tmp) >> 8);
		vepu_write_relaxed(vpu, reg,
				   VEPU_REG_VP8_INTRA_PENALTY(i + 2));
	}

	vepu_write_relaxed(vpu, 0, VEPU_REG_VP8_CTRL1);

	reg = params->intra_frm_delta
		| VEPU_REG_VP8_LF_REF_DELTA_LAST_REF(params->last_frm_delta)
		| VEPU_REG_VP8_LF_REF_DELTA_GOLDEN(params->golden_frm_delta)
		| VEPU_REG_VP8_LF_REF_DELTA_ALT_REF(params->altref_frm_delta);
	vepu_write_relaxed(vpu, reg, VEPU_REG_VP8_LOOP_FILTER_REF_DELTA);

	reg = params->bpred_mode_delta
		| VEPU_REG_VP8_LF_MODE_DELTA_ZEROMV(params->zero_mode_delta)
		| VEPU_REG_VP8_LF_MODE_DELTA_NEWMV(params->newmv_mode_delta)
		| VEPU_REG_VP8_LF_MODE_DELTA_SPLITMV(params->splitmv_mode_delta);
	vepu_write_relaxed(vpu, reg, VEPU_REG_VP8_LOOP_FILTER_MODE_DELTA);

	for (i = 0; i < 128; i += 4) {
		u32 x;
		u32 y;

		reg = VEPU_REG_DMV_4P_1P_PENALTY_BIT(i * 2, 3);
		reg |= VEPU_REG_DMV_4P_1P_PENALTY_BIT((i + 1) * 2, 2);
		reg |= VEPU_REG_DMV_4P_1P_PENALTY_BIT((i + 2) * 2, 1);
		reg |= VEPU_REG_DMV_4P_1P_PENALTY_BIT((i + 3) * 2, 0);
		vepu_write_relaxed(vpu, reg, VEPU_REG_DMV_4P_1P_PENALTY(i / 4));

		y = cost_mv(i * 2, params->mv_prob[0]);	/* mv y */
		x = cost_mv(i * 2, params->mv_prob[1]);	/* mv x */

		reg = VEPU_REG_DMV_QPEL_PENALTY_BIT(
			MIN(255, (y + x + 1) / 2 * weight[qp] >> 8), 3);

		y = cost_mv((i + 1) * 2, params->mv_prob[0]); /* mv y */
		x = cost_mv((i + 1) * 2, params->mv_prob[1]); /* mv x */
		reg |= VEPU_REG_DMV_QPEL_PENALTY_BIT(
			MIN(255, (y + x + 1) / 2 * weight[qp] >> 8), 2);

		y = cost_mv((i + 2) * 2, params->mv_prob[0]); /* mv y */
		x = cost_mv((i + 2) * 2, params->mv_prob[1]); /* mv x */
		reg |= VEPU_REG_DMV_QPEL_PENALTY_BIT(
			MIN(255, (y + x + 1) / 2 * weight[qp] >> 8), 1);

		y = cost_mv((i + 3) * 2, params->mv_prob[0]); /* mv y */
		x = cost_mv((i + 3) * 2, params->mv_prob[1]); /* mv x */
		reg |= VEPU_REG_DMV_QPEL_PENALTY_BIT(
			MIN(255, (y + x + 1) / 2 * weight[qp] >> 8), 0);

		vepu_write_relaxed(vpu, reg,
				   VEPU_REG_DMV_QPEL_PENALTY(i / 4));
	}

	vpu_debug_leave();
}

void rk3288_vpu_vp8e_run(struct rockchip_vpu_ctx *ctx)
{
	struct vb2_v4l2_buffer *vb2_dst = &ctx->run.dst->b;
	struct rockchip_vpu_dev *vpu = ctx->dev;
	u32 reg;

	vpu_debug_enter();

	/* The hardware expects the control buffer to be zeroed. */
	memset(ctx->hw.vp8e.ctrl_buf.cpu, 0,
		sizeof(struct rk3288_vpu_vp8e_ctrl_buf));

	/*
	 * Program the hardware.
	 */
	rockchip_vpu_power_on(vpu);

	vepu_write_relaxed(vpu, VEPU_REG_ENC_CTRL_ENC_MODE_VP8,
				VEPU_REG_ENC_CTRL);

	rk3288_vpu_vp8e_set_params(vpu, ctx);
	rk3288_vpu_vp8e_set_buffers(vpu, ctx);

	/* Make sure that all registers are written at this point. */
	wmb();

	/* Set the watchdog. */
	schedule_delayed_work(&vpu->watchdog_work, msecs_to_jiffies(2000));

	/* Start the hardware. */
	reg = VEPU_REG_AXI_CTRL_OUTPUT_SWAP16
		| VEPU_REG_AXI_CTRL_INPUT_SWAP16
		| VEPU_REG_AXI_CTRL_BURST_LEN(16)
		| VEPU_REG_AXI_CTRL_GATE_BIT
		| VEPU_REG_AXI_CTRL_OUTPUT_SWAP32
		| VEPU_REG_AXI_CTRL_INPUT_SWAP32
		| VEPU_REG_AXI_CTRL_OUTPUT_SWAP8
		| VEPU_REG_AXI_CTRL_INPUT_SWAP8;
	vepu_write(vpu, reg, VEPU_REG_AXI_CTRL);

	vepu_write(vpu, 0, VEPU_REG_INTERRUPT);

	reg = VEPU_REG_ENC_CTRL_NAL_MODE_BIT
		| VEPU_REG_ENC_CTRL_WIDTH(MB_WIDTH(ctx->src_fmt.width))
		| VEPU_REG_ENC_CTRL_HEIGHT(MB_HEIGHT(ctx->src_fmt.height))
		| VEPU_REG_ENC_CTRL_ENC_MODE_VP8
		| VEPU_REG_ENC_CTRL_EN_BIT;

	if (vb2_dst->flags & V4L2_BUF_FLAG_KEYFRAME)
		reg |= VEPU_REG_ENC_CTRL_KEYFRAME_BIT;

	vepu_write(vpu, reg, VEPU_REG_ENC_CTRL);

	vpu_debug_leave();
}

void rk3288_vpu_vp8e_done(struct rockchip_vpu_ctx *ctx,
			  enum vb2_buffer_state result)
{
	struct rk3288_vpu_vp8e_ctrl_buf *ctrl_buf = ctx->hw.vp8e.ctrl_buf.cpu;
	const struct rk3399_vp8e_reg_params *params =
		&ctx->run.vp8e.reg_params->rk3399_vp8e;

	vpu_debug_enter();

	/* Read length information of this run from utility buffer. */
	ctx->run.dst->vp8e.ext_hdr_size = ctrl_buf->ext_hdr_size -
		(params->frm_hdr_size & 7);
	ctx->run.dst->vp8e.dct_size = ctrl_buf->dct_size;

	rockchip_vpu_run_done(ctx, result);
}

/*
 * WAR for encoder state corruption after decoding
 */

static const struct rk3288_vp8e_reg_params dummy_encode_reg_params = {
	/* 00000014 */ .hdr_len = 0x00000000,
	/* 00000038 */ .enc_ctrl = VEPU_REG_ENC_CTRL_KEYFRAME_BIT,
	/* 00000040 */ .enc_ctrl0 = 0x00000000,
	/* 00000044 */ .enc_ctrl1 = 0x00000000,
	/* 00000048 */ .enc_ctrl2 = 0x00040014,
	/* 0000004c */ .enc_ctrl3 = 0x404083c0,
	/* 00000050 */ .enc_ctrl5 = 0x01006bff,
	/* 00000054 */ .enc_ctrl4 = 0x00000039,
	/* 00000058 */ .str_hdr_rem_msb = 0x85848805,
	/* 0000005c */ .str_hdr_rem_lsb = 0x02000000,
	/* 00000064 */ .mad_ctrl = 0x00000000,
	/* 0000006c */ .qp_val = {
		/* 0000006c */ 0x020213b1,
		/* 00000070 */ 0x02825249,
		/* 00000074 */ 0x048409d8,
		/* 00000078 */ 0x03834c30,
		/* 0000007c */ 0x020213b1,
		/* 00000080 */ 0x02825249,
		/* 00000084 */ 0x00340e0d,
		/* 00000088 */ 0x401c1a15,
	},
	/* 0000008c */ .bool_enc = 0x00018140,
	/* 00000090 */ .vp8_ctrl0 = 0x000695c0,
	/* 00000094 */ .rlc_ctrl = 0x14000000,
	/* 00000098 */ .mb_ctrl = 0x00000000,
	/* 000000d4 */ .rgb_yuv_coeff = {
		/* 000000d4 */ 0x962b4c85,
		/* 000000d8 */ 0x90901d50,
	},
	/* 000000dc */ .rgb_mask_msb = 0x0000b694,
	/* 000000e0 */ .intra_area_ctrl = 0xffffffff,
	/* 000000e4 */ .cir_intra_ctrl = 0x00000000,
	/* 000000f0 */ .first_roi_area = 0xffffffff,
	/* 000000f4 */ .second_roi_area = 0xffffffff,
	/* 000000f8 */ .mvc_ctrl = 0x01780000,
	/* 00000100 */ .intra_penalty = {
		/* 00000100 */ 0x00010005,
		/* 00000104 */ 0x00015011,
		/* 00000108 */ 0x0000c005,
		/* 0000010c */ 0x00016010,
		/* 00000110 */ 0x0001a018,
		/* 00000114 */ 0x00018015,
		/* 00000118 */ 0x0001d01a,
	},
	/* 00000120 */ .seg_qp = {
		/* 00000120 */ 0x020213b1,
		/* 00000124 */ 0x02825249,
		/* 00000128 */ 0x048409d8,
		/* 0000012c */ 0x03834c30,
		/* 00000130 */ 0x020213b1,
		/* 00000134 */ 0x02825249,
		/* 00000138 */ 0x00340e0d,
		/* 0000013c */ 0x341c1a15,
		/* 00000140 */ 0x020213b1,
		/* 00000144 */ 0x02825249,
		/* 00000148 */ 0x048409d8,
		/* 0000014c */ 0x03834c30,
		/* 00000150 */ 0x020213b1,
		/* 00000154 */ 0x02825249,
		/* 00000158 */ 0x00340e0d,
		/* 0000015c */ 0x341c1a15,
		/* 00000160 */ 0x020213b1,
		/* 00000164 */ 0x02825249,
		/* 00000168 */ 0x048409d8,
		/* 0000016c */ 0x03834c30,
		/* 00000170 */ 0x020213b1,
		/* 00000174 */ 0x02825249,
		/* 00000178 */ 0x00340e0d,
		/* 0000017c */ 0x341c1a15,
	},
	/* 00000180 */ .dmv_4p_1p_penalty = {
		/* 00000180 */ 0x00020406,
		/* 00000184 */ 0x080a0c0e,
		/* 00000188 */ 0x10121416,
		/* 0000018c */ 0x181a1c1e,
		/* 00000190 */ 0x20222426,
		/* 00000194 */ 0x282a2c2e,
		/* 00000198 */ 0x30323436,
		/* 0000019c */ 0x383a3c3e,
		/* 000001a0 */ 0x40424446,
		/* 000001a4 */ 0x484a4c4e,
		/* 000001a8 */ 0x50525456,
		/* 000001ac */ 0x585a5c5e,
		/* 000001b0 */ 0x60626466,
		/* 000001b4 */ 0x686a6c6e,
		/* 000001b8 */ 0x70727476,
		/* NOTE: Further 17 registers set to 0. */
	},
	/*
	 * NOTE: Following registers all set to 0:
	 * - dmv_qpel_penalty,
	 * - vp8_ctrl1,
	 * - bit_cost_golden,
	 * - loop_flt_delta.
	 */
};

const struct rk3288_vp8e_reg_params *rk3288_vpu_vp8e_get_dummy_params(void)
{
	return &dummy_encode_reg_params;
}
