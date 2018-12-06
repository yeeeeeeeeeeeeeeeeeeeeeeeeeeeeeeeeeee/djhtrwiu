// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Frederic Chen <frederic.chen@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/dma-mapping.h>
#include <linux/platform_device.h>
#include <media/videobuf2-dma-contig.h>
#include <media/v4l2-event.h>
#include "mtk_dip-dev.h"
#include "mtk_dip-smem.h"
#include "mtk-mdp3-regs.h"
#include "mtk-img-ipi.h"

int mtk_dip_pipe_init(struct mtk_dip_pipe *dip_pipe,
		      struct mtk_dip_dev *dip_dev,
		      struct mtk_dip_pipe_desc *setting,
		      struct media_device *media_dev,
		      struct v4l2_device *v4l2_dev,
		      struct mtk_dip_smem_dev *smem_alloc_dev)
{
	int ret, i;

	dip_pipe->dip_dev = dip_dev;
	dip_pipe->desc = setting;
	dip_pipe->smem_alloc_dev = smem_alloc_dev;

	atomic_set(&dip_pipe->pipe_job_sequence, 0);
	spin_lock_init(&dip_pipe->job_lock);
	mutex_init(&dip_pipe->lock);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev, "init pipe(%s,%d)\n",
		dip_pipe->desc->name,
		dip_pipe->desc->id);

	dip_pipe->num_nodes = MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM;

	for (i = 0; i < MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM; i++) {
		dip_pipe->nodes[i].desc =
			&dip_pipe->desc->output_queue_descs[i];
		dip_pipe->nodes[i].immutable = 0;
		dip_pipe->nodes[i].enabled =
			dip_pipe->nodes[i].desc->default_enable;
		dip_pipe->nodes[i].crop.left = 0;
		dip_pipe->nodes[i].crop.top = 0;
		dip_pipe->nodes[i].compose.left = 0;
		dip_pipe->nodes[i].compose.top = 0;

		if (V4L2_TYPE_IS_OUTPUT(dip_pipe->nodes[i].desc->buf_type)) {
			dip_pipe->nodes[i].crop.width =
				MTK_DIP_OUTPUT_MAX_WIDTH;
			dip_pipe->nodes[i].crop.height =
				MTK_DIP_OUTPUT_MAX_HEIGHT;
			dip_pipe->nodes[i].compose.width =
				MTK_DIP_OUTPUT_MAX_WIDTH;
			dip_pipe->nodes[i].compose.height =
				MTK_DIP_OUTPUT_MAX_HEIGHT;
		} else {
			dip_pipe->nodes[i].crop.width =
				MTK_DIP_CAPTURE_MAX_WIDTH;
			dip_pipe->nodes[i].crop.height =
				MTK_DIP_CAPTURE_MAX_HEIGHT;
			dip_pipe->nodes[i].compose.width =
				MTK_DIP_CAPTURE_MAX_WIDTH;
			dip_pipe->nodes[i].compose.height =
				MTK_DIP_CAPTURE_MAX_HEIGHT;
		}

		atomic_set(&dip_pipe->nodes[i].sequence, 0);

		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"%s: init node(%s,%d)\n",
			dip_pipe->desc->name,
			dip_pipe->nodes[i].desc->name, i);
	}

	for (i = MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM;
	     i < MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM; i++) {
		int cap_idx = i - MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM;

		dip_pipe->nodes[i].desc =
			&dip_pipe->desc->capture_queue_descs[cap_idx];
		dip_pipe->nodes[i].immutable = 0;
		dip_pipe->nodes[i].enabled =
			dip_pipe->nodes[i].desc->default_enable;
		atomic_set(&dip_pipe->nodes[i].sequence, 0);

		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"%s: init node(%s,%d)\n",
			dip_pipe->desc->name,
			dip_pipe->nodes[i].desc->name, i);
	}

	if (dip_pipe->desc->master >= 0 &&
	    dip_pipe->desc->master < MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM) {
		dip_pipe->nodes[dip_pipe->desc->master].immutable = 1;
		dip_pipe->nodes[dip_pipe->desc->master].enabled = 1;
	}

	ret = mtk_dip_ctrl_init(dip_pipe);

	if (ret) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s: failed(%d) to initialize ctrls\n",
			dip_pipe->desc->name, ret);
		goto failed_ctrl;
	}

	ret = mtk_dip_pipe_v4l2_register(dip_pipe, media_dev, v4l2_dev);

	if (ret) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s: failed(%d) to create V4L2 devices\n",
			dip_pipe->desc->name, ret);
		goto failed_pipe;
	}

	return 0;

failed_ctrl:
failed_pipe:
	mutex_destroy(&dip_pipe->lock);
	return ret;
}

static int mtk_dip_pipe_next_job_id(struct mtk_dip_pipe *dip_pipe)
{
	int global_job_id =
		atomic_inc_return(&dip_pipe->pipe_job_sequence);

	global_job_id =
		(global_job_id & 0x0000FFFF) |
		(dip_pipe->desc->id << 16);

	return global_job_id;
}

int mtk_dip_pipe_init_job_infos(struct mtk_dip_pipe *dip_pipe)
{
	int i;

	spin_lock(&dip_pipe->job_lock);

	dip_pipe->num_pipe_job_infos = ARRAY_SIZE(dip_pipe->pipe_job_infos);
	INIT_LIST_HEAD(&dip_pipe->pipe_job_running_list);
	INIT_LIST_HEAD(&dip_pipe->pipe_job_free_list);

	for (i = 0; i < dip_pipe->num_pipe_job_infos; i++) {
		struct mtk_dip_pipe_job_info *pipe_job_info =
			&dip_pipe->pipe_job_infos[i];
		list_add_tail(&pipe_job_info->list,
			      &dip_pipe->pipe_job_free_list);
	}

	spin_unlock(&dip_pipe->job_lock);

	return 0;
}

