// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 Mediatek Corporation.
 * Copyright (c) 2017 Intel Corporation.
 *
 * MTK_cam-dev is highly based on Intel IPU3 ImgU driver.
 */

#include <linux/module.h>
#include <linux/device.h>
#include <linux/dma-mapping.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/videodev2.h>
#include <media/v4l2-ioctl.h>
#include <media/v4l2-event.h>
#include <media/videobuf2-dma-contig.h>

#include "mtk_cam.h"
#include "mtk_cam-dev.h"
#include "mtk_cam-v4l2-util.h"

static const struct v4l2_ioctl_ops mtk_cam_v4l2_vcap_ioctl_ops = {
	.vidioc_querycap = mtk_cam_videoc_querycap,
	.vidioc_enum_framesizes = mtk_cam_enum_framesizes,
	.vidioc_enum_fmt_vid_cap_mplane = mtk_cam_videoc_enum_fmt,
	.vidioc_g_fmt_vid_cap_mplane = mtk_cam_videoc_g_fmt,
	.vidioc_s_fmt_vid_cap_mplane = mtk_cam_videoc_s_fmt,
	.vidioc_try_fmt_vid_cap_mplane = mtk_cam_videoc_try_fmt,
	.vidioc_enum_input = mtk_cam_vidioc_enum_input,
	.vidioc_g_input = mtk_cam_vidioc_g_input,
	.vidioc_s_input = mtk_cam_vidioc_s_input,
	/* buffer queue management */
	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,
	.vidioc_subscribe_event = v4l2_ctrl_subscribe_event,
	.vidioc_unsubscribe_event = v4l2_event_unsubscribe,
};

static const struct v4l2_ioctl_ops mtk_cam_v4l2_vout_ioctl_ops = {
	.vidioc_querycap = mtk_cam_videoc_querycap,
	.vidioc_enum_framesizes = mtk_cam_enum_framesizes,
	.vidioc_enum_fmt_vid_out_mplane = mtk_cam_videoc_enum_fmt,
	.vidioc_g_fmt_vid_out_mplane = mtk_cam_videoc_g_fmt,
	.vidioc_s_fmt_vid_out_mplane = mtk_cam_videoc_s_fmt,
	.vidioc_try_fmt_vid_out_mplane = mtk_cam_videoc_try_fmt,
	.vidioc_enum_input = mtk_cam_vidioc_enum_input,
	.vidioc_g_input = mtk_cam_vidioc_g_input,
	.vidioc_s_input = mtk_cam_vidioc_s_input,
	/* buffer queue management */
	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,
};

static const struct v4l2_ioctl_ops mtk_cam_v4l2_meta_cap_ioctl_ops = {
	.vidioc_querycap = mtk_cam_videoc_querycap,
	.vidioc_enum_fmt_meta_cap = mtk_cam_meta_enum_format,
	.vidioc_g_fmt_meta_cap = mtk_cam_videoc_g_meta_fmt,
	.vidioc_s_fmt_meta_cap = mtk_cam_videoc_g_meta_fmt,
	.vidioc_try_fmt_meta_cap = mtk_cam_videoc_g_meta_fmt,
	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,
};

static const struct v4l2_ioctl_ops mtk_cam_v4l2_meta_out_ioctl_ops = {
	.vidioc_querycap = mtk_cam_videoc_querycap,
	.vidioc_enum_fmt_meta_out = mtk_cam_meta_enum_format,
	.vidioc_g_fmt_meta_out = mtk_cam_videoc_g_meta_fmt,
	.vidioc_s_fmt_meta_out = mtk_cam_videoc_g_meta_fmt,
	.vidioc_try_fmt_meta_out = mtk_cam_videoc_g_meta_fmt,
	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,
};

static const struct v4l2_format meta_fmts[] = {
	{
		.fmt.meta = {
			.dataformat = V4L2_META_FMT_MTISP_PARAMS,
			.buffersize = 128 * PAGE_SIZE,
		},
	},
	{
		.fmt.meta = {
			.dataformat = V4L2_META_FMT_MTISP_3A,
			.buffersize = 300 * PAGE_SIZE,
		},
	},
	{
		.fmt.meta = {
			.dataformat = V4L2_META_FMT_MTISP_AF,
			.buffersize = 160 * PAGE_SIZE,
		},
	},
	{
		.fmt.meta = {
			.dataformat = V4L2_META_FMT_MTISP_LCS,
			.buffersize = 72 * PAGE_SIZE,
		},
	},
	{
		.fmt.meta = {
			.dataformat = V4L2_META_FMT_MTISP_LMV,
			.buffersize = 256,
		},
	},
};

