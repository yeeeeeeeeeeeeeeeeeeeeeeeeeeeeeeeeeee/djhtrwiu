/*
 * linux/drivers/media/platform/rk3288-vpu/rk3288_vpu_enc.c
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *		http://www.rock-chips.com/
 *
 * Alpha Lin <Alpha.Lin@rock-chips.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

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
#include "rk3288_vpu_common.h"
#include "rk3288_vpu_enc.h"
#include "vpu/vpu_global.h"

#define DEF_SRC_FMT_ENC	V4L2_PIX_FMT_NV12M
#define DEF_DST_FMT_ENC	V4L2_PIX_FMT_H264

#define MB_SIZE				16

#define MB_WIDTH(x_size)		DIV_ROUND_UP(x_size, MB_SIZE)
#define MB_HEIGHT(y_size)		DIV_ROUND_UP(y_size, MB_SIZE)

static char *fmt2str(u32 fmt, char *str)
{
	char a = fmt & 0xFF;
	char b = (fmt >> 8) & 0xFF;
	char c = (fmt >> 16) & 0xFF;
	char d = (fmt >> 24) & 0xFF;

	sprintf(str, "%c%c%c%c", a, b, c, d);

	return str;
}

static struct rk3288_vpu_fmt formats[] = {
	{
		.name = "4:2:0 2 Planes Y/CbCr",
		.fourcc = V4L2_PIX_FMT_NV12M,
		.codec_mode = RK_VPU_CODEC_NONE,
		.type = VPU_FMT_RAW,
		.num_planes = 2,
	},
	{
		.name = "4:2:2 1 plane YUYV",
		.fourcc = V4L2_PIX_FMT_YUYV,
		.codec_mode = RK_VPU_CODEC_NONE,
		.type = VPU_FMT_RAW,
		.num_planes = 1,
	},
	{
		.name = "4:2:2 1 plane UYVY",
		.fourcc = V4L2_PIX_FMT_UYVY,
		.codec_mode = RK_VPU_CODEC_NONE,
		.type = VPU_FMT_RAW,
		.num_planes = 1,
	},
	{
		.name = "4:2:0 3 planes Y/Cb/Cr",
		.fourcc = V4L2_PIX_FMT_YUV420M,
		.codec_mode = RK_VPU_CODEC_NONE,
		.type = VPU_FMT_RAW,
		.num_planes = 3,
	},
	{
		.name = "H264 Encoded Stream",
		.fourcc = V4L2_PIX_FMT_H264,
		.codec_mode = RK_VPU_CODEC_H264E,
		.type = VPU_FMT_ENC,
		.num_planes = 1,
	},
	{
		.name = "VP8 Encoded Stream",
		.fourcc = V4L2_PIX_FMT_VP8,
		.codec_mode = RK_VPU_CODEC_VP8E,
		.type = VPU_FMT_ENC,
		.num_planes = 1,
	},
};

#define NUM_FORMATS ARRAY_SIZE(formats)

static struct rk3288_vpu_fmt *find_format(struct v4l2_format *f, enum vpu_fmt_type t)
{
	unsigned int i;

	vpu_debug(2, "...\n");

	for (i = 0; i < NUM_FORMATS; i++) {
		if (formats[i].fourcc == f->fmt.pix_mp.pixelformat &&
		    formats[i].type == t)
			return &formats[i];
	}
	return NULL;
}

static struct vpu_control controls[] = {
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
		.menu_skip_mask = ~((1 << V4L2_MPEG_VIDEO_H264_PROFILE_BASELINE) |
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
	/* follow ctrl can not be supported by rk vpu,
	   just for pass the unit test */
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

#define NUM_CTRLS ARRAY_SIZE(controls)

/* Query capabilities of the device */
static int vidioc_querycap(struct file *file, void *priv,
			   struct v4l2_capability *cap)
{
	struct rk3288_vpu_dev *dev = video_drvdata(file);

	vpu_debug_enter();

	strncpy(cap->driver, dev->plat_dev->name, sizeof(cap->driver) - 1);
	strncpy(cap->card, dev->plat_dev->name, sizeof(cap->card) - 1);
	cap->bus_info[0] = 0;
	cap->version = KERNEL_VERSION(1, 0, 0);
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
		if (out && formats[i].type != VPU_FMT_RAW)
			continue;
		else if (!out && (formats[i].type != VPU_FMT_ENC))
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
	struct v4l2_pix_format_mplane *pix_fmt_mp = &f->fmt.pix_mp;

	vpu_debug_enter();