static int mtk_dip_pipe_process_pipe_job_info(struct mtk_dip_pipe *dip_pipe,
					      struct mtk_dip_pipe_job_info
					      *pipe_job_info)
{
	spin_lock(&dip_pipe->job_lock);

	list_del(&pipe_job_info->list);
	list_add_tail(&pipe_job_info->list, &dip_pipe->pipe_job_running_list);

	spin_unlock(&dip_pipe->job_lock);
	return 0;
}

struct mtk_dip_pipe_job_info *
mtk_dip_pipe_get_running_job_info(struct mtk_dip_pipe *dip_pipe,
				  int pipe_job_id)
{
	struct mtk_dip_pipe_job_info *pipe_job_info = NULL;

	spin_lock(&dip_pipe->job_lock);

	list_for_each_entry(pipe_job_info,
			    &dip_pipe->pipe_job_running_list, list) {
		if (pipe_job_info->id == pipe_job_id) {
			spin_unlock(&dip_pipe->job_lock);
			return pipe_job_info;
		}
	}

	spin_unlock(&dip_pipe->job_lock);

	return NULL;
}

static int
mtk_dip_pipe_free_job_info(struct mtk_dip_pipe *dip_pipe,
			   struct mtk_dip_pipe_job_info *pipe_job_info)
{
	spin_lock(&dip_pipe->job_lock);

	list_del(&pipe_job_info->list);
	list_add_tail(&pipe_job_info->list, &dip_pipe->pipe_job_free_list);

	spin_unlock(&dip_pipe->job_lock);

	return 0;
}

static struct mtk_dip_pipe_job_info *
mtk_dip_pipe_get_free_job_info(struct mtk_dip_pipe *dip_pipe)
{
	struct mtk_dip_pipe_job_info *pipe_job_info = NULL;

	spin_lock(&dip_pipe->job_lock);
	list_for_each_entry(pipe_job_info,
			    &dip_pipe->pipe_job_free_list, list) {
		dev_dbg(&dip_pipe->dip_dev->pdev->dev, "Found free pipe job\n");
		spin_unlock(&dip_pipe->job_lock);
		return pipe_job_info;
	}
	spin_unlock(&dip_pipe->job_lock);

	dev_err(&dip_pipe->dip_dev->pdev->dev,
		"%s: can't found free pipe job\n",
		dip_pipe->desc->name);

	return NULL;
}

static void
mtk_dip_pipe_update_job_info(struct mtk_dip_pipe *dip_pipe,
			     struct mtk_dip_pipe_job_info *pipe_job_info,
			     struct mtk_dip_video_device *node,
			     struct mtk_dip_dev_buffer *dev_buf)
{
	if (!pipe_job_info || !dev_buf || !node) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s: update pipe-job(%p) failed, buf(%p),node(%p)\n",
			dip_pipe->desc->name,
			pipe_job_info, dev_buf, node);
		return;
	}

	if (pipe_job_info->buf_map[node->desc->id])
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: buf overwrite\n",
			 dip_pipe->desc->name,
			 node->desc->name);

	if (node->desc->buf_type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE)
		pipe_job_info->num_img_capture_bufs++;

	if (node->desc->buf_type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE)
		pipe_job_info->num_img_output_bufs++;

	if (node->desc->buf_type == V4L2_BUF_TYPE_META_OUTPUT)
		pipe_job_info->num_meta_output_bufs++;

	if (node->desc->buf_type == V4L2_BUF_TYPE_META_CAPTURE)
		pipe_job_info->num_meta_capture_bufs++;

	pipe_job_info->buf_map[node->desc->id] = dev_buf;

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s: added buf(%p) to pipe-job(%p)\n",
		dip_pipe->desc->name, node->desc->name, dev_buf,
		pipe_job_info);
}

static void mtk_dip_pipe_debug_job(struct mtk_dip_pipe *dip_pipe,
				   struct mtk_dip_pipe_job_info *pipe_job_info)
{
	int i;

	if (!dip_pipe || !pipe_job_info)
		return;

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s: pipe-job(%p),id(%d),req(%p)buf nums(%d,%d,%d,%d)\n",
		dip_pipe->desc->name,
		pipe_job_info,
		pipe_job_info->id,
		pipe_job_info->req,
		pipe_job_info->num_img_capture_bufs,
		pipe_job_info->num_img_output_bufs,
		pipe_job_info->num_meta_capture_bufs,
		pipe_job_info->num_meta_output_bufs);

	for (i = 0; i < MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM ; i++) {
		if (pipe_job_info->buf_map[i])
			dev_dbg(&dip_pipe->dip_dev->pdev->dev,
				"Node(%s,%d), buf(%p)\n",
				dip_pipe->nodes[i].desc->name, i,
				pipe_job_info->buf_map[i]);
	}
}

int mtk_dip_pipe_job_finish(struct mtk_dip_pipe *dip_pipe,
			    unsigned int pipe_job_info_id,
			    enum vb2_buffer_state vbf_state)
{
	int i;
	struct mtk_dip_pipe_job_info *job_info = NULL;
	const int pipe_id =
		mtk_dip_pipe_get_pipe_from_job_id(pipe_job_info_id);
	u64 timestamp = 0;

	if (!dip_pipe)
		pr_err("%s: pipe-job id(%d) release failed, dip_pipe is null\n",
		       __func__, pipe_job_info_id);

	job_info = mtk_dip_pipe_get_running_job_info(dip_pipe,
						     pipe_job_info_id);

	if (!job_info) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: can't find pipe-job id(%d)\n",
			__func__, dip_pipe->desc->name, pipe_id);
		return -EINVAL;
	}

	timestamp = ktime_get_ns();

	for (i = 0; i < MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM; i++) {
		struct mtk_dip_dev_buffer *dev_buf = job_info->buf_map[i];

		if (!dev_buf) {
			continue;
		} else {
			dev_buf->vbb.vb2_buf.timestamp = ktime_get_ns();
			mtk_dip_v4l2_buffer_done(&dev_buf->vbb.vb2_buf,
						 vbf_state);
		}
	}

	mtk_dip_pipe_free_job_info(dip_pipe, job_info);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s: finish pipe-job, id(%d), vb state(%d)\n",
		__func__, dip_pipe->desc->name, pipe_id,
		pipe_job_info_id, vbf_state);

	return 0;
}

