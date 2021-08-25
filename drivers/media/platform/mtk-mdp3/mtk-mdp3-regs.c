// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Ping-Hsun Wu <ping-hsun.wu@mediatek.com>
 */

#include <media/v4l2-common.h>
#include <media/videobuf2-v4l2.h>
#include <media/videobuf2-dma-contig.h>
#include "mtk-mdp3-core.h"
#include "mtk-mdp3-regs.h"

#define BYTE_PER_MB_Y				(4)
#define BYTE_PER_MB_C				(2)
#define DMA_HYFBC_HWPATCH_DUMP			(0)

#define CEIL(a, b) ((a%b==0)? (a/b): (a/b+1))
#define ALIGN_UP(val, a)						\
({												\
	typeof(val) _a = (a);						\
	(_a==0)? val : ((val+(_a-1))/(_a)*(_a));	\
})

static const struct mdp_format mdp_formats[] = {
	{
		.pixelformat	= V4L2_PIX_FMT_GREY,
		.mdp_color	= MDP_COLOR_GREY,
		.depth		= { 8 },
		.row_depth	= { 8 },
		.num_planes	= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_RGB565X,
		.mdp_color	= MDP_COLOR_RGB565,
		.depth		= { 16 },
		.row_depth	= { 16 },
		.num_planes	= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_RGB565,
		.mdp_color	= MDP_COLOR_BGR565,
		.depth		= { 16 },
		.row_depth	= { 16 },
		.num_planes	= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_RGB24,
		.mdp_color	= MDP_COLOR_RGB888,
		.depth		= { 24 },
		.row_depth	= { 24 },
		.num_planes	= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_BGR24,
		.mdp_color	= MDP_COLOR_BGR888,
		.depth		= { 24 },
		.row_depth	= { 24 },
		.num_planes	= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_ABGR32,
		.mdp_color	= MDP_COLOR_BGRA8888,
		.depth		= { 32 },
		.row_depth	= { 32 },
		.num_planes	= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_ARGB32,
		.mdp_color	= MDP_COLOR_ARGB8888,
		.depth		= { 32 },
		.row_depth	= { 32 },
		.num_planes	= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_UYVY,
		.mdp_color	= MDP_COLOR_UYVY,
		.depth		= { 16 },
		.row_depth	= { 16 },
		.num_planes	= 1,
		.walign		= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_VYUY,
		.mdp_color	= MDP_COLOR_VYUY,
		.depth		= { 16 },
		.row_depth	= { 16 },
		.num_planes	= 1,
		.walign		= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_YUYV,
		.mdp_color	= MDP_COLOR_YUYV,
		.depth		= { 16 },
		.row_depth	= { 16 },
		.num_planes	= 1,
		.walign		= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_YVYU,
		.mdp_color	= MDP_COLOR_YVYU,
		.depth		= { 16 },
		.row_depth	= { 16 },
		.num_planes	= 1,
		.walign		= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_YUV420,
		.mdp_color	= MDP_COLOR_I420,
		.depth		= { 12 },
		.row_depth	= { 8 },
		.num_planes	= 1,
		.walign		= 1,
		.halign		= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_YVU420,
		.mdp_color	= MDP_COLOR_YV12,
		.depth		= { 12 },
		.row_depth	= { 8 },
		.num_planes	= 1,
		.walign		= 1,
		.halign		= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_NV12,
		.mdp_color	= MDP_COLOR_NV12,
		.depth		= { 12 },
		.row_depth	= { 8 },
		.num_planes	= 1,
		.walign		= 1,
		.halign		= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_NV21,
		.mdp_color	= MDP_COLOR_NV21,
		.depth		= { 12 },
		.row_depth	= { 8 },
		.num_planes	= 1,
		.walign		= 1,
		.halign		= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_NV16,
		.mdp_color	= MDP_COLOR_NV16,
		.depth		= { 16 },
		.row_depth	= { 8 },
		.num_planes	= 1,
		.walign		= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT,
	}, {
		.pixelformat	= V4L2_PIX_FMT_NV61,
		.mdp_color	= MDP_COLOR_NV61,
		.depth		= { 16 },
		.row_depth	= { 8 },
		.num_planes	= 1,
		.walign		= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT,
	}, {
		.pixelformat	= V4L2_PIX_FMT_NV24,
		.mdp_color	= MDP_COLOR_NV24,
		.depth		= { 24 },
		.row_depth	= { 8 },
		.num_planes	= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT,
	}, {
		.pixelformat	= V4L2_PIX_FMT_NV42,
		.mdp_color	= MDP_COLOR_NV42,
		.depth		= { 24 },
		.row_depth	= { 8 },
		.num_planes	= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT,
	}, {
		.pixelformat	= V4L2_PIX_FMT_MT21C,
		.mdp_color	= MDP_COLOR_NV12_HYFBC,
		.depth		= { 8, 4 },
		.row_depth	= { 8, 8 },
		.num_planes	= 1,
		.walign		= 4,
		.halign		= 4,
		.flags		= MDP_FMT_FLAG_OUTPUT,
	}, {
		.pixelformat	= V4L2_PIX_FMT_MM21,
		.mdp_color	= MDP_COLOR_420_BLKP,
		.depth		= { 8, 4 },
		.row_depth	= { 8, 8 },
		.num_planes	= 2,
		.walign		= 4,
		.halign		= 5,
		.flags		= MDP_FMT_FLAG_OUTPUT,
	}, {
		.pixelformat	= V4L2_PIX_FMT_NV12M,
		.mdp_color	= MDP_COLOR_NV12,
		.depth		= { 8, 4 },
		.row_depth	= { 8, 8 },
		.num_planes	= 2,
		.walign		= 1,
		.halign		= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_NV21M,
		.mdp_color	= MDP_COLOR_NV21,
		.depth		= { 8, 4 },
		.row_depth	= { 8, 8 },
		.num_planes	= 2,
		.walign		= 1,
		.halign		= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_NV16M,
		.mdp_color	= MDP_COLOR_NV16,
		.depth		= { 8, 8 },
		.row_depth	= { 8, 8 },
		.num_planes	= 2,
		.walign		= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT,
	}, {
		.pixelformat	= V4L2_PIX_FMT_NV61M,
		.mdp_color	= MDP_COLOR_NV61,
		.depth		= { 8, 8 },
		.row_depth	= { 8, 8 },
		.num_planes	= 2,
		.walign		= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT,
	}, {
		.pixelformat	= V4L2_PIX_FMT_YUV420M,
		.mdp_color	= MDP_COLOR_I420,
		.depth		= { 8, 2, 2 },
		.row_depth	= { 8, 4, 4 },
		.num_planes	= 3,
		.walign		= 1,
		.halign		= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}, {
		.pixelformat	= V4L2_PIX_FMT_YVU420M,
		.mdp_color	= MDP_COLOR_YV12,
		.depth		= { 8, 2, 2 },
		.row_depth	= { 8, 4, 4 },
		.num_planes	= 3,
		.walign		= 1,
		.halign		= 1,
		.flags		= MDP_FMT_FLAG_OUTPUT | MDP_FMT_FLAG_CAPTURE,
	}
};