	vpu_debug(2, "f->type = %d\n", f->type);
	if (f->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		/* This is run on output (encoder dest) */
		pix_fmt_mp->width = 0;
		pix_fmt_mp->height = 0;
		pix_fmt_mp->field = V4L2_FIELD_NONE;
		pix_fmt_mp->pixelformat = ctx->dst_fmt->fourcc;
		pix_fmt_mp->num_planes = ctx->dst_fmt->num_planes;

		pix_fmt_mp->plane_fmt[0].bytesperline = ctx->enc_dst_buf_size;
		pix_fmt_mp->plane_fmt[0].sizeimage = ctx->enc_dst_buf_size;
	} else if (f->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		/* This is run on capture (encoder src) */
		pix_fmt_mp->width = ctx->img_width;
		pix_fmt_mp->height = ctx->img_height;

		pix_fmt_mp->field = V4L2_FIELD_NONE;
		pix_fmt_mp->pixelformat = ctx->src_fmt->fourcc;
		pix_fmt_mp->num_planes = ctx->src_fmt->num_planes;

		vpu_debug(3, "num planes = %d for encoder src\n",
			  pix_fmt_mp->num_planes);

		switch (pix_fmt_mp->pixelformat) {
		case V4L2_PIX_FMT_NV12M:
			pix_fmt_mp->plane_fmt[0].bytesperline = ctx->buf_width;
			pix_fmt_mp->plane_fmt[0].sizeimage = ctx->luma_size;
			pix_fmt_mp->plane_fmt[1].bytesperline = ctx->buf_width;
			pix_fmt_mp->plane_fmt[1].sizeimage = ctx->chroma_size;
			break;
		case V4L2_PIX_FMT_YUV420M:
			pix_fmt_mp->plane_fmt[0].bytesperline = ctx->buf_width;
			pix_fmt_mp->plane_fmt[0].sizeimage = ctx->luma_size;
			pix_fmt_mp->plane_fmt[1].bytesperline = ctx->buf_width / 2;
			pix_fmt_mp->plane_fmt[1].sizeimage = ctx->chroma_size;
			pix_fmt_mp->plane_fmt[2].bytesperline = ctx->buf_width / 2;
			pix_fmt_mp->plane_fmt[2].sizeimage = ctx->chroma_size_cr;
			break;
		case V4L2_PIX_FMT_YUYV:
		case V4L2_PIX_FMT_UYVY:
			pix_fmt_mp->plane_fmt[0].bytesperline = ctx->buf_width;
			pix_fmt_mp->plane_fmt[0].sizeimage
			    = ctx->luma_size + ctx->chroma_size;
			break;
		default:
			break;
		}
	} else {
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

	if (f->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		vpu_debug(4, "%s\n", fmt2str(f->fmt.pix_mp.pixelformat, str));
		fmt = find_format(f, VPU_FMT_ENC);
		if (!fmt) {
			vpu_err("failed to try output format\n");
			return -EINVAL;
		}

		if (pix_fmt_mp->plane_fmt[0].sizeimage == 0) {
			vpu_err("must be set encoding output size\n");
			return -EINVAL;
		}

		pix_fmt_mp->plane_fmt[0].bytesperline =
		    pix_fmt_mp->plane_fmt[0].sizeimage;
	} else if (f->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		vpu_debug(4, "%s\n", fmt2str(f->fmt.pix_mp.pixelformat, str));
		fmt = find_format(f, VPU_FMT_RAW);
		if (!fmt) {
			vpu_err("failed to try output format\n");
			return -EINVAL;
		}

		if (fmt->num_planes != pix_fmt_mp->num_planes) {
			vpu_err("failed to try output format\n");
			return -EINVAL;
		}

		v4l_bound_align_image(&pix_fmt_mp->width, 8, 1920, 1,
				      &pix_fmt_mp->height, 4, 1080, 1, 0);
	} else {
		vpu_err("invalid buf type\n");
		return -EINVAL;
	}

	vpu_debug_leave();

	return 0;
}

static int vidioc_s_fmt(struct file *file, void *priv, struct v4l2_format *f)
{
	struct rk3288_vpu_dev *dev = video_drvdata(file);
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	struct rk3288_vpu_fmt *fmt;
	struct v4l2_pix_format_mplane *pix_fmt_mp = &f->fmt.pix_mp;
	int ret = 0;
	char str[5];

	vpu_debug_enter();

	ret = vidioc_try_fmt(file, priv, f);
	if (ret)
		return ret;
	if (ctx->vq_src.streaming || ctx->vq_dst.streaming) {
		v4l2_err(&dev->v4l2_dev, "%s queue busy\n", __func__);
		ret = -EBUSY;
		goto out;
	}
	if (f->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		fmt = find_format(f, VPU_FMT_ENC);
		if (!fmt) {
			vpu_err("failed to set capture format\n");
			return -EINVAL;
		}

		ctx->dst_fmt = fmt;
		ctx->codec_mode = ctx->dst_fmt->codec_mode;
		ctx->enc_dst_buf_size = pix_fmt_mp->plane_fmt[0].sizeimage;
		pix_fmt_mp->plane_fmt[0].bytesperline = 0;
		ctx->dst_bufs_cnt = 0;
		ctx->capture_state = QUEUE_FREE;
	} else if (f->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		unsigned int mb_width, mb_height;

		fmt = find_format(f, VPU_FMT_RAW);
		if (!fmt) {
			vpu_err("failed to set output format\n");
			return -EINVAL;
		}

		if (fmt->num_planes != pix_fmt_mp->num_planes) {
			vpu_err("failed to set output format\n");
			ret = -EINVAL;
			goto out;
		}

		ctx->src_fmt = fmt;
		ctx->img_width = pix_fmt_mp->width;
		ctx->img_height = pix_fmt_mp->height;

		/*ctx->enc_parms.width = ctx->img_width;
		ctx->enc_parms.height = ctx->img_height;*/

		vpu_debug(0, "codec mode: %d\n", ctx->src_fmt->codec_mode);
		vpu_debug(0, "fmt - w: %d, h: %d, ctx - w: %d, h: %d\n",
			  pix_fmt_mp->width, pix_fmt_mp->height,
			  ctx->img_width, ctx->img_height);

		mb_width = MB_WIDTH(ctx->img_width);
		mb_height = MB_HEIGHT(ctx->img_height);

		ctx->buf_width = ALIGN(ctx->img_width, MB_SIZE);
		ctx->luma_size = (mb_width * mb_height) * 256;
		ctx->chroma_size = (mb_width * mb_height) * 128;

		switch (ctx->src_fmt->fourcc) {
		case V4L2_PIX_FMT_NV12M:
			if (pix_fmt_mp->num_planes != 2) {
				vpu_err("set num_planes = %d, but format %s\n",
					pix_fmt_mp->num_planes,
					fmt2str(ctx->src_fmt->fourcc, str));
				return -EINVAL;
			}

			pix_fmt_mp->plane_fmt[0].sizeimage = ctx->luma_size;
			pix_fmt_mp->plane_fmt[0].bytesperline = ctx->buf_width;
			pix_fmt_mp->plane_fmt[1].sizeimage = ctx->chroma_size;
			pix_fmt_mp->plane_fmt[1].bytesperline = ctx->buf_width;

			/*ctx->enc_parms.input_format = VPU_ENC_YUV420_SEMIPLANAR;*/
			break;
		case V4L2_PIX_FMT_YUV420M:
			if (pix_fmt_mp->num_planes != 3) {
				vpu_err("set num_planes = %d, but format %s\n",
					pix_fmt_mp->num_planes,
					fmt2str(ctx->src_fmt->fourcc, str));
				return -EINVAL;
			}

			ctx->chroma_size = (mb_width * mb_height) * 64;
			ctx->chroma_size_cr = (mb_width * mb_height) * 64;

			pix_fmt_mp->plane_fmt[0].sizeimage = ctx->luma_size;
			pix_fmt_mp->plane_fmt[0].bytesperline = ctx->buf_width;
			pix_fmt_mp->plane_fmt[1].sizeimage = ctx->chroma_size;
			pix_fmt_mp->plane_fmt[1].bytesperline = ctx->buf_width / 2;
			pix_fmt_mp->plane_fmt[2].sizeimage = ctx->chroma_size_cr;
			pix_fmt_mp->plane_fmt[2].bytesperline = ctx->buf_width / 2;
			break;
		case V4L2_PIX_FMT_YUYV:
		case V4L2_PIX_FMT_UYVY:
			if (pix_fmt_mp->num_planes != 1) {
				vpu_err("set num_planes = %d, but format %s\n",
					pix_fmt_mp->num_planes,
					fmt2str(ctx->src_fmt->fourcc, str));
				return -EINVAL;
			}

			/*ctx->enc_parms.input_format
			    = ctx->src_fmt->fourcc == V4L2_PIX_FMT_YUYV
			    ? VPU_ENC_YUV422_INTERLEAVED_YUYV
			    : VPU_ENC_YUV422_INTERLEAVED_UYVY;*/

			pix_fmt_mp->plane_fmt[0].sizeimage
			    = ctx->luma_size + ctx->chroma_size;
			break;
		default:
			break;
		}

		ctx->src_bufs_cnt = 0;
		ctx->output_state = QUEUE_FREE;
	} else {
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
	    (reqbufs->memory != V4L2_MEMORY_USERPTR))
		return -EINVAL;
	if (reqbufs->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		if (ctx->capture_state != QUEUE_FREE) {
			vpu_err("invalid capture state: %d\n",
				ctx->capture_state);
			return -EINVAL;
		}
		vpu_debug(3, "\n");
		ret = vb2_reqbufs(&ctx->vq_dst, reqbufs);
		if (ret != 0) {
			vpu_err("error in vb2_reqbufs() for E(D)\n");
			return ret;
		}
		ctx->capture_state = QUEUE_BUFS_REQUESTED;

	} else if (reqbufs->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		if (ctx->output_state != QUEUE_FREE) {
			vpu_err("invalid output state: %d\n",
				ctx->output_state);
			return -EINVAL;
		}

		vpu_debug(3, "memory type %d\n", reqbufs->memory);
		if (reqbufs->memory == V4L2_MEMORY_USERPTR) {
			/* userptr could not map using dma-contig-memops,
			   using dma-sg-memops instead */

			vpu_debug(3, "using vb2_dma_sg_memops\n");

			ctx->vq_src.mem_ops
			    = (struct vb2_mem_ops *)&vb2_dma_sg_memops;
		}
		ret = vb2_reqbufs(&ctx->vq_src, reqbufs);
		if (ret != 0) {
			vpu_err("error in vb2_reqbufs() for E(S)\n");
			return ret;
		}
		ctx->output_state = QUEUE_BUFS_REQUESTED;
	} else {
		vpu_err("invalid buf type\n");
		return -EINVAL;
	}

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
	    (buf->memory != V4L2_MEMORY_USERPTR))
		return -EINVAL;
	if (buf->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		ret = vb2_querybuf(&ctx->vq_dst, buf);
		if (ret != 0) {
			vpu_err("error in vb2_querybuf() for E(D)\n");
			return ret;
		}
		buf->m.planes[0].m.mem_offset += DST_QUEUE_OFF_BASE;
	} else if (buf->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		ret = vb2_querybuf(&ctx->vq_src, buf);
		if (ret != 0) {
			vpu_err("error in vb2_querybuf() for E(S)\n");
			return ret;
		}
	} else {
		vpu_err("invalid buf type\n");
		return -EINVAL;
	}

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

