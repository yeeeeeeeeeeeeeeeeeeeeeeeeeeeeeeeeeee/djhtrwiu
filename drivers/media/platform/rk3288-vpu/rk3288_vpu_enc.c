/*
 * Rockchip RK3288 VPU codec driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Alpha Lin <Alpha.Lin@rock-chips.com>
 *	Jeffy Chen <jeffy.chen@rock-chips.com>
 *
 * Copyright (C) 2014 Google, Inc.
 *	Tomasz Figa <tfiga@chromium.org>
 *
 * Based on s5p-mfc driver by Samsung Electronics Co., Ltd.
 *
 * Copyright (c) 2010-2011 Samsung Electronics Co., Ltd.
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

#include "rk3288_vpu_common.h"

#include <linux/clk.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/sched.h>
#include <linux/version.h>
#include <linux/videodev2.h>
#include <media/v4l2-event.h>
#include <linux/workqueue.h>
#include <media/v4l2-ctrls.h>
#include <media/videobuf2-core.h>
#include <media/videobuf2-dma-sg.h>

#include "rk3288_vpu_enc.h"
#include "rk3288_vpu_hw.h"

#define DEF_SRC_FMT_ENC				V4L2_PIX_FMT_NV12
#define DEF_DST_FMT_ENC				V4L2_PIX_FMT_H264

#define V4L2_CID_PRIVATE_RK3288_HEADER		(V4L2_CID_CUSTOM_BASE + 0)
#define V4L2_CID_PRIVATE_RK3288_REG_PARAMS	(V4L2_CID_CUSTOM_BASE + 1)
#define V4L2_CID_PRIVATE_RK3288_HW_PARAMS	(V4L2_CID_CUSTOM_BASE + 2)
#define V4L2_CID_PRIVATE_RK3288_RET_PARAMS	(V4L2_CID_CUSTOM_BASE + 3)

/**
 * enum rk3288_vpu_enc_fmt - source format ID for hardware registers.
 */
enum rk3288_vpu_enc_fmt {
	RK3288_VPU_ENC_FMT_YUV420P,
	RK3288_VPU_ENC_FMT_YUV420SP,
	RK3288_VPU_ENC_FMT_YUYV422,
	RK3288_VPU_ENC_FMT_UYVY422,
};

static struct rk3288_vpu_fmt formats[] = {
	/* Source formats. */
	{
		.name = "4:2:0 3 planes Y/Cb/Cr",
		.fourcc = V4L2_PIX_FMT_YUV420M,
		.codec_mode = RK_VPU_CODEC_NONE,
		.num_planes = 3,
		.depth = { 8, 4, 4 },
		.hw_fmt = RK3288_VPU_ENC_FMT_YUV420P,
	},
	{
		.name = "4:2:0 2 plane Y/CbCr",
		.fourcc = V4L2_PIX_FMT_NV12M,
		.codec_mode = RK_VPU_CODEC_NONE,
		.num_planes = 2,
		.depth = { 8, 8 },
		.hw_fmt = RK3288_VPU_ENC_FMT_YUV420SP,
	},
	{
		.name = "4:2:2 1 plane YUYV",
		.fourcc = V4L2_PIX_FMT_YUYV,
		.codec_mode = RK_VPU_CODEC_NONE,
		.num_planes = 1,
		.depth = { 16 },
		.hw_fmt = RK3288_VPU_ENC_FMT_YUYV422,
	},
	{
		.name = "4:2:2 1 plane UYVY",
		.fourcc = V4L2_PIX_FMT_UYVY,
		.codec_mode = RK_VPU_CODEC_NONE,
		.num_planes = 1,
		.depth = { 16 },
		.hw_fmt = RK3288_VPU_ENC_FMT_UYVY422,
	},
	/* Destination formats. */
	{
		.name = "VP8 Encoded Stream",
		.fourcc = V4L2_PIX_FMT_VP8,
		.codec_mode = RK_VPU_CODEC_VP8E,
		.num_planes = 1,
	},
};

static struct rk3288_vpu_fmt *find_format(struct v4l2_format *f, bool bitstream)
{
	unsigned int i;

	vpu_debug(4, "...\n");

	for (i = 0; i < ARRAY_SIZE(formats); i++) {
		if (formats[i].fourcc != f->fmt.pix_mp.pixelformat)
			continue;
		if (bitstream && formats[i].codec_mode != RK_VPU_CODEC_NONE)
			return &formats[i];
		if (!bitstream && formats[i].codec_mode == RK_VPU_CODEC_NONE)
			return &formats[i];
	}

	return NULL;
}

/* Indices of controls that need to be accessed directly. */
enum {
	RK3288_VPU_ENC_CTRL_HEADER,
	RK3288_VPU_ENC_CTRL_REG_PARAMS,
	RK3288_VPU_ENC_CTRL_HW_PARAMS,
	RK3288_VPU_ENC_CTRL_RET_PARAMS,
};