static const struct mdp_limit mdp_def_limit = {
	.out_limit = {
		.wmin	= 16,
		.hmin	= 16,
		.wmax	= 8176,
		.hmax	= 8176,
	},
	.cap_limit = {
		.wmin	= 2,
		.hmin	= 2,
		.wmax	= 8176,
		.hmax	= 8176,
	},
	.h_scale_up_max = 32,
	.v_scale_up_max = 32,
	.h_scale_down_max = 20,
	.v_scale_down_max = 128,
};

static const struct mdp_format *mdp_find_fmt(u32 pixelformat, u32 type)
{
	u32 i, flag;

	flag = V4L2_TYPE_IS_OUTPUT(type) ? MDP_FMT_FLAG_OUTPUT :
					MDP_FMT_FLAG_CAPTURE;
	for (i = 0; i < ARRAY_SIZE(mdp_formats); ++i) {
		if (!(mdp_formats[i].flags & flag))
			continue;
		if (mdp_formats[i].pixelformat == pixelformat)
			return &mdp_formats[i];
	}
	return NULL;
}

static const struct mdp_format *mdp_find_fmt_by_index(u32 index, u32 type)
{
	u32 i, flag, num = 0;

	flag = V4L2_TYPE_IS_OUTPUT(type) ? MDP_FMT_FLAG_OUTPUT :
					MDP_FMT_FLAG_CAPTURE;
	for (i = 0; i < ARRAY_SIZE(mdp_formats); ++i) {
		if (!(mdp_formats[i].flags & flag))
			continue;
		if (index == num)
			return &mdp_formats[i];
		num++;
	}
	return NULL;
}

enum mdp_ycbcr_profile mdp_map_ycbcr_prof_mplane(struct v4l2_format *f,
						 u32 mdp_color)
{
	struct v4l2_pix_format_mplane *pix_mp = &f->fmt.pix_mp;

	if (MDP_COLOR_IS_RGB(mdp_color))
		return MDP_YCBCR_PROFILE_FULL_BT601;

	switch (pix_mp->colorspace) {
	case V4L2_COLORSPACE_JPEG:
		return MDP_YCBCR_PROFILE_JPEG;
	case V4L2_COLORSPACE_REC709:
	case V4L2_COLORSPACE_DCI_P3:
		if (pix_mp->quantization == V4L2_QUANTIZATION_FULL_RANGE)
			return MDP_YCBCR_PROFILE_FULL_BT709;
		return MDP_YCBCR_PROFILE_BT709;
	case V4L2_COLORSPACE_BT2020:
		if (pix_mp->quantization == V4L2_QUANTIZATION_FULL_RANGE)
			return MDP_YCBCR_PROFILE_FULL_BT2020;
		return MDP_YCBCR_PROFILE_BT2020;
	default:
		if (pix_mp->quantization == V4L2_QUANTIZATION_FULL_RANGE)
			return MDP_YCBCR_PROFILE_FULL_BT601;
		return MDP_YCBCR_PROFILE_BT601;
	}
}

