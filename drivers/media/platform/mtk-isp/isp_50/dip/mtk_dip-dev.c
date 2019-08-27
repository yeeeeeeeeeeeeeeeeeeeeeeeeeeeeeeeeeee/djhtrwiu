// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 *
 * Author: Frederic Chen <frederic.chen@mediatek.com>
 *
 */

#include <linux/dma-mapping.h>
#include <linux/platform_device.h>
#include <media/videobuf2-dma-contig.h>
#include <media/v4l2-event.h>
#include "mtk_dip-dev.h"
#include "mtk-mdp3-regs.h"
#include "mtk-img-ipi.h"

int mtk_dip_pipe_init(struct mtk_dip_pipe *pipe,
		      struct mtk_dip_dev *dip_dev,
		      const struct mtk_dip_pipe_desc *setting,
		      struct media_device *media_dev,
		      struct v4l2_device *v4l2_dev)
{
	int ret, i;

	pipe->dip_dev = dip_dev;
	pipe->desc = setting;
	pipe->num_nodes = MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM;
	pipe->nodes_enabled = 0;
	pipe->nodes_streaming = 0;

	atomic_set(&pipe->pipe_job_sequence, 0);
	INIT_LIST_HEAD(&pipe->pipe_job_running_list);
	INIT_LIST_HEAD(&pipe->pipe_job_pending_list);
	spin_lock_init(&pipe->job_lock);
	mutex_init(&pipe->lock);

	for (i = 0; i < MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM; i++) {
		if (i < MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM) {
			pipe->nodes[i].desc =
			&pipe->desc->output_queue_descs[i];
		} else {
			int cap_idx = i - MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM;

			pipe->nodes[i].desc =
				&pipe->desc->capture_queue_descs[cap_idx];
		}

		pipe->nodes[i].flags =
			pipe->nodes[i].desc->flags;
		atomic_set(&pipe->nodes[i].sequence, 0);
		spin_lock_init(&pipe->nodes[i].buf_list_lock);
		INIT_LIST_HEAD(&pipe->nodes[i].buf_list);

		if (pipe->nodes[i].flags & MEDIA_LNK_FL_ENABLED)
			pipe->nodes_enabled |= 1 << i;

		pipe->nodes[i].crop.left = 0;
		pipe->nodes[i].crop.top = 0;
		pipe->nodes[i].compose.left = 0;
		pipe->nodes[i].compose.top = 0;

		if (V4L2_TYPE_IS_OUTPUT(pipe->nodes[i].desc->buf_type)) {
			pipe->nodes[i].crop.width =
				MTK_DIP_OUTPUT_MAX_WIDTH;
			pipe->nodes[i].crop.height =
				MTK_DIP_OUTPUT_MAX_HEIGHT;
			pipe->nodes[i].compose.width =
				MTK_DIP_OUTPUT_MAX_WIDTH;
			pipe->nodes[i].compose.height =
				MTK_DIP_OUTPUT_MAX_HEIGHT;
		} else {
			pipe->nodes[i].crop.width =
				MTK_DIP_CAPTURE_MAX_WIDTH;
			pipe->nodes[i].crop.height =
				MTK_DIP_CAPTURE_MAX_HEIGHT;
			pipe->nodes[i].compose.width =
				MTK_DIP_CAPTURE_MAX_WIDTH;
			pipe->nodes[i].compose.height =
				MTK_DIP_CAPTURE_MAX_HEIGHT;
		}
	}

	if (pipe->desc->master >= 0 &&
	    pipe->desc->master < MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM) {
		if (!(pipe->nodes[pipe->desc->master].flags &
		    MEDIA_LNK_FL_ENABLED))
			pipe->nodes_enabled |= 1 << pipe->desc->master;

		pipe->nodes[pipe->desc->master].flags |=
			MEDIA_LNK_FL_ENABLED | MEDIA_LNK_FL_IMMUTABLE;
	}

	ret = mtk_dip_pipe_v4l2_register(pipe, media_dev, v4l2_dev);
	if (ret) {
		dev_err(&pipe->dip_dev->pdev->dev,
			"%s: failed(%d) to create V4L2 devices\n",
			pipe->desc->name, ret);

		goto err_destroy_pipe_lock;
	}

	return 0;

err_destroy_pipe_lock:
	mutex_destroy(&pipe->lock);