static struct rk3288_vpu_control controls[] = {
	/* Private, per-frame controls. */
	[RK3288_VPU_ENC_CTRL_HEADER] = {
		.id = V4L2_CID_PRIVATE_RK3288_HEADER,
		.type = V4L2_CTRL_TYPE_PRIVATE,
		.name = "Rk3288 Private Header",
		.elem_size = RK3288_HEADER_SIZE,
		.max_stores = VIDEO_MAX_FRAME,
		.can_store = true,
	},
	[RK3288_VPU_ENC_CTRL_REG_PARAMS] = {
		.id = V4L2_CID_PRIVATE_RK3288_REG_PARAMS,
		.type = V4L2_CTRL_TYPE_PRIVATE,
		.name = "Rk3288 Private Reg Params",
		.elem_size = sizeof(struct rk3288_vp8e_reg_params),
		.max_stores = VIDEO_MAX_FRAME,
		.can_store = true,
	},
	[RK3288_VPU_ENC_CTRL_HW_PARAMS] = {
		.id = V4L2_CID_PRIVATE_RK3288_HW_PARAMS,
		.type = V4L2_CTRL_TYPE_PRIVATE,
		.name = "Rk3288 Private Hw Params",
		.elem_size = RK3288_HW_PARAMS_SIZE,
		.max_stores = VIDEO_MAX_FRAME,
		.can_store = true,
	},
	[RK3288_VPU_ENC_CTRL_RET_PARAMS] = {
		.id = V4L2_CID_PRIVATE_RK3288_RET_PARAMS,
		.type = V4L2_CTRL_TYPE_PRIVATE,
		.name = "Rk3288 Private Ret Params",
		.is_volatile = true,
		.is_read_only = true,
		.max_stores = VIDEO_MAX_FRAME,
		.elem_size = RK3288_RET_PARAMS_SIZE,
	},
	/* Generic controls. (currently ignored) */
	{
		.id = V4L2_CID_MPEG_VIDEO_GOP_SIZE,
		.type = V4L2_CTRL_TYPE_INTEGER,
		.minimum = 1,
		.maximum = 150,
		.step = 1,
		.default_value = 30,
	},
	{
		.id = V4L2_CID_MPEG_VIDEO_FRAME_RC_ENABLE,
		.type = V4L2_CTRL_TYPE_BOOLEAN,
		.minimum = 0,
		.maximum = 1,
		.step = 1,
		.default_value = 0,
	},
	{
		.id = V4L2_CID_MPEG_VIDEO_MB_RC_ENABLE,
		.type = V4L2_CTRL_TYPE_BOOLEAN,
		.minimum = 0,
		.maximum = 1,
		.step = 1,
		.default_value = 0,
	},
	{
		.id = V4L2_CID_MPEG_VIDEO_BITRATE,
		.type = V4L2_CTRL_TYPE_INTEGER,
		.minimum = 10000,
		.maximum = 288000000,
		.step = 1,
		.default_value = 2097152,
	},
	{
		.id = V4L2_CID_MPEG_VIDEO_H264_PROFILE,
		.type = V4L2_CTRL_TYPE_MENU,
		.minimum = V4L2_MPEG_VIDEO_H264_PROFILE_BASELINE,
		.maximum = V4L2_MPEG_VIDEO_H264_PROFILE_MULTIVIEW_HIGH,
		.default_value = V4L2_MPEG_VIDEO_H264_PROFILE_BASELINE,
		.menu_skip_mask = ~(
				(1 << V4L2_MPEG_VIDEO_H264_PROFILE_BASELINE) |
				(1 << V4L2_MPEG_VIDEO_H264_PROFILE_MAIN) |
				(1 << V4L2_MPEG_VIDEO_H264_PROFILE_HIGH)
			),
	},
	{
		.id = V4L2_CID_MPEG_VIDEO_H264_LEVEL,
		.type = V4L2_CTRL_TYPE_MENU,
		.minimum = V4L2_MPEG_VIDEO_H264_LEVEL_1_0,
		.maximum = V4L2_MPEG_VIDEO_H264_LEVEL_4_1,
		.default_value = V4L2_MPEG_VIDEO_H264_LEVEL_1_0,
	},
	{
		.id = V4L2_CID_MPEG_VIDEO_H264_MAX_QP,
		.type = V4L2_CTRL_TYPE_INTEGER,
		.minimum = 0,
		.maximum = 51,
		.step = 1,
		.default_value = 30,
	},
	{
		.id = V4L2_CID_MPEG_VIDEO_H264_MIN_QP,
		.type = V4L2_CTRL_TYPE_INTEGER,
		.minimum = 0,
		.maximum = 51,
		.step = 1,
		.default_value = 18,
	},
	{
		.id = V4L2_CID_MPEG_VIDEO_H264_8X8_TRANSFORM,
		.type = V4L2_CTRL_TYPE_BOOLEAN,
		.minimum = 0,
		.maximum = 1,
		.step = 1,
		.default_value = 0,
	},
	{
		.id = V4L2_CID_MPEG_VIDEO_H264_CPB_SIZE,
		.type = V4L2_CTRL_TYPE_INTEGER,
		.minimum = 0,
		.maximum = 288000,
		.step = 1,
		.default_value = 30000,
	},
	{
		.id = V4L2_CID_MPEG_VIDEO_H264_SEI_FRAME_PACKING,
		.type = V4L2_CTRL_TYPE_BOOLEAN,
		.minimum = 0,
		.maximum = 1,
		.step = 1,
		.default_value = 0,
	},
	{
		.id = V4L2_CID_MPEG_MFC51_VIDEO_FORCE_FRAME_TYPE,
		.type = V4L2_CTRL_TYPE_MENU,
		.name = "Force frame type",
		.minimum = V4L2_MPEG_MFC51_VIDEO_FORCE_FRAME_TYPE_DISABLED,
		.maximum = V4L2_MPEG_MFC51_VIDEO_FORCE_FRAME_TYPE_NOT_CODED,
		.default_value =
			V4L2_MPEG_MFC51_VIDEO_FORCE_FRAME_TYPE_DISABLED,
		.menu_skip_mask = 0,
	},
	/*
	 * This hardware does not support features provided by controls
	 * below, but they are required for compatibility with certain
	 * userspace software.
	 */
	{
		.id = V4L2_CID_MPEG_MFC51_VIDEO_RC_REACTION_COEFF,
		.type = V4L2_CTRL_TYPE_INTEGER,
		.name = "Rate Control Reaction Coeff.",
		.minimum = 1,
		.maximum = (1 << 16) - 1,
		.step = 1,
		.default_value = 1,
	},
	{
		.id = V4L2_CID_MPEG_VIDEO_HEADER_MODE,
		.type = V4L2_CTRL_TYPE_MENU,
		.minimum = V4L2_MPEG_VIDEO_HEADER_MODE_SEPARATE,
		.maximum = V4L2_MPEG_VIDEO_HEADER_MODE_JOINED_WITH_1ST_FRAME,
		.default_value = V4L2_MPEG_VIDEO_HEADER_MODE_SEPARATE,
		.menu_skip_mask = 0,
	},
	{
		.id = V4L2_CID_MPEG_MFC51_VIDEO_RC_FIXED_TARGET_BIT,
		.type = V4L2_CTRL_TYPE_BOOLEAN,
		.name = "Fixed Target Bit Enable",
		.minimum = 0,
		.maximum = 1,
		.default_value = 0,
		.step = 1,
		.menu_skip_mask = 0,
	},
	{
		.id = V4L2_CID_MPEG_VIDEO_B_FRAMES,
		.type = V4L2_CTRL_TYPE_INTEGER,
		.minimum = 0,
		.maximum = 2,
		.step = 1,
		.default_value = 0,
	},
	{
		.id = V4L2_CID_MPEG_VIDEO_H264_B_FRAME_QP,
		.type = V4L2_CTRL_TYPE_INTEGER,
		.minimum = 0,
		.maximum = 51,
		.step = 1,
		.default_value = 1,
	},
};