static void mdp_bound_align_image(u32 *w, unsigned int wmin, unsigned int wmax,
				  unsigned int walign,
				u32 *h, unsigned int hmin, unsigned int hmax,
				unsigned int halign, unsigned int salign)
{
	unsigned int org_w, org_h, wstep, hstep;

	org_w = *w;
	org_h = *h;
	v4l_bound_align_image(w, wmin, wmax, walign, h, hmin, hmax, halign,
			      salign);

	wstep = 1 << walign;
	hstep = 1 << halign;
	if (*w < org_w && (*w + wstep) <= wmax)
		*w += wstep;
	if (*h < org_h && (*h + hstep) <= hmax)
		*h += hstep;
}

static int mdp_clamp_align(s32 *x, int min, int max, unsigned int align)
{
	unsigned int mask;

	if (min < 0 || max < 0)
		return -ERANGE;

	/* Bits that must be zero to be aligned */
	mask = ~((1 << align) - 1);

	min = 0 ? 0 : ((min + ~mask) & mask);
	max = max & mask;
	if ((unsigned int)min > (unsigned int)max)
		return -ERANGE;

	/* Clamp to aligned min and max */
	*x = clamp(*x, min, max);

	/* Round to nearest aligned value */
	if (align)
		*x = (*x + (1 << (align - 1))) & mask;
	return 0;
}

int mdp_enum_fmt_mplane(struct v4l2_fmtdesc *f)
{
	const struct mdp_format *fmt;

	if (!V4L2_TYPE_IS_MULTIPLANAR(f->type))
		return -EINVAL;

	fmt = mdp_find_fmt_by_index(f->index, f->type);
	if (!fmt)
		return -EINVAL;

	/* f->description */
	f->pixelformat = fmt->pixelformat;
	return 0;
}

static u32 mdp_fmt_get_hyfbc_plane_size(u32 width, u32 height, u32 color)
{
	u32 yDataSize = 0;
	u32 cDataSize = 0;
	u32 yHeaderSize = 0;
	u32 cHeaderSize = 0;
	u32 yDataOfst = 0;
	u32 yHdrOfst = 0;
	u32 cDataOfst = 0;
	u32 cHdrOfst = 0;

	yDataSize = (((width + 63) >> 6) << 6) * (((height + 63) >> 6) << 6);
	yHeaderSize = yDataSize >> 6;
	if (MDP_COLOR_IS_10BIT_PACKED(color))
	{
		yDataSize = (yDataSize * 6) >> 2;
	}
	cDataSize = yDataSize >> 1;
	cHeaderSize = (((yHeaderSize >> 1) + 63) >> 6) << 6;

	// Setup source buffer base
	yDataOfst = ((yHeaderSize + 4095) >> 12) << 12; // align 4k
	yHdrOfst = yDataOfst - yHeaderSize;
	cDataOfst = ((yDataOfst + yDataSize + cHeaderSize + 4095) >> 12) << 12; // align 4k
	cHdrOfst = cDataOfst - cHeaderSize;

	return (cDataOfst + cDataSize);
}

static u32 mdp_fmt_get_afbc_plane_size(u32 width, u32 height, u32 color)
{
	u32 align_w = ((width + 31) >> 5) << 5;
	u32 align_h = ((height + 31) >> 5) << 5;
	if(MDP_COLOR_IS_10BIT_PACKED(color))
	{
		return ((align_w >> 4) * (align_h >> 4) * (16+512));
	}
	else
	{
		return ((align_w >> 4) * (align_h >> 4) * (16+384));
	}
}