static const struct v4l2_format stream_out_fmts[] = {
	{
		.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_B8,
			.field = V4L2_FIELD_NONE,
			.colorspace = V4L2_COLORSPACE_SRGB,
			.num_planes = 1,
		},
	},
	{
		.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_B10,
			.field = V4L2_FIELD_NONE,
			.colorspace = V4L2_COLORSPACE_SRGB,
			.num_planes = 1,
		},
	},
	{
		.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_B12,
			.field = V4L2_FIELD_NONE,
			.colorspace = V4L2_COLORSPACE_SRGB,
			.num_planes = 1,
		},
	},
	{
		.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_B14,
			.field = V4L2_FIELD_NONE,
			.colorspace = V4L2_COLORSPACE_SRGB,
			.num_planes = 1,
		},
	},
};

static const struct v4l2_format bin_out_fmts[] = {
	{
		.fmt.pix_mp = {
			.width = RRZ_MAX_WIDTH,
			.height = RRZ_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_F8,
			.field = V4L2_FIELD_NONE,
			.colorspace = V4L2_COLORSPACE_RAW,
			.num_planes = 1,
		},
	},
	{
		.fmt.pix_mp = {
			.width = RRZ_MAX_WIDTH,
			.height = RRZ_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_F10,
			.field = V4L2_FIELD_NONE,
			.colorspace = V4L2_COLORSPACE_RAW,
			.num_planes = 1,
		},
	},
	{
		.fmt.pix_mp = {
			.width = RRZ_MAX_WIDTH,
			.height = RRZ_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_F12,
			.field = V4L2_FIELD_NONE,
			.colorspace = V4L2_COLORSPACE_RAW,
			.num_planes = 1,
		},
	},
	{
		.fmt.pix_mp = {
			.width = RRZ_MAX_WIDTH,
			.height = RRZ_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_F14,
			.field = V4L2_FIELD_NONE,
			.colorspace = V4L2_COLORSPACE_RAW,
			.num_planes = 1,
		},
	},
};

static const struct v4l2_frmsizeenum img_frm_size_nums[] = {
	{
		.index = 0,
		.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
		.stepwise = {
			.max_width = IMG_MAX_WIDTH,
			.min_width = IMG_MIN_WIDTH,
			.max_height = IMG_MAX_HEIGHT,
			.min_height = IMG_MIN_HEIGHT,
			.step_height = 1,
			.step_width = 1,
		},
	},
	{
		.index = 0,
		.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
		.stepwise = {
			.max_width = RRZ_MAX_WIDTH,
			.min_width = RRZ_MIN_WIDTH,
			.max_height = RRZ_MAX_HEIGHT,
			.min_height = RRZ_MIN_HEIGHT,
			.step_height = 1,
			.step_width = 1,
		},
	},
};

static const struct
mtk_cam_dev_node_desc output_queues[MTK_CAM_P1_TOTAL_OUTPUT] = {
	{
		.id = MTK_CAM_P1_META_IN_0,
		.name = "meta input",
		.description = "ISP tuning parameters",
		.cap = V4L2_CAP_META_OUTPUT,
		.buf_type = V4L2_BUF_TYPE_META_OUTPUT,
		.link_flags = 0,
		.capture = false,
		.image = false,
		.smem_alloc = true,
		.fmts = meta_fmts,
		.num_fmts = ARRAY_SIZE(meta_fmts),
		.default_fmt_idx = 0,
		.max_buf_count = 10,
		.ioctl_ops = &mtk_cam_v4l2_meta_out_ioctl_ops,
	},
};

