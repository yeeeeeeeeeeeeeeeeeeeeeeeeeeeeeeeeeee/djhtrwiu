/*
 * Rockchip RK3288 VPU codec driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Hertz Wong <hertz.wong@rock-chips.com>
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

#include "rk3288_vpu_dec.h"
#include "rk3288_vpu_hw.h"

#define DEF_SRC_FMT_DEC				V4L2_PIX_FMT_H264_SLICE
#define DEF_DST_FMT_DEC				V4L2_PIX_FMT_NV12

#define RK3288_H264_MAX_SLICES_PER_FRAME	16

static struct rk3288_vpu_fmt formats[] = {
	{
		.name = "4:2:0 1 plane Y/CbCr",
		.fourcc = V4L2_PIX_FMT_NV12,
		.codec_mode = RK_VPU_CODEC_NONE,
		.num_planes = 1,
		.depth = { 12 },
	},
	{
		.name = "Slices of H264 Encoded Stream",
		.fourcc = V4L2_PIX_FMT_H264_SLICE,
		.codec_mode = RK_VPU_CODEC_H264D,
		.num_planes = 1,
	},
	{
		.name = "Frames of VP8 Encoded Stream",
		.fourcc = V4L2_PIX_FMT_VP8_FRAME,
		.codec_mode = RK_VPU_CODEC_VP8D,
		.num_planes = 1,
	},
};

#define NUM_FORMATS	ARRAY_SIZE(formats)

static struct rk3288_vpu_fmt *find_format(struct v4l2_format *f, bool bitstream)
{
	unsigned int i;

	vpu_debug(4, "...\n");

	for (i = 0; i < NUM_FORMATS; i++) {
		if (formats[i].fourcc == f->fmt.pix_mp.pixelformat &&
		    !!bitstream == (formats[i].codec_mode != RK_VPU_CODEC_NONE))
			return &formats[i];
	}

	return NULL;
}

/* Indices of controls that need to be accessed directly. */
enum {
	RK3288_VPU_DEC_CTRL_H264_SPS,
	RK3288_VPU_DEC_CTRL_H264_PPS,
	RK3288_VPU_DEC_CTRL_H264_SCALING_MATRIX,
	RK3288_VPU_DEC_CTRL_H264_SLICE_PARAM,
	RK3288_VPU_DEC_CTRL_H264_DECODE_PARAM,
	RK3288_VPU_DEC_CTRL_VP8_FRAME_HDR,
};

