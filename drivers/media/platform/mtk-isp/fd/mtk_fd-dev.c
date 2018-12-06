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

#include <linux/platform_device.h>
#include <media/videobuf2-dma-contig.h>
#include "mtk_fd-dev.h"
#include "mtk_fd-smem.h"
#include "mtk-mdp3-regs.h"

int mtk_fd_pipe_init(struct mtk_fd_pipe *fd_pipe,
		     struct mtk_fd_dev *fd_dev,
		     struct mtk_fd_pipe_desc *setting,
		     struct media_device *media_dev,
		     struct v4l2_device *v4l2_dev,
		     struct device *smem_alloc_dev)
{
	int ret, i;

	fd_pipe->fd_dev = fd_dev;
	fd_pipe->desc = setting;
	fd_pipe->smem_alloc_dev = smem_alloc_dev;

	atomic_set(&fd_pipe->pipe_job_sequence, 0);
	spin_lock_init(&fd_pipe->job_lock);
	mutex_init(&fd_pipe->lock);

	dev_dbg(&fd_pipe->fd_dev->pdev->dev, "init pipe(%s,%d)\n",
		fd_pipe->desc->name,
		fd_pipe->desc->id);

	fd_pipe->num_nodes = MTK_FD_VIDEO_NODE_ID_TOTAL_NUM;

	for (i = 0; i < MTK_FD_VIDEO_NODE_ID_OUT_TOTAL_NUM; i++) {
		fd_pipe->nodes[i].desc =
			&fd_pipe->desc->output_queue_descs[i];
		fd_pipe->nodes[i].immutable = 0;
		fd_pipe->nodes[i].enabled =
			fd_pipe->nodes[i].desc->default_enable;
		atomic_set(&fd_pipe->nodes[i].sequence, 0);

		dev_dbg(&fd_pipe->fd_dev->pdev->dev,
			"%s: init node(%s,%d)\n",
			fd_pipe->desc->name,
			fd_pipe->nodes[i].desc->name, i);
	}

	for (i = MTK_FD_VIDEO_NODE_ID_OUT_TOTAL_NUM;
	     i < MTK_FD_VIDEO_NODE_ID_TOTAL_NUM; i++) {
		int cap_idx = i - MTK_FD_VIDEO_NODE_ID_OUT_TOTAL_NUM;

		fd_pipe->nodes[i].desc =
			&fd_pipe->desc->capture_queue_descs[cap_idx];
		fd_pipe->nodes[i].immutable = 0;
		fd_pipe->nodes[i].enabled =
			fd_pipe->nodes[i].desc->default_enable;
		atomic_set(&fd_pipe->nodes[i].sequence, 0);

		dev_dbg(&fd_pipe->fd_dev->pdev->dev,
			"%s: init node(%s,%d)\n",
			fd_pipe->desc->name,
			fd_pipe->nodes[i].desc->name, i);
	}

	if (fd_pipe->desc->master >= 0 &&
	    fd_pipe->desc->master < MTK_FD_VIDEO_NODE_ID_TOTAL_NUM) {
		fd_pipe->nodes[fd_pipe->desc->master].immutable = 1;
		fd_pipe->nodes[fd_pipe->desc->master].enabled = 1;
	}

	ret = mtk_fd_pipe_v4l2_register(fd_pipe, media_dev, v4l2_dev);

	if (ret) {
		dev_err(&fd_pipe->fd_dev->pdev->dev,
			"%s: failed(%d) to create V4L2 devices\n",
			fd_pipe->desc->name, ret);
		goto failed_pipe;
	}

	return 0;

failed_pipe:
	mutex_destroy(&fd_pipe->lock);
	return ret;
}

static int mtk_fd_pipe_next_job_id(struct mtk_fd_pipe *fd_pipe)
{
	int global_job_id =
		atomic_inc_return(&fd_pipe->pipe_job_sequence);

	global_job_id =
		(global_job_id & 0x0000FFFF) |
		(fd_pipe->desc->id << 16);

	return global_job_id;
}

int mtk_fd_pipe_init_job_infos(struct mtk_fd_pipe *fd_pipe)
{
	int i;

	spin_lock(&fd_pipe->job_lock);

	fd_pipe->num_pipe_job_infos = ARRAY_SIZE(fd_pipe->pipe_job_infos);
	INIT_LIST_HEAD(&fd_pipe->pipe_job_running_list);
	INIT_LIST_HEAD(&fd_pipe->pipe_job_free_list);

	for (i = 0; i < fd_pipe->num_pipe_job_infos; i++) {
		struct mtk_fd_pipe_job_info *pipe_job_info =
			&fd_pipe->pipe_job_infos[i];
		list_add_tail(&pipe_job_info->list,
			      &fd_pipe->pipe_job_free_list);
	}

	spin_unlock(&fd_pipe->job_lock);

	return 0;
}