static void mtk_dip_dev_buf_fill_info(struct mtk_dip_pipe *dip_pipe,
				      struct mtk_dip_dev_buffer *dev_buf)
{
	struct vb2_v4l2_buffer *b;
	struct mtk_dip_video_device *node;
	struct mtk_dip_video_device_desc *desc;

	b = &dev_buf->vbb;
	node = mtk_dip_vbq_to_node(b->vb2_buf.vb2_queue);
	desc = node->desc;
	dev_buf->fmt = node->vdev_fmt;
	dev_buf->dev_fmt = node->dev_q.dev_fmt;
	dev_buf->isp_daddr =
		vb2_dma_contig_plane_dma_addr(&b->vb2_buf, 0);
	dev_buf->vaddr = vb2_plane_vaddr(&b->vb2_buf, 0);
	dev_buf->buffer_usage = desc->dma_port;
	dev_buf->rotation = node->rotation;
	dev_buf->crop.c = node->crop;
	dev_buf->compose = node->compose;

	if (desc->smem_alloc) {
		dev_buf->scp_daddr =
			mtk_dip_smem_iova_to_phys
			(dip_pipe->smem_alloc_dev,
			 dev_buf->isp_daddr);
	} else {
		dev_buf->scp_daddr = 0;
	}

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s: buf type(%d), idx(%d), mem(%d), isp_daddr(%pad), scp_daddr(%pad)\n",
		dip_pipe->desc->name,
		desc->name,
		b->vb2_buf.type,
		b->vb2_buf.index,
		b->vb2_buf.memory,
		&dev_buf->isp_daddr,
		&dev_buf->scp_daddr);
}

int mtk_dip_pipe_queue_buffers(struct media_request *req,
			       int initial)
{
	struct media_request_object *obj;
	struct mtk_dip_pipe *dip_pipe;
	struct mtk_dip_pipe_job_info *pipe_job_info = NULL;
	int ret = 0;

	list_for_each_entry(obj, &req->objects, list) {
		struct vb2_buffer *vb;

		if (vb2_request_object_is_buffer(obj)) {
			struct mtk_dip_dev_buffer *buf;
			struct mtk_dip_dev_buffer *dev_buf;
			struct mtk_dip_video_device *node;

			vb = container_of(obj, struct vb2_buffer, req_obj);
			node = mtk_dip_vbq_to_node(vb->vb2_queue);
			dip_pipe = vb2_get_drv_priv(vb->vb2_queue);
			dev_buf = mtk_dip_vb2_buf_to_dev_buf(vb);
			buf = dev_buf;

			if (!pipe_job_info) {
				pipe_job_info = mtk_dip_pipe_get_free_job_info
					(dip_pipe);

				if (!pipe_job_info)
					goto FAILE_JOB_NOT_TRIGGER;

				memset(pipe_job_info->buf_map, 0,
				       sizeof(pipe_job_info->buf_map));
				pipe_job_info->num_img_capture_bufs = 0;
				pipe_job_info->num_img_output_bufs = 0;
				pipe_job_info->num_meta_capture_bufs = 0;
				pipe_job_info->num_meta_output_bufs = 0;
			}

			mtk_dip_dev_buf_fill_info(dip_pipe,
						  buf);

			mtk_dip_pipe_update_job_info(dip_pipe,
						     pipe_job_info,
						     node,
						     buf);
		}
	}

	if (!pipe_job_info)
		return -EINVAL;

	pipe_job_info->id =
		mtk_dip_pipe_next_job_id(dip_pipe);

	mtk_dip_pipe_debug_job(dip_pipe, pipe_job_info);

	mutex_lock(&dip_pipe->lock);

	if (!dip_pipe->streaming) {
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s:  stream is off, no hw enqueue triggered\n",
			__func__, dip_pipe->desc->name);
		mutex_unlock(&dip_pipe->lock);
		return 0;
	}

	if (mtk_dip_pipe_process_pipe_job_info(dip_pipe, pipe_job_info)) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: can't start to run pipe job id(%d)\n",
			__func__, dip_pipe->desc->name,
			pipe_job_info->id);
		mutex_unlock(&dip_pipe->lock);
		goto FAILE_JOB_NOT_TRIGGER;
	}

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s: trigger pipe job, id(%d)\n",
		dip_pipe->desc->name,
		dip_pipe->desc->id);

	if (mtk_dip_pipe_job_start(dip_pipe, pipe_job_info)) {
		mutex_unlock(&dip_pipe->lock);
		goto FAILE_JOB_NOT_TRIGGER;
	}

	mutex_unlock(&dip_pipe->lock);

	return 0;

FAILE_JOB_NOT_TRIGGER:
	if (initial)
		return ret;

	mtk_dip_pipe_job_finish(dip_pipe, pipe_job_info->id,
				VB2_BUF_STATE_ERROR);

	return -EINVAL;
}

int mtk_dip_pipe_release(struct mtk_dip_pipe *dip_pipe)
{
	mtk_dip_pipe_v4l2_unregister(dip_pipe);
	v4l2_ctrl_handler_free(&dip_pipe->ctrl_handler);
	mutex_destroy(&dip_pipe->lock);

	return 0;
}

enum {
	mtk_dip_pixel_mode_default = 0,
	mtk_dip_pixel_mode_1, /* 1 pixel mode */
	mtk_dip_pixel_mode_2, /* 2 pixel mode */
	mtk_dip_pixel_mode_4, /* 4 pixel mode */
	pixel_mode_num,
};