static const struct
mtk_cam_dev_node_desc capture_queues[MTK_CAM_P1_TOTAL_CAPTURE] = {
	{
		.id = MTK_CAM_P1_MAIN_STREAM_OUT,
		.name = "main stream",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.link_flags = 0,
		.capture = true,
		.image = true,
		.smem_alloc = false,
		.dma_port = R_IMGO,
		.fmts = stream_out_fmts,
		.num_fmts = ARRAY_SIZE(stream_out_fmts),
		.default_fmt_idx = 1,
		.ioctl_ops = &mtk_cam_v4l2_vcap_ioctl_ops,
		.frmsizes = &img_frm_size_nums[0],
	},
	{
		.id = MTK_CAM_P1_PACKED_BIN_OUT,
		.name = "packed out",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.link_flags = 0,
		.capture = true,
		.image = true,
		.smem_alloc = false,
		.dma_port = R_RRZO,
		.fmts = bin_out_fmts,
		.num_fmts = ARRAY_SIZE(bin_out_fmts),
		.default_fmt_idx = 1,
		.ioctl_ops = &mtk_cam_v4l2_vcap_ioctl_ops,
		.frmsizes = &img_frm_size_nums[1],
	},
	{
		.id = MTK_CAM_P1_META_OUT_0,
		.name = "partial meta 0",
		.description = "AE/AWB histogram",
		.cap = V4L2_CAP_META_CAPTURE,
		.buf_type = V4L2_BUF_TYPE_META_CAPTURE,
		.link_flags = 0,
		.capture = true,
		.image = false,
		.smem_alloc = false,
		.dma_port = R_AAO | R_FLKO | R_PSO,
		.fmts = meta_fmts,
		.num_fmts = ARRAY_SIZE(meta_fmts),
		.default_fmt_idx = 1,
		.max_buf_count = 5,
		.ioctl_ops = &mtk_cam_v4l2_meta_cap_ioctl_ops,
	},
	{
		.id = MTK_CAM_P1_META_OUT_1,
		.name = "partial meta 1",
		.description = "AF histogram",
		.cap = V4L2_CAP_META_CAPTURE,
		.buf_type = V4L2_BUF_TYPE_META_CAPTURE,
		.link_flags = 0,
		.capture = true,
		.image = false,
		.smem_alloc = false,
		.dma_port = R_AFO,
		.fmts = meta_fmts,
		.num_fmts = ARRAY_SIZE(meta_fmts),
		.default_fmt_idx = 2,
		.max_buf_count = 5,
		.ioctl_ops = &mtk_cam_v4l2_meta_cap_ioctl_ops,
	},
	{
		.id = MTK_CAM_P1_META_OUT_2,
		.name = "partial meta 2",
		.description = "Local contrast enhanced statistics",
		.cap = V4L2_CAP_META_CAPTURE,
		.buf_type = V4L2_BUF_TYPE_META_CAPTURE,
		.link_flags = MEDIA_LNK_FL_DYNAMIC,
		.capture = true,
		.image = false,
		.smem_alloc = false,
		.dma_port = R_LCSO,
		.fmts = meta_fmts,
		.num_fmts = ARRAY_SIZE(meta_fmts),
		.default_fmt_idx = 3,
		.max_buf_count = 10,
		.ioctl_ops = &mtk_cam_v4l2_meta_cap_ioctl_ops,
	},
	{
		.id = MTK_CAM_P1_META_OUT_3,
		.name = "partial meta 3",
		.description = "Local motion vector histogram",
		.cap = V4L2_CAP_META_CAPTURE,
		.buf_type = V4L2_BUF_TYPE_META_CAPTURE,
		.link_flags = MEDIA_LNK_FL_DYNAMIC,
		.capture = true,
		.image = false,
		.smem_alloc = false,
		.dma_port = R_LMVO,
		.fmts = meta_fmts,
		.num_fmts = ARRAY_SIZE(meta_fmts),
		.default_fmt_idx = 4,
		.max_buf_count = 10,
		.ioctl_ops = &mtk_cam_v4l2_meta_cap_ioctl_ops,
	},
};

static const struct mtk_cam_dev_queues_setting queues_setting = {
	.output_node_descs = output_queues,
	.total_output_nodes = MTK_CAM_P1_TOTAL_OUTPUT,
	.capture_node_descs = capture_queues,
	.total_capture_nodes = MTK_CAM_P1_TOTAL_CAPTURE,
};