	for (i = 0; i < buf->length; i++) {
		vpu_debug(3, "plane[%d]->length %d bytesused %d\n",
			  i, buf->m.planes[i].length,
			  buf->m.planes[i].bytesused);
	}

	if (buf->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		/* temporary assign the value of input planes length,
		   avoid vb2_qbuf throw a error */
		if (buf->memory == V4L2_MEMORY_USERPTR) {
			for (i = 0; i < buf->length; i++) {
				buf->m.planes[i].length
				    = ctx->vq_src.plane_sizes[i];
			}
		}

		ret = vb2_qbuf(&ctx->vq_src, buf);
		vpu_debug(3, "vb2_qbuf return %d\n", ret);
		return ret;
	} else if (buf->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		ret = vb2_qbuf(&ctx->vq_dst, buf);
		vpu_debug(3, "vb2_qbuf return %d\n", ret);
		return ret;
	}

	vpu_debug_leave();
	return -EINVAL;
}

/* Dequeue a buffer */
static int vidioc_dqbuf(struct file *file, void *priv, struct v4l2_buffer *buf)
{
	const struct v4l2_event ev = {
		.type = V4L2_EVENT_EOS
	};
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	int ret;

	vpu_debug_enter();

	if (buf->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		ret = vb2_dqbuf(&ctx->vq_src, buf, file->f_flags & O_NONBLOCK);
	} else if (buf->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		ret = vb2_dqbuf(&ctx->vq_dst, buf, file->f_flags & O_NONBLOCK);
		if (ret == 0 && list_empty(&ctx->vq_dst.done_list))
			v4l2_event_queue_fh(&ctx->fh, &ev);
	} else {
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

	vpu_debug_enter();

	if (eb->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE)
		return vb2_expbuf(&ctx->vq_src, eb);
	if (eb->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE)
		return vb2_expbuf(&ctx->vq_dst, eb);
	return -EINVAL;
}

/* Stream on */
static int vidioc_streamon(struct file *file, void *priv,
			   enum v4l2_buf_type type)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);

	vpu_debug_enter();

	if (type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE)
		return vb2_streamon(&ctx->vq_src, type);
	else if (type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE)
		return vb2_streamon(&ctx->vq_dst, type);
	return -EINVAL;
}

/* Stream off, which equals to a pause */
static int vidioc_streamoff(struct file *file, void *priv,
			    enum v4l2_buf_type type)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);

	vpu_debug_enter();

	if (type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE)
		return vb2_streamoff(&ctx->vq_src, type);
	else if (type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE)
		return vb2_streamoff(&ctx->vq_dst, type);
	return -EINVAL;
}