const struct mdp_format *mdp_try_fmt_mplane(struct v4l2_format *f,
					    struct mdp_frameparam *param,
					    u32 ctx_id)
{
	struct v4l2_pix_format_mplane *pix_mp = &f->fmt.pix_mp;
	const struct mdp_format *fmt;
	const struct mdp_pix_limit *pix_limit;
	u32 wmin, wmax, hmin, hmax, org_w, org_h;
	unsigned int i;
	u32 ysize;
	u32 exsize;

	if (!V4L2_TYPE_IS_MULTIPLANAR(f->type))
		return NULL;

	fmt = mdp_find_fmt(pix_mp->pixelformat, f->type);
	if (!fmt)
		fmt = mdp_find_fmt_by_index(0, f->type);
	if (!fmt) {
		mdp_dbg(0, "[%d] pixelformat %c%c%c%c invalid", ctx_id,
			(pix_mp->pixelformat & 0xff),
			(pix_mp->pixelformat >>  8) & 0xff,
			(pix_mp->pixelformat >> 16) & 0xff,
			(pix_mp->pixelformat >> 24) & 0xff);
		return NULL;
	}

	pix_mp->field = V4L2_FIELD_NONE;
	pix_mp->flags = 0;
	pix_mp->pixelformat = fmt->pixelformat;
	if (!V4L2_TYPE_IS_OUTPUT(f->type)) {
		pix_mp->colorspace = param->colorspace;
		pix_mp->xfer_func = param->xfer_func;
		pix_mp->ycbcr_enc = param->ycbcr_enc;
		pix_mp->quantization = param->quant;
	}
	memset(pix_mp->reserved, 0, sizeof(pix_mp->reserved));

	pix_limit = V4L2_TYPE_IS_OUTPUT(f->type) ? &param->limit->out_limit :
		&param->limit->cap_limit;
	wmin = pix_limit->wmin;
	wmax = pix_limit->wmax;
	hmin = pix_limit->hmin;
	hmax = pix_limit->hmax;
	org_w = pix_mp->width;
	org_h = pix_mp->height;

	mdp_bound_align_image(&pix_mp->width, wmin, wmax, fmt->walign,
			      &pix_mp->height, hmin, hmax, fmt->halign,
				fmt->salign);
	if (org_w != pix_mp->width || org_h != pix_mp->height)
		mdp_dbg(1, "[%d] size change: %ux%u to %ux%u", ctx_id,
			org_w, org_h, pix_mp->width, pix_mp->height);

	if (pix_mp->num_planes && pix_mp->num_planes != fmt->num_planes)
		mdp_dbg(1, "[%d] num of planes change: %u to %u", ctx_id,
			pix_mp->num_planes, fmt->num_planes);

	pix_mp->num_planes = fmt->num_planes;

	for (i = 0; i < pix_mp->num_planes; ++i) {
		u32 min_bpl = (pix_mp->width * fmt->row_depth[i]) / 8;
		u32 bpl = pix_mp->plane_fmt[i].bytesperline;
		u32 si;

		if (bpl < min_bpl)
			bpl = min_bpl;
		si = (bpl * pix_mp->height * fmt->depth[i]) / fmt->row_depth[i];

		if(MDP_COLOR_IS_HYFBC_COMPRESS(fmt->mdp_color))
		{
			si = mdp_fmt_get_hyfbc_plane_size(pix_mp->width,
				pix_mp->height,fmt->mdp_color);
		}
		else if(MDP_COLOR_IS_COMPRESS(fmt->mdp_color))
		{
			si = mdp_fmt_get_afbc_plane_size(pix_mp->width,
				pix_mp->height,fmt->mdp_color);
		}
		else if(MDP_COLOR_IS_UFP(fmt->mdp_color))
		{
			if(i == 0)
				ysize = si;

			exsize = (((ysize + 255) >> 8) + 128);
			exsize = ((exsize + 63) >> 6) << 6;

			if(i == 1)
			{
				exsize = exsize / 2 + 128;
				exsize = ((exsize + 15) >> 4) << 4;
			}
			si += exsize;
		}

		pix_mp->plane_fmt[i].bytesperline = bpl;
		if (pix_mp->plane_fmt[i].sizeimage < si)
			pix_mp->plane_fmt[i].sizeimage = si;
		memset(pix_mp->plane_fmt[i].reserved, 0,
		       sizeof(pix_mp->plane_fmt[i].reserved));
		mdp_dbg(2, "[%d] p%u, bpl:%u (%u), sizeimage:%u (%u)", ctx_id,
			i, bpl, min_bpl, pix_mp->plane_fmt[i].sizeimage, si);
	}

	return fmt;
}
static int mdp_clamp_start(s32 *x, int min, int max, unsigned int align,
			   u32 flags)
{
	if (flags & V4L2_SEL_FLAG_GE)
		max = *x;
	if (flags & V4L2_SEL_FLAG_LE)
		min = *x;
	return mdp_clamp_align(x, min, max, align);
}

static int mdp_clamp_end(s32 *x, int min, int max, unsigned int align,
			 u32 flags)
{
	if (flags & V4L2_SEL_FLAG_GE)
		min = *x;
	if (flags & V4L2_SEL_FLAG_LE)
		max = *x;
	return mdp_clamp_align(x, min, max, align);
}

int mdp_try_crop(struct v4l2_rect *r, const struct v4l2_selection *s,
		 struct mdp_frame *frame, u32 ctx_id)
{
	s32 left, top, right, bottom;
	u32 framew, frameh, walign, halign;
	int ret;

	mdp_dbg(2, "[%d] target:%d, set:(%d,%d) %ux%u", ctx_id, s->target,
		s->r.left, s->r.top, s->r.width, s->r.height);

	left = s->r.left;
	top = s->r.top;
	right = s->r.left + s->r.width;
	bottom = s->r.top + s->r.height;
	framew = frame->format.fmt.pix_mp.width;
	frameh = frame->format.fmt.pix_mp.height;