	return ret;
}

int mtk_dip_pipe_release(struct mtk_dip_pipe *pipe)
{
	mtk_dip_pipe_v4l2_unregister(pipe);
	mutex_destroy(&pipe->lock);

	return 0;
}

int mtk_dip_pipe_next_job_id(struct mtk_dip_pipe *pipe)
{
	int global_job_id = atomic_inc_return(&pipe->pipe_job_sequence);

	return (global_job_id & 0x0000FFFF) | (pipe->desc->id << 16);
}

struct mtk_dip_pipe_job_info*
mtk_dip_pipe_get_running_job_info(struct mtk_dip_pipe *pipe, int pipe_job_id)
{
	struct mtk_dip_pipe_job_info *job_info;

	spin_lock(&pipe->job_lock);
	list_for_each_entry(job_info,
			    &pipe->pipe_job_running_list, list) {
		if (job_info->id == pipe_job_id) {
			spin_unlock(&pipe->job_lock);
			return job_info;
		}
	}
	spin_unlock(&pipe->job_lock);

	return NULL;
}

void mtk_dip_pipe_remove_job_info(struct mtk_dip_request *req)
{
	spin_lock(&req->dip_pipe->job_lock);
	list_del(&req->job_info.list);
	req->dip_pipe->num_jobs = req->dip_pipe->num_jobs - 1;
	dev_dbg(&req->dip_pipe->dip_dev->pdev->dev,
		"%s:%s: num of running jobs(%d)\n", __func__,
		req->dip_pipe->desc->name, req->dip_pipe->num_jobs);
	spin_unlock(&req->dip_pipe->job_lock);
}

void mtk_dip_pipe_debug_job(struct mtk_dip_pipe *pipe,
			    struct mtk_dip_pipe_job_info *job_info)
{
	int i;

	dev_dbg(&pipe->dip_dev->pdev->dev, "%s:%s: pipe-job(%p),id(%d)\n",
		__func__, pipe->desc->name, job_info, job_info->id);

	for (i = 0; i < MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM ; i++) {
		if (job_info->buf_map[i])
			dev_dbg(&pipe->dip_dev->pdev->dev, "%s:%s:buf(%p)\n",
				pipe->desc->name, pipe->nodes[i].desc->name,
				job_info->buf_map[i]);
	}
}

int mtk_dip_pipe_job_finish(struct mtk_dip_request *req,
			    enum vb2_buffer_state vbf_state)
{
	struct mtk_dip_pipe *pipe = req->dip_pipe;
	struct mtk_dip_pipe_job_info *job_info = &req->job_info;
	struct mtk_dip_dev_buffer *in_buf;
	int i;

	in_buf = job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_RAW_OUT];

	for (i = 0; i < MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM; i++) {
		struct mtk_dip_dev_buffer *dev_buf = job_info->buf_map[i];
		struct mtk_dip_video_device *node;

		if (!dev_buf)
			continue;

		if (in_buf && dev_buf != in_buf)
			dev_buf->vbb.vb2_buf.timestamp =
				in_buf->vbb.vb2_buf.timestamp;

		vb2_buffer_done(&dev_buf->vbb.vb2_buf, vbf_state);

		node = mtk_dip_vbq_to_node(dev_buf->vbb.vb2_buf.vb2_queue);
		spin_lock(&node->buf_list_lock);
		list_del(&dev_buf->list);
		spin_unlock(&node->buf_list_lock);

		dev_dbg(&pipe->dip_dev->pdev->dev,
			"%s:%s: return buf, idx(%d), state(%d)\n",
			pipe->desc->name, node->desc->name,
			dev_buf->vbb.vb2_buf.index, vbf_state);
	}

	dev_dbg(&pipe->dip_dev->pdev->dev,
		"%s:%s: finished job id(%d), vbf_state(%d)\n",
		__func__, pipe->desc->name, req->job_info.id, vbf_state);

	return 0;
}

static __u32 get_pixel_byte_by_fmt(__u32 pix_fmt)
{
	switch (pix_fmt) {
	case V4L2_PIX_FMT_MTISP_SBGGR10:
	case V4L2_PIX_FMT_MTISP_SGBRG10:
	case V4L2_PIX_FMT_MTISP_SGRBG10:
	case V4L2_PIX_FMT_MTISP_SRGGB10:
	case V4L2_PIX_FMT_MTISP_SBGGR10F:
	case V4L2_PIX_FMT_MTISP_SGBRG10F:
	case V4L2_PIX_FMT_MTISP_SGRBG10F:
	case V4L2_PIX_FMT_MTISP_SRGGB10F:
		return 10;
	default:
		return 0;
	}
}