static __u32 get_pixel_byte_by_fmt(__u32 pix_fmt)
{
	switch (pix_fmt) {
	case V4L2_PIX_FMT_MTISP_B8:
	case V4L2_PIX_FMT_MTISP_F8:
		return 8;
	case V4L2_PIX_FMT_MTISP_B10:
	case V4L2_PIX_FMT_MTISP_F10:
		return 10;
	case V4L2_PIX_FMT_MTISP_B12:
	case V4L2_PIX_FMT_MTISP_F12:
		return 12;
	case V4L2_PIX_FMT_MTISP_B14:
	case V4L2_PIX_FMT_MTISP_F14:
		return 14;
	case V4L2_PIX_FMT_MTISP_U8:
	case V4L2_PIX_FMT_MTISP_U10:
	case V4L2_PIX_FMT_MTISP_U12:
	case V4L2_PIX_FMT_MTISP_U14:
		return 16;
	default:
		return 0;
	}
}

static __u32 align_main_stream_size(__u32 size, unsigned int pix_mode)
{
	switch (pix_mode) {
	case default_pixel_mode:
	case four_pixel_mode:
		return ALIGN(size, 8);
	case two_pixel_mode:
		return ALIGN(size, 4);
	case one_pixel_mode:
		return ALIGN(size, 2);
	default:
		break;
	}
	return 0;
}

static unsigned int align_packetd_out_size(__u32 size,
					   unsigned int pix_mode,
					   __u32 fmt)
{
	switch (pix_mode) {
	case default_pixel_mode:
	case four_pixel_mode:
		return ALIGN(size, 16);
	case two_pixel_mode:
		return ALIGN(size, 8);
	case one_pixel_mode:
		if (fmt == V4L2_PIX_FMT_MTISP_F10)
			return ALIGN(size, 4);
		else
			return ALIGN(size, 8);
	default:
		return ALIGN(size, 16);
	}
	return 0;
}

static __u32 cal_main_stream_stride(struct device *dev,
				    __u32 width,
				    __u32 pix_fmt,
				    __u32 pix_mode)
{
	__u32 stride;
	__u32 pixel_byte = get_pixel_byte_by_fmt(pix_fmt);

	width = ALIGN(width, 4);
	stride = ALIGN(DIV_ROUND_UP(width * pixel_byte, 8), 2);
	/* expand stride, instead of shrink width */
	stride = align_main_stream_size(stride, pix_mode);

	dev_dbg(dev,
		"main width:%d, pix_mode:%d, stride:%d\n",
		width, pix_mode, stride);
	return stride;
}

static __u32 cal_packed_out_stride(struct device *dev,
				   __u32 width,
				   __u32 pix_fmt,
				   __u32 pix_mode)
{
	__u32 stride;
	__u32 pixel_byte = get_pixel_byte_by_fmt(pix_fmt);

	width = ALIGN(width, 4);
	stride = DIV_ROUND_UP(width * 3, 2);
	stride = DIV_ROUND_UP(stride * pixel_byte, 8);
	/* expand stride, instead of shrink width */
	stride = align_packetd_out_size(stride, pix_mode, pix_fmt);

	dev_dbg(dev,
		"packed width:%d, pix_mode:%d, stride:%d\n",
		width, pix_mode, stride);

	return stride;
}

static __u32 cal_img_stride(struct device *dev,
			    int node_id,
			    __u32 width,
			    __u32 pix_fmt)
{
	__u32 bpl;

	/* Currently, only support one_pixel_mode */
	if (node_id == MTK_CAM_P1_MAIN_STREAM_OUT)
		bpl = cal_main_stream_stride(dev, width, pix_fmt,
					     one_pixel_mode);
	else if (node_id == MTK_CAM_P1_PACKED_BIN_OUT)
		bpl = cal_packed_out_stride(dev, width, pix_fmt,
					    one_pixel_mode);

	/* For DIP HW constrained, it needs 4 byte alignment */
	bpl = ALIGN(bpl, 4);

	return bpl;
}

const struct v4l2_format *
mtk_cam_dev_find_fmt(struct mtk_cam_dev_node_desc *desc, u32 format)
{
	unsigned int i;
	const struct v4l2_format *dev_fmt;

	for (i = 0; i < desc->num_fmts; i++) {
		dev_fmt = &desc->fmts[i];
		if (dev_fmt->fmt.pix_mp.pixelformat == format)
			return dev_fmt;
	}

	return NULL;
}