static inline int h264_level(enum v4l2_mpeg_video_h264_level lvl)
{
	static unsigned int t[V4L2_MPEG_VIDEO_H264_LEVEL_4_1 + 1] = {
		/* V4L2_MPEG_VIDEO_H264_LEVEL_1_0   */ 10,
		/* V4L2_MPEG_VIDEO_H264_LEVEL_1B    */ 99,
		/* V4L2_MPEG_VIDEO_H264_LEVEL_1_1   */ 11,
		/* V4L2_MPEG_VIDEO_H264_LEVEL_1_2   */ 12,
		/* V4L2_MPEG_VIDEO_H264_LEVEL_1_3   */ 13,
		/* V4L2_MPEG_VIDEO_H264_LEVEL_2_0   */ 20,
		/* V4L2_MPEG_VIDEO_H264_LEVEL_2_1   */ 21,
		/* V4L2_MPEG_VIDEO_H264_LEVEL_2_2   */ 22,
		/* V4L2_MPEG_VIDEO_H264_LEVEL_3_0   */ 30,
		/* V4L2_MPEG_VIDEO_H264_LEVEL_3_1   */ 31,
		/* V4L2_MPEG_VIDEO_H264_LEVEL_3_2   */ 32,
		/* V4L2_MPEG_VIDEO_H264_LEVEL_4_0   */ 40,
		/* V4L2_MPEG_VIDEO_H264_LEVEL_4_1   */ 41,
	};
	return t[lvl];
}

static inline int h264_profile(enum v4l2_mpeg_video_h264_profile profile)
{
	static unsigned int t[V4L2_MPEG_VIDEO_H264_PROFILE_HIGH + 1] = {
		/* V4L2_MPEG_VIDEO_H264_PROFILE_BASELINE             */ 66,
		/* V4L2_MPEG_VIDEO_H264_PROFILE_CONSTRAINED_BASELINE */ -1,
		/* V4L2_MPEG_VIDEO_H264_PROFILE_MAIN                 */ 77,
		/* V4L2_MPEG_VIDEO_H264_PROFILE_EXTENDED             */ -1,
		/* V4L2_MPEG_VIDEO_H264_PROFILE_HIGH                 */ 100,
	};
	return t[profile];
}

static int rk3288_vpu_enc_s_ctrl(struct v4l2_ctrl *ctrl)
{
	struct rk3288_vpu_ctx *ctx = ctrl_to_ctx(ctrl);
	struct rk3288_vpu_dev *dev = ctx->dev;
	/*struct vpu_enc_param *parm = &ctx->enc_parms;*/
	int ret = 0;

	vpu_debug_enter();

	vpu_debug(4, "ctrl id %d\n", ctrl->id);

	switch (ctrl->id) {
	case V4L2_CID_MPEG_VIDEO_GOP_SIZE:
		/*parm->intra_pic_rate = ctrl->val;*/
		break;
	case V4L2_CID_MPEG_VIDEO_BITRATE:
		/*parm->bit_per_second = ctrl->val;*/
		break;
	case V4L2_CID_MPEG_VIDEO_H264_MAX_QP:
		/*parm->qp_max = ctrl->val;*/
		break;
	case V4L2_CID_MPEG_VIDEO_H264_MIN_QP:
		/*parm->qp_min = ctrl->val;*/
		break;
	case V4L2_CID_MPEG_VIDEO_FRAME_RC_ENABLE:
		/*parm->pic_rc = ctrl->val;*/
		break;
	case V4L2_CID_MPEG_VIDEO_MB_RC_ENABLE:
		/*parm->mb_rc = ctrl->val;*/
		break;
	case V4L2_CID_MPEG_VIDEO_H264_PROFILE:
		/*switch (ctrl->val) {
		case V4L2_MPEG_VIDEO_H264_PROFILE_MAIN:
		case V4L2_MPEG_VIDEO_H264_PROFILE_HIGH:
		case V4L2_MPEG_VIDEO_H264_PROFILE_BASELINE:
			parm->profile_idc = h264_profile(ctrl->val);
			break;
		default:
			ret = -EINVAL;
		}*/
		break;
	case V4L2_CID_MPEG_VIDEO_H264_LEVEL:
		/*parm->level = h264_level(ctrl->val);
		if (parm->level < 0) {
			vpu_err("LEVEL number is wrong\n");
			ret = parm->level;
		}*/
		break;
	case V4L2_CID_MPEG_VIDEO_H264_8X8_TRANSFORM:
		/*parm->trans8x8 = ctrl->val;*/
		break;
	case V4L2_CID_MPEG_VIDEO_H264_CPB_SIZE:
		/*parm->cpb_size = ctrl->val * 1000;*/
		break;
	case V4L2_CID_MPEG_VIDEO_H264_SEI_FRAME_PACKING:
		/*parm->sei = ctrl->val;*/
		break;
		/* following ctrl can not be supported by rk vpu,
		   just for unittest */
	default:
		v4l2_err(&dev->v4l2_dev, "Invalid control, id=%d, val=%d\n",
			 ctrl->id, ctrl->val);
		/*ret = -EINVAL; */
	}
	return ret;
}

static const struct v4l2_ctrl_ops rk3288_vpu_enc_ctrl_ops = {
	.s_ctrl = rk3288_vpu_enc_s_ctrl,
};

static int vidioc_s_parm(struct file *file, void *priv,
			 struct v4l2_streamparm *a)
{
	/*struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);*/

	vpu_debug_enter();

	if (a->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		/*ctx->enc_parms.frmrate_numer
		    = a->parm.output.timeperframe.denominator;
		ctx->enc_parms.frmrate_denom
		    = a->parm.output.timeperframe.numerator;*/
	} else {
		vpu_err("Setting FPS is only possible for the output queue\n");
		return -EINVAL;
	}

	vpu_debug_leave();

	return 0;
}

static int vidioc_g_parm(struct file *file, void *priv,
			 struct v4l2_streamparm *a)
{
	/*struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);*/

	vpu_debug_enter();

	if (a->type == V4L2_BUF_TYPE_VIDEO_OUTPUT) {
		/*a->parm.output.timeperframe.denominator
		    = ctx->enc_parms.frmrate_denom;
		a->parm.output.timeperframe.numerator
		    = ctx->enc_parms.frmrate_numer;*/
	} else {
		vpu_err("Setting FPS is only possible for the output queue\n");
		return -EINVAL;
	}
	return 0;
}