static int vidioc_querycap(struct file *file, void *priv,
			   struct v4l2_capability *cap)
{
	struct rk3288_vpu_dev *dev = video_drvdata(file);

	vpu_debug_enter();

	strlcpy(cap->driver, RK3288_VPU_ENC_NAME, sizeof(cap->driver));
	strlcpy(cap->card, dev->pdev->name, sizeof(cap->card));
	strlcpy(cap->bus_info, "platform:" RK3288_VPU_NAME,
		sizeof(cap->bus_info));

	/*
	 * This is only a mem-to-mem video device. The capture and output
	 * device capability flags are left only for backward compatibility
	 * and are scheduled for removal.
	 */
	cap->capabilities = V4L2_CAP_VIDEO_M2M_MPLANE | V4L2_CAP_STREAMING |
	    V4L2_CAP_VIDEO_CAPTURE_MPLANE | V4L2_CAP_VIDEO_OUTPUT_MPLANE;

	vpu_debug_leave();

	return 0;
}

static int vidioc_enum_fmt(struct v4l2_fmtdesc *f, bool mplane, bool out)
{
	struct rk3288_vpu_fmt *fmt;
	int i, j = 0;

	vpu_debug_enter();

	for (i = 0; i < ARRAY_SIZE(formats); ++i) {
		if (!mplane && formats[i].num_planes > 1)
			continue;
		else if (out && formats[i].codec_mode != RK_VPU_CODEC_NONE)
			continue;
		else if (!out && formats[i].codec_mode == RK_VPU_CODEC_NONE)
			continue;

		if (j == f->index) {
			fmt = &formats[i];
			strlcpy(f->description, fmt->name,
				sizeof(f->description));
			f->pixelformat = fmt->fourcc;

			vpu_debug_leave();

			return 0;
		}

		++j;
	}

	vpu_debug_leave();

	return -EINVAL;
}

static int vidioc_enum_fmt_vid_cap(struct file *file, void *pirv,
				   struct v4l2_fmtdesc *f)
{
	return vidioc_enum_fmt(f, false, false);
}

static int vidioc_enum_fmt_vid_cap_mplane(struct file *file, void *pirv,
					  struct v4l2_fmtdesc *f)
{
	return vidioc_enum_fmt(f, true, false);
}

static int vidioc_enum_fmt_vid_out(struct file *file, void *prov,
				   struct v4l2_fmtdesc *f)
{
	return vidioc_enum_fmt(f, false, true);
}

static int vidioc_enum_fmt_vid_out_mplane(struct file *file, void *prov,
					  struct v4l2_fmtdesc *f)
{
	return vidioc_enum_fmt(f, true, true);
}

static int vidioc_g_fmt(struct file *file, void *priv, struct v4l2_format *f)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);

	vpu_debug_enter();

	vpu_debug(4, "f->type = %d\n", f->type);

	switch (f->type) {
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		memcpy(&f->fmt.pix_mp, &ctx->dst_fmt, sizeof(f->fmt.pix_mp));
		break;

	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		memcpy(&f->fmt.pix_mp, &ctx->src_fmt, sizeof(f->fmt.pix_mp));
		break;

	default:
		vpu_err("invalid buf type\n");
		return -EINVAL;
	}

	vpu_debug_leave();

	return 0;
}

static int vidioc_try_fmt(struct file *file, void *priv, struct v4l2_format *f)
{
	struct rk3288_vpu_fmt *fmt;
	struct v4l2_pix_format_mplane *pix_fmt_mp = &f->fmt.pix_mp;
	char str[5];

	vpu_debug_enter();

	switch (f->type) {
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		vpu_debug(4, "%s\n", fmt2str(f->fmt.pix_mp.pixelformat, str));

		fmt = find_format(f, true);
		if (!fmt) {
			vpu_err("failed to try capture format\n");
			return -EINVAL;
		}

		if (pix_fmt_mp->plane_fmt[0].sizeimage == 0) {
			vpu_err("must be set encoding output size\n");
			return -EINVAL;
		}

		pix_fmt_mp->plane_fmt[0].bytesperline =
			pix_fmt_mp->plane_fmt[0].sizeimage;
		break;

	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		vpu_debug(4, "%s\n", fmt2str(f->fmt.pix_mp.pixelformat, str));

		fmt = find_format(f, false);
		if (!fmt) {
			vpu_err("failed to try output format\n");
			return -EINVAL;
		}

		if (fmt->num_planes != pix_fmt_mp->num_planes) {
			vpu_err("plane number mismatches on output format\n");
			return -EINVAL;
		}

		v4l_bound_align_image(&pix_fmt_mp->width, 8, 1920, 1,
				      &pix_fmt_mp->height, 4, 1080, 1, 0);
		break;

	default:
		vpu_err("invalid buf type\n");
		return -EINVAL;
	}

	vpu_debug_leave();

	return 0;
}