static struct rk3288_vpu_control controls[] = {
	/* H264 slice-based interface. */
	[RK3288_VPU_DEC_CTRL_H264_SPS] = {
		.id = V4L2_CID_MPEG_VIDEO_H264_SPS,
		.type = V4L2_CTRL_TYPE_PRIVATE,
		.name = "H264 SPS Parameters",
		.elem_size = sizeof(struct v4l2_ctrl_h264_sps),
		.max_stores = VIDEO_MAX_FRAME,
		.can_store = true,
	},
	[RK3288_VPU_DEC_CTRL_H264_PPS] = {
		.id = V4L2_CID_MPEG_VIDEO_H264_PPS,
		.type = V4L2_CTRL_TYPE_PRIVATE,
		.name = "H264 PPS Parameters",
		.elem_size = sizeof(struct v4l2_ctrl_h264_pps),
		.max_stores = VIDEO_MAX_FRAME,
		.can_store = true,
	},
	[RK3288_VPU_DEC_CTRL_H264_SCALING_MATRIX] = {
		.id = V4L2_CID_MPEG_VIDEO_H264_SCALING_MATRIX,
		.type = V4L2_CTRL_TYPE_PRIVATE,
		.name = "H264 Scaling Matrix",
		.elem_size = sizeof(struct v4l2_ctrl_h264_scaling_matrix),
		.max_stores = VIDEO_MAX_FRAME,
		.can_store = true,
	},
	[RK3288_VPU_DEC_CTRL_H264_SLICE_PARAM] = {
		.id = V4L2_CID_MPEG_VIDEO_H264_SLICE_PARAM,
		.type = V4L2_CTRL_TYPE_PRIVATE,
		.name = "H264 Slice Parameters",
		.max_stores = VIDEO_MAX_FRAME,
		.elem_size = sizeof(struct v4l2_ctrl_h264_slice_param),
		.dims = { RK3288_H264_MAX_SLICES_PER_FRAME, },
		.can_store = true,
	},
	[RK3288_VPU_DEC_CTRL_H264_DECODE_PARAM] = {
		.id = V4L2_CID_MPEG_VIDEO_H264_DECODE_PARAM,
		.type = V4L2_CTRL_TYPE_PRIVATE,
		.name = "H264 Decode Parameters",
		.max_stores = VIDEO_MAX_FRAME,
		.elem_size = sizeof(struct v4l2_ctrl_h264_decode_param),
		.can_store = true,
	},
	[RK3288_VPU_DEC_CTRL_VP8_FRAME_HDR] = {
		.id = V4L2_CID_MPEG_VIDEO_VP8_FRAME_HDR,
		.type = V4L2_CTRL_TYPE_PRIVATE,
		.name = "VP8 Frame Header Parameters",
		.max_stores = VIDEO_MAX_FRAME,
		.elem_size = sizeof(struct v4l2_ctrl_vp8_frame_hdr),
		.can_store = true,
	},
	/* Generic H264 controls. */
	{
		.id = V4L2_CID_MPEG_MFC51_VIDEO_DECODER_H264_DISPLAY_DELAY,
		.type = V4L2_CTRL_TYPE_INTEGER,
		.name = "H264 Display Delay",
		.minimum = 0,
		.maximum = 16383,
		.step = 1,
		.default_value = 0,
	},
	{
		.id = V4L2_CID_MPEG_MFC51_VIDEO_DECODER_H264_DISPLAY_DELAY_ENABLE,
		.type = V4L2_CTRL_TYPE_BOOLEAN,
		.name = "H264 Display Delay Enable",
		.minimum = 0,
		.maximum = 1,
		.step = 1,
		.default_value = 0,
	},
	{
		.id = V4L2_CID_MPEG_VIDEO_DECODER_MPEG4_DEBLOCK_FILTER,
		.type = V4L2_CTRL_TYPE_BOOLEAN,
		.name = "Mpeg4 Loop Filter Enable",
		.minimum = 0,
		.maximum = 1,
		.step = 1,
		.default_value = 0,
	},
	{
		.id = V4L2_CID_MPEG_VIDEO_DECODER_SLICE_INTERFACE,
		.type = V4L2_CTRL_TYPE_BOOLEAN,
		.name = "Slice Interface Enable",
		.minimum = 0,
		.maximum = 1,
		.step = 1,
		.default_value = 0,
	},
	{
		.id = V4L2_CID_MIN_BUFFERS_FOR_CAPTURE,
		.type = V4L2_CTRL_TYPE_INTEGER,
		.name = "Minimum number of cap bufs",
		.minimum = 16,
		.maximum = 16,
		.step = 1,
		.default_value = 16,
		.is_read_only = true,
	},
};

static inline const void *get_ctrl_ptr(struct rk3288_vpu_ctx *ctx, unsigned id)
{
	struct v4l2_ctrl *ctrl = ctx->ctrls[id];

	return ctrl->p_cur.p;
}

/* Query capabilities of the device */
static int vidioc_querycap(struct file *file, void *priv,
			   struct v4l2_capability *cap)
{
	struct rk3288_vpu_dev *dev = video_drvdata(file);

	vpu_debug_enter();

	strlcpy(cap->driver, RK3288_VPU_DEC_NAME, sizeof(cap->driver));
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
		else if (out && formats[i].codec_mode == RK_VPU_CODEC_NONE)
			continue;
		else if (!out && (formats[i].codec_mode != RK_VPU_CODEC_NONE))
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
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		vpu_debug(4, "%s\n", fmt2str(f->fmt.pix_mp.pixelformat, str));

		fmt = find_format(f, true);
		if (!fmt) {
			vpu_err("failed to try capture format\n");
			return -EINVAL;
		}

		if (pix_fmt_mp->plane_fmt[0].sizeimage == 0) {
			vpu_err("must be set decoding output size\n");
			return -EINVAL;
		}