static int
mtk_fd_pipe_process_pipe_job_info(struct mtk_fd_pipe *fd_pipe,
				  struct mtk_fd_pipe_job_info *pipe_job_info)
{
	spin_lock(&fd_pipe->job_lock);

	list_del(&pipe_job_info->list);
	list_add_tail(&pipe_job_info->list, &fd_pipe->pipe_job_running_list);

	spin_unlock(&fd_pipe->job_lock);
	return 0;
}

struct mtk_fd_pipe_job_info *
mtk_fd_pipe_get_running_job_info(struct mtk_fd_pipe *fd_pipe,
				 int pipe_job_id)
{
	struct mtk_fd_pipe_job_info *pipe_job_info = NULL;

	spin_lock(&fd_pipe->job_lock);

	list_for_each_entry(pipe_job_info,
			    &fd_pipe->pipe_job_running_list, list) {
		if (pipe_job_info->id == pipe_job_id) {
			spin_unlock(&fd_pipe->job_lock);
			return pipe_job_info;
		}
	}

	spin_unlock(&fd_pipe->job_lock);

	return NULL;
}

static int
mtk_fd_pipe_free_job_info(struct mtk_fd_pipe *fd_pipe,
			  struct mtk_fd_pipe_job_info *pipe_job_info)
{
	spin_lock(&fd_pipe->job_lock);

	list_del(&pipe_job_info->list);
	list_add_tail(&pipe_job_info->list, &fd_pipe->pipe_job_free_list);

	spin_unlock(&fd_pipe->job_lock);

	return 0;
}

static struct mtk_fd_pipe_job_info *
mtk_fd_pipe_get_free_job_info(struct mtk_fd_pipe *fd_pipe)
{
	struct mtk_fd_pipe_job_info *pipe_job_info = NULL;

	spin_lock(&fd_pipe->job_lock);
	list_for_each_entry(pipe_job_info,
			    &fd_pipe->pipe_job_free_list, list) {
		dev_dbg(&fd_pipe->fd_dev->pdev->dev, "Found free pipe job\n");
		spin_unlock(&fd_pipe->job_lock);
		return pipe_job_info;
	}
	spin_unlock(&fd_pipe->job_lock);

	dev_err(&fd_pipe->fd_dev->pdev->dev,
		"%s: can't found free pipe job\n",
		fd_pipe->desc->name);

	return NULL;
}

static void
mtk_fd_pipe_update_job_info(struct mtk_fd_pipe *fd_pipe,
			    struct mtk_fd_pipe_job_info *pipe_job_info,
			    struct mtk_fd_video_device *node,
			    struct mtk_fd_dev_buffer *dev_buf)
{
	if (!pipe_job_info || !dev_buf || !node) {
		dev_err(&fd_pipe->fd_dev->pdev->dev,
			"%s: update pipe-job(%p) failed, buf(%p),node(%p)\n",
			fd_pipe->desc->name,
			pipe_job_info, dev_buf, node);
		return;
	}

	if (pipe_job_info->buf_map[node->desc->id])
		dev_dbg(&fd_pipe->fd_dev->pdev->dev,
			"%s:%s: buf overwrite\n",
			 fd_pipe->desc->name,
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

	dev_dbg(&fd_pipe->fd_dev->pdev->dev,
		"%s:%s: added buf(%p) to pipe-job(%p)\n",
		fd_pipe->desc->name, node->desc->name, dev_buf,
		pipe_job_info);
}

static void mtk_fd_pipe_debug_job(struct mtk_fd_pipe *fd_pipe,
				  struct mtk_fd_pipe_job_info *pipe_job_info)
{
	int i;

	if (!fd_pipe || !pipe_job_info)
		return;

	dev_dbg(&fd_pipe->fd_dev->pdev->dev,
		"%s: pipe-job(%p),id(%d),req(%p)buf nums(%d,%d,%d,%d)\n",
		fd_pipe->desc->name,
		pipe_job_info,
		pipe_job_info->id,
		pipe_job_info->req,
		pipe_job_info->num_img_capture_bufs,
		pipe_job_info->num_img_output_bufs,
		pipe_job_info->num_meta_capture_bufs,
		pipe_job_info->num_meta_output_bufs);