static __u32 get_pixel_byte_by_fmt(__u32 pix_fmt)
{
	switch (pix_fmt) {
	case V4L2_PIX_FMT_MTISP_B8:
	case V4L2_PIX_FMT_MTISP_F8:
		return 8;
	case V4L2_PIX_FMT_MTISP_B10:
	case V4L2_PIX_FMT_MTISP_F10:
	case V4L2_PIX_FMT_MTISP_SBGGR10:
	case V4L2_PIX_FMT_MTISP_SGBRG10:
	case V4L2_PIX_FMT_MTISP_SGRBG10:
	case V4L2_PIX_FMT_MTISP_SRGGB10:
	case V4L2_PIX_FMT_MTISP_SBGGR10F:
	case V4L2_PIX_FMT_MTISP_SGBRG10F:
	case V4L2_PIX_FMT_MTISP_SGRBG10F:
	case V4L2_PIX_FMT_MTISP_SRGGB10F:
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

static __u32
mtk_dip_pass1_align_main_size(__u32 size, unsigned int pix_mode)
{
	switch (pix_mode) {
	case mtk_dip_pixel_mode_default:
	case mtk_dip_pixel_mode_4:
		return ALIGN(size, 8);
	case mtk_dip_pixel_mode_2:
		return ALIGN(size, 4);
	case mtk_dip_pixel_mode_1:
		return ALIGN(size, 2);
	default:
		break;
	}
	return 0;
}

static unsigned int
mtk_dip_pass1_align_pack_size(__u32 size,
			      unsigned int pix_mode,
				     __u32 fmt)
{
	switch (pix_mode) {
	case mtk_dip_pixel_mode_default:
	case mtk_dip_pixel_mode_4:
		return ALIGN(size, 16);
	case mtk_dip_pixel_mode_2:
		return ALIGN(size, 8);
	case mtk_dip_pixel_mode_1:
		if (fmt == V4L2_PIX_FMT_MTISP_F10 ||
		    fmt == V4L2_PIX_FMT_MTISP_SBGGR10F ||
		    fmt == V4L2_PIX_FMT_MTISP_SGBRG10F ||
		    fmt == V4L2_PIX_FMT_MTISP_SGRBG10F ||
		    fmt == V4L2_PIX_FMT_MTISP_SRGGB10F)
			return ALIGN(size, 4);
		else
			return ALIGN(size, 8);
	default:
		return ALIGN(size, 16);
	}
	return 0;
}

static __u32
mtk_dip_pass1_cal_main_stride(__u32 width,
			      __u32 pix_fmt, __u32 pix_mode)
{
	__u32 stride;
	__u32 pixel_byte = get_pixel_byte_by_fmt(pix_fmt);

	width = ALIGN(width, 4);
	stride = ALIGN(DIV_ROUND_UP(width * pixel_byte, 8), 2);
	/* expand stride, instead of shrink width */
	stride = mtk_dip_pass1_align_main_size(stride,
					       pix_mode);

	pr_debug("main width:%d, pix_mode:%d, stride:%d\n",
		 width, pix_mode, stride);
	return stride;
}

static __u32
mtk_dip_pass1_cal_pack_stride(__u32 width,
			      __u32 pix_fmt, __u32 pix_mode)
{
	__u32 stride;
	__u32 pixel_byte = get_pixel_byte_by_fmt(pix_fmt);

	width = ALIGN(width, 4);
	stride = DIV_ROUND_UP(width * 3, 2);
	stride = DIV_ROUND_UP(stride * pixel_byte, 8);
	/* expand stride, instead of shrink width */
	stride = mtk_dip_pass1_align_pack_size(stride,
					       pix_mode,
						      pix_fmt);

	pr_debug("packed width:%d, pix_mode:%d, stride:%d\n",
		 width, pix_mode, stride);

	return stride;
}

static	u32 fmts_pass1_main[] = {
	V4L2_PIX_FMT_MTISP_B8,
	V4L2_PIX_FMT_MTISP_B10,
	V4L2_PIX_FMT_MTISP_SBGGR10,
	V4L2_PIX_FMT_MTISP_SGBRG10,
	V4L2_PIX_FMT_MTISP_SGRBG10,
	V4L2_PIX_FMT_MTISP_SRGGB10,
};

static u32 fmts_pass1_pack[] = {
	V4L2_PIX_FMT_MTISP_F8,
	V4L2_PIX_FMT_MTISP_F10,
	V4L2_PIX_FMT_MTISP_SBGGR10F,
	V4L2_PIX_FMT_MTISP_SGBRG10F,
	V4L2_PIX_FMT_MTISP_SGRBG10F,
	V4L2_PIX_FMT_MTISP_SRGGB10F,
};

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

static void set_img_fmt(struct v4l2_pix_format_mplane *mfmt_to_fill,
			struct mtk_dip_dev_format *dev_fmt)
{
	int i;

	mfmt_to_fill->pixelformat = dev_fmt->fmt.img.pixelformat;
	mfmt_to_fill->num_planes = dev_fmt->fmt.img.num_planes;
	mfmt_to_fill->ycbcr_enc = V4L2_YCBCR_ENC_DEFAULT;
	mfmt_to_fill->quantization = V4L2_QUANTIZATION_DEFAULT;
	mfmt_to_fill->colorspace = dev_fmt->fmt.img.colorspace;

	memset(mfmt_to_fill->reserved, 0, sizeof(mfmt_to_fill->reserved));

	pr_debug("%s: Fmt(%d),w(%d),h(%d),f(%d)\n",
		 __func__,
		 mfmt_to_fill->pixelformat,
		 mfmt_to_fill->width,
		 mfmt_to_fill->height,
		 mfmt_to_fill->field);

	for (i = 0 ; i < mfmt_to_fill->num_planes; ++i) {
		int bpl;
		int sizeimage;

		if (is_stride_need_to_align(mfmt_to_fill->pixelformat,
					    fmts_pass1_main,
					    ARRAY_SIZE(fmts_pass1_main))) {
			bpl = mtk_dip_pass1_cal_main_stride
				(mfmt_to_fill->width,
				 mfmt_to_fill->pixelformat,
				 mtk_dip_pixel_mode_1);
			bpl = ALIGN(bpl, 4);
		} else if (is_stride_need_to_align
				(mfmt_to_fill->pixelformat, fmts_pass1_pack,
				 ARRAY_SIZE(fmts_pass1_pack))) {
			bpl = mtk_dip_pass1_cal_pack_stride
				(mfmt_to_fill->width,
				 mfmt_to_fill->pixelformat,
				 mtk_dip_pixel_mode_1);
			bpl = ALIGN(bpl, 4);

		} else {
			bpl = (mfmt_to_fill->width *
				dev_fmt->fmt.img.row_depth[i]) / 8;
		}

		sizeimage = (mfmt_to_fill->width * mfmt_to_fill->height *
			     dev_fmt->fmt.img.depth[i]) / 8;
		mfmt_to_fill->plane_fmt[i].bytesperline = bpl;
		mfmt_to_fill->plane_fmt[i].sizeimage = sizeimage;

		memset(mfmt_to_fill->plane_fmt[i].reserved,
		       0, sizeof(mfmt_to_fill->plane_fmt[i].reserved));

		pr_debug("plane(%d):bpl(%d),sizeimage(%u)\n",
			 i, bpl,
			 mfmt_to_fill->plane_fmt[i].sizeimage);
	}
}

static void set_meta_fmt(struct v4l2_meta_format *metafmt_to_fill,
			 struct mtk_dip_dev_format *dev_fmt)
{
	metafmt_to_fill->dataformat = dev_fmt->fmt.meta.dataformat;

	if (dev_fmt->fmt.meta.max_buffer_size <= 0) {
		pr_debug("Invalid meta buf size(%u), use default(%u)\n",
			 dev_fmt->fmt.meta.max_buffer_size,
			 MTK_DIP_DEV_META_BUF_DEFAULT_SIZE);
		metafmt_to_fill->buffersize = MTK_DIP_DEV_META_BUF_DEFAULT_SIZE;
	} else {
		pr_debug("Use meta size(%u)\n",
			 dev_fmt->fmt.meta.max_buffer_size);
		metafmt_to_fill->buffersize = dev_fmt->fmt.meta.max_buffer_size;
	}
}

void mtk_dip_pipe_load_default_fmt(struct mtk_dip_pipe *dip_pipe,
				   struct mtk_dip_video_device *node,
				   struct v4l2_format *fmt_to_fill)
{
	struct mtk_dip_dev_format *dev_fmt;
	struct mtk_dip_video_device_desc *desc = node->desc;

	if (desc->num_fmts == 0) {
		pr_err("%s:%s: desc->num_fmts is 0, no format support list\n",
		       __func__, desc->name);
		return;
	}

	if (desc->default_fmt_idx >= desc->num_fmts) {
		pr_debug("%s:%s: invalid idx(%d), must < num_fmts(%d)\n",
			 __func__, desc->name, desc->default_fmt_idx,
			desc->num_fmts);
		desc->default_fmt_idx = 0;
	}

	dev_fmt	= &desc->fmts[desc->default_fmt_idx];
	fmt_to_fill->type = desc->buf_type;
	if (mtk_dip_buf_is_meta(desc->buf_type)) {
		set_meta_fmt(&fmt_to_fill->fmt.meta, dev_fmt);
	} else {
		fmt_to_fill->fmt.pix_mp.width = desc->default_width;
		fmt_to_fill->fmt.pix_mp.height = desc->default_height;
		fmt_to_fill->fmt.pix_mp.field = V4L2_FIELD_NONE;

		set_img_fmt(&fmt_to_fill->fmt.pix_mp, dev_fmt);
	}
}

struct mtk_dip_dev_format *
mtk_dip_pipe_find_fmt(struct mtk_dip_pipe *dip_pipe,
		      struct mtk_dip_video_device *node,
		      u32 format)
{
	int i;
	struct mtk_dip_dev_format *dev_fmt;

	struct mtk_dip_video_device_desc *desc = node->desc;

	dev_dbg(&dip_pipe->dip_dev->pdev->dev, "fmt to find(%x)\n", format);

	for (i = 0; i < desc->num_fmts; i++) {
		dev_fmt = &desc->fmts[i];
		if (!mtk_dip_buf_is_meta(desc->buf_type)) {
			if (dev_fmt->fmt.img.pixelformat == format)
				return dev_fmt;
		} else {
			if (dev_fmt->fmt.meta.dataformat == format)
				return dev_fmt;
		}
	}

	return NULL;
}

int mtk_dip_pipe_set_meta_fmt(struct mtk_dip_pipe *dip_pipe,
			      struct mtk_dip_video_device *node,
			      struct v4l2_meta_format *user_fmt,
			      struct v4l2_meta_format *node_fmt)
{
	struct mtk_dip_dev_format *dev_fmt;

	if (!user_fmt || !node_fmt)
		return -EINVAL;

	dev_fmt = mtk_dip_pipe_find_fmt(dip_pipe, node,
					user_fmt->dataformat);

	if (!dev_fmt)
		return -EINVAL;

	node->dev_q.dev_fmt = dev_fmt;
	set_meta_fmt(node_fmt, dev_fmt);
	*user_fmt = *node_fmt;

	return 0;
}

int mtk_dip_pipe_set_img_fmt(struct mtk_dip_pipe *dip_pipe,
			     struct mtk_dip_video_device *node,
			     struct v4l2_pix_format_mplane *user_fmt,
			     struct v4l2_pix_format_mplane *dest_fmt)
{
	struct mtk_dip_dev_format *dev_fmt;

	if (!user_fmt || !dest_fmt)
		return -EINVAL;

	dev_fmt = mtk_dip_pipe_find_fmt(dip_pipe, node,
					user_fmt->pixelformat);

	if (!dev_fmt) {
		pr_debug("%s:%s:%s: dev_fmt(%d) not found\n",
			 __func__, dip_pipe->desc->name,
			 node->desc->name, user_fmt->pixelformat);
		return -EINVAL;
	}

	node->dev_q.dev_fmt = dev_fmt;
	dest_fmt->width = user_fmt->width;
	dest_fmt->height = user_fmt->height;
	dest_fmt->field = V4L2_FIELD_NONE;

	set_img_fmt(dest_fmt, dev_fmt);

	return 0;
}

int mtk_dip_pipe_streamon(struct mtk_dip_pipe *dip_pipe)
{
	int ret;
	struct mtk_dip_dev *dip_dev;

	if (!dip_pipe)
		return -EINVAL;

	dip_dev = dev_get_drvdata(&dip_pipe->dip_dev->pdev->dev);

	mutex_lock(&dip_pipe->lock);

	ret = mtk_dip_hw_streamon(&dip_dev->dip_hw,
				  dip_pipe->desc->id);

	if (ret) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s:%d: failed to start hw\n",
			__func__, dip_pipe->desc->name,
			dip_pipe->desc->id);
		mutex_unlock(&dip_pipe->lock);
		return -EBUSY;
	}

	dip_pipe->streaming = 1;
	mutex_unlock(&dip_pipe->lock);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s:%d: start hw\n",
		__func__, dip_pipe->desc->name,
		dip_pipe->desc->id);

	return ret;
}