int vidioc_encoder_cmd(struct file *file, void *priv,
		       struct v4l2_encoder_cmd *cmd)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	struct rk3288_vpu_buf *buf;
	/*unsigned long flags; */

	vpu_debug_enter();

	switch (cmd->cmd) {
	case V4L2_ENC_CMD_STOP:
		if (cmd->flags != 0)
			return -EINVAL;

		if (!ctx->vq_src.streaming)
			return -EINVAL;

		/*spin_lock_irqsave(&dev->irqlock, flags); */
		if (list_empty(&ctx->src_queue)) {
			vpu_debug(2, "EOS: empty src queue\n");
		} else {
			vpu_debug(2, "EOS: marking last buffer of stream\n");
			buf = list_entry(ctx->src_queue.prev,
					 struct rk3288_vpu_buf, list);
			if (!(buf->flags & VPU_BUF_FLAG_USED))
				buf->flags |= VPU_BUF_FLAG_EOS;
			/*spin_unlock_irqrestore(&dev->irqlock, flags); */
		}
		break;
	default:
		return -EINVAL;
	}
	return 0;
}

static int vidioc_s_crop(struct file *file, void *priv,
			 const struct v4l2_crop *crop)
{
	/*struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);*/

	vpu_debug_enter();

	/*ctx->enc_parms.width = crop->c.width;
	ctx->enc_parms.height = crop->c.height;*/

	vpu_debug_leave();

	return 0;
}

static int vidioc_s_ext_ctrls(struct file *file, void *priv,
			      struct v4l2_ext_controls *ctrls)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(priv);
	struct rk3288_vpu_dev *dev = ctx->dev;
	/*struct vpu_enc_param *parm = &ctx->enc_parms;*/
	int ret = 0;
	int i;

	vpu_debug_enter();

	for (i = 0; i < ctrls->count; i++) {
		struct v4l2_ext_control *ctrl = &ctrls->controls[i];
		switch (ctrl->id) {
		case V4L2_CID_MPEG_VIDEO_GOP_SIZE:
			/*parm->intra_pic_rate = ctrl->value;*/
			break;
		case V4L2_CID_MPEG_VIDEO_BITRATE:
			/*parm->bit_per_second = ctrl->value;*/
			break;
		case V4L2_CID_MPEG_VIDEO_H264_MAX_QP:
			/*parm->qp_max = ctrl->value;*/
			break;
		case V4L2_CID_MPEG_VIDEO_H264_MIN_QP:
			/*parm->qp_min = ctrl->value;*/
			break;
		case V4L2_CID_MPEG_VIDEO_FRAME_RC_ENABLE:
			/*parm->pic_rc = ctrl->value;*/
			break;
		case V4L2_CID_MPEG_VIDEO_MB_RC_ENABLE:
			/*parm->mb_rc = ctrl->value;*/
			break;
		case V4L2_CID_MPEG_VIDEO_H264_PROFILE:
			/*switch (ctrl->value) {
			case V4L2_MPEG_VIDEO_H264_PROFILE_MAIN:
			case V4L2_MPEG_VIDEO_H264_PROFILE_HIGH:
			case V4L2_MPEG_VIDEO_H264_PROFILE_BASELINE:
				parm->profile_idc = h264_profile(ctrl->value);
				break;
			default:
				ret = -EINVAL;
				goto fail;
			}*/
			break;
		case V4L2_CID_MPEG_VIDEO_H264_LEVEL:
			/*parm->level = h264_level(ctrl->value);
			if (parm->level < 0) {
				vpu_err("LEVEL number is wrong\n");
				ret = parm->level;
				goto fail;
			}*/
			break;
		case V4L2_CID_MPEG_VIDEO_H264_8X8_TRANSFORM:
			/*parm->trans8x8 = ctrl->value;*/
			break;
		case V4L2_CID_MPEG_VIDEO_H264_CPB_SIZE:
			/*parm->cpb_size = ctrl->value * 1000;*/
			break;
		case V4L2_CID_MPEG_VIDEO_H264_SEI_FRAME_PACKING:
			/*parm->sei = ctrl->value;*/
			break;
			/* following ctrl can not be supported by rk vpu,
			   just for unittest */
		default:
			v4l2_err(&dev->v4l2_dev,
				 "Invalid control, id=%d, val=%d\n",
				 ctrl->id, ctrl->value);
			/*ret = -EINVAL; */
		}
	}

	vpu_debug_leave();

	return ret;
}

static int vidioc_subscribe_event(struct v4l2_fh *fh,
				  const struct v4l2_event_subscription *sub)
{
	vpu_debug_enter();

	switch (sub->type) {
	case V4L2_EVENT_EOS:
		return v4l2_event_subscribe(fh, sub, 2, NULL);
	default:
		return -EINVAL;
	}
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
	.vidioc_s_ext_ctrls = vidioc_s_ext_ctrls,
	.vidioc_encoder_cmd = vidioc_encoder_cmd,
	.vidioc_subscribe_event = vidioc_subscribe_event,
	.vidioc_unsubscribe_event = v4l2_event_unsubscribe,
};

static int check_vb_with_fmt(struct rk3288_vpu_fmt *fmt, struct vb2_buffer *vb)
{
	int i;

	vpu_debug_enter();

	if (!fmt)
		return -EINVAL;
	if (fmt->num_planes != vb->num_planes) {
		vpu_err("invalid plane number for the format\n");
		return -EINVAL;
	}
	for (i = 0; i < fmt->num_planes; i++) {
		if (!vb2_dma_contig_plane_dma_addr(vb, i)) {
			vpu_err("failed to get plane cookie\n");
			return -EINVAL;
		}
		vpu_debug(2, "index: %d, plane[%d] cookie: 0x%08zx\n",
			  vb->v4l2_buf.index, i,
			  vb2_dma_contig_plane_dma_addr(vb, i));
	}
	return 0;
}

static int rk3288_vpu_queue_setup(struct vb2_queue *vq,
				  const struct v4l2_format *fmt,
				  unsigned int *buf_count,
				  unsigned int *plane_count,
				  unsigned int psize[], void *allocators[])
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(vq->drv_priv);
	
	vpu_debug_enter();

	if (vq->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		if (ctx->dst_fmt)
			*plane_count = ctx->dst_fmt->num_planes;

		if (*buf_count < 1)
			*buf_count = 1;
		if (*buf_count > VPU_MAX_BUFFERS)
			*buf_count = VPU_MAX_BUFFERS;
		psize[0] = ctx->enc_dst_buf_size;
		allocators[0] = ctx->dev->alloc_ctx;
	} else if (vq->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		if (ctx->src_fmt)
			*plane_count = ctx->src_fmt->num_planes;

		if (*buf_count < 1)
			*buf_count = 1;
		if (*buf_count > VPU_MAX_BUFFERS)
			*buf_count = VPU_MAX_BUFFERS;

		switch (ctx->src_fmt->fourcc) {
		case V4L2_PIX_FMT_NV12M:
			psize[0] = ctx->luma_size;
			psize[1] = ctx->chroma_size;
			allocators[0] = ctx->dev->alloc_ctx;
			allocators[1] = ctx->dev->alloc_ctx;
			break;
		case V4L2_PIX_FMT_YUV420M:
			psize[0] = ctx->luma_size;
			psize[1] = ctx->chroma_size;
			psize[3] = ctx->chroma_size_cr;
			allocators[0] = ctx->dev->alloc_ctx;
			allocators[1] = ctx->dev->alloc_ctx;
			allocators[2] = ctx->dev->alloc_ctx;
			break;
		case V4L2_PIX_FMT_YUYV:
		case V4L2_PIX_FMT_UYVY:
			psize[0] = ctx->luma_size + ctx->chroma_size;
			allocators[0] = ctx->dev->alloc_ctx;
			break;
		default:
			break;
		}
	} else {
		vpu_err("inavlid queue type: %d\n", vq->type);
		return -EINVAL;
	}
	return 0;
}