static __u32
mtk_dip_pass1_cal_main_stride(__u32 width, __u32 pix_fmt)
{
	__u32 stride;
	__u32 pixel_byte = get_pixel_byte_by_fmt(pix_fmt);

	width = ALIGN(width, 4);
	stride = ALIGN(DIV_ROUND_UP(width * pixel_byte, 8), 2);

	return ALIGN(stride, 4);
}

static __u32
mtk_dip_pass1_cal_pack_stride(__u32 width, __u32 pix_fmt)
{
	__u32 stride;
	__u32 pixel_byte = get_pixel_byte_by_fmt(pix_fmt);

	width = ALIGN(width, 4);
	stride = DIV_ROUND_UP(width * 3, 2);
	stride = DIV_ROUND_UP(stride * pixel_byte, 8);

	if (pix_fmt == V4L2_PIX_FMT_MTISP_SBGGR10F ||
	    pix_fmt == V4L2_PIX_FMT_MTISP_SGBRG10F ||
	    pix_fmt == V4L2_PIX_FMT_MTISP_SGRBG10F ||
	    pix_fmt == V4L2_PIX_FMT_MTISP_SRGGB10F)
		stride =  ALIGN(stride, 4);
	else
		stride =  ALIGN(stride, 8);

	return stride;
}

static int is_stride_need_to_align(u32 format, u32 *need_aligned_fmts,
				   int length)
{
	int i;

	for (i = 0; i < length; i++) {
		if (format == need_aligned_fmts[i])
			return true;
	}

	return false;
}