static int vidioc_s_fmt(struct file *file, void *priv, struct v4l2_format *f)
{
	struct v4l2_pix_format_mplane *pix_fmt_mp = &f->fmt.pix_mp;
	struct rk3288_vpu_dev *dev = video_drvdata(file);
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	unsigned int mb_width, mb_height;
	struct rk3288_vpu_fmt *fmt;
	int ret = 0;
	int i;

	vpu_debug_enter();

	ret = vidioc_try_fmt(file, priv, f);
	if (ret)
		goto out;

	if (ctx->vq_src.streaming || ctx->vq_dst.streaming
	    || test_bit(VPU_CTX_CAP_REQBUFS, &ctx->state)
	    || test_bit(VPU_CTX_OUT_REQBUFS, &ctx->state)) {
		v4l2_err(&dev->v4l2_dev, "%s queue busy\n", __func__);
		ret = -EBUSY;
		goto out;
	}

	switch (f->type) {
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		ctx->vpu_dst_fmt = find_format(f, true);
		pix_fmt_mp->plane_fmt[0].bytesperline = 0;

		memcpy(&ctx->dst_fmt, pix_fmt_mp, sizeof(ctx->dst_fmt));

		ctx->dst_bufs_cnt = 0;
		break;

	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		fmt = find_format(f, false);
		ctx->vpu_src_fmt = fmt;

		mb_width = MB_WIDTH(pix_fmt_mp->width);
		mb_height = MB_HEIGHT(pix_fmt_mp->height);

		vpu_debug(0, "OUTPUT codec mode: %d\n", fmt->codec_mode);
		vpu_debug(0, "fmt - w: %d, h: %d, mb - w: %d, h: %d\n",
			  pix_fmt_mp->width, pix_fmt_mp->width,
			  mb_width, mb_height);

		for (i = 0; i < fmt->num_planes; ++i) {
			pix_fmt_mp->plane_fmt[i].bytesperline =
				ALIGN(pix_fmt_mp->width, MB_DIM)
				* fmt->depth[i] / 8;
			pix_fmt_mp->plane_fmt[i].sizeimage =
				pix_fmt_mp->plane_fmt[i].bytesperline
				* mb_height * MB_DIM;
			if (i != 0)
				pix_fmt_mp->plane_fmt[i].sizeimage /= 2;
		}

		memcpy(&ctx->src_fmt, pix_fmt_mp, sizeof(ctx->src_fmt));

		ctx->src_bufs_cnt = 0;
		break;

	default:
		vpu_err("invalid buf type\n");
		return -EINVAL;
	}

out:
	vpu_debug_leave();

	return ret;
}

static int vidioc_reqbufs(struct file *file, void *priv,
			  struct v4l2_requestbuffers *reqbufs)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	int ret = 0;

	vpu_debug_enter();

	/* if memory is not mmap or userptr return error */
	if ((reqbufs->memory != V4L2_MEMORY_MMAP) &&
	    (reqbufs->memory != V4L2_MEMORY_USERPTR)) {
		ret = -EINVAL;
		goto out;
	}

	switch (reqbufs->type) {
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		vpu_debug(4, "\n");

		ret = vb2_reqbufs(&ctx->vq_dst, reqbufs);
		if (ret != 0) {
			vpu_err("error in vb2_reqbufs() for E(D)\n");
			return ret;
		}

		if (reqbufs->count)
			set_bit(VPU_CTX_CAP_REQBUFS, &ctx->state);
		else
			clear_bit(VPU_CTX_CAP_REQBUFS, &ctx->state);
		break;

	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		vpu_debug(4, "memory type %d\n", reqbufs->memory);

		ret = vb2_reqbufs(&ctx->vq_src, reqbufs);
		if (ret != 0) {
			vpu_err("error in vb2_reqbufs() for E(S)\n");
			return ret;
		}

		if (reqbufs->count)
			set_bit(VPU_CTX_OUT_REQBUFS, &ctx->state);
		else
			clear_bit(VPU_CTX_OUT_REQBUFS, &ctx->state);
		break;

	default:
		vpu_err("invalid buf type\n");
		return -EINVAL;
	}

out:
	vpu_debug_leave();

	return ret;
}

static int vidioc_querybuf(struct file *file, void *priv,
			   struct v4l2_buffer *buf)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	int ret = 0;

	vpu_debug_enter();

	/* if memory is not mmap or userptr return error */
	if ((buf->memory != V4L2_MEMORY_MMAP) &&
	    (buf->memory != V4L2_MEMORY_USERPTR)) {
		ret = -EINVAL;
		goto out;
	}

	switch (buf->type) {
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		ret = vb2_querybuf(&ctx->vq_dst, buf);
		if (ret != 0) {
			vpu_err("error in vb2_querybuf() for E(D)\n");
			return ret;
		}

		buf->m.planes[0].m.mem_offset += DST_QUEUE_OFF_BASE;
		break;

	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		ret = vb2_querybuf(&ctx->vq_src, buf);
		if (ret != 0) {
			vpu_err("error in vb2_querybuf() for E(S)\n");
			return ret;
		}
		break;

	default:
		vpu_err("invalid buf type\n");
		return -EINVAL;
	}

out:
	vpu_debug_leave();

	return ret;
}

static int vidioc_qbuf(struct file *file, void *priv, struct v4l2_buffer *buf)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	int ret;
	int i;

	vpu_debug_enter();

	for (i = 0; i < buf->length; i++) {
		vpu_debug(4, "plane[%d]->length %d bytesused %d\n",
			  i, buf->m.planes[i].length,
			  buf->m.planes[i].bytesused);
	}

	switch (buf->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		ret = vb2_qbuf(&ctx->vq_src, buf);
		vpu_debug(4, "vb2_qbuf return %d\n", ret);
		break;

	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		ret = vb2_qbuf(&ctx->vq_dst, buf);
		vpu_debug(4, "vb2_qbuf return %d\n", ret);
		break;

	default:
		ret = -EINVAL;
	}

	vpu_debug_leave();

	return ret;
}

static int vidioc_dqbuf(struct file *file, void *priv, struct v4l2_buffer *buf)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	const struct v4l2_event ev = { .type = V4L2_EVENT_EOS };
	int ret;

	vpu_debug_enter();

	switch (buf->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		ret = vb2_dqbuf(&ctx->vq_src, buf, file->f_flags & O_NONBLOCK);
		break;

	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		ret = vb2_dqbuf(&ctx->vq_dst, buf, file->f_flags & O_NONBLOCK);
		if (ret == 0 && list_empty(&ctx->vq_dst.done_list))
			v4l2_event_queue_fh(&ctx->fh, &ev);
		break;

	default:
		ret = -EINVAL;
	}

	vpu_debug_leave();

	return ret;
}