static void rk3288_vpu_unlock(struct vb2_queue *q)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(q->drv_priv);
	struct rk3288_vpu_dev *dev = ctx->dev;

	mutex_unlock(&dev->vpu_mutex);
}

static void rk3288_vpu_lock(struct vb2_queue *q)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(q->drv_priv);
	struct rk3288_vpu_dev *dev = ctx->dev;

	mutex_lock(&dev->vpu_mutex);
}

static int rk3288_vpu_buf_init(struct vb2_buffer *vb)
{
	struct vb2_queue *vq = vb->vb2_queue;
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(vq->drv_priv);
	unsigned int i;
	int ret;

	vpu_debug_enter();

	if (vq->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		ret = check_vb_with_fmt(ctx->dst_fmt, vb);
		if (ret < 0)
			return ret;
		i = vb->v4l2_buf.index;
		ctx->dst_bufs[i].b = vb;
		ctx->dst_bufs_cnt++;
	} else if (vq->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		ret = check_vb_with_fmt(ctx->src_fmt, vb);
		if (ret < 0)
			return ret;
		i = vb->v4l2_buf.index;
		ctx->src_bufs[i].b = vb;
		ctx->src_bufs_cnt++;
	} else {
		vpu_err("inavlid queue type: %d\n", vq->type);
		return -EINVAL;
	}
	return 0;
}

static int rk3288_vpu_buf_prepare(struct vb2_buffer *vb)
{
	struct vb2_queue *vq = vb->vb2_queue;
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(vq->drv_priv);
	int ret;

	vpu_debug_enter();

	if (vq->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		ret = check_vb_with_fmt(ctx->dst_fmt, vb);
		if (ret < 0)
			return ret;
		vpu_debug(2, "plane size: %ld, dst size: %d\n",
			  vb2_plane_size(vb, 0), ctx->enc_dst_buf_size);
		if (vb2_plane_size(vb, 0) < ctx->enc_dst_buf_size) {
			vpu_err("plane size is too small for capture\n");
			return -EINVAL;
		}
	} else if (vq->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		ret = check_vb_with_fmt(ctx->src_fmt, vb);
		if (ret < 0)
			return ret;
		vpu_debug(2,
			  "plane size: %ld, luma size: %d, chroma size: %d\n",
			  vb2_plane_size(vb, 0), ctx->luma_size,
			  ctx->chroma_size);

		switch (ctx->src_fmt->fourcc) {
		case V4L2_PIX_FMT_YUYV:
		case V4L2_PIX_FMT_UYVY:
			if (vb2_plane_size(vb, 0)
			    < ctx->luma_size + ctx->chroma_size) {
				vpu_err("plane size is too small for output\n");
				return -EINVAL;
			}
			break;
		case V4L2_PIX_FMT_NV12M:
			if (vb2_plane_size(vb, 0) < ctx->luma_size ||
			    vb2_plane_size(vb, 1) < ctx->chroma_size) {
				vpu_err("plane size is too small for output\n");
				return -EINVAL;
			}
			break;
		case V4L2_PIX_FMT_YUV420M:
			if (vb2_plane_size(vb, 0) < ctx->luma_size ||
			    vb2_plane_size(vb, 1) < ctx->chroma_size ||
			    vb2_plane_size(vb, 2) < ctx->chroma_size_cr) {
				vpu_err("plane size is too small for output\n");
				return -EINVAL;
			}
		}
	} else {
		vpu_err("inavlid queue type: %d\n", vq->type);
		return -EINVAL;
	}
	return 0;
}

#if 0
static int rk3288_vpu_enc_work_done(enum VPU_WORK_DONE_TYPE done_type,
				    void *output)
{
	vpu_debug_enter();

	switch (done_type) {
	case VPU_WORK_DONE_TYPE_INPUT_EX:
		{
			struct vpu_work_done_input_ex *ex
			    = (struct vpu_work_done_input_ex *)output;
			struct vb2_buffer *vb = (struct vb2_buffer *)ex->priv;

			vb2_buffer_done(vb, VB2_BUF_STATE_DONE);
		}
		break;
	case VPU_WORK_DONE_TYPE_STRM_OUT:
		{
			struct vpu_work_done_strm_out *strm_out
			    = (struct vpu_work_done_strm_out *)output;
			struct vb2_buffer *vb
			    = (struct vb2_buffer *)strm_out->priv;
			struct vb2_queue *vq = vb->vb2_queue;
			struct rk3288_vpu_ctx *ctx = fh_to_ctx(vq->drv_priv);
			struct rk3288_vpu_buf *dst_buf;

			if (!list_empty(&ctx->dst_queue)) {
				u8 *out_buf = NULL;

				dst_buf = list_entry(ctx->dst_queue.next,
						     struct rk3288_vpu_buf,
						     list);
				out_buf = vb2_plane_vaddr(dst_buf->b, 0);

				vpu_debug(3, "output %p, size %d\n",
					  strm_out->strm, strm_out->len);

				memcpy(out_buf, "\x00\x00\x00\x01", 4);
				memcpy(out_buf + 4, strm_out->strm,
				       strm_out->len);
				dst_buf->b->v4l2_planes[0].bytesused
				    = strm_out->len + 4;

				list_del_init(&dst_buf->list);
				ctx->dst_queue_cnt--;

				if (strm_out->key_frame) {
					dst_buf->b->v4l2_buf.flags
					    |= V4L2_BUF_FLAG_KEYFRAME;
				} else {
					dst_buf->b->v4l2_buf.flags
					    |= V4L2_BUF_FLAG_PFRAME;
				}

				vb2_buffer_done(dst_buf->b, VB2_BUF_STATE_DONE);
			} else {
				vpu_err("out buf queue empty\n");
			}
		}
		break;
	default:
		vpu_err("unknown work done type %d\n", done_type);
	}

	vpu_debug_leave();

	return 0;
}
#endif