/* Stride that is accepted by MDP HW */
static u32 dip_mdp_fmt_get_stride(struct v4l2_pix_format_mplane *mfmt,
				  const struct mtk_dip_dev_format *fmt,
				  unsigned int plane)
{
	enum mdp_color c = fmt->mdp_color;
	u32 bytesperline = (mfmt->width * fmt->row_depth[plane]) / 8;
	u32 stride = (bytesperline * MDP_COLOR_BITS_PER_PIXEL(c))
		/ fmt->row_depth[0];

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
static u32
dip_mdp_fmt_get_stride_contig(const struct mtk_dip_dev_format *fmt,
			      u32 pix_stride,
			      unsigned int plane)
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
static u32
dip_mdp_fmt_get_plane_size(const struct mtk_dip_dev_format *fmt,
			   u32 stride, u32 height,
			   unsigned int plane)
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

static int mtk_dip_pipe_get_stride(struct mtk_dip_pipe *pipe,
				   struct v4l2_pix_format_mplane *mfmt,
				   const struct mtk_dip_dev_format *dfmt,
				   int plane,
				   char *buf_name)
{
	int bpl;
	u32 fmts_pass1_main[] = {
		V4L2_PIX_FMT_MTISP_SBGGR10,
		V4L2_PIX_FMT_MTISP_SGBRG10,
		V4L2_PIX_FMT_MTISP_SGRBG10,
		V4L2_PIX_FMT_MTISP_SRGGB10,
	};

	u32 fmts_pass1_pack[] = {
		V4L2_PIX_FMT_MTISP_SBGGR10F,
		V4L2_PIX_FMT_MTISP_SGBRG10F,
		V4L2_PIX_FMT_MTISP_SGRBG10F,
		V4L2_PIX_FMT_MTISP_SRGGB10F,
	};

	if (is_stride_need_to_align(mfmt->pixelformat, fmts_pass1_main,
				    ARRAY_SIZE(fmts_pass1_main)))
		bpl = mtk_dip_pass1_cal_main_stride(mfmt->width,
						    mfmt->pixelformat);
	else if (is_stride_need_to_align(mfmt->pixelformat, fmts_pass1_pack,
					 ARRAY_SIZE(fmts_pass1_pack)))
		bpl = mtk_dip_pass1_cal_pack_stride(mfmt->width,
						    mfmt->pixelformat);
	else
		bpl = dip_mdp_fmt_get_stride(mfmt, dfmt, plane);

	dev_dbg(&pipe->dip_dev->pdev->dev,
		"%s:%s:%s: plane(%d), pixelformat(%x) width(%d), stride(%d)",
		__func__, pipe->desc->name, buf_name, plane,
		mfmt->pixelformat, mfmt->width, bpl);

	return bpl;
}

void mtk_dip_pipe_set_img_fmt(struct mtk_dip_pipe *pipe,
			      struct mtk_dip_video_device *node,
			      struct v4l2_pix_format_mplane *mfmt_to_fill,
			      const struct mtk_dip_dev_format *dev_fmt)
{
	int i;

	mfmt_to_fill->pixelformat = dev_fmt->format;
	mfmt_to_fill->num_planes = dev_fmt->num_planes;
	mfmt_to_fill->ycbcr_enc = V4L2_YCBCR_ENC_DEFAULT;
	mfmt_to_fill->field = V4L2_FIELD_NONE;

	memset(mfmt_to_fill->reserved, 0, sizeof(mfmt_to_fill->reserved));

	dev_dbg(&pipe->dip_dev->pdev->dev,
		"%s:%s:%s: Fmt(%c%c%c%c),  w(%d),h(%d), f(%d)\n",
		__func__, pipe->desc->name, node->desc->name,
		mfmt_to_fill->pixelformat & 0xff,
		mfmt_to_fill->pixelformat >> 8 & 0xff,
		mfmt_to_fill->pixelformat >> 16 & 0xff,
		mfmt_to_fill->pixelformat >> 24 & 0xff,
		mfmt_to_fill->width, mfmt_to_fill->height,
		mfmt_to_fill->field);

	for (i = 0; i < mfmt_to_fill->num_planes; ++i) {
		u32 min_bpl = (mfmt_to_fill->width * dev_fmt->row_depth[i]) / 8;
		u32 bpl = mfmt_to_fill->plane_fmt[i].bytesperline;
		u32 sizeimage;

		if (bpl < min_bpl)
			bpl = min_bpl;

		sizeimage = (bpl * mfmt_to_fill->height * dev_fmt->depth[i])
			/ dev_fmt->row_depth[i];
		mfmt_to_fill->plane_fmt[i].bytesperline = bpl;
		if (mfmt_to_fill->plane_fmt[i].sizeimage < sizeimage)
			mfmt_to_fill->plane_fmt[i].sizeimage = sizeimage;

		memset(mfmt_to_fill->plane_fmt[i].reserved,
		       0, sizeof(mfmt_to_fill->plane_fmt[i].reserved));

		dev_dbg(&pipe->dip_dev->pdev->dev,
			"%s:%s:%s: plane(%d): bpl(%u), min_bpl(%u), s(%u)\n",
			__func__, pipe->desc->name, node->desc->name,
			i, bpl, min_bpl, mfmt_to_fill->plane_fmt[i].sizeimage);
	}
}

static void set_meta_fmt(struct mtk_dip_pipe *pipe,
			 struct v4l2_meta_format *metafmt_to_fill,
			 const struct mtk_dip_dev_format *dev_fmt)
{
	metafmt_to_fill->dataformat = dev_fmt->format;

	if (dev_fmt->buffer_size <= 0) {
		dev_dbg(&pipe->dip_dev->pdev->dev,
			"%s: Invalid meta buf size(%u), use default(%u)\n",
			pipe->desc->name, dev_fmt->buffer_size,
			MTK_DIP_DEV_META_BUF_DEFAULT_SIZE);

		metafmt_to_fill->buffersize =
			MTK_DIP_DEV_META_BUF_DEFAULT_SIZE;
	} else {
		metafmt_to_fill->buffersize = dev_fmt->buffer_size;
	}
}

void mtk_dip_pipe_load_default_fmt(struct mtk_dip_pipe *pipe,
				   struct mtk_dip_video_device *node,
				   struct v4l2_format *fmt_to_fill)
{
	int idx = node->desc->default_fmt_idx;

	if (node->desc->num_fmts == 0) {
		dev_err(&pipe->dip_dev->pdev->dev,
			"%s:%s: desc->num_fmts is 0, no format support list\n",
		       __func__, node->desc->name);

		return;
	}

	if (idx >= node->desc->num_fmts) {
		dev_err(&pipe->dip_dev->pdev->dev,
			"%s:%s: invalid idx(%d), must < num_fmts(%d)\n",
			__func__, node->desc->name, idx, node->desc->num_fmts);

		idx = 0;
	}

	fmt_to_fill->type = node->desc->buf_type;
	if (mtk_dip_buf_is_meta(node->desc->buf_type)) {
		set_meta_fmt(pipe, &fmt_to_fill->fmt.meta,
			     &node->desc->fmts[idx]);
	} else {
		fmt_to_fill->fmt.pix_mp.width = node->desc->default_width;
		fmt_to_fill->fmt.pix_mp.height = node->desc->default_height;
		mtk_dip_pipe_set_img_fmt(pipe, node, &fmt_to_fill->fmt.pix_mp,
					 &node->desc->fmts[idx]);
	}
}

const struct mtk_dip_dev_format*
mtk_dip_pipe_find_fmt(struct mtk_dip_pipe *pipe,
		      struct mtk_dip_video_device *node,
		      u32 format)
{
	int i;

	for (i = 0; i < node->desc->num_fmts; i++) {
		if (node->desc->fmts[i].format == format)
			return &node->desc->fmts[i];
	}

	return NULL;
}

static enum mdp_ycbcr_profile
map_ycbcr_prof_mplane(struct v4l2_pix_format_mplane *pix_mp, u32 mdp_color)
{
	switch (pix_mp->colorspace) {
	case V4L2_COLORSPACE_DEFAULT:
		if (pix_mp->quantization == V4L2_QUANTIZATION_FULL_RANGE)
			return MDP_YCBCR_PROFILE_FULL_BT601;
		return MDP_YCBCR_PROFILE_BT601;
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
	}

	if (MDP_COLOR_IS_RGB(mdp_color))
		return MDP_YCBCR_PROFILE_FULL_BT601;

	if (pix_mp->quantization == V4L2_QUANTIZATION_FULL_RANGE)
		return MDP_YCBCR_PROFILE_FULL_BT601;

	return MDP_YCBCR_PROFILE_BT601; }

static inline int is_contig_mp_buffer(struct mtk_dip_dev_buffer *dev_buf)
{
	return !(MDP_COLOR_GET_PLANE_COUNT(dev_buf->dev_fmt->mdp_color) == 1);
}

static int fill_ipi_img_param_mp(struct mtk_dip_pipe *pipe,
				 struct img_image_buffer *b,
				 struct mtk_dip_dev_buffer *dev_buf,
				 char *buf_name)
{
	struct v4l2_pix_format_mplane *pix_mp;
	const struct mtk_dip_dev_format *mdp_fmt;
	unsigned int i;
	unsigned int total_plane_size = 0;

	if (!dev_buf->dev_fmt) {
		dev_err(&pipe->dip_dev->pdev->dev,
			"%s: %s's dev format not set\n",
			__func__, buf_name);
		return -EINVAL;
	}

	pix_mp = &dev_buf->fmt.fmt.pix_mp;
	mdp_fmt = dev_buf->dev_fmt;

	b->usage = dev_buf->dma_port;
	b->format.colorformat = dev_buf->dev_fmt->mdp_color;
	b->format.width = dev_buf->fmt.fmt.pix_mp.width;
	b->format.height = dev_buf->fmt.fmt.pix_mp.height;
	b->format.ycbcr_prof =
		map_ycbcr_prof_mplane(pix_mp,
				      dev_buf->dev_fmt->mdp_color);
	dev_dbg(&pipe->dip_dev->pdev->dev,
		"%s: buf(%s), IPI: w(%d),h(%d),c(0x%x),cp(%d)\n",
		pipe->desc->name,
		buf_name,
		b->format.width,
		b->format.height,
		b->format.colorformat,
		b->format.ycbcr_prof);

	for (i = 0; i < pix_mp->num_planes; ++i) {
		u32 stride = mtk_dip_pipe_get_stride(pipe, pix_mp, mdp_fmt,
						     i, buf_name);

		b->format.plane_fmt[i].stride = stride;
		b->format.plane_fmt[i].size =
			dip_mdp_fmt_get_plane_size(mdp_fmt, stride,
						   pix_mp->height, i);
		b->iova[i] = dev_buf->isp_daddr[i];
		dev_dbg(&pipe->dip_dev->pdev->dev,
			"Non-contiguous-mp-buf:plane(%i),stride(%d),size(%d),iova(%lx)",
			i,
			b->format.plane_fmt[i].stride,
			b->format.plane_fmt[i].size,
			b->iova[i]);
		total_plane_size += b->format.plane_fmt[i].size;
	}

	if (!is_contig_mp_buffer(dev_buf)) {
		dev_dbg(&pipe->dip_dev->pdev->dev,
			"Non-contiguous-mp-buf(%s),total-plane-size(%d),dma_port(%d)\n",
			buf_name,
			total_plane_size,
			b->usage);
		return 0;
	}

	for (; i < MDP_COLOR_GET_PLANE_COUNT(b->format.colorformat); ++i) {
		u32 stride = dip_mdp_fmt_get_stride_contig
				(mdp_fmt, b->format.plane_fmt[0].stride, i);

		b->format.plane_fmt[i].stride = stride;
		b->format.plane_fmt[i].size =
			dip_mdp_fmt_get_plane_size(mdp_fmt, stride,
						   pix_mp->height, i);
		b->iova[i] = b->iova[i - 1] + b->format.plane_fmt[i - 1].size;
		dev_dbg(&pipe->dip_dev->pdev->dev,
			"Contiguous-mp-buf:plane(%i),stride(%d),size(%d),iova(%lx)",
			i,
			b->format.plane_fmt[i].stride,
			b->format.plane_fmt[i].size,
			b->iova[i]);
		total_plane_size += b->format.plane_fmt[i].size;
	}

	dev_dbg(&pipe->dip_dev->pdev->dev,
		"Contiguous-mp-buf(%s),v4l2-sizeimage(%d),total-plane-size(%d)\n",
		buf_name,
		pix_mp->plane_fmt[0].sizeimage,
		total_plane_size);

	return 0;
}

static int fill_input_ipi_param(struct mtk_dip_pipe *pipe,
				struct img_input *iin,
				struct mtk_dip_dev_buffer *dev_buf,
				char *buf_name)
{
	struct img_image_buffer *img = &iin->buffer;

	return fill_ipi_img_param_mp(pipe, img, dev_buf,
				     buf_name);
}

static int fill_output_ipi_param(struct mtk_dip_pipe *pipe,
				 struct img_output *iout,
				 struct mtk_dip_dev_buffer *dev_buf_out,
				 struct mtk_dip_dev_buffer *dev_buf_in,
				 char *buf_name)
{
	int ret;
	struct img_image_buffer *img = &iout->buffer;

	ret = fill_ipi_img_param_mp(pipe, img, dev_buf_out,
				    buf_name);
	iout->crop.left = 0;
	iout->crop.top = 0;
	iout->crop.width = dev_buf_in->fmt.fmt.pix_mp.width;
	iout->crop.height = dev_buf_in->fmt.fmt.pix_mp.height;
	iout->crop.left_subpix = 0;
	iout->crop.top_subpix = 0;
	iout->crop.width_subpix = 0;
	iout->crop.height_subpix = 0;
	iout->rotation = 0;

	dev_dbg(&pipe->dip_dev->pdev->dev,
		"%s: buf(%s) IPI-ext:c_l(%d),c_t(%d),c_w(%d),c_h(%d)\n",
		pipe->desc->name,
		buf_name,
		iout->crop.left,
		iout->crop.top,
		iout->crop.width,
		iout->crop.height);

	dev_dbg(&pipe->dip_dev->pdev->dev,
		"c_ls(%d),c_ts(%d),c_ws(%d),c_hs(%d),rot(%d)\n",
		iout->crop.left_subpix,
		iout->crop.top_subpix,
		iout->crop.width_subpix,
		iout->crop.height_subpix,
		iout->rotation);

	return ret;
}

static u32 dip_to_fixed(u32 *r, struct v4l2_fract *f)
{
	u32 q;

	if (f->denominator == 0) {
		*r = 0;
		return 0;
	}

	q = f->numerator / f->denominator;
	*r = (((u64)f->numerator - q * f->denominator) << IMG_SUBPIXEL_SHIFT)
		/ f->denominator;
	return q;
}

static void dip_set_src_crop(struct img_crop *c, struct mtk_dip_crop *crop)
{
	c->left = crop->c.left
		+ dip_to_fixed(&c->left_subpix, &crop->left_subpix);
	c->top = crop->c.top
		+ dip_to_fixed(&c->top_subpix, &crop->top_subpix);
	c->width = crop->c.width
		+ dip_to_fixed(&c->width_subpix, &crop->width_subpix);
	c->height = crop->c.height
		+ dip_to_fixed(&c->height_subpix, &crop->height_subpix);
}

static void dip_set_orientation(struct img_output *out,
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

static void dip_set_crop_config(struct mtk_dip_dev *dip_dev,
				struct mtk_dip_dev_buffer *dev_buf_out,
				struct img_output *iout, char *buf_name)
{
	iout->buffer.format.width = dev_buf_out->compose.width;
	iout->buffer.format.height = dev_buf_out->compose.height;

	dip_set_src_crop(&iout->crop, &dev_buf_out->crop);

	dev_dbg(&dip_dev->pdev->dev,
		"IPI-ext(%s):c_l(%d),c_t(%d),c_w(%d),c_h(%d)\n",
		buf_name, iout->crop.left, iout->crop.top,
		iout->crop.width,
		iout->crop.height);

	dev_dbg(&dip_dev->pdev->dev,
		"c_ls(%d),c_ts(%d),c_ws(%d),c_hs(%d)\n",
		iout->crop.left_subpix,
		iout->crop.top_subpix,
		iout->crop.width_subpix, iout->crop.height_subpix);
}

static void dip_set_rotate_config(struct mtk_dip_dev *dev_ctx,
				  struct mtk_dip_dev_buffer *dev_buf_in,
				  struct mtk_dip_dev_buffer *dev_buf_out,
				  struct img_output *iout, char *buf_name)
{
	dip_set_orientation(iout, dev_buf_out->rotation,
			    dev_buf_out->hflip, dev_buf_out->vflip);

	dev_dbg(&dev_ctx->pdev->dev,
		"IPI-ext(%s)r(%d)\n", buf_name, iout->rotation);
}

void mtk_dip_pipe_ipi_params_config(struct mtk_dip_request *req)
{
	struct mtk_dip_pipe *pipe = req->dip_pipe;
	struct platform_device *pdev = pipe->dip_dev->pdev;
	struct mtk_dip_pipe_job_info *pipe_job_info = &req->job_info;
	int out_img_buf_idx;
	int in_img_buf_idx;
	struct img_ipi_frameparam *dip_param = &req->img_fparam.frameparam;
	struct mtk_dip_dev_buffer *dev_buf_in;
	struct mtk_dip_dev_buffer *dev_buf_out;
	struct mtk_dip_dev_buffer *dev_buf_tuning;
	int i = 0;
	int mdp_ids[2] = {MTK_DIP_VIDEO_NODE_ID_MDP0_CAPTURE,
			  MTK_DIP_VIDEO_NODE_ID_MDP1_CAPTURE};
	char *mdp_names[2] = {"mdp0", "mdp1"};

	dev_dbg(&pdev->dev,
		"%s:%s: pipe-job id(%d)\n",
		__func__, pipe->desc->name,
		pipe_job_info->id);

	/* Fill ipi params for DIP driver */
	memset(dip_param, 0, sizeof(*dip_param));
	dip_param->index = pipe_job_info->id;
	dip_param->type = STREAM_ISP_IC;

	/* Tuning buffer */
	dev_buf_tuning =
		pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_TUNING_OUT];
	if (dev_buf_tuning) {
		dev_dbg(&pdev->dev,
			"Tuning buf queued: scp_daddr(%pad),isp_daddr(%pad)\n",
			&dev_buf_tuning->scp_daddr[0],
			&dev_buf_tuning->isp_daddr[0]);
		dip_param->tuning_data.pa =
			(uint32_t)dev_buf_tuning->scp_daddr[0];
		dip_param->tuning_data.present = true;
		dip_param->tuning_data.iova =
			(uint32_t)dev_buf_tuning->isp_daddr[0];
	} else {
		dev_dbg(&pdev->dev,
			"No enqueued tuning buffer: scp_daddr(%llx),present(%llx),isp_daddr(%llx\n",
			dip_param->tuning_data.pa,
			dip_param->tuning_data.present,
			dip_param->tuning_data.iova);
	}

	in_img_buf_idx = 0;

	/* Raw-in buffer */
	dev_buf_in =
		pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_RAW_OUT];
	if (dev_buf_in) {
		struct img_input *iin = &dip_param->inputs[in_img_buf_idx];

		fill_input_ipi_param(pipe, iin, dev_buf_in, "RAW");
		in_img_buf_idx++;
	}

	/* Array of MDP buffers */
	out_img_buf_idx = 0;

	for (i = 0; i < ARRAY_SIZE(mdp_ids); i++) {
		dev_buf_out =
			pipe_job_info->buf_map[mdp_ids[i]];
		if (dev_buf_out) {
			struct img_output *iout =
				&dip_param->outputs[out_img_buf_idx];

			fill_output_ipi_param(pipe, iout, dev_buf_out,
					      dev_buf_in, mdp_names[i]);

			dip_set_crop_config(pipe->dip_dev, dev_buf_out,
					    iout, mdp_names[i]);

			/* MDP 0 support rotation */
			if (i == 0)
				dip_set_rotate_config(pipe->dip_dev,
						      dev_buf_in, dev_buf_out,
						      iout, mdp_names[i]);
			out_img_buf_idx++;
		}
	}

	/* IMG2O buffer */
	dev_buf_out =
		pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_IMG2_CAPTURE];
	if (dev_buf_out) {
		struct img_output *iout = &dip_param->outputs[out_img_buf_idx];

		fill_output_ipi_param(pipe, iout, dev_buf_out,
				      dev_buf_in,  "IMG2O");
		out_img_buf_idx++;
	}

	/* IMG3O buffer */
	dev_buf_out =
		pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_IMG3_CAPTURE];
	if (dev_buf_out) {
		struct img_output *iout = &dip_param->outputs[out_img_buf_idx];

		fill_output_ipi_param(pipe, iout, dev_buf_out,
				      dev_buf_in,  "IMG3O");
		out_img_buf_idx++;
	}

	/* VIPI buffer */
	dev_buf_in =
		pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_VIPI_OUT];
	if (dev_buf_in) {
		struct img_input *iin = &dip_param->inputs[in_img_buf_idx];

		fill_input_ipi_param(pipe, iin, dev_buf_in, "VIPI");
		in_img_buf_idx++;
	}

	/* LCEI buffer */
	dev_buf_in =
		pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_LCEI_OUT];
	if (dev_buf_in) {
		struct img_input *iin = &dip_param->inputs[in_img_buf_idx];

		fill_input_ipi_param(pipe, iin, dev_buf_in, "LCEI");
		in_img_buf_idx++;
	}

	dip_param->num_outputs = out_img_buf_idx;
	dip_param->num_inputs = in_img_buf_idx;
}