static int vidioc_expbuf(struct file *file, void *priv,
			 struct v4l2_exportbuffer *eb)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	int ret;

	vpu_debug_enter();

	switch (eb->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		ret = vb2_expbuf(&ctx->vq_src, eb);
		break;

	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		ret = vb2_expbuf(&ctx->vq_dst, eb);
		break;

	default:
		ret = -EINVAL;
	}

	vpu_debug_leave();

	return ret;
}

static int vidioc_streamon(struct file *file, void *priv,
			   enum v4l2_buf_type type)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	int ret;

	vpu_debug_enter();

	switch (type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		ret = vb2_streamon(&ctx->vq_src, type);
		break;

	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		ret = vb2_streamon(&ctx->vq_dst, type);
		break;

	default:
		ret = -EINVAL;
	}

	vpu_debug_leave();

	return ret;
}

static int vidioc_streamoff(struct file *file, void *priv,
			    enum v4l2_buf_type type)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	int ret;

	vpu_debug_enter();

	switch (type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		ret = vb2_streamoff(&ctx->vq_src, type);
		break;

	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		ret = vb2_streamoff(&ctx->vq_dst, type);
		break;

	default:
		ret = -EINVAL;
	}

	vpu_debug_leave();

	return ret;
}

static int rk3288_vpu_enc_s_ctrl(struct v4l2_ctrl *ctrl)
{
	struct rk3288_vpu_ctx *ctx = ctrl_to_ctx(ctrl);
	struct rk3288_vpu_dev *dev = ctx->dev;
	int ret = 0;

	vpu_debug_enter();

	vpu_debug(4, "ctrl id %d\n", ctrl->id);

	switch (ctrl->id) {
	case V4L2_CID_MPEG_VIDEO_GOP_SIZE:
	case V4L2_CID_MPEG_VIDEO_BITRATE:
	case V4L2_CID_MPEG_VIDEO_H264_MAX_QP:
	case V4L2_CID_MPEG_VIDEO_H264_MIN_QP:
	case V4L2_CID_MPEG_VIDEO_FRAME_RC_ENABLE:
	case V4L2_CID_MPEG_VIDEO_MB_RC_ENABLE:
	case V4L2_CID_MPEG_VIDEO_H264_PROFILE:
	case V4L2_CID_MPEG_VIDEO_H264_LEVEL:
	case V4L2_CID_MPEG_VIDEO_H264_8X8_TRANSFORM:
	case V4L2_CID_MPEG_VIDEO_H264_CPB_SIZE:
	case V4L2_CID_MPEG_VIDEO_H264_SEI_FRAME_PACKING:
	case V4L2_CID_MPEG_MFC51_VIDEO_RC_REACTION_COEFF:
	case V4L2_CID_MPEG_VIDEO_HEADER_MODE:
	case V4L2_CID_MPEG_MFC51_VIDEO_RC_FIXED_TARGET_BIT:
	case V4L2_CID_MPEG_VIDEO_B_FRAMES:
	case V4L2_CID_MPEG_VIDEO_H264_B_FRAME_QP:
	case V4L2_CID_MPEG_MFC51_VIDEO_FORCE_FRAME_TYPE:
		/* Ignore these controls for now. (FIXME?) */
		break;

	case V4L2_CID_PRIVATE_RK3288_HEADER:
	case V4L2_CID_PRIVATE_RK3288_REG_PARAMS:
	case V4L2_CID_PRIVATE_RK3288_HW_PARAMS:
		/* Nothing to do here. The control is used directly. */
		break;

	default:
		v4l2_err(&dev->v4l2_dev, "Invalid control, id=%d, val=%d\n",
			 ctrl->id, ctrl->val);
		ret = -EINVAL;
	}

	vpu_debug_leave();

	return ret;
}

static int rk3288_vpu_enc_g_volatile_ctrl(struct v4l2_ctrl *ctrl)
{
	struct rk3288_vpu_ctx *ctx = ctrl_to_ctx(ctrl);
	struct rk3288_vpu_dev *dev = ctx->dev;
	int ret = 0;

	vpu_debug_enter();

	vpu_debug(4, "ctrl id %d\n", ctrl->id);

	switch (ctrl->id) {
	case V4L2_CID_PRIVATE_RK3288_RET_PARAMS:
		memcpy(ctrl->p_new.p, ctx->run.priv_dst,
			RK3288_RET_PARAMS_SIZE);
		break;

	default:
		v4l2_err(&dev->v4l2_dev, "Invalid control, id=%d, val=%d\n",
			 ctrl->id, ctrl->val);
		ret = -EINVAL;
	}

	vpu_debug_leave();

	return ret;
}

static const struct v4l2_ctrl_ops rk3288_vpu_enc_ctrl_ops = {
	.s_ctrl = rk3288_vpu_enc_s_ctrl,
	.g_volatile_ctrl = rk3288_vpu_enc_g_volatile_ctrl,
};

static int vidioc_s_parm(struct file *file, void *priv,
			 struct v4l2_streamparm *a)
{
	int ret = 0;

	vpu_debug_enter();

	if (a->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		/* FIXME */
	} else {
		vpu_err("Setting FPS is only possible for the output queue\n");
		ret = -EINVAL;
	}

	vpu_debug_leave();

	return ret;
}

static int vidioc_g_parm(struct file *file, void *priv,
			 struct v4l2_streamparm *a)
{
	int ret = 0;

	vpu_debug_enter();

	if (a->type == V4L2_BUF_TYPE_VIDEO_OUTPUT) {
		/* FIXME */
	} else {
		vpu_err("Setting FPS is only possible for the output queue\n");
		ret = -EINVAL;
	}

	vpu_debug_leave();

	return ret;
}