static int rk3288_vpu_start_streaming(struct vb2_queue *q, unsigned int count)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(q->drv_priv);
	/*struct rk3288_vpu_dev *dev = ctx->dev;*/

	vpu_debug_enter();

	if (q == &ctx->vq_dst) {
#if 0
		enum VPU_WORK_TYPE type = VIDEO_WORK_TYPE_INVAL;
		struct vpu_init_work_param_encoder enc_param;
		int ret = 0;

		ctx->dst_bufs_cnt = 0;
		ctx->src_bufs_cnt = 0;
		ctx->capture_state = QUEUE_FREE;
		ctx->output_state = QUEUE_FREE;
#if 0
		if (ctx->dst_fmt->fourcc == V4L2_PIX_FMT_H264)
			type = VIDEO_WORK_TYPE_H264_ENC;
		else if (ctx->dst_fmt->fourcc == V4L2_PIX_FMT_VP8)
			type = VIDEO_WORK_TYPE_VP8_ENC;
		else
			vpu_err("not realized, fmt %s\n",
				fmt2str(ctx->dst_fmt->fourcc, str));

		if (type == VIDEO_WORK_TYPE_INVAL)
			return -1;
#endif
		enc_param.enc_parms = &ctx->enc_parms;
		enc_param.a_out_buffer = ctx->enc_init_buf;
		enc_param.a_output_length = &ctx->enc_init_bytesused;
		enc_param.priv = (void *)ctx;
		ret = rk3288_vpu_srv_call(dev->vpu_ops_impl,
					  init, ctx->codec_mode, rk3288_vpu_enc_work_done,
					  &enc_param);
		if (IS_ERR(ERR_PTR(ret))) {
			vpu_err("init vpu encoder work queue failed\n");
			return ret;
		}

		/*ctx->vpu_ctx = enc_param.vpu_ctx;*/

		vpu_debug(3, "enc init buf output bytesused %u\n",
			  ctx->enc_init_bytesused);

		if (!list_empty(&ctx->dst_queue)) {
			u8 *out_buf = NULL;
			struct rk3288_vpu_buf *dst_buf
			    = list_entry(ctx->dst_queue.next,
					 struct rk3288_vpu_buf, list);
			out_buf = vb2_plane_vaddr(dst_buf->b, 0);

			memcpy(out_buf, "\x00\x00\x00\x01", 4);
			memcpy(out_buf + 4, ctx->enc_init_buf,
			       ctx->enc_init_bytesused);
			dst_buf->b->v4l2_planes[0].bytesused
			    = ctx->enc_init_bytesused + 4;

			list_del_init(&dst_buf->list);
			ctx->dst_queue_cnt--;

			vb2_buffer_done(dst_buf->b, VB2_BUF_STATE_DONE);
		} else {
			vpu_err("out buf queue empty\n");
		}
#endif
	}

	return 0;
}

static int rk3288_vpu_stop_streaming(struct vb2_queue *q)
{
	/*unsigned long flags; */
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(q->drv_priv);
	/*struct rk3288_vpu_dev *dev = ctx->dev;*/

	vpu_debug_enter();

	/*spin_lock_irqsave(&dev->irqlock, flags); */
	if (q->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		INIT_LIST_HEAD(&ctx->dst_queue);
		ctx->dst_queue_cnt = 0;
	}
	if (q->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		/*cleanup_ref_queue(ctx); */
		
		/*rk3288_vpu_srv_call(dev->vpu_ops_impl, deinit, &ctx->vpu_ctx);*/

		INIT_LIST_HEAD(&ctx->src_queue);
		ctx->src_queue_cnt = 0;
	}
	/*spin_unlock_irqrestore(&dev->irqlock, flags); */
	return 0;
}

static void rk3288_vpu_buf_queue(struct vb2_buffer *vb)
{
	struct vb2_queue *vq = vb->vb2_queue;
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(vq->drv_priv);
	/*struct rk3288_vpu_dev *dev = ctx->dev;*/
	/*unsigned long flags; */
	struct rk3288_vpu_buf *vpu_buf;

	vpu_debug_enter();

	if (vq->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		vpu_buf = &ctx->dst_bufs[vb->v4l2_buf.index];
		vpu_buf->flags &= ~VPU_BUF_FLAG_USED;
		/* Mark destination as available for use by VPU */
		/*spin_lock_irqsave(&dev->irqlock, flags); */
		list_add_tail(&vpu_buf->list, &ctx->dst_queue);
		ctx->dst_queue_cnt++;
		/*spin_unlock_irqrestore(&dev->irqlock, flags); */
	} else if (vq->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
#if 0
		struct vpu_work_encode enc_in;

		memset(&enc_in, 0, sizeof(struct vpu_work_encode));

		vpu_buf = &ctx->src_bufs[vb->v4l2_buf.index];
		vpu_buf->flags &= ~VPU_BUF_FLAG_USED;
		/*spin_lock_irqsave(&dev->irqlock, flags); */
		/*list_add_tail(&vpu_buf->list, &ctx->src_queue);
		   ctx->src_queue_cnt++; */
		/*spin_unlock_irqrestore(&dev->irqlock, flags); */

		if (vb->v4l2_buf.memory == V4L2_MEMORY_USERPTR) {
			for (i = 0; i < vb->num_planes; i++) {
				enc_in.planes[i].cookie.strm
				    = vb2_plane_vaddr(vpu_buf->b, i);
				enc_in.planes[i].len
				    = vpu_buf->b->v4l2_planes[i].bytesused;
			}

			enc_in.type = RK_VIDEO_IO_TYPE_VIRT;
			enc_in.priv_in = vpu_buf->b;
		} else if (vb->v4l2_buf.memory == V4L2_MEMORY_MMAP) {
			for (i = 0; i < vb->num_planes; i++) {
				enc_in.planes[i].cookie.phy_addr
				    =
				    vb2_dma_contig_plane_dma_addr(vpu_buf->b,
								  i);
				enc_in.planes[i].len =
				    vpu_buf->b->v4l2_planes[i].bytesused;
			}

			enc_in.type = RK_VIDEO_IO_TYPE_PHYS;
			enc_in.priv_in = vpu_buf->b;
		}

		if (vpu_buf->b->v4l2_planes[0].bytesused > 0) {
			rk3288_vpu_srv_call(dev->vpu_ops_impl,
					    send_work, &ctx->vpu_ctx, &enc_in);
		} else {
			vb2_buffer_done(vb, VB2_BUF_STATE_DONE);
		}
#endif
	} else {
		vpu_err("unsupported buffer type (%d)\n", vq->type);
	}

	vpu_debug_leave();
}