	for (i = 0; i < MTK_FD_VIDEO_NODE_ID_TOTAL_NUM ; i++) {
		if (pipe_job_info->buf_map[i])
			dev_dbg(&fd_pipe->fd_dev->pdev->dev,
				"Node(%s,%d), buf(%p)\n",
				fd_pipe->nodes[i].desc->name, i,
				pipe_job_info->buf_map[i]);
	}
}

int mtk_fd_pipe_job_finish(struct mtk_fd_pipe *fd_pipe,
			   unsigned int pipe_job_info_id,
			   enum vb2_buffer_state vbf_state)
{
	int i;
	struct mtk_fd_pipe_job_info *job_info = NULL;
	const int pipe_id =
		mtk_fd_pipe_get_pipe_from_job_id(pipe_job_info_id);
	u64 timestamp = 0;

	if (!fd_pipe)
		pr_err("%s: pipe-job id(%d) release failed, fd_pipe is null\n",
		       __func__, pipe_job_info_id);

	job_info = mtk_fd_pipe_get_running_job_info(fd_pipe,
						    pipe_job_info_id);

	if (!job_info) {
		dev_err(&fd_pipe->fd_dev->pdev->dev,
			"%s:%s: can't find pipe-job id(%d)\n",
			__func__, fd_pipe->desc->name, pipe_id);
		return -EINVAL;
	}

	timestamp = ktime_get_ns();

	for (i = 0; i < MTK_FD_VIDEO_NODE_ID_TOTAL_NUM; i++) {
		struct mtk_fd_dev_buffer *dev_buf = job_info->buf_map[i];

		if (!dev_buf) {
			continue;
		} else {
			dev_buf->vbb.vb2_buf.timestamp = ktime_get_ns();
			mtk_fd_v4l2_buffer_done(&dev_buf->vbb.vb2_buf,
						vbf_state);
		}
	}

	mtk_fd_pipe_free_job_info(fd_pipe, job_info);

	dev_dbg(&fd_pipe->fd_dev->pdev->dev,
		"%s:%s: finish pipe-job, id(%d), vb state(%d)\n",
		__func__, fd_pipe->desc->name, pipe_id,
		pipe_job_info_id, vbf_state);

	return 0;
}

static void mtk_fd_dev_buf_fill_info(struct mtk_fd_pipe *fd_pipe,
				     struct mtk_fd_dev_buffer *dev_buf)
{
	struct vb2_v4l2_buffer *b;
	struct mtk_fd_video_device *node;
	struct mtk_fd_video_device_desc *desc;

	b = &dev_buf->vbb;
	node = mtk_fd_vbq_to_node(b->vb2_buf.vb2_queue);
	desc = node->desc;
	dev_buf->fmt = node->vdev_fmt;
	dev_buf->dev_fmt = node->dev_q.dev_fmt;
	dev_buf->isp_daddr =
		vb2_dma_contig_plane_dma_addr(&b->vb2_buf, 0);
	dev_buf->vaddr = vb2_plane_vaddr(&b->vb2_buf, 0);
	dev_buf->buffer_usage = node->dev_q.buffer_usage;
	dev_buf->rotation = node->dev_q.rotation;

	if (desc->smem_alloc) {
		dev_buf->scp_daddr =
			mtk_fd_smem_iova_to_phys
			(fd_pipe->smem_alloc_dev,
			 dev_buf->isp_daddr);
	} else {
		dev_buf->scp_daddr = 0;
	}