/* The helper to configure the device context */
void mtk_cam_dev_queue_setup(struct mtk_cam_dev *cam_dev,
			     const struct mtk_cam_dev_queues_setting *setting)
{
	unsigned int i, node_idx;

	node_idx = 0;

	/* Setup the output queue */
	for (i = 0; i < setting->total_output_nodes; i++)
		cam_dev->mem2mem2_nodes[node_idx++].desc =
			setting->output_node_descs[i];

	/* Setup the capture queue */
	for (i = 0; i < setting->total_capture_nodes; i++)
		cam_dev->mem2mem2_nodes[node_idx++].desc =
			setting->capture_node_descs[i];

	cam_dev->dev_node_num = node_idx;
}

int mtk_cam_dev_job_finish(struct mtk_cam_dev *cam_dev,
			   struct mtk_cam_dev_finish_param *fram_param)
{
	struct mtk_cam_dev_buffer *buf, *b0;

	if (!cam_dev->streaming)
		return 0;

	dev_dbg(&cam_dev->pdev->dev,
		"job recvied request fd:%d, frame_seq:%d state:%d\n",
		fram_param->request_fd,
		fram_param->frame_seq_no,
		fram_param->state);

	/*
	 * Set the buffer's VB2 status so that the user can dequeue
	 * the buffer.
	 */
	list_for_each_entry_safe(buf, b0, fram_param->list_buf, list) {
		list_del(&buf->list);
		buf->vbb.vb2_buf.timestamp = ktime_get_ns();
		buf->vbb.sequence = fram_param->frame_seq_no;
		if (buf->vbb.vb2_buf.state == VB2_BUF_STATE_ACTIVE)
			vb2_buffer_done(&buf->vbb.vb2_buf, fram_param->state);
	}

	return 0;
}

int mtk_cam_dev_event_frame_sync(struct mtk_cam_dev *cam_dev,
				 __u32 frame_seq_no)
{
	struct v4l2_event event;

	memset(&event, 0, sizeof(event));
	event.type = V4L2_EVENT_FRAME_SYNC;
	event.u.frame_sync.frame_sequence = frame_seq_no;
	v4l2_event_queue(cam_dev->subdev.devnode, &event);

	return 0;
}

/* Calcuate mplane pix format */
void mtk_cam_dev_cal_mplane_pix_fmt(struct device *dev,
				    struct v4l2_pix_format_mplane *dest_fmt,
				    unsigned int node_id)
{
	unsigned int i;
	__u32 bpl, sizeimage, imagsize;

	imagsize = 0;
	for (i = 0 ; i < dest_fmt->num_planes; ++i) {
		bpl = cal_img_stride(dev,
				     node_id,
				     dest_fmt->width,
				     dest_fmt->pixelformat);
		sizeimage = bpl * dest_fmt->height;
		imagsize += sizeimage;
		dest_fmt->plane_fmt[i].bytesperline = bpl;
		dest_fmt->plane_fmt[i].sizeimage = sizeimage;
		memset(dest_fmt->plane_fmt[i].reserved,
		       0, sizeof(dest_fmt->plane_fmt[i].reserved));
		dev_dbg(dev, "plane:%d,bpl:%d,sizeimage:%u\n",
			i,  bpl, dest_fmt->plane_fmt[i].sizeimage);
	}

	if (dest_fmt->num_planes == 1)
		dest_fmt->plane_fmt[0].sizeimage = imagsize;
}

void mtk_cam_dev_fmt_set_img(struct device *dev,
			     struct v4l2_pix_format_mplane *dest_fmt,
			     const struct v4l2_pix_format_mplane *src_fmt,
			     unsigned int node_id)
{
	dest_fmt->width = src_fmt->width;
	dest_fmt->height = src_fmt->height;
	dest_fmt->pixelformat = src_fmt->pixelformat;
	dest_fmt->field = src_fmt->field;
	dest_fmt->colorspace = src_fmt->colorspace;
	dest_fmt->num_planes = src_fmt->num_planes;
	/* Use default */
	dest_fmt->ycbcr_enc = V4L2_YCBCR_ENC_DEFAULT;
	dest_fmt->quantization = V4L2_QUANTIZATION_DEFAULT;
	dest_fmt->xfer_func =
		V4L2_MAP_XFER_FUNC_DEFAULT(dest_fmt->colorspace);
	memset(dest_fmt->reserved, 0, sizeof(dest_fmt->reserved));

	dev_dbg(dev, "%s: Dest Fmt:%c%c%c%c, w*h:%d*%d\n",
		__func__,
		(dest_fmt->pixelformat & 0xFF),
		(dest_fmt->pixelformat >> 8) & 0xFF,
		(dest_fmt->pixelformat >> 16) & 0xFF,
		(dest_fmt->pixelformat >> 24) & 0xFF,
		dest_fmt->width,
		dest_fmt->height);

	mtk_cam_dev_cal_mplane_pix_fmt(dev, dest_fmt, node_id);
}