int vidioc_encoder_cmd(struct file *file, void *priv,
		       struct v4l2_encoder_cmd *cmd)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	struct rk3288_vpu_dev *dev = ctx->dev;
	struct rk3288_vpu_buf *buf;
	unsigned long flags;
	int ret = 0;

	vpu_debug_enter();

	switch (cmd->cmd) {
	case V4L2_ENC_CMD_STOP:
		if (cmd->flags != 0) {
			ret = -EINVAL;
			break;
		}

		if (!ctx->vq_src.streaming) {
			ret = -EINVAL;
			break;
		}

		spin_lock_irqsave(&dev->irqlock, flags);

		if (list_empty(&ctx->src_queue)) {
			vpu_debug(0, "EOS: empty src queue\n");
		} else {
			vpu_debug(0, "EOS: marking last buffer of stream\n");
			buf = list_entry(ctx->src_queue.prev,
					 struct rk3288_vpu_buf, list);
			if (!(buf->flags & VPU_BUF_FLAG_USED))
				buf->flags |= VPU_BUF_FLAG_EOS;
		}

		spin_unlock_irqrestore(&dev->irqlock, flags);
		break;

	default:
		ret = -EINVAL;
	}

	vpu_debug_leave();

	return ret;
}

static int vidioc_s_crop(struct file *file, void *priv,
			 const struct v4l2_crop *crop)
{
	vpu_debug_enter();

	/* FIXME: Ignore crop setting for now. */

	vpu_debug_leave();

	return 0;
}

static int vidioc_subscribe_event(struct v4l2_fh *fh,
				  const struct v4l2_event_subscription *sub)
{
	int ret;

	vpu_debug_enter();

	switch (sub->type) {
	case V4L2_EVENT_EOS:
		ret = v4l2_event_subscribe(fh, sub, 2, NULL);
		break;

	default:
		ret = -EINVAL;
	}

	vpu_debug_leave();

	return ret;
}

static const struct v4l2_ioctl_ops rk3288_vpu_enc_ioctl_ops = {
	.vidioc_querycap = vidioc_querycap,
	.vidioc_enum_fmt_vid_cap = vidioc_enum_fmt_vid_cap,
	.vidioc_enum_fmt_vid_cap_mplane = vidioc_enum_fmt_vid_cap_mplane,
	.vidioc_enum_fmt_vid_out = vidioc_enum_fmt_vid_out,
	.vidioc_enum_fmt_vid_out_mplane = vidioc_enum_fmt_vid_out_mplane,
	.vidioc_g_fmt_vid_cap_mplane = vidioc_g_fmt,
	.vidioc_g_fmt_vid_out_mplane = vidioc_g_fmt,
	.vidioc_try_fmt_vid_cap_mplane = vidioc_try_fmt,
	.vidioc_try_fmt_vid_out_mplane = vidioc_try_fmt,
	.vidioc_s_fmt_vid_cap_mplane = vidioc_s_fmt,
	.vidioc_s_fmt_vid_out_mplane = vidioc_s_fmt,
	.vidioc_reqbufs = vidioc_reqbufs,
	.vidioc_querybuf = vidioc_querybuf,
	.vidioc_qbuf = vidioc_qbuf,
	.vidioc_dqbuf = vidioc_dqbuf,
	.vidioc_expbuf = vidioc_expbuf,
	.vidioc_streamon = vidioc_streamon,
	.vidioc_streamoff = vidioc_streamoff,
	.vidioc_s_parm = vidioc_s_parm,
	.vidioc_g_parm = vidioc_g_parm,
	.vidioc_s_crop = vidioc_s_crop,
	.vidioc_encoder_cmd = vidioc_encoder_cmd,
	.vidioc_subscribe_event = vidioc_subscribe_event,
	.vidioc_unsubscribe_event = v4l2_event_unsubscribe,
};

static int check_vb_with_fmt(struct rk3288_vpu_fmt *fmt, struct vb2_buffer *vb)
{
	int ret = 0;
	int i;

	vpu_debug_enter();

	if (!fmt) {
		ret = -EINVAL;
		goto out;
	}

	if (fmt->num_planes != vb->num_planes) {
		vpu_err("invalid plane number for the format\n");
		ret = -EINVAL;
		goto out;
	}

	for (i = 0; i < fmt->num_planes; i++) {
		if (!vb2_dma_contig_plane_dma_addr(vb, i)) {
			vpu_err("failed to get plane cookie\n");
			ret = -EINVAL;
			goto out;
		}

		vpu_debug(4, "index: %d, plane[%d] cookie: 0x%08zx\n",
			  vb->v4l2_buf.index, i,
			  vb2_dma_contig_plane_dma_addr(vb, i));
	}

out:
	vpu_debug_leave();

	return ret;
}

static int rk3288_vpu_queue_setup(struct vb2_queue *vq,
				  const struct v4l2_format *fmt,
				  unsigned int *buf_count,
				  unsigned int *plane_count,
				  unsigned int psize[], void *allocators[])
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(vq->drv_priv);
	int ret = 0;
	int i;

	vpu_debug_enter();

	switch (vq->type) {
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		*plane_count = ctx->vpu_dst_fmt->num_planes;

		if (*buf_count < 1)
			*buf_count = 1;

		if (*buf_count > RK3288_VPU_MAX_BUFFERS)
			*buf_count = RK3288_VPU_MAX_BUFFERS;

		psize[0] = ctx->dst_fmt.plane_fmt[0].sizeimage;
		allocators[0] = ctx->dev->alloc_ctx;
		vpu_debug(0, "capture psize[%d]: %d\n", 0, psize[0]);
		break;

	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		*plane_count = ctx->vpu_src_fmt->num_planes;

		if (*buf_count < 1)
			*buf_count = 1;

		if (*buf_count > RK3288_VPU_MAX_BUFFERS)
			*buf_count = RK3288_VPU_MAX_BUFFERS;

		for (i = 0; i < ctx->vpu_src_fmt->num_planes; ++i) {
			psize[i] = ctx->src_fmt.plane_fmt[i].sizeimage;
			vpu_debug(0, "output psize[%d]: %d\n", i, psize[i]);
			allocators[i] = ctx->dev->alloc_ctx;
		}
		break;

	default:
		vpu_err("inavlid queue type: %d\n", vq->type);
		ret = -EINVAL;
	}

	vpu_debug_leave();

	return ret;
}