	dev_dbg(&fd_pipe->fd_dev->pdev->dev,
		"%s:%s: buf type(%d), idx(%d), mem(%d), isp_daddr(%p), scp_daddr(%p)\n",
		fd_pipe->desc->name,
		desc->name,
		b->vb2_buf.type,
		b->vb2_buf.index,
		b->vb2_buf.memory,
		dev_buf->isp_daddr,
		dev_buf->scp_daddr);
}

int mtk_fd_pipe_queue_buffers(struct media_request *req,
			      int initial)
{
	struct media_request_object *obj;
	struct mtk_fd_pipe *fd_pipe;
	struct mtk_fd_pipe_job_info *pipe_job_info = NULL;

	list_for_each_entry(obj, &req->objects, list) {
		struct vb2_buffer *vb;

		if (vb2_request_object_is_buffer(obj)) {
			struct mtk_fd_dev_buffer *buf;
			struct mtk_fd_dev_buffer *dev_buf;
			struct mtk_fd_video_device *node;

			vb = container_of(obj, struct vb2_buffer, req_obj);
			node = mtk_fd_vbq_to_node(vb->vb2_queue);
			fd_pipe = vb2_get_drv_priv(vb->vb2_queue);
			dev_buf = mtk_fd_vb2_buf_to_dev_buf(vb);
			buf = dev_buf;

			if (!pipe_job_info) {
				pipe_job_info = mtk_fd_pipe_get_free_job_info
					(fd_pipe);

				if (!pipe_job_info)
					goto FAILE_JOB_NOT_TRIGGER;

				memset(pipe_job_info->buf_map, 0,
				       sizeof(pipe_job_info->buf_map));
				pipe_job_info->req = req;
				pipe_job_info->num_img_capture_bufs = 0;
				pipe_job_info->num_img_output_bufs = 0;
				pipe_job_info->num_meta_capture_bufs = 0;
				pipe_job_info->num_meta_output_bufs = 0;
			}

			mtk_fd_dev_buf_fill_info(fd_pipe,
						 buf);

			mtk_fd_pipe_update_job_info(fd_pipe,
						    pipe_job_info,
						     node,
						     buf);
		}
	}

	if (!pipe_job_info)
		return -EINVAL;

	pipe_job_info->id =
		mtk_fd_pipe_next_job_id(fd_pipe);

	mtk_fd_pipe_debug_job(fd_pipe, pipe_job_info);

	mutex_lock(&fd_pipe->lock);

	if (!fd_pipe->streaming) {
		dev_dbg(&fd_pipe->fd_dev->pdev->dev,
			"%s:%s:  stream is off, no hw enqueue triggered\n",
			__func__, fd_pipe->desc->name);
		mutex_unlock(&fd_pipe->lock);
		return 0;
	}

	if (mtk_fd_pipe_process_pipe_job_info(fd_pipe, pipe_job_info)) {
		dev_err(&fd_pipe->fd_dev->pdev->dev,
			"%s:%s: can't start to run pipe job id(%d)\n",
			__func__, fd_pipe->desc->name,
			pipe_job_info->id);
		mutex_unlock(&fd_pipe->lock);
		goto FAILE_JOB_NOT_TRIGGER;
	}

	dev_dbg(&fd_pipe->fd_dev->pdev->dev,
		"%s: trigger pipe job, id(%d)\n",
		fd_pipe->desc->name,
		fd_pipe->desc->id);

	if (mtk_fd_pipe_job_start(fd_pipe, pipe_job_info)) {
		mutex_unlock(&fd_pipe->lock);
		goto FAILE_JOB_NOT_TRIGGER;
	}

	mutex_unlock(&fd_pipe->lock);

	return 0;

FAILE_JOB_NOT_TRIGGER:
	if (initial)
		return 0;

	mtk_fd_pipe_job_finish(fd_pipe, pipe_job_info->id,
			       VB2_BUF_STATE_ERROR);

	return -EINVAL;
}

int mtk_fd_pipe_release(struct mtk_fd_pipe *fd_pipe)
{
	mtk_fd_pipe_v4l2_unregister(fd_pipe);
	mutex_destroy(&fd_pipe->lock);

	return 0;
}

static void set_img_fmt(struct v4l2_pix_format_mplane *mfmt_to_fill,
			struct mtk_fd_dev_format *dev_fmt)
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
		int bpl = (mfmt_to_fill->width *
			dev_fmt->fmt.img.row_depth[i]) / 8;
		int sizeimage = (mfmt_to_fill->width * mfmt_to_fill->height *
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
			 struct mtk_fd_dev_format *dev_fmt)
{
	metafmt_to_fill->dataformat = dev_fmt->fmt.meta.dataformat;