int mtk_dip_pipe_streamoff(struct mtk_dip_pipe *dip_pipe)
{
	int ret;
	struct mtk_dip_dev *dip_dev;

	if (!dip_pipe)
		return -EINVAL;

	dip_dev = dev_get_drvdata(&dip_pipe->dip_dev->pdev->dev);

	mutex_lock(&dip_pipe->lock);

	ret = mtk_dip_hw_streamoff(&dip_dev->dip_hw,
				   dip_pipe->desc->id);

	if (ret) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s:%d: failed to stop hw\n",
			__func__, dip_pipe->desc->name,
			dip_pipe->desc->id);
		mutex_unlock(&dip_pipe->lock);
		return -EBUSY;
	}

	dip_pipe->streaming = 0;
	mutex_unlock(&dip_pipe->lock);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s:%d: stop hw\n",
		__func__, dip_pipe->desc->name,
		dip_pipe->desc->id);

	return 0;
}

static enum mdp_ycbcr_profile
map_ycbcr_prof_mplane(struct v4l2_pix_format_mplane *pix_mp,
		      u32 mdp_color)
{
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
	}
	/* V4L2_COLORSPACE_SRGB or else */
	if (pix_mp->quantization == V4L2_QUANTIZATION_FULL_RANGE)
		return MDP_YCBCR_PROFILE_FULL_BT601;
	return MDP_YCBCR_PROFILE_BT601;
}