static int rk3288_vpu_buf_init(struct vb2_buffer *vb)
{
	struct vb2_queue *vq = vb->vb2_queue;
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(vq->drv_priv);
	unsigned int i;
	int ret;

	vpu_debug_enter();

	switch (vq->type) {
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		ret = check_vb_with_fmt(ctx->vpu_dst_fmt, vb);
		if (ret)
			break;

		i = vb->v4l2_buf.index;
		ctx->dst_bufs[i].b = vb;
		ctx->dst_bufs_cnt++;
		break;

	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		ret = check_vb_with_fmt(ctx->vpu_src_fmt, vb);
		if (ret)
			break;

		i = vb->v4l2_buf.index;
		ctx->src_bufs[i].b = vb;
		ctx->src_bufs_cnt++;
		break;

	default:
		vpu_err("inavlid queue type: %d\n", vq->type);
		ret = -EINVAL;
	}

	vpu_debug_leave();

	return ret;
}

static int rk3288_vpu_buf_prepare(struct vb2_buffer *vb)
{
	struct vb2_queue *vq = vb->vb2_queue;
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(vq->drv_priv);
	int ret;
	int i;

	vpu_debug_enter();

	switch (vq->type) {
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		ret = check_vb_with_fmt(ctx->vpu_dst_fmt, vb);
		if (ret < 0)
			break;

		vpu_debug(4, "plane size: %ld, dst size: %d\n",
				vb2_plane_size(vb, 0),
				ctx->dst_fmt.plane_fmt[0].sizeimage);

		if (vb2_plane_size(vb, 0)
		    < ctx->dst_fmt.plane_fmt[0].sizeimage) {
			vpu_err("plane size is too small for capture\n");
			ret = -EINVAL;
		}
		break;

	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		ret = check_vb_with_fmt(ctx->vpu_src_fmt, vb);
		if (ret < 0)
			break;

		for (i = 0; i < ctx->vpu_src_fmt->num_planes; ++i) {
			vpu_debug(4, "plane %d size: %ld, sizeimage: %u\n", i,
					vb2_plane_size(vb, i),
					ctx->src_fmt.plane_fmt[i].sizeimage);

			if (vb2_plane_size(vb, i)
			    < ctx->src_fmt.plane_fmt[i].sizeimage) {
				vpu_err("size of plane %d is too small for output\n",
					i);
				break;
			}
		}

		if (i != ctx->vpu_src_fmt->num_planes)
			ret = -EINVAL;
		break;

	default:
		vpu_err("inavlid queue type: %d\n", vq->type);
		ret = -EINVAL;
	}

	vpu_debug_leave();

	return ret;
}

static void rk3288_vpu_buf_finish(struct vb2_buffer *vb)
{
	struct vb2_queue *vq = vb->vb2_queue;
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(vq->drv_priv);

	vpu_debug_enter();

	if (vq->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE
	    && vb->state == VB2_BUF_STATE_DONE
	    && ctx->vpu_dst_fmt->fourcc == V4L2_PIX_FMT_VP8) {
		struct rk3288_vpu_buf *buf;

		buf = &ctx->dst_bufs[vb->v4l2_buf.index];
		rk3288_vpu_vp8e_assemble_bitstream(ctx, buf);

		if (buf->flags & VPU_BUF_FLAG_KEYFRAME)
			vb->v4l2_buf.flags |= V4L2_BUF_FLAG_KEYFRAME;
	}

	vpu_debug_leave();
}

static int rk3288_vpu_start_streaming(struct vb2_queue *q, unsigned int count)
{
	int ret = 0;
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(q->drv_priv);
	struct rk3288_vpu_dev *dev = ctx->dev;

	vpu_debug_enter();

	if (q->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE)
		set_bit(VPU_CTX_CAP_STREAMING, &ctx->state);
	else if (q->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE)
		set_bit(VPU_CTX_OUT_STREAMING, &ctx->state);

	if (test_bit(VPU_CTX_CAP_STREAMING, &ctx->state)
	    && test_bit(VPU_CTX_OUT_STREAMING, &ctx->state)) {
		ret = rk3288_vpu_init(ctx);
		if (ret < 0) {
			vpu_err("rk3288_vpu_init failed\n");
			return ret;
		}

		set_bit(VPU_CTX_STREAMING, &ctx->state);
		rk3288_vpu_try_context(dev, ctx);
	}

	vpu_debug_leave();

	return 0;
}

static void rk3288_vpu_stop_streaming(struct vb2_queue *q)
{
	unsigned long flags;
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(q->drv_priv);
	struct rk3288_vpu_dev *dev = ctx->dev;
	struct list_head *queue = NULL;
	struct rk3288_vpu_buf *b;
	bool deinit;
	int i;

	vpu_debug_enter();

	spin_lock_irqsave(&dev->irqlock, flags);

	list_del_init(&ctx->list);
	deinit = test_and_clear_bit(VPU_CTX_STREAMING, &ctx->state);

	spin_unlock_irqrestore(&dev->irqlock, flags);

	if (test_bit(VPU_CTX_ACTIVE, &ctx->state))
		wait_for_completion(&ctx->complete);

	spin_lock_irqsave(&dev->irqlock, flags);

	switch (q->type) {
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		clear_bit(VPU_CTX_CAP_STREAMING, &ctx->state);
		queue = &ctx->dst_queue;
		ctx->dst_queue_cnt = 0;
		break;

	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		clear_bit(VPU_CTX_OUT_STREAMING, &ctx->state);
		queue = &ctx->src_queue;
		ctx->src_queue_cnt = 0;
		break;

	default:
		break;
	}

	while (!list_empty(queue)) {
		b = list_entry(queue->next, struct rk3288_vpu_buf, list);
		for (i = 0; i < b->b->num_planes; i++)
			vb2_set_plane_payload(b->b, i, 0);
		vb2_buffer_done(b->b, VB2_BUF_STATE_ERROR);
		list_del(&b->list);
	}

	spin_unlock_irqrestore(&dev->irqlock, flags);

	if (deinit)
		rk3288_vpu_deinit(ctx);

	vpu_debug_leave();
}