	if (dev_fmt->fmt.meta.max_buffer_size <= 0) {
		pr_debug("Invalid meta buf size(%u), use default(%u)\n",
			 dev_fmt->fmt.meta.max_buffer_size,
			 MTK_FD_DEV_META_BUF_DEFAULT_SIZE);
		metafmt_to_fill->buffersize = MTK_FD_DEV_META_BUF_DEFAULT_SIZE;
	} else {
		pr_debug("Use meta size(%u)\n",
			 dev_fmt->fmt.meta.max_buffer_size);
		metafmt_to_fill->buffersize = dev_fmt->fmt.meta.max_buffer_size;
	}
}

void mtk_fd_pipe_load_default_fmt(struct mtk_fd_pipe *fd_pipe,
				  struct mtk_fd_video_device *node,
				  struct v4l2_format *fmt_to_fill)
{
	struct mtk_fd_dev_format *dev_fmt;
	struct mtk_fd_video_device_desc *desc = node->desc;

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
	if (mtk_fd_buf_is_meta(desc->buf_type)) {
		set_meta_fmt(&fmt_to_fill->fmt.meta, dev_fmt);
	} else {
		fmt_to_fill->fmt.pix_mp.width = desc->default_width;
		fmt_to_fill->fmt.pix_mp.height = desc->default_height;
		fmt_to_fill->fmt.pix_mp.field = V4L2_FIELD_NONE;

		set_img_fmt(&fmt_to_fill->fmt.pix_mp, dev_fmt);
	}
}

struct mtk_fd_dev_format *
mtk_fd_pipe_find_fmt(struct mtk_fd_pipe *fd_pipe,
		     struct mtk_fd_video_device *node,
		     u32 format)
{
	int i;
	struct mtk_fd_dev_format *dev_fmt;

	struct mtk_fd_video_device_desc *desc = node->desc;

	dev_dbg(&fd_pipe->fd_dev->pdev->dev, "fmt to find(%x)\n", format);

	for (i = 0; i < desc->num_fmts; i++) {
		dev_fmt = &desc->fmts[i];
		if (!mtk_fd_buf_is_meta(desc->buf_type)) {
			if (dev_fmt->fmt.img.pixelformat == format)
				return dev_fmt;
		} else {
			if (dev_fmt->fmt.meta.dataformat == format)
				return dev_fmt;
		}
	}

	return NULL;
}

int mtk_fd_pipe_set_meta_fmt(struct mtk_fd_pipe *fd_pipe,
			     struct mtk_fd_video_device *node,
			     struct v4l2_meta_format *user_fmt,
			     struct v4l2_meta_format *node_fmt)
{
	struct mtk_fd_dev_format *dev_fmt;

	if (!user_fmt || !node_fmt)
		return -EINVAL;

	dev_fmt = mtk_fd_pipe_find_fmt(fd_pipe, node,
				       user_fmt->dataformat);

	if (!dev_fmt)
		return -EINVAL;

	node->dev_q.dev_fmt = dev_fmt;
	set_meta_fmt(node_fmt, dev_fmt);
	*user_fmt = *node_fmt;

	return 0;
}

int mtk_fd_pipe_set_img_fmt(struct mtk_fd_pipe *fd_pipe,
			    struct mtk_fd_video_device *node,
			    struct v4l2_pix_format_mplane *user_fmt,
			    struct v4l2_pix_format_mplane *dest_fmt)
{
	struct mtk_fd_dev_format *dev_fmt;

	if (!user_fmt || !dest_fmt)
		return -EINVAL;

	dev_fmt = mtk_fd_pipe_find_fmt(fd_pipe, node,
				       user_fmt->pixelformat);