/* Stride that is accepted by MDP HW */
static u32 dip_mdp_fmt_get_stride(const struct mtk_dip_dev_mdp_format *fmt,
				  u32 bytesperline,
				  unsigned int plane)
{
	enum mdp_color c = fmt->mdp_color;
	u32 stride;

	stride = (bytesperline * MDP_COLOR_BITS_PER_PIXEL(c))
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
dip_mdp_fmt_get_stride_contig(const struct mtk_dip_dev_mdp_format *fmt,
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
dip_mdp_fmt_get_plane_size(const struct mtk_dip_dev_mdp_format *fmt,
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

static int is_contig_mp_buffer(struct mtk_dip_dev_buffer *dev_buf)
{
	if (MDP_COLOR_GET_PLANE_COUNT(dev_buf->dev_fmt->fmt.img.mdp_color)
	    == 1)
		return 0;
	else
		return 1;
}

static int fill_ipi_img_param_mp(struct mtk_dip_pipe *dip_pipe,
				 struct img_image_buffer *b,
				 struct mtk_dip_dev_buffer *dev_buf,
				 char *buf_name)
{
	struct v4l2_pix_format_mplane *pix_mp;
	struct mtk_dip_dev_mdp_format *mdp_fmt;
	unsigned int i;
	unsigned int total_plane_size = 0;

	if (!dev_buf || !dev_buf->dev_fmt) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s: %s's dev format not set\n",
			__func__, buf_name);
		return -EINVAL;
	}

	pix_mp = &dev_buf->fmt.fmt.pix_mp;
	mdp_fmt = &dev_buf->dev_fmt->fmt.img;

	b->format.colorformat = dev_buf->dev_fmt->fmt.img.mdp_color;
	b->format.width = dev_buf->fmt.fmt.pix_mp.width;
	b->format.height = dev_buf->fmt.fmt.pix_mp.height;
	b->format.ycbcr_prof =
		map_ycbcr_prof_mplane(pix_mp,
				      dev_buf->dev_fmt->fmt.img.mdp_color);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s: buf(%s), IPI: w(%d),h(%d),c(0x%x)\n",
		dip_pipe->desc->name,
		buf_name,
		b->format.width,
		b->format.height,
		b->format.colorformat);

	for (i = 0; i < pix_mp->num_planes; ++i) {
		u32 stride =
			dip_mdp_fmt_get_stride
			(mdp_fmt, pix_mp->plane_fmt[i].bytesperline, i);

		b->format.plane_fmt[i].stride = stride;
		b->format.plane_fmt[i].size =
			dip_mdp_fmt_get_plane_size(mdp_fmt,
						   stride,
						   pix_mp->height, i);
		b->iova[i] = dev_buf->isp_daddr;
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"Contiguous-mp-buf:plane(%i),stride(%d),size(%d),iova(%llx)",
			i,
			b->format.plane_fmt[i].stride,
			b->format.plane_fmt[i].size,
			b->iova[i]);
		total_plane_size = b->format.plane_fmt[i].size;
	}

	for (; i < MDP_COLOR_GET_PLANE_COUNT(b->format.colorformat); ++i) {
		u32 stride =
			dip_mdp_fmt_get_stride_contig
			(mdp_fmt, b->format.plane_fmt[0].stride, i);

		b->format.plane_fmt[i].stride = stride;
		b->format.plane_fmt[i].size =
			dip_mdp_fmt_get_plane_size(mdp_fmt, stride,
						   pix_mp->height, i);
		b->iova[i] = b->iova[i - 1] + b->format.plane_fmt[i - 1].size;
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"Contiguous-mp-buf:plane(%i),stride(%d),size(%d),iova(%llx)",
			i,
			b->format.plane_fmt[i].stride,
			b->format.plane_fmt[i].size,
			b->iova[i]);
		total_plane_size += b->format.plane_fmt[i].size;
	}

	b->usage = dev_buf->buffer_usage;
	if (b->usage == 0xf) {
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"Invalid usage as 0xf for buf(%s)\n", buf_name);
		b->usage = 0;
	}

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"Contiguous-mp-buf(%s),v4l2-sizeimage(%d),total-plane-size(%d)\n",
		buf_name,
		pix_mp->plane_fmt[0].sizeimage,
		total_plane_size);

	return 0;
}