static void rk3288_vpu_buf_queue(struct vb2_buffer *vb)
{
	struct vb2_queue *vq = vb->vb2_queue;
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(vq->drv_priv);
	struct rk3288_vpu_dev *dev = ctx->dev;
	struct rk3288_vpu_buf *vpu_buf;
	unsigned long flags;

	vpu_debug_enter();

	switch (vq->type) {
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		vpu_buf = &ctx->dst_bufs[vb->v4l2_buf.index];
		vpu_buf->flags &= ~VPU_BUF_FLAG_USED;

		/* Mark destination as available for use by VPU */
		spin_lock_irqsave(&dev->irqlock, flags);

		list_add_tail(&vpu_buf->list, &ctx->dst_queue);
		ctx->dst_queue_cnt++;

		spin_unlock_irqrestore(&dev->irqlock, flags);
		break;

	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		vpu_buf = &ctx->src_bufs[vb->v4l2_buf.index];
		vpu_buf->flags &= ~VPU_BUF_FLAG_USED;

		spin_lock_irqsave(&dev->irqlock, flags);

		list_add_tail(&vpu_buf->list, &ctx->src_queue);
		ctx->src_queue_cnt++;

		spin_unlock_irqrestore(&dev->irqlock, flags);
		break;

	default:
		vpu_err("unsupported buffer type (%d)\n", vq->type);
	}

	if (test_bit(VPU_CTX_CAP_STREAMING, &ctx->state))
		rk3288_vpu_try_context(dev, ctx);

	vpu_debug_leave();
}

static struct vb2_ops rk3288_vpu_enc_qops = {
	.queue_setup = rk3288_vpu_queue_setup,
	.wait_prepare = vb2_ops_wait_prepare,
	.wait_finish = vb2_ops_wait_finish,
	.buf_init = rk3288_vpu_buf_init,
	.buf_prepare = rk3288_vpu_buf_prepare,
	.buf_finish = rk3288_vpu_buf_finish,
	.start_streaming = rk3288_vpu_start_streaming,
	.stop_streaming = rk3288_vpu_stop_streaming,
	.buf_queue = rk3288_vpu_buf_queue,
};

struct vb2_ops *get_enc_queue_ops(void)
{
	return &rk3288_vpu_enc_qops;
}

const struct v4l2_ioctl_ops *get_enc_v4l2_ioctl_ops(void)
{
	return &rk3288_vpu_enc_ioctl_ops;
}

static void rk3288_vpu_enc_prepare_run(struct rk3288_vpu_ctx *ctx)
{
	struct vb2_buffer *vb2_src = ctx->run.src->b;
	unsigned config_store = vb2_src->v4l2_buf.config_store;
	struct v4l2_ctrl *ctrl;

	v4l2_ctrl_apply_store(&ctx->ctrl_handler, config_store);

	ctrl = ctx->ctrls[RK3288_VPU_ENC_CTRL_HEADER];
	memcpy(ctx->run.dst->vp8e.header, ctrl->p_cur.p, RK3288_HEADER_SIZE);

	ctrl = ctx->ctrls[RK3288_VPU_ENC_CTRL_REG_PARAMS];
	ctx->run.vp8e.reg_params = ctrl->p_cur.p;

	ctrl = ctx->ctrls[RK3288_VPU_ENC_CTRL_HW_PARAMS];
	memcpy(ctx->run.priv_src, ctrl->p_cur.p, RK3288_HW_PARAMS_SIZE);
}

static const struct rk3288_vpu_run_ops rk3288_vpu_enc_run_ops = {
	.prepare_run = rk3288_vpu_enc_prepare_run,
};

int rk3288_vpu_enc_init(struct rk3288_vpu_ctx *ctx)
{
	struct device *dev = ctx->dev->dev;
	struct v4l2_format f;
	int ret;

	f.fmt.pix_mp.pixelformat = DEF_SRC_FMT_ENC;
	ctx->vpu_src_fmt = find_format(&f, false);
	f.fmt.pix_mp.pixelformat = DEF_DST_FMT_ENC;
	ctx->vpu_dst_fmt = find_format(&f, true);

	ctx->run.priv_src = dma_alloc_coherent(dev, RK3288_HW_PARAMS_SIZE,
						&ctx->run.priv_src_buf,
						GFP_KERNEL);
	if (!ctx->run.priv_src) {
		vpu_err("Failed to allocate private source buffer.\n");
		return -ENOMEM;
	}

	ctx->run.priv_dst = dma_alloc_coherent(dev, RK3288_RET_PARAMS_SIZE,
						&ctx->run.priv_dst_buf,
						GFP_KERNEL);
	if (!ctx->run.priv_dst) {
		vpu_err("Failed to allocate private destination buffer.\n");
		ret = -ENOMEM;
		goto err_priv_src;
	}

	ret = rk3288_vpu_ctrls_setup(ctx, &rk3288_vpu_enc_ctrl_ops,
					controls, ARRAY_SIZE(controls));
	if (ret) {
		vpu_err("Failed to set up controls\n");
		goto err_priv_dst;
	}

	ctx->run_ops = &rk3288_vpu_enc_run_ops;

	return 0;

err_priv_dst:
	dma_free_coherent(dev, RK3288_RET_PARAMS_SIZE,
				ctx->run.priv_dst, ctx->run.priv_dst_buf);
err_priv_src:
	dma_free_coherent(dev, RK3288_HW_PARAMS_SIZE,
				ctx->run.priv_src, ctx->run.priv_src_buf);

	return ret;
}

void rk3288_vpu_enc_exit(struct rk3288_vpu_ctx *ctx)
{
	struct device *dev = ctx->dev->dev;

	rk3288_vpu_ctrls_delete(ctx);

	dma_free_coherent(dev, RK3288_RET_PARAMS_SIZE,
				ctx->run.priv_dst, ctx->run.priv_dst_buf);
	dma_free_coherent(dev, RK3288_HW_PARAMS_SIZE,
				ctx->run.priv_src, ctx->run.priv_src_buf);
}