	if (mdp_target_is_crop(s->target)) {
		walign = 1;
		halign = 1;
	} else {
		walign = frame->mdp_fmt->walign;
		halign = frame->mdp_fmt->halign;
	}

	mdp_dbg(2, "[%d] align:%u,%u, bound:%ux%u", ctx_id,
		walign, halign, framew, frameh);

	ret = mdp_clamp_start(&left, 0, right, walign, s->flags);
	if (ret)
		return ret;
	ret = mdp_clamp_start(&top, 0, bottom, halign, s->flags);
	if (ret)
		return ret;
	ret = mdp_clamp_end(&right, left, framew, walign, s->flags);
	if (ret)
		return ret;
	ret = mdp_clamp_end(&bottom, top, frameh, halign, s->flags);
	if (ret)
		return ret;

	r->left = left;
	r->top = top;
	r->width = right - left;
	r->height = bottom - top;

	mdp_dbg(2, "[%d] crop:(%d,%d) %ux%u", ctx_id,
		r->left, r->top, r->width, r->height);
	return 0;
}

int mdp_check_scaling_ratio(const struct v4l2_rect *crop,
			    const struct v4l2_rect *compose, s32 rotation,
	const struct mdp_limit *limit)
{
	u32 crop_w, crop_h, comp_w, comp_h;

	crop_w = crop->width;
	crop_h = crop->height;
	if (90 == rotation || 270 == rotation) {
		comp_w = compose->height;
		comp_h = compose->width;
	} else {
		comp_w = compose->width;
		comp_h = compose->height;
	}

	if ((crop_w / comp_w) > limit->h_scale_down_max ||
	    (crop_h / comp_h) > limit->v_scale_down_max ||
	    (comp_w / crop_w) > limit->h_scale_up_max ||
	    (comp_h / crop_h) > limit->v_scale_up_max)
		return -ERANGE;
	return 0;
}

/* Stride that is accepted by MDP HW */
static u32 mdp_fmt_get_stride(const struct mdp_format *fmt,
			      u32 bytesperline, unsigned int plane)
{
	enum mdp_color c = fmt->mdp_color;
	u32 stride;

	if(MDP_COLOR_IS_COMPRESS(c)) {
		bytesperline = ((bytesperline + 31) >> 5) << 5;
		stride = (bytesperline * MDP_COLOR_BITS_PER_PIXEL(c))
			/ fmt->row_depth[0];
	}
	else {
		stride = (bytesperline * MDP_COLOR_BITS_PER_PIXEL(c))
			/ fmt->row_depth[0];
	}

	if (plane == 0)
		return stride;
	if (plane < MDP_COLOR_GET_PLANE_COUNT(c)) {
		if (MDP_COLOR_IS_BLOCK_MODE(c))
			stride = stride / 2;
		return stride;
	}
	return 0;
}

/* Stride that is accepted by MDP HW of format with contiguous planes */
static u32 mdp_fmt_get_stride_contig(const struct mdp_format *fmt,
				     u32 pix_stride, unsigned int plane)
{
	enum mdp_color c = fmt->mdp_color;
	u32 stride = pix_stride;

	if (plane == 0)
		return stride;
	if (plane < MDP_COLOR_GET_PLANE_COUNT(c)) {
		stride = stride >> MDP_COLOR_GET_H_SUBSAMPLE(c);
		if (MDP_COLOR_IS_UV_COPLANE(c) && !MDP_COLOR_IS_BLOCK_MODE(c))
			stride = stride * 2;
		return stride;
	}
	return 0;
}

/* Plane size that is accepted by MDP HW */
static u32 mdp_fmt_get_plane_size(const struct mdp_format *fmt,
				  u32 stride, u32 height, unsigned int plane)
{
	enum mdp_color c = fmt->mdp_color;
	u32 bytesperline;

	bytesperline = (stride * fmt->row_depth[0])
		/ MDP_COLOR_BITS_PER_PIXEL(c);
	if (plane == 0)
		return bytesperline * height;
	if (plane < MDP_COLOR_GET_PLANE_COUNT(c)) {
		height = height >> MDP_COLOR_GET_V_SUBSAMPLE(c);
		if (MDP_COLOR_IS_BLOCK_MODE(c))
			bytesperline = bytesperline * 2;
		return bytesperline * height;
	}
	return 0;
}

void mdp_set_scenario(struct img_ipi_frameparam *param,
			struct mdp_frame *frame)
{
	u32 width = frame->format.fmt.pix_mp.width;
	u32 height = frame->format.fmt.pix_mp.height;

	if((width * height) >= (1920 * 1080))
	{
		param->type = MDP_STREAM_TYPE_DUAL_BITBLT;
	}
	mdp_dbg(2, "Scenario: %d\n",param->type);
}