static int fill_ipi_img_param(struct mtk_dip_pipe *dip_pipe,
			      struct img_image_buffer *img,
			      struct mtk_dip_dev_buffer *dev_buf,
			      char *buf_name)
{
	int bpl;

	img->format.width = dev_buf->fmt.fmt.pix_mp.width;
	img->format.height = dev_buf->fmt.fmt.pix_mp.height;

	if (dev_buf && dev_buf->dev_fmt) {
		img->format.colorformat =
			dev_buf->dev_fmt->fmt.img.mdp_color;
	} else {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s: %s's dev format not set\n",
			__func__, buf_name);
		return -EINVAL;
	}

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s: buf(%s) IPI: w(%d),h(%d),c(0x%x)\n",
		dip_pipe->desc->name,
		buf_name,
		img->format.width,
		img->format.height,
		img->format.colorformat);

	img->format.plane_fmt[0].size =
			dev_buf->fmt.fmt.pix_mp.plane_fmt[0].sizeimage;

	if (is_stride_need_to_align(dev_buf->fmt.fmt.pix_mp.pixelformat,
				    fmts_pass1_main,
				    ARRAY_SIZE(fmts_pass1_main))) {
		bpl = mtk_dip_pass1_cal_main_stride
			(img->format.width,
			 dev_buf->fmt.fmt.pix_mp.pixelformat,
			 mtk_dip_pixel_mode_1);
		bpl = ALIGN(bpl, 4);
	} else if (is_stride_need_to_align(dev_buf->fmt.fmt.pix_mp.pixelformat,
					   fmts_pass1_pack,
					   ARRAY_SIZE(fmts_pass1_pack))) {
		bpl = mtk_dip_pass1_cal_pack_stride
			(img->format.width,
			 dev_buf->fmt.fmt.pix_mp.pixelformat,
			 mtk_dip_pixel_mode_1);
		bpl = ALIGN(bpl, 4);
	} else {
		bpl = dev_buf->fmt.fmt.pix_mp.plane_fmt[0].bytesperline;
	}

	img->format.plane_fmt[0].stride = bpl;
	img->iova[0] = dev_buf->isp_daddr;
	img->usage = dev_buf->buffer_usage;
	if (img->usage == 0xf) {
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"Invalid usage as 0xf for img(%s)\n", buf_name);
		img->usage = 0;
	}

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"size(%d), stride(%d),ycbcr(%d),iova(%p),u(%d)\n",
		img->format.plane_fmt[0].size,
		img->format.plane_fmt[0].stride,
		img->format.ycbcr_prof,
		img->iova[0],
		img->usage);

	return 0;
}

static int fill_input_ipi_param(struct mtk_dip_pipe *dip_pipe,
				struct img_input *iin,
				struct mtk_dip_dev_buffer *dev_buf,
				char *buf_name)
{
	struct img_image_buffer *img = &iin->buffer;

	/* Will map the vale with V4L2 color space in the future */
	img->format.ycbcr_prof = 1;
	if (is_contig_mp_buffer(dev_buf))
		return fill_ipi_img_param_mp(dip_pipe, img, dev_buf,
					     buf_name);
	else
		return fill_ipi_img_param(dip_pipe, img, dev_buf,
					  buf_name);
}

static int fill_output_ipi_param(struct mtk_dip_pipe *dip_pipe,
				 struct img_output *iout,
				 struct mtk_dip_dev_buffer *dev_buf_out,
				 struct mtk_dip_dev_buffer *dev_buf_in,
				 char *buf_name)
{
	int ret;
	struct img_image_buffer *img = &iout->buffer;

	img->format.ycbcr_prof = 0;

	if (is_contig_mp_buffer(dev_buf_out))
		ret = fill_ipi_img_param_mp(dip_pipe, img, dev_buf_out,
					    buf_name);
	else
		ret = fill_ipi_img_param(dip_pipe, img, dev_buf_out,
					 buf_name);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s: buf(%s):img_output(%p),dev_buf_out(%p),dev_buf_in(%p)\n",
		dip_pipe->desc->name,
		buf_name, iout, dev_buf_out, dev_buf_in);

	iout->crop.left = 0;
	iout->crop.top = 0;
	iout->crop.width = dev_buf_in->fmt.fmt.pix_mp.width;
	iout->crop.height = dev_buf_in->fmt.fmt.pix_mp.height;
	iout->crop.left_subpix = 0;
	iout->crop.top_subpix = 0;
	iout->crop.width_subpix = 0;
	iout->crop.height_subpix = 0;
	iout->rotation = 0;

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s: buf(%s) IPI-ext:c_l(%d),c_t(%d),c_w(%d),c_h(%d)\n",
		dip_pipe->desc->name,
		buf_name,
		iout->crop.left,
		iout->crop.top,
		iout->crop.width,
		iout->crop.height);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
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

int mtk_dip_pipe_job_start(struct mtk_dip_pipe *dip_pipe,
			   struct mtk_dip_pipe_job_info *pipe_job_info)
{
	struct platform_device *pdev = dip_pipe->dip_dev->pdev;
	int ret;
	int out_img_buf_idx;
	int in_img_buf_idx;
	struct img_ipi_frameparam dip_param;
	struct mtk_dip_dev_buffer *dev_buf_in;
	struct mtk_dip_dev_buffer *dev_buf_out;
	struct mtk_dip_dev_buffer *dev_buf_tuning;