	if (!dev_fmt) {
		pr_debug("%s:%s:%s: dev_fmt(%d) not found\n",
			 __func__, fd_pipe->desc->name,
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

int mtk_fd_pipe_streamon(struct mtk_fd_pipe *fd_pipe)
{
	struct mtk_fd_dev *fd_dev;

	if (!fd_pipe)
		return -EINVAL;

	fd_dev = dev_get_drvdata(&fd_pipe->fd_dev->pdev->dev);

	mutex_lock(&fd_pipe->lock);
	fd_pipe->streaming = 1;
	mutex_unlock(&fd_pipe->lock);

	dev_dbg(&fd_pipe->fd_dev->pdev->dev,
		"%s:%s:%d: start stream\n",
		__func__, fd_pipe->desc->name,
		fd_pipe->desc->id);

	return 0;
}

int mtk_fd_pipe_streamoff(struct mtk_fd_pipe *fd_pipe)
{
	struct mtk_fd_dev *fd_dev;

	if (!fd_pipe)
		return -EINVAL;

	fd_dev = dev_get_drvdata(&fd_pipe->fd_dev->pdev->dev);

	mutex_lock(&fd_pipe->lock);
	fd_pipe->streaming = 0;
	mutex_unlock(&fd_pipe->lock);

	dev_dbg(&fd_pipe->fd_dev->pdev->dev,
		"%s:%s:%d: stop stream\n",
		__func__, fd_pipe->desc->name,
		fd_pipe->desc->id);

	return 0;
}

int mtk_fd_pipe_job_start(struct mtk_fd_pipe *fd_pipe,
			  struct mtk_fd_pipe_job_info *pipe_job_info)
{
	struct platform_device *pdev = fd_pipe->fd_dev->pdev;
	int ret;
	struct fd_hw_param fd_param;
	struct mtk_fd_dev_buffer *dev_buf_yuv_in = NULL;
	struct mtk_fd_dev_buffer *dev_buf_meta_in = NULL;
	struct mtk_fd_dev_buffer *dev_buf_meta_out = NULL;

	if (!pipe_job_info) {
		dev_err(&pdev->dev,
			"pipe_job_info(%p) in start can't be NULL\n",
			pipe_job_info);
		return -EINVAL;
	}

	/* We need all the 3 buffers to trigger a FD job */
	if (!pipe_job_info->buf_map[MTK_FD_VIDEO_NODE_ID_YUV_OUT] ||
	    !pipe_job_info->buf_map[MTK_FD_VIDEO_NODE_ID_CONFIG_OUT] ||
	    !pipe_job_info->buf_map[MTK_FD_VIDEO_NODE_ID_CAPTURE]){
		struct mtk_fd_dev_buffer **map = pipe_job_info->buf_map;

		dev_dbg(&pdev->dev,
			"can't trigger job: yuv_out(%p), config_out(%p), capture(%p)\n",
			map[MTK_FD_VIDEO_NODE_ID_YUV_OUT],
			map[MTK_FD_VIDEO_NODE_ID_CONFIG_OUT],
			map[MTK_FD_VIDEO_NODE_ID_CAPTURE]);
		return -EINVAL;
	}

	dev_dbg(&pdev->dev,
		"%s:%s: pipe-job id(%d)\n",
		__func__, fd_pipe->desc->name,
		pipe_job_info->id);

	memset(&fd_param, 0, sizeof(struct fd_hw_param));
	fd_param.frame_id = pipe_job_info->id;

	/* yuv_out buffer */
	dev_buf_yuv_in = pipe_job_info->buf_map[MTK_FD_VIDEO_NODE_ID_YUV_OUT];
	if (dev_buf_yuv_in) {
		fd_param.src_img.iova =	(uint32_t)dev_buf_yuv_in->isp_daddr;
		fd_param.src_img.va = (uint64_t)dev_buf_yuv_in->vaddr;
		fd_param.src_img_h =
			(uint16_t)dev_buf_yuv_in->fmt.fmt.pix_mp.height;
		fd_param.src_img_w =
			(uint16_t)dev_buf_yuv_in->fmt.fmt.pix_mp.width;
	}

	/* config_out */
	dev_buf_meta_in =
		pipe_job_info->buf_map[MTK_FD_VIDEO_NODE_ID_CONFIG_OUT];
	if (dev_buf_meta_in) {
		fd_param.fd_user_param.va = (uint64_t)dev_buf_meta_in->vaddr;
		fd_param.fd_user_param.pa =
			(uint32_t)dev_buf_meta_in->scp_daddr;
		fd_param.fd_user_param.iova =
			(uint32_t)dev_buf_meta_in->isp_daddr;
	}

	/* capture */
	dev_buf_meta_out =
		pipe_job_info->buf_map[MTK_FD_VIDEO_NODE_ID_CAPTURE];
	if (dev_buf_meta_out) {
		fd_param.fd_user_result.va = (uint64_t)dev_buf_meta_out->vaddr;
		fd_param.fd_user_result.pa =
			(uint32_t)dev_buf_meta_out->scp_daddr;
		fd_param.fd_user_result.iova =
			(uint32_t)dev_buf_meta_out->isp_daddr;
	}

	dev_dbg(&pdev->dev, "%s:%s: Send pipe job(%d) to fd hw\n",
		__func__, fd_pipe->desc->name, pipe_job_info->id);

	ret = mtk_fd_hw_job_exec(&fd_pipe->fd_dev->fd_hw, &fd_param);

	if (ret) {
		dev_dbg(&pdev->dev,
			"%s:%s: enqueue job(%d) to HW failed(%d)\n",
			 __func__, fd_pipe->desc->name, pipe_job_info->id, ret);
		return -EBUSY;
	}

	return ret;
}