static void mdp_set_hyfbc_patch(struct img_image_buffer *b,
			       struct mdp_frame *frame, struct vb2_buffer *vb)
{
#define _DUMP_BUFF(st, sz) \
do \
{ \
	uint8_t *_stva = (uint8_t *)st; \
	uint8_t *_edva = (uint8_t *)(_stva+sz); \
	mdp_dbg(0, "dump range[%p][%p] \n",_stva,_edva); \
	while(_stva < _edva) { \
		mdp_dbg(0, "[%p] [%02x][%02x][%02x][%02x][%02x][%02x][%02x][%02x] [%02x][%02x][%02x][%02x][%02x][%02x][%02x][%02x] \n", \
			_stva, \
			*(_stva+0), *(_stva+1), *(_stva+2), *(_stva+3), \
			*(_stva+4), *(_stva+5), *(_stva+6), *(_stva+7), \
			*(_stva+8), *(_stva+9), *(_stva+10), *(_stva+11),   \
			*(_stva+12), *(_stva+13), *(_stva+14), *(_stva+15)); \
		_stva+=16; \
	} \
}while(0)

	uint32_t src_width;
	uint32_t src_height;
	uint32_t src_width_stride;
	uint32_t src_height_stride;
	uint32_t pitch_in_mb;
	uint32_t pic_width_in_mb;
	uint32_t pic_height_in_mb;
	uint32_t byte_per_mb_row;
	uint32_t yDataSize;
	uint32_t yHeaderSize;
	uint32_t cDataSize;
	uint32_t cHeaderSize;
	uint32_t srcBufSize;
	uint32_t srcDataSize;
	uintptr_t yDataAddr;
	uintptr_t yHeaderAddr;
	uintptr_t cDataAddr;
	uintptr_t cHeaderAddr;
	uintptr_t init_start_byte;

	int i;
	void *va_base;
	uint32_t va_size = b->format.plane_fmt[0].size;

	src_width = frame->format.fmt.pix_mp.width;
	src_height = frame->format.fmt.pix_mp.height;
	src_width_stride = frame->stride.width;
	src_height_stride = frame->stride.height;

	if (MDP_COLOR_IS_HYFBC_COMPRESS(frame->mdp_fmt->mdp_color) &&
		src_width % 32 != 0)
	{
		mdp_dbg(1, "src[%d %d] stride[%d %d] f[%x] 10b[%d] 10bPack[%d] \n",
			src_width,
			src_height,
			src_width_stride,
			src_height_stride,
			frame->mdp_fmt->mdp_color,
			MDP_COLOR_IS_10BIT(frame->mdp_fmt->mdp_color),
			MDP_COLOR_IS_10BIT_PACKED(frame->mdp_fmt->mdp_color));

		/* Addressing */
		va_base = vb2_plane_vaddr(vb, 0);
		if(!va_base)
		{
			mdp_dbg(0, "[%s] Error: vb2_plane_vaddr\n",__FUNCTION__);
			return;
		}

		/* Calculate Offset */
		yDataSize = (((src_width_stride + 63) >> 6) << 6) * (((src_height_stride + 63) >> 6) << 6);
		yHeaderSize = yDataSize >> 6;
		if (MDP_COLOR_IS_10BIT_PACKED(frame->mdp_fmt->mdp_color))
		{
			yDataSize = (yDataSize * 6) >> 2;
		}
		cDataSize = yDataSize >> 1;
		cHeaderSize = (((yHeaderSize >> 1) + 63) >> 6) << 6;
		yDataAddr = (((uintptr_t)va_base + yHeaderSize + 4095) >> 12) << 12;
		yHeaderAddr = yDataAddr - yHeaderSize;
		cDataAddr = ((yDataAddr + yDataSize + cHeaderSize + 4095) >> 12) << 12;
		cHeaderAddr = cDataAddr - cHeaderSize;

		mdp_dbg(1, "Y: HdrAddr[0x%08x] HdrSz[0x%08x] DataAddr[0x%08x] DataSz[0x%08x] \n",
				yHeaderAddr, yHeaderSize, yDataAddr, yDataSize);
		mdp_dbg(1, "C: HdrAddr[0x%08x] HdrSz[0x%08x] DataAddr[0x%08x] DataSz[0x%08x] \n",
				cHeaderAddr, cHeaderSize, cDataAddr, cDataSize);
		mdp_dbg(1, "SrcBuf Base[0x%08x], Sz[0x%08x]\n",
				va_base, va_size);

		return;

		srcBufSize = va_size;
		srcDataSize = yHeaderSize + yDataSize + cHeaderSize + cDataSize;
		if(srcDataSize > srcBufSize)
		{
			mdp_dbg(1, "Warning !! buffer size not match. Data[%x] Src[%x]\n",
				srcDataSize, srcBufSize);
		}

		/* Fill in Y header */
		pic_width_in_mb = CEIL(src_width , 16);
		pic_height_in_mb = CEIL(src_height, 16);

		pitch_in_mb = CEIL(ALIGN_UP(src_width_stride, 32), 16);
		byte_per_mb_row = pitch_in_mb * BYTE_PER_MB_Y;

		mdp_dbg(1, "width_in_mb[%d] height_in_mb[%d] pitch_in_mb[%d] byte_per_mb_row[%d]\n",
			pic_width_in_mb, pic_height_in_mb, pitch_in_mb, byte_per_mb_row);

		for (i=0 ; i<pic_height_in_mb ; i++) // loop of MB row
		{
			init_start_byte = yHeaderAddr + (pic_width_in_mb*BYTE_PER_MB_Y) + (i*byte_per_mb_row);
			if (MDP_COLOR_IS_10BIT(frame->mdp_fmt->mdp_color))
				*(uint32_t *)init_start_byte = 0xcf27cf27;
			else
				*(uint32_t *)init_start_byte = 0x1fbf1fbf;
		}

		/* Fill in C header */
		pitch_in_mb = CEIL(ALIGN_UP(src_width_stride, 32), 16);
		byte_per_mb_row = pitch_in_mb * BYTE_PER_MB_C;

		mdp_dbg(1, "width_in_mb[%d] height_in_mb[%d] pitch_in_mb[%d] byte_per_mb_row[%d]\n",
				pic_width_in_mb, pic_height_in_mb, pitch_in_mb, byte_per_mb_row);

		for (i=0 ; i<pic_height_in_mb ; i++) // loop of MB row
		{
			init_start_byte = cHeaderAddr + (pic_width_in_mb*BYTE_PER_MB_C) + (i*byte_per_mb_row);
			if (MDP_COLOR_IS_10BIT(frame->mdp_fmt->mdp_color))
				*(uint16_t *)init_start_byte = 0xcf27;
			else
				*(uint16_t *)init_start_byte = 0x1fbf;
		}

#if DMA_HYFBC_HWPATCH_DUMP
		/* Dump New Header */
		mdp_dbg(0, "Dump Y hdr [%x][%x]\n", yHeaderAddr, yHeaderSize);
		_DUMP_BUFF(yHeaderAddr, yHeaderSize);

		mdp_dbg(0, "Dump C hdr [%x][%x]\n", cHeaderAddr, cHeaderSize);
		_DUMP_BUFF(cHeaderAddr, cHeaderSize);
#endif
    }

}