		pix_fmt_mp->plane_fmt[0].bytesperline =
			pix_fmt_mp->plane_fmt[0].sizeimage;
		break;

	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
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

	if (ctx->vq_src.streaming || ctx->vq_dst.streaming) {
		v4l2_err(&dev->v4l2_dev, "%s queue busy\n", __func__);
		ret = -EBUSY;
		goto out;
	}

	switch (f->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		ctx->vpu_src_fmt = find_format(f, true);
		pix_fmt_mp->plane_fmt[0].bytesperline = 0;

		memcpy(&ctx->src_fmt, pix_fmt_mp, sizeof(ctx->src_fmt));

		ctx->src_bufs_cnt = 0;
		break;

	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		fmt = find_format(f, false);
		ctx->vpu_dst_fmt = fmt;

		mb_width = MB_WIDTH(pix_fmt_mp->width);
		mb_height = MB_HEIGHT(pix_fmt_mp->height);

		vpu_debug(0, "CAPTURE codec mode: %d\n", fmt->codec_mode);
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

		memcpy(&ctx->dst_fmt, pix_fmt_mp, sizeof(ctx->dst_fmt));

		ctx->dst_bufs_cnt = 0;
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

	/* if memory is not mmp or userptr return error */
	if ((reqbufs->memory != V4L2_MEMORY_MMAP) &&
	    (reqbufs->memory != V4L2_MEMORY_USERPTR)) {
		ret = -EINVAL;
		goto out;
	}

	switch (reqbufs->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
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

	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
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

	/* if memory is not mmp or userptr return error */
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

/* Queue a buffer */
static int vidioc_qbuf(struct file *file, void *priv, struct v4l2_buffer *buf)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	int ret;
	int i;

	vpu_debug_enter();

	for (i = 0; i < buf->length; i++)
		vpu_debug(4, "plane[%d]->length %d bytesused %d\n",
				i, buf->m.planes[i].length,
				buf->m.planes[i].bytesused);

	switch (buf->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		ret = vb2_qbuf(&ctx->vq_src, buf);
		vpu_debug(4, "OUTPUT_MPLANE : vb2_qbuf return %d\n", ret);
		break;

	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		ret = vb2_qbuf(&ctx->vq_dst, buf);
		vpu_debug(4, "CAPTURE_MPLANE: vb2_qbuf return %d\n", ret);
		break;

	default:
		ret = -EINVAL;
	}

	vpu_debug_leave();

	return ret;
}

/* Dequeue a buffer */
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

/* Export DMA buffer */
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

/* Stream on */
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

/* Stream off, which equals to a pause */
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

static int rk3288_vpu_dec_s_ctrl(struct v4l2_ctrl *ctrl)
{
	struct rk3288_vpu_ctx *ctx = ctrl_to_ctx(ctrl);
	struct rk3288_vpu_dev *dev = ctx->dev;
	int ret = 0;

	vpu_debug_enter();

	vpu_debug(4, "ctrl id %d\n", ctrl->id);

	switch (ctrl->id) {
	case V4L2_CID_MPEG_MFC51_VIDEO_DECODER_H264_DISPLAY_DELAY:
	case V4L2_CID_MPEG_MFC51_VIDEO_DECODER_H264_DISPLAY_DELAY_ENABLE:
	case V4L2_CID_MPEG_VIDEO_DECODER_MPEG4_DEBLOCK_FILTER:
	case V4L2_CID_MPEG_VIDEO_DECODER_SLICE_INTERFACE:
		/* FIXME: Ignore these controls for now. */
		break;

	case V4L2_CID_MPEG_VIDEO_H264_SPS:
	case V4L2_CID_MPEG_VIDEO_H264_PPS:
	case V4L2_CID_MPEG_VIDEO_H264_SCALING_MATRIX:
	case V4L2_CID_MPEG_VIDEO_H264_SLICE_PARAM:
	case V4L2_CID_MPEG_VIDEO_H264_DECODE_PARAM:
	case V4L2_CID_MPEG_VIDEO_VP8_FRAME_HDR:
		/* These controls are used directly. */
		break;

	default:
		v4l2_err(&dev->v4l2_dev, "Invalid control, id=%d, val=%d\n",
			 ctrl->id, ctrl->val);
		ret = -EINVAL;
	}

	vpu_debug_leave();

	return ret;
}

static const struct v4l2_ctrl_ops rk3288_vpu_dec_ctrl_ops = {
	.s_ctrl = rk3288_vpu_dec_s_ctrl,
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

int vidioc_decoder_cmd(struct file *file, void *priv,
		       struct v4l2_decoder_cmd *cmd)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	struct rk3288_vpu_dev *dev = ctx->dev;
	struct rk3288_vpu_buf *buf;
	unsigned long flags;
	int ret = 0;

	vpu_debug_enter();

	switch (cmd->cmd) {
	case V4L2_DEC_CMD_STOP:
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

static const struct v4l2_ioctl_ops rk3288_vpu_dec_ioctl_ops = {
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
	.vidioc_decoder_cmd = vidioc_decoder_cmd,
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

	vpu_debug_enter();

	switch (vq->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		*plane_count = ctx->vpu_src_fmt->num_planes;

		if (*buf_count < 1)
			*buf_count = 1;

		if (*buf_count > RK3288_VPU_MAX_BUFFERS)
			*buf_count = RK3288_VPU_MAX_BUFFERS;

		psize[0] = ctx->src_fmt.plane_fmt[0].sizeimage;
		allocators[0] = ctx->dev->alloc_ctx;
		vpu_debug(0, "output psize[%d]: %d\n", 0, psize[0]);
		break;

	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		*plane_count = ctx->vpu_dst_fmt->num_planes;

		if (*buf_count < 1)
			*buf_count = 1;

		if (*buf_count > RK3288_VPU_MAX_BUFFERS)
			*buf_count = RK3288_VPU_MAX_BUFFERS;

		psize[0] = ALIGN(ctx->dst_fmt.plane_fmt[0].sizeimage, 8);
		allocators[0] = ctx->dev->alloc_ctx;

		if (ctx->vpu_src_fmt->fourcc == V4L2_PIX_FMT_H264_SLICE)
			/* Add space for appended motion vectors. */
			psize[0] += 64 * MB_WIDTH(ctx->dst_fmt.width)
					* MB_HEIGHT(ctx->dst_fmt.height);

		vpu_debug(0, "capture psize[%d]: %d\n", 0, psize[0]);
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
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		ret = check_vb_with_fmt(ctx->vpu_src_fmt, vb);
		if (ret)
			break;

		i = vb->v4l2_buf.index;
		ctx->src_bufs[i].b = vb;
		ctx->src_bufs_cnt++;
		break;

	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		ret = check_vb_with_fmt(ctx->vpu_dst_fmt, vb);
		if (ret)
			break;

		i = vb->v4l2_buf.index;
		ctx->dst_bufs[i].b = vb;
		ctx->dst_bufs_cnt++;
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
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		ret = check_vb_with_fmt(ctx->vpu_src_fmt, vb);
		if (ret < 0)
			break;

		vpu_debug(4, "plane size: %ld, dst size: %d\n",
				vb2_plane_size(vb, 0),
				ctx->src_fmt.plane_fmt[0].sizeimage);

		if (vb2_plane_size(vb, 0)
		    < ctx->src_fmt.plane_fmt[0].sizeimage) {
			vpu_err("plane size is too small for output\n");
			ret = -EINVAL;
		}
		break;

	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		ret = check_vb_with_fmt(ctx->vpu_dst_fmt, vb);
		if (ret < 0)
			break;

		for (i = 0; i < ctx->vpu_dst_fmt->num_planes; ++i) {
			vpu_debug(4, "plane %d size: %ld, sizeimage: %u\n", i,
					vb2_plane_size(vb, i),
					ctx->dst_fmt.plane_fmt[i].sizeimage);

			if (vb2_plane_size(vb, i)
			    < ctx->dst_fmt.plane_fmt[i].sizeimage) {
				vpu_err("size of plane %d is too small for capture\n",
					i);
				break;
			}
		}

		if (i != ctx->vpu_dst_fmt->num_planes)
			ret = -EINVAL;
		break;

	default:
		vpu_err("inavlid queue type: %d\n", vq->type);
		ret = -EINVAL;
	}

	vpu_debug_leave();

	return ret;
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

static struct vb2_ops rk3288_vpu_dec_qops = {
	.queue_setup = rk3288_vpu_queue_setup,
	.wait_prepare = vb2_ops_wait_prepare,
	.wait_finish = vb2_ops_wait_finish,
	.buf_init = rk3288_vpu_buf_init,
	.buf_prepare = rk3288_vpu_buf_prepare,
	.start_streaming = rk3288_vpu_start_streaming,
	.stop_streaming = rk3288_vpu_stop_streaming,
	.buf_queue = rk3288_vpu_buf_queue,
};

struct vb2_ops *get_dec_queue_ops(void)
{
	return &rk3288_vpu_dec_qops;
}

const struct v4l2_ioctl_ops *get_dec_v4l2_ioctl_ops(void)
{
	return &rk3288_vpu_dec_ioctl_ops;
}

static void rk3288_vpu_dec_prepare_run(struct rk3288_vpu_ctx *ctx)
{
	struct v4l2_buffer *src = &ctx->run.src->b->v4l2_buf;

	v4l2_ctrl_apply_store(&ctx->ctrl_handler, src->config_store);

	if (ctx->vpu_src_fmt->fourcc == V4L2_PIX_FMT_H264_SLICE) {
		ctx->run.h264d.sps = get_ctrl_ptr(ctx, RK3288_VPU_DEC_CTRL_H264_SPS);
		ctx->run.h264d.pps = get_ctrl_ptr(ctx, RK3288_VPU_DEC_CTRL_H264_PPS);
		ctx->run.h264d.scaling_matrix = get_ctrl_ptr(ctx,
				RK3288_VPU_DEC_CTRL_H264_SCALING_MATRIX);
		ctx->run.h264d.slice_param = get_ctrl_ptr(ctx,
				RK3288_VPU_DEC_CTRL_H264_SLICE_PARAM);
		ctx->run.h264d.decode_param = get_ctrl_ptr(ctx,
				RK3288_VPU_DEC_CTRL_H264_DECODE_PARAM);
	} else { /* TODO: case vp8 dec */
		ctx->run.vp8d.frame_hdr = get_ctrl_ptr(ctx,
				RK3288_VPU_DEC_CTRL_VP8_FRAME_HDR);
	}
}

static void rk3288_vpu_dec_run_done(struct rk3288_vpu_ctx *ctx, int result)
{
	struct v4l2_plane_pix_format *plane_fmts = ctx->dst_fmt.plane_fmt;
	struct vb2_buffer *dst = ctx->run.dst->b;
	int i;

	if (!result) {
		/* Assume no payload after failed run. */
		for (i = 0; i < dst->num_planes; ++i)
			vb2_set_plane_payload(dst, i, 0);
		return;
	}

	for (i = 0; i < dst->num_planes; ++i)
		vb2_set_plane_payload(dst, i, plane_fmts[i].sizeimage);
}

static const struct rk3288_vpu_run_ops rk3288_vpu_dec_run_ops = {
	.prepare_run = rk3288_vpu_dec_prepare_run,
	.run_done = rk3288_vpu_dec_run_done,
};

int rk3288_vpu_dec_init(struct rk3288_vpu_ctx *ctx)
{
	struct v4l2_format f;

	f.fmt.pix_mp.pixelformat = DEF_SRC_FMT_DEC;
	ctx->vpu_src_fmt = find_format(&f, false);
	f.fmt.pix_mp.pixelformat = DEF_DST_FMT_DEC;
	ctx->vpu_dst_fmt = find_format(&f, true);

	ctx->run_ops = &rk3288_vpu_dec_run_ops;

	return rk3288_vpu_ctrls_setup(ctx, &rk3288_vpu_dec_ctrl_ops,
					controls, ARRAY_SIZE(controls));
}

void rk3288_vpu_dec_exit(struct rk3288_vpu_ctx *ctx)
{
	rk3288_vpu_ctrls_delete(ctx);
}