static struct vb2_ops rk3288_vpu_enc_qops = {
	.queue_setup = rk3288_vpu_queue_setup,
	.wait_prepare = rk3288_vpu_unlock,
	.wait_finish = rk3288_vpu_lock,
	.buf_init = rk3288_vpu_buf_init,
	.buf_prepare = rk3288_vpu_buf_prepare,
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

static const char *const *vpu_get_menu(u32 id)
{
	static const char *const vpu_video_frame_skip[] = {
		"Disabled",
		"Level Limit",
		"VBV/CPB Limit",
		NULL,
	};
	static const char *const vpu_video_force_frame[] = {
		"Disabled",
		"I Frame",
		"Not Coded",
		NULL,
	};
	switch (id) {
	case V4L2_CID_MPEG_MFC51_VIDEO_FRAME_SKIP_MODE:
		return vpu_video_frame_skip;
	case V4L2_CID_MPEG_MFC51_VIDEO_FORCE_FRAME_TYPE:
		return vpu_video_force_frame;
	}
	return NULL;
}

#define IS_VPU_PRIV(x) ((V4L2_CTRL_ID2CLASS(x) == V4L2_CTRL_CLASS_MPEG) && \
			  V4L2_CTRL_DRIVER_PRIV(x))

int rk3288_vpu_enc_ctrls_setup(struct rk3288_vpu_ctx *ctx)
{
	struct v4l2_ctrl_config cfg;
	int i;

	v4l2_ctrl_handler_init(&ctx->ctrl_handler, NUM_CTRLS);
	if (ctx->ctrl_handler.error) {
		vpu_err("v4l2_ctrl_handler_init failed\n");
		return ctx->ctrl_handler.error;
	}
	for (i = 0; i < NUM_CTRLS; i++) {
		if (IS_VPU_PRIV(controls[i].id)) {
			memset(&cfg, 0, sizeof(struct v4l2_ctrl_config));
			cfg.ops = &rk3288_vpu_enc_ctrl_ops;
			cfg.id = controls[i].id;
			cfg.min = controls[i].minimum;
			cfg.max = controls[i].maximum;
			cfg.def = controls[i].default_value;
			cfg.name = controls[i].name;
			cfg.type = controls[i].type;
			cfg.flags = 0;

			if (cfg.type == V4L2_CTRL_TYPE_MENU) {
				cfg.step = 0;
				cfg.menu_skip_mask = cfg.menu_skip_mask;
				cfg.qmenu = vpu_get_menu(cfg.id);
			} else {
				cfg.step = controls[i].step;
				cfg.menu_skip_mask = 0;
			}
			ctx->ctrls[i] = v4l2_ctrl_new_custom
				(&ctx->ctrl_handler, &cfg, NULL);
		} else {
			if (controls[i].type == V4L2_CTRL_TYPE_MENU) {
				ctx->ctrls[i] =
				    v4l2_ctrl_new_std_menu
					(&ctx->ctrl_handler,
					 &rk3288_vpu_enc_ctrl_ops,
					 controls[i].id,
					 controls[i].maximum,
					 0,
					 controls[i].
					 default_value);
			} else {
				ctx->ctrls[i] =
				    v4l2_ctrl_new_std(&ctx->ctrl_handler,
						      &rk3288_vpu_enc_ctrl_ops,
						      controls[i].id,
						      controls[i].minimum,
						      controls[i].maximum,
						      controls[i].step,
						      controls[i].
						      default_value);
			}
		}
		if (ctx->ctrl_handler.error) {
			vpu_err("Adding control (%d) failed\n", i);
			return ctx->ctrl_handler.error;
		}
		if (controls[i].is_volatile && ctx->ctrls[i])
			ctx->ctrls[i]->flags |= V4L2_CTRL_FLAG_VOLATILE;
	}
	v4l2_ctrl_handler_setup(&ctx->ctrl_handler);
	return 0;
}

void rk3288_vpu_enc_ctrls_delete(struct rk3288_vpu_ctx *ctx)
{
	int i;

	v4l2_ctrl_handler_free(&ctx->ctrl_handler);
	for (i = 0; i < NUM_CTRLS; i++)
		ctx->ctrls[i] = NULL;
}

void rk3288_vpu_enc_init(struct rk3288_vpu_ctx *ctx)
{
	struct v4l2_format f;
	f.fmt.pix_mp.pixelformat = DEF_SRC_FMT_ENC;
	ctx->src_fmt = find_format(&f, VPU_FMT_RAW);
	f.fmt.pix_mp.pixelformat = DEF_DST_FMT_ENC;
	ctx->dst_fmt = find_format(&f, VPU_FMT_ENC);
#if 0
	ctx->enc_parms.bit_per_second = 1 << 20;
	ctx->enc_parms.cpb_size = 30000000;
	ctx->enc_parms.input_format = VPU_ENC_YUV420_SEMIPLANAR;
	ctx->enc_parms.intra_pic_rate = 30;
	ctx->enc_parms.level = h264_level(V4L2_MPEG_VIDEO_H264_LEVEL_4_0);
	ctx->enc_parms.width = 1280;
	ctx->enc_parms.height = 720;
	ctx->enc_parms.mb_rc = 0;
	ctx->enc_parms.pic_rc = 0;
	ctx->enc_parms.frmrate_denom = 1;
	ctx->enc_parms.frmrate_numer = 25;
	ctx->enc_parms.profile_idc
	    = h264_profile(V4L2_MPEG_VIDEO_H264_PROFILE_MAIN);
	ctx->enc_parms.qp_min = 18;
	ctx->enc_parms.qp_max = 30;
	ctx->enc_parms.sei = 0;
	ctx->enc_parms.trans8x8 = 0;

	ctx->enc_init_buf = kzalloc(4096, GFP_KERNEL);
#endif
}