static void mdp_prepare_buffer(struct img_image_buffer *b,
			       struct mdp_frame *frame, struct vb2_buffer *vb)
{
	struct v4l2_pix_format_mplane *pix_mp = &frame->format.fmt.pix_mp;
	unsigned int i;
	u32 exsize;

	b->format.colorformat = frame->mdp_fmt->mdp_color;
	b->format.ycbcr_prof = frame->ycbcr_prof;
	for (i = 0; i < pix_mp->num_planes; ++i) {
		u32 stride = mdp_fmt_get_stride(frame->mdp_fmt,
			pix_mp->plane_fmt[i].bytesperline, i);

		b->format.plane_fmt[i].stride = stride;
		/*
		 * TODO(crbug.com/901264): The way to pass an offset within a
		 * DMA-buf is not defined in V4L2 specification, so we abuse
		 * data_offset for now. Fix it when we have the right interface,
		 * including any necessary validation and potential alignment
		 * issues.
		 */
		b->format.plane_fmt[i].size =
			mdp_fmt_get_plane_size(frame->mdp_fmt, stride,
					       pix_mp->height, i) -
					       vb->planes[i].data_offset;

		if(MDP_COLOR_IS_HYFBC_COMPRESS(b->format.colorformat))
		{
			b->format.plane_fmt[i].size =
				mdp_fmt_get_hyfbc_plane_size(pix_mp->width,
					pix_mp->height, b->format.colorformat);
		}
		else if(MDP_COLOR_IS_COMPRESS(b->format.colorformat))
		{
			b->format.plane_fmt[i].size =
				mdp_fmt_get_afbc_plane_size(pix_mp->width,
					pix_mp->height, b->format.colorformat);
		}
		else if(MDP_COLOR_IS_UFP(b->format.colorformat))
		{
			exsize = (((b->format.plane_fmt[0].size + 255)>>8) + 128);
			exsize = ((exsize + 63) >> 6) << 6;

			if(i == 1)
			{
				exsize = exsize / 2 + 128;
				exsize = ((exsize + 15) >> 4) << 4;
			}
			b->format.plane_fmt[i].size += exsize;
		}

		b->iova[i] = vb2_dma_contig_plane_dma_addr(vb, i) +
			     vb->planes[i].data_offset;
	}
	for (; i < MDP_COLOR_GET_PLANE_COUNT(b->format.colorformat); ++i) {
		u32 stride = mdp_fmt_get_stride_contig(frame->mdp_fmt,
			b->format.plane_fmt[0].stride, i);

		b->format.plane_fmt[i].stride = stride;
		b->format.plane_fmt[i].size =
			mdp_fmt_get_plane_size(frame->mdp_fmt, stride,
					       pix_mp->height, i);

		if(MDP_COLOR_IS_HYFBC_COMPRESS(b->format.colorformat))
		{
			b->format.plane_fmt[i].size =
				mdp_fmt_get_hyfbc_plane_size(pix_mp->width,
					pix_mp->height, b->format.colorformat);
		}
		else if(MDP_COLOR_IS_COMPRESS(b->format.colorformat))
		{
			b->format.plane_fmt[i].size =
				mdp_fmt_get_afbc_plane_size(pix_mp->width,
					pix_mp->height, b->format.colorformat);
		}
		else if(MDP_COLOR_IS_UFP(b->format.colorformat))
		{
			exsize = (((b->format.plane_fmt[0].size + 255)>>8) + 128);
			exsize = ((exsize + 63) >> 6) << 6;

			if(i == 1)
			{
				exsize = exsize / 2 + 128;
				exsize = ((exsize + 15) >> 4) << 4;
			}
			b->format.plane_fmt[i].size += exsize;
		}
		b->iova[i] = b->iova[i - 1] + b->format.plane_fmt[i - 1].size;
	}
	b->usage = frame->usage;
}