/* Get the default format setting */
void mtk_cam_dev_load_default_fmt(struct device *dev,
				  struct mtk_cam_dev_node_desc *queue_desc,
				  struct v4l2_format *dest)
{
	const struct v4l2_format *default_fmt =
		&queue_desc->fmts[queue_desc->default_fmt_idx];

	dest->type = queue_desc->buf_type;

	/* Configure default format based on node type */
	if (queue_desc->image) {
		mtk_cam_dev_fmt_set_img(dev,
					&dest->fmt.pix_mp,
					&default_fmt->fmt.pix_mp,
					queue_desc->id);
	} else {
		dest->fmt.meta.dataformat = default_fmt->fmt.meta.dataformat;
		dest->fmt.meta.buffersize = default_fmt->fmt.meta.buffersize;
	}
}

/* Get a free buffer from a video node */
static struct mtk_cam_dev_buffer *
mtk_cam_dev_get_pending_buf(struct mtk_cam_dev *cam_dev, int node)
{
	struct mtk_cam_dev_buffer *buf;
	struct mtk_cam_video_device *vdev;

	if (node > cam_dev->dev_node_num || node < 0) {
		dev_err(&cam_dev->pdev->dev, "Invalid mtk_cam_dev node.\n");
		return NULL;
	}
	vdev = &cam_dev->mem2mem2_nodes[node];

	spin_lock(&vdev->slock);
	buf = list_first_entry_or_null(&vdev->pending_list,
				       struct mtk_cam_dev_buffer,
				       list);
	if (!buf) {
		spin_unlock(&vdev->slock);
		return NULL;
	}
	list_del(&buf->list);
	spin_unlock(&vdev->slock);

	return buf;
}

int mtk_cam_dev_queue_req_buffers(struct mtk_cam_dev *cam_dev)
{
	unsigned int node;
	const int mtk_cam_dev_node_num = cam_dev->dev_node_num;
	struct device *dev = &cam_dev->pdev->dev;
	struct mtk_cam_dev_start_param s_param;
	struct mtk_cam_dev_buffer *buf;

	memset(&s_param, 0, sizeof(s_param));

	if (!cam_dev->streaming) {
		dev_dbg(dev, "%s: stream off, no enqueue\n", __func__);
		return 0;
	}

	/* Check all enabled nodes to collect its buffer  */
	for (node = 0; node < mtk_cam_dev_node_num; node++) {
		if (!cam_dev->mem2mem2_nodes[node].enabled)
			continue;
		buf = mtk_cam_dev_get_pending_buf(cam_dev, node);
		if (!buf)
			continue;

		dev_dbg(dev,
			"Node:%d fd:%d idx:%d state:%d daddr:%pad addr:%pad",
			node,
			buf->vbb.request_fd,
			buf->vbb.vb2_buf.index,
			buf->vbb.vb2_buf.state,
			&buf->daddr,
			&buf->scp_addr);

		s_param.buffers[node] = buf;
		s_param.request_fd = buf->vbb.request_fd;
	}

	/* Trigger en-queued job to driver */
	mtk_isp_req_enqueue(dev, &s_param);

	return 0;
}

int mtk_cam_dev_init(struct platform_device *pdev,
		     struct mtk_cam_dev *cam_dev)
{
	int ret;

	cam_dev->pdev = pdev;

	mtk_cam_dev_queue_setup(cam_dev, &queues_setting);

	/* v4l2 sub-device registration */
	dev_dbg(&cam_dev->pdev->dev, "mem2mem2.name: %s\n",
		MTK_CAM_DEV_P1_NAME);

	ret = mtk_cam_mem2mem2_v4l2_register(cam_dev);
	if (ret)
		return ret;

	ret = mtk_cam_v4l2_async_register(cam_dev);
	if (ret)
		return ret;

	return 0;
}

int mtk_cam_dev_release(struct platform_device *pdev,
			struct mtk_cam_dev *cam_dev)
{
	mtk_cam_v4l2_async_unregister(cam_dev);
	mtk_cam_v4l2_unregister(cam_dev);

	return 0;
}