void mtk_dip_pipe_try_enqueue(struct mtk_dip_pipe *pipe)
{
	struct mtk_dip_pipe_job_info *job_info;
	struct mtk_dip_pipe_job_info *tmp_job_info;
	struct list_head enqueue_job_list;

	INIT_LIST_HEAD(&enqueue_job_list);
	if (!pipe->streaming)
		return;

	spin_lock(&pipe->job_lock);
	list_for_each_entry_safe(job_info, tmp_job_info,
				 &pipe->pipe_job_pending_list,
				 list) {
		list_del(&job_info->list);
		pipe->num_pending_jobs--;
		dev_dbg(&pipe->dip_dev->pdev->dev,
			"%s:%s: current num of pending jobs(%d)\n",
			__func__, pipe->desc->name,
			pipe->num_pending_jobs);
		list_add_tail(&job_info->list,
			      &enqueue_job_list);
	}
	spin_unlock(&pipe->job_lock);

	list_for_each_entry_safe(job_info, tmp_job_info,
				 &enqueue_job_list,
				 list) {
		struct mtk_dip_request *req =
				mtk_dip_pipe_job_info_to_req(job_info);

		list_del(&job_info->list);

		spin_lock(&pipe->job_lock);
		list_add_tail(&job_info->list,
			      &pipe->pipe_job_running_list);
			pipe->num_jobs++;
			dev_dbg(&pipe->dip_dev->pdev->dev,
				"%s:%s: current num of running jobs(%d)\n",
				__func__, pipe->desc->name,
				pipe->num_jobs);
		spin_unlock(&pipe->job_lock);

		mtk_dip_hw_enqueue(&pipe->dip_dev->dip_hw, req);
	}
}