	if (!pipe_job_info) {
		dev_err(&pdev->dev,
			"pipe_job_info(%p) in start can't be NULL\n",
			pipe_job_info);
		return -EINVAL;
	}

	/* We need RAW and at least MDP0 or MDP 1 buffer */
	if (!pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_RAW_OUT] ||
	    (!pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_MDP0_CAPTURE] &&
		 !pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_MDP1_CAPTURE] &&
		 !pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_IMG3_CAPTURE])){
		struct mtk_dip_dev_buffer **map = pipe_job_info->buf_map;

		dev_dbg(&pdev->dev,
			"can't trigger job: raw(%p), mdp0(%p), mdp1(%p)\n",
			map[MTK_DIP_VIDEO_NODE_ID_RAW_OUT],
			map[MTK_DIP_VIDEO_NODE_ID_MDP0_CAPTURE],
			map[MTK_DIP_VIDEO_NODE_ID_MDP1_CAPTURE]);
		return -EINVAL;
	}

	dev_dbg(&pdev->dev,
		"%s:%s: pipe-job id(%d)\n",
		__func__, dip_pipe->desc->name,
		pipe_job_info->id);

	/* Fill ipi params for DIP driver */
	memset(&dip_param, 0, sizeof(struct img_ipi_frameparam));

	dip_param.index = pipe_job_info->id;
	dip_param.type = STREAM_ISP_IC;

	/* Tuning buffer */
	dev_buf_tuning =
		pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_TUNING_OUT];
	if (dev_buf_tuning) {
		dev_dbg(&pdev->dev,
			"Tuning buf queued: scp_daddr(%pad),va(%p),isp_daddr(%pad)\n",
			&dev_buf_tuning->scp_daddr,
			dev_buf_tuning->vaddr,
			&dev_buf_tuning->isp_daddr);
		dip_param.tuning_data.pa = (uint32_t)dev_buf_tuning->scp_daddr;
		dip_param.tuning_data.va = (uint64_t)dev_buf_tuning->vaddr;
		dip_param.tuning_data.iova =
			(uint32_t)dev_buf_tuning->isp_daddr;
	} else {
		dev_dbg(&pdev->dev,
			"Doesn't enqueued tuning buffer, by-pass\n");
	dip_param.tuning_data.pa = 0;
	dip_param.tuning_data.va = 0;
	dip_param.tuning_data.iova = 0;
	}

	/* Raw-in buffer */
	in_img_buf_idx = 0;
	dev_buf_in =
		pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_RAW_OUT];
	if (dev_buf_in) {
		struct img_input *iin = &dip_param.inputs[in_img_buf_idx];

		fill_input_ipi_param(dip_pipe, iin, dev_buf_in, "RAW");
		in_img_buf_idx++;
	}

	out_img_buf_idx = 0;

	/* MDP 0 buffer */
	dev_buf_out =
		pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_MDP0_CAPTURE];
	if (dev_buf_out) {
		struct img_output *iout = &dip_param.outputs[out_img_buf_idx];

		fill_output_ipi_param(dip_pipe, iout, dev_buf_out,
				      dev_buf_in, "MDP0");
		dip_set_crop_config(dip_pipe->dip_dev, dev_buf_out, iout,
				    "MPD0");
		dip_set_rotate_config(dip_pipe->dip_dev, dev_buf_in,
				      dev_buf_out, iout, "MPD0");
		out_img_buf_idx++;
	}

	/* MDP 1 buffer */
	dev_buf_out =
		pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_MDP1_CAPTURE];
	if (dev_buf_out) {
		struct img_output *iout = &dip_param.outputs[out_img_buf_idx];

		fill_output_ipi_param(dip_pipe, iout, dev_buf_out,
				      dev_buf_in, "MDP1");
		dip_set_crop_config(dip_pipe->dip_dev, dev_buf_out, iout,
				    "MPD1");
		out_img_buf_idx++;
	}

	/* IMG2O buffer */
	dev_buf_out =
		pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_IMG2_CAPTURE];
	if (dev_buf_out) {
		struct img_output *iout = &dip_param.outputs[out_img_buf_idx];

		fill_output_ipi_param(dip_pipe, iout, dev_buf_out,
				      dev_buf_in,  "IMG2O");
		out_img_buf_idx++;
	}

	/* IMG3O buffer */
	dev_buf_out =
		pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_IMG3_CAPTURE];
	if (dev_buf_out) {
		struct img_output *iout = &dip_param.outputs[out_img_buf_idx];

		fill_output_ipi_param(dip_pipe, iout, dev_buf_out,
				      dev_buf_in,  "IMG3O");
		out_img_buf_idx++;
	}

	/* VIPI buffer */
	dev_buf_in =
		pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_VIPI_OUT];
	if (dev_buf_in) {
		struct img_input *iin = &dip_param.inputs[in_img_buf_idx];

		fill_input_ipi_param(dip_pipe, iin, dev_buf_in, "VIPI");
		in_img_buf_idx++;
	}

	/* LCEI buffer */
	dev_buf_in =
		pipe_job_info->buf_map[MTK_DIP_VIDEO_NODE_ID_LCEI_OUT];
	if (dev_buf_in) {
		struct img_input *iin = &dip_param.inputs[in_img_buf_idx];

		fill_input_ipi_param(dip_pipe, iin, dev_buf_in, "LCEI");
		in_img_buf_idx++;
	}

	dip_param.num_outputs = out_img_buf_idx;
	dip_param.num_inputs = in_img_buf_idx;

	dev_dbg(&pdev->dev, "%s:%s: dip frame buf(frame=%d), img-in(%d), img-out(%d):\n",
		__func__,
		dip_pipe->desc->name,
		pipe_job_info->id,
		dip_param.num_inputs,
		dip_param.num_outputs);

	ret = mtk_dip_hw_enqueue(&dip_pipe->dip_dev->dip_hw, &dip_param);

	if (ret) {
		dev_dbg(&pdev->dev,
			"%s:%s: enqueue to HW failed(%d)\n",
			 __func__, dip_pipe->desc->name, ret);
		return -EBUSY;
	}

	return ret;
}