void mdp_set_src_config(struct img_input *in,
			struct mdp_frame *frame, struct vb2_buffer *vb)
{
	in->buffer.format.width = frame->format.fmt.pix_mp.width;
	in->buffer.format.height = frame->format.fmt.pix_mp.height;
	mdp_prepare_buffer(&in->buffer, frame, vb);
	mdp_set_hyfbc_patch(&in->buffer, frame, vb);

	/* in->flags |= ; */	/* HDR, DRE, dither */
}

static u32 mdp_to_fixed(u32 *r, struct v4l2_fract *f)
{
	u32 q;

	if (f->denominator == 0) {
		*r = 0;
		return 0;
	}

	q = f->numerator / f->denominator;
	*r = div_u64(((u64)f->numerator - q * f->denominator) <<
		     IMG_SUBPIXEL_SHIFT, f->denominator);
	return q;
}

static void mdp_set_src_crop(struct img_crop *c, struct mdp_crop *crop)
{
	c->left = crop->c.left
		+ mdp_to_fixed(&c->left_subpix, &crop->left_subpix);
	c->top = crop->c.top
		+ mdp_to_fixed(&c->top_subpix, &crop->top_subpix);
	c->width = crop->c.width
		+ mdp_to_fixed(&c->width_subpix, &crop->width_subpix);
	c->height = crop->c.height
		+ mdp_to_fixed(&c->height_subpix, &crop->height_subpix);
}

static void mdp_set_orientation(struct img_output *out,
				s32 rotation, bool hflip, bool vflip)
{
	u8 flip = 0;

	if (hflip)
		flip ^= 1;
	if (vflip) {
		/*
		 * A vertical flip is equivalent to
		 * a 180-degree rotation with a horizontal flip
		 */
		rotation += 180;
		flip ^= 1;
	}

	out->rotation = rotation % 360;
	if (flip != 0)
		out->flags |= IMG_CTRL_FLAG_HFLIP;
	else
		out->flags &= ~IMG_CTRL_FLAG_HFLIP;
}

void mdp_set_dst_config(struct img_output *out,
			struct mdp_frame *frame, struct vb2_buffer *vb)
{
	out->buffer.format.width = frame->compose.width;
	out->buffer.format.height = frame->compose.height;
	mdp_prepare_buffer(&out->buffer, frame, vb);
	mdp_set_src_crop(&out->crop, &frame->crop);

	mdp_set_orientation(out, frame->rotation, frame->hflip, frame->vflip);

	/* out->flags |= ; */	/* sharpness, dither */
}

int mdp_frameparam_init(struct mdp_frameparam *param)
{
	struct mdp_frame *frame;

	if (!param)
		return -EINVAL;

	INIT_LIST_HEAD(&param->list);
	mutex_init(&param->state_lock);
	param->limit = &mdp_def_limit;
	param->type = MDP_STREAM_TYPE_BITBLT;

	frame = &param->output;
	frame->format.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	frame->mdp_fmt = mdp_try_fmt_mplane(&frame->format, param, 0);
	frame->ycbcr_prof =
		mdp_map_ycbcr_prof_mplane(&frame->format,
					  frame->mdp_fmt->mdp_color);
	frame->usage = MDP_BUFFER_USAGE_HW_READ;

	param->num_captures = 1;
	frame = &param->captures[0];
	frame->format.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	frame->mdp_fmt = mdp_try_fmt_mplane(&frame->format, param, 0);
	frame->ycbcr_prof =
		mdp_map_ycbcr_prof_mplane(&frame->format,
					  frame->mdp_fmt->mdp_color);
	frame->usage = MDP_BUFFER_USAGE_MDP;
	frame->crop.c.width = param->output.format.fmt.pix_mp.width;
	frame->crop.c.height = param->output.format.fmt.pix_mp.height;
	frame->compose.width = frame->format.fmt.pix_mp.width;
	frame->compose.height = frame->format.fmt.pix_mp.height;

	return 0;
}

