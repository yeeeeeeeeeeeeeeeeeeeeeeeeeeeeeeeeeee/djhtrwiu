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
#include <linux/videodev2.h>
#include <media/videobuf2-dma-contig.h>
#include <media/v4l2-ioctl.h>
#include <media/v4l2-subdev.h>
#include <media/v4l2-event.h>
#include "mtk_dip-dev.h"
#include "mtk_dip-hw.h"
#include "mtk-mdp3-regs.h"

static int mtk_dip_subdev_open(struct v4l2_subdev *sd,
			       struct v4l2_subdev_fh *fh)
{
	struct mtk_dip_pipe *dip_pipe = mtk_dip_subdev_to_pipe(sd);
	struct mtk_dip_dev *dip_dev =
		dev_get_drvdata(&dip_pipe->dip_dev->pdev->dev);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s: pipe(%d) connects to dip_hw\n",
		__func__, dip_pipe->desc->name,
		dip_pipe->desc->id);

	dip_pipe->fh = fh;

	mtk_dip_pipe_init_job_infos(dip_pipe);

	return mtk_dip_hw_connect(&dip_dev->dip_hw);
}

static int mtk_dip_subdev_close(struct v4l2_subdev *sd,
				struct v4l2_subdev_fh *fh)
{
	struct mtk_dip_pipe *dip_pipe = mtk_dip_subdev_to_pipe(sd);
	struct mtk_dip_dev *dip_dev =
		dev_get_drvdata(&dip_pipe->dip_dev->pdev->dev);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s: pipe(%d) disconnect to dip_hw\n",
		__func__, dip_pipe->desc->name,
		dip_pipe->desc->id);

	return mtk_dip_hw_disconnect(&dip_dev->dip_hw);
}

static int mtk_dip_subdev_s_stream(struct v4l2_subdev *sd,
				   int enable)
{
	struct mtk_dip_pipe *dip_pipe = mtk_dip_subdev_to_pipe(sd);
	int ret;

	if (enable)
		ret = mtk_dip_pipe_streamon(dip_pipe);
	else
		ret = mtk_dip_pipe_streamoff(dip_pipe);

	return ret;
}

static int mtk_dip_subdev_subscribe_event(struct v4l2_subdev *subdev,
					  struct v4l2_fh *fh,
					  struct v4l2_event_subscription *sub)
{
	switch (sub->type) {
	case V4L2_EVENT_CTRL:
		return v4l2_ctrl_subscribe_event(fh, sub);
	default:
		return -EINVAL;
	}
}

static int mtk_dip_subdev_get_fmt(struct v4l2_subdev *sd,
				  struct v4l2_subdev_pad_config *cfg,
				  struct v4l2_subdev_format *fmt)
{
	struct mtk_dip_pipe *dip_pipe = mtk_dip_subdev_to_pipe(sd);
	struct v4l2_mbus_framefmt *mf;

	u32 pad = fmt->pad;

	if (fmt->which == V4L2_SUBDEV_FORMAT_ACTIVE) {
		fmt->format = dip_pipe->nodes[pad].pad_fmt;
	} else {
		mf = v4l2_subdev_get_try_format(sd, cfg, pad);
		fmt->format = *mf;
	}

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"get(try:%d) node:%s(pad:%d)fmt: %dx%d",
		fmt->which, dip_pipe->nodes[pad].desc->name, pad,
		fmt->format.width, fmt->format.height);

	return 0;
}

static int mtk_dip_subdev_set_fmt(struct v4l2_subdev *sd,
				  struct v4l2_subdev_pad_config *cfg,
				  struct v4l2_subdev_format *fmt)
{
	struct mtk_dip_pipe *dip_pipe = mtk_dip_subdev_to_pipe(sd);
	struct v4l2_mbus_framefmt *mf;
	u32 pad = fmt->pad;

	dev_dbg(&dip_pipe->dip_dev->pdev->dev, "set(try:%d) node:%s(pad:%d)fmt: %dx%d",
		fmt->which, dip_pipe->nodes[pad].desc->name, pad,
		fmt->format.width, fmt->format.height);

	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY)
		mf = v4l2_subdev_get_try_format(sd, cfg, pad);
	else
		mf = &dip_pipe->nodes[pad].pad_fmt;

	fmt->format.code = mf->code;

	/* Clamp the w and h based on the hardware capabilities */
	if (dip_pipe->subdev_pads[pad].flags & MEDIA_PAD_FL_SOURCE) {
		fmt->format.width = clamp(fmt->format.width,
					  MTK_DIP_CAPTURE_MIN_WIDTH,
					  MTK_DIP_CAPTURE_MAX_WIDTH);
		fmt->format.height = clamp(fmt->format.height,
					   MTK_DIP_CAPTURE_MIN_HEIGHT,
					   MTK_DIP_CAPTURE_MAX_HEIGHT);
	} else {
		fmt->format.width = clamp(fmt->format.width,
					  MTK_DIP_OUTPUT_MIN_WIDTH,
					  MTK_DIP_OUTPUT_MAX_WIDTH);
		fmt->format.height = clamp(fmt->format.height,
					   MTK_DIP_OUTPUT_MIN_WIDTH,
					   MTK_DIP_OUTPUT_MAX_WIDTH);
	}

	*mf = fmt->format;

	return 0;
}

static int mtk_dip_subdev_get_selection(struct v4l2_subdev *sd,
					struct v4l2_subdev_pad_config *cfg,
					struct v4l2_subdev_selection *sel)
{
	struct v4l2_rect *try_sel, *r;
	struct mtk_dip_pipe *dip_pipe = mtk_dip_subdev_to_pipe(sd);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"get subdev %s sel which %d target 0x%4x rect [%dx%d]",
		dip_pipe->desc->name, sel->which, sel->target,
		sel->r.width, sel->r.height);

	if (sel->pad != MTK_DIP_VIDEO_NODE_ID_MDP0_CAPTURE &&
	    sel->pad != MTK_DIP_VIDEO_NODE_ID_MDP1_CAPTURE) {
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"g_select failed(%s:%d):not support\n",
			dip_pipe->nodes[sel->pad].desc->name, sel->pad);
		return -EINVAL;
	}

	switch (sel->target) {
	case V4L2_SEL_TGT_CROP:
		try_sel = v4l2_subdev_get_try_crop(sd, cfg, sel->pad);
		r = &dip_pipe->nodes[sel->pad].crop;  /* effective resolution */
		break;
	default:
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"s_select failed(%s:%d):target(%d) not support\n",
			dip_pipe->nodes[sel->pad].desc->name, sel->pad,
			sel->target);
		return -EINVAL;
	}

	if (sel->which == V4L2_SUBDEV_FORMAT_TRY)
		sel->r = *try_sel;
	else
		sel->r = *r;

	return 0;
}

static int mtk_dip_subdev_set_selection(struct v4l2_subdev *sd,
					struct v4l2_subdev_pad_config *cfg,
					struct v4l2_subdev_selection *sel)
{
	struct v4l2_rect *rect, *try_sel;
	struct mtk_dip_pipe *dip_pipe = mtk_dip_subdev_to_pipe(sd);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"set subdev %s sel which %d target 0x%4x rect [%dx%d]",
		dip_pipe->desc->name, sel->which, sel->target,
		sel->r.width, sel->r.height);

	if (sel->pad != MTK_DIP_VIDEO_NODE_ID_MDP0_CAPTURE &&
	    sel->pad != MTK_DIP_VIDEO_NODE_ID_MDP1_CAPTURE) {
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"g_select failed(%s:%d):not support\n",
			dip_pipe->nodes[sel->pad].desc->name, sel->pad);
		return -EINVAL;
	}

	switch (sel->target) {
	case V4L2_SEL_TGT_CROP:
		try_sel = v4l2_subdev_get_try_crop(sd, cfg, sel->pad);
		rect = &dip_pipe->nodes[sel->pad].crop;
		break;
	default:
		dev_dbg(&dip_pipe->dip_dev->pdev->dev,
			"s_select failed(%s:%d):target(%d) not support\n",
			dip_pipe->nodes[sel->pad].desc->name, sel->pad,
			sel->target);
		return -EINVAL;
	}

	if (sel->which == V4L2_SUBDEV_FORMAT_TRY)
		*try_sel = sel->r;
	else
		*rect = sel->r;

	return 0;
}

static int mtk_dip_link_setup(struct media_entity *entity,
			      const struct media_pad *local,
			      const struct media_pad *remote, u32 flags)
{
	struct mtk_dip_pipe *dip_pipe =
		container_of(entity, struct mtk_dip_pipe, subdev.entity);
	u32 pad = local->index;

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s: link setup, flags(0x%x), (%s)%d -->(%s)%d\n",
		dip_pipe->desc->name,
		flags,
		local->entity->name,
		local->index,
		remote->entity->name,
		remote->index);

	WARN_ON(entity->obj_type != MEDIA_ENTITY_TYPE_V4L2_SUBDEV);

	WARN_ON(pad >= dip_pipe->num_nodes);

	dip_pipe->nodes[pad].enabled = !!(flags & MEDIA_LNK_FL_ENABLED);

	return 0;
}

static int mtk_dip_vb2_buf_prepare(struct vb2_buffer *vb)
{
	struct vb2_v4l2_buffer *v4l2_buf = to_vb2_v4l2_buffer(vb);

	v4l2_buf->field = V4L2_FIELD_NONE;
	return 0;
}

static int mtk_dip_vb2_buf_out_validate(struct vb2_buffer *vb)
{
	struct vb2_v4l2_buffer *v4l2_buf = to_vb2_v4l2_buffer(vb);

	v4l2_buf->field = V4L2_FIELD_NONE;

	return 0;
}

static void mtk_dip_vb2_buf_queue(struct vb2_buffer *vb)
{
	struct vb2_v4l2_buffer *v4l2_buf = to_vb2_v4l2_buffer(vb);

	v4l2_buf->field = V4L2_FIELD_NONE;
}

static int mtk_dip_vb2_queue_setup(struct vb2_queue *vq,
				   unsigned int *num_buffers,
				   unsigned int *num_planes,
				   unsigned int sizes[],
				   struct device *alloc_devs[])
{
	struct mtk_dip_pipe *dip_pipe = vb2_get_drv_priv(vq);
	struct mtk_dip_video_device *node =
		mtk_dip_vbq_to_node(vq);
	struct device *dev = &dip_pipe->dip_dev->pdev->dev;
	struct device *buf_alloc_ctx;

	/* Get V4L2 format with the following method */
	const struct v4l2_format *fmt = &node->vdev_fmt;
	unsigned int size;

	*num_buffers = clamp_val(*num_buffers, 1, VB2_MAX_FRAME);

	if (node->desc->smem_alloc) {
		buf_alloc_ctx = &dip_pipe->smem_alloc_dev->dev;
		dev_dbg(dev, "%s:%s: select smem_vb2_alloc_ctx(%p)\n",
			dip_pipe->desc->name,
			node->desc->name,
			buf_alloc_ctx);
	} else {
		buf_alloc_ctx = &dip_pipe->dip_dev->pdev->dev;
		dev_dbg(dev, "%s:%s: select default_vb2_alloc_ctx(%p)\n",
			dip_pipe->desc->name,
			node->desc->name,
			buf_alloc_ctx);
	}

	alloc_devs[0] = buf_alloc_ctx;
	vq->dma_attrs |= DMA_ATTR_NON_CONSISTENT;

	if (vq->type == V4L2_BUF_TYPE_META_CAPTURE ||
	    vq->type == V4L2_BUF_TYPE_META_OUTPUT)
		size = fmt->fmt.meta.buffersize;
	else
		size = fmt->fmt.pix_mp.plane_fmt[0].sizeimage;

	if (*num_planes) {
		if (sizes[0] < size) {
			dev_dbg(dev, "%s:%s:%s: size error(user:%d, max:%d)\n",
				__func__, dip_pipe->desc->name,
				node->desc->name, sizes[0], size);
			return -EINVAL;
		}
	} else {
		*num_planes = 1;
		sizes[0] = size;
	}

	dev_dbg(dev, "%s:%s:%s: n_planes(%d), n_bufs(%d), size(%d)\n",
		__func__, dip_pipe->desc->name,
		node->desc->name, *num_planes, *num_buffers, sizes[0]);

	return 0;
}

static int
	mtk_dip_all_nodes_streaming(struct mtk_dip_pipe *dip_pipe,
				    struct mtk_dip_video_device *except)
{
	int i;

	for (i = 0; i < dip_pipe->num_nodes; i++) {
		struct mtk_dip_video_device *node = &dip_pipe->nodes[i];

		if (node == except)
			continue;
		if (node->enabled &&
		    !vb2_start_streaming_called(&node->dev_q.vbq))
			return 0;
	}

	return 1;
}

static void mtk_dip_return_all_buffers(struct mtk_dip_pipe *dip_pipe,
				       struct mtk_dip_video_device *node,
				       enum vb2_buffer_state state)
{
	int i;

	for (i = 0; i < node->dev_q.vbq.num_buffers; i++) {
		if (node->dev_q.vbq.bufs[i]->state ==
			VB2_BUF_STATE_ACTIVE)
			vb2_buffer_done(node->dev_q.vbq.bufs[i],
					state);
	}
}

static int mtk_dip_vb2_start_streaming(struct vb2_queue *vq, unsigned int count)
{
	struct mtk_dip_pipe *dip_pipe = vb2_get_drv_priv(vq);
	struct mtk_dip_video_device *node =
		mtk_dip_vbq_to_node(vq);
	int ret;

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s:%s\n",
		dip_pipe->desc->name, node->desc->name,
		__func__);

	if (!node->enabled) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: stream on failed, node is not enabled\n",
			dip_pipe->desc->name, node->desc->name);
		ret = -EINVAL;
		goto fail_return_bufs;
	}

	ret = media_pipeline_start(&node->vdev.entity, &dip_pipe->pipeline);

	if (ret < 0) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: media_pipeline_start failed(%d)\n",
			dip_pipe->desc->name, node->desc->name,
			ret);
		goto fail_return_bufs;
	}

	if (!mtk_dip_all_nodes_streaming(dip_pipe, node))
		return 0;

	/* Start streaming of the whole pipeline */
	ret = v4l2_subdev_call(&dip_pipe->subdev, video, s_stream, 1);
	if (ret < 0) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: sub dev s_stream(1) failed(%d)\n",
			dip_pipe->desc->name, node->desc->name,
			ret);
		goto fail_stop_pipeline;
	}
	return 0;

fail_stop_pipeline:
	media_pipeline_stop(&node->vdev.entity);
fail_return_bufs:
	mtk_dip_return_all_buffers(dip_pipe, node, VB2_BUF_STATE_QUEUED);

	return ret;
}

static void mtk_dip_vb2_stop_streaming(struct vb2_queue *vq)
{
	struct mtk_dip_pipe *dip_pipe = vb2_get_drv_priv(vq);
	struct mtk_dip_video_device *node =
		mtk_dip_vbq_to_node(vq);
	int ret;

	WARN_ON(!node->enabled);

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s:%s\n",
		dip_pipe->desc->name, node->desc->name,
		__func__);

	if (mtk_dip_all_nodes_streaming(dip_pipe, node)) {
		ret = v4l2_subdev_call(&dip_pipe->subdev, video, s_stream, 0);

	if (ret)
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"%s:%s: sub dev s_stream(0) failed(%d)\n",
			dip_pipe->desc->name, node->desc->name,
			ret);
	}

	mtk_dip_return_all_buffers(dip_pipe, node, VB2_BUF_STATE_ERROR);
	media_pipeline_stop(&node->vdev.entity);
}

static void mtk_dip_vb2_request_complete(struct vb2_buffer *vb)
{
	struct mtk_dip_video_device *node =
		mtk_dip_vbq_to_node(vb->vb2_queue);

	v4l2_ctrl_request_complete(vb->req_obj.req,
				   &node->ctrl_handler);
}

static u32 mtk_dip_node_get_v4l2_cap(struct mtk_dip_pipe *dip_pipe,
				     struct mtk_dip_video_device *node)
{
	return node->desc->cap;
}

static int mtk_dip_videoc_querycap(struct file *file, void *fh,
				   struct v4l2_capability *cap)
{
	struct mtk_dip_pipe *dip_pipe = video_drvdata(file);

	strlcpy(cap->driver, dip_pipe->desc->name,
		sizeof(cap->driver));
	strlcpy(cap->card, dip_pipe->desc->name,
		sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info),
		 "platform:%s", dev_name(dip_pipe->dip_dev->mdev.dev));

	return 0;
}

static int mtk_dip_videoc_try_fmt(struct file *file,
				  void *fh,
	 struct v4l2_format *f)
{
	struct mtk_dip_pipe *dip_pipe = video_drvdata(file);
	struct mtk_dip_video_device *node = mtk_dip_file_to_node(file);
	struct v4l2_format try_fmt;
	int ret;

	memset(&try_fmt, 0, sizeof(try_fmt));

	try_fmt.type = node->dev_q.vbq.type;

	ret = mtk_dip_pipe_set_img_fmt(dip_pipe, node, &f->fmt.pix_mp,
				       &try_fmt.fmt.pix_mp);

	if (ret)
		mtk_dip_pipe_load_default_fmt(dip_pipe, node, &try_fmt);

	*f = try_fmt;

	return 0;
}

static int mtk_dip_videoc_g_fmt(struct file *file, void *fh,
				struct v4l2_format *f)
{
	struct mtk_dip_video_device *node = mtk_dip_file_to_node(file);

	*f = node->vdev_fmt;

	return 0;
}

static int mtk_dip_videoc_s_fmt(struct file *file, void *fh,
				struct v4l2_format *f)
{
	struct mtk_dip_video_device *node = mtk_dip_file_to_node(file);
	struct mtk_dip_pipe *dip_pipe = video_drvdata(file);

	int ret;

	if (dip_pipe->streaming)
		return -EBUSY;

	ret = mtk_dip_videoc_try_fmt(file, fh, f);

	if (!ret) {
		node->vdev_fmt = *f;
		/* reset crop setting of nodes */
		node->crop.left = 0;
		node->crop.top = 0;
		node->crop.width = f->fmt.pix_mp.width;
		node->crop.height = f->fmt.pix_mp.height;
		node->compose.left = 0;
		node->compose.top = 0;
		node->compose.width = f->fmt.pix_mp.width;
		node->compose.height = f->fmt.pix_mp.height;
	}

	return 0;
}

static int mtk_dip_videoc_enum_framesizes(struct file *file,
					  void *priv,
					  struct v4l2_frmsizeenum *sizes)
{
	struct mtk_dip_pipe *dip_pipe = video_drvdata(file);
	struct mtk_dip_video_device *node = mtk_dip_file_to_node(file);
	struct mtk_dip_dev_format *dev_fmt;

	dev_fmt = mtk_dip_pipe_find_fmt(dip_pipe, node, sizes->pixel_format);

	if (!dev_fmt || sizes->index)
		return -EINVAL;

	sizes->type = V4L2_FRMSIZE_TYPE_CONTINUOUS;

	if (V4L2_TYPE_IS_OUTPUT(node->desc->buf_type)) {
		sizes->stepwise.max_width = MTK_DIP_OUTPUT_MAX_WIDTH;
		sizes->stepwise.min_width = MTK_DIP_OUTPUT_MIN_WIDTH;
		sizes->stepwise.max_height = MTK_DIP_OUTPUT_MAX_HEIGHT;
		sizes->stepwise.min_height = MTK_DIP_OUTPUT_MIN_HEIGHT;
		sizes->stepwise.step_height = 1;
		sizes->stepwise.step_width = 1;
	} else {
		sizes->stepwise.max_width = MTK_DIP_CAPTURE_MAX_WIDTH;
		sizes->stepwise.min_width = MTK_DIP_CAPTURE_MIN_WIDTH;
		sizes->stepwise.max_height = MTK_DIP_CAPTURE_MAX_HEIGHT;
		sizes->stepwise.min_height = MTK_DIP_CAPTURE_MIN_HEIGHT;
		sizes->stepwise.step_height = 1;
		sizes->stepwise.step_width = 1;
	}

	return 0;
}

static int mtk_dip_videoc_enum_fmt(struct file *file, void *fh,
				   struct v4l2_fmtdesc *f)
{
	struct mtk_dip_video_device *node = mtk_dip_file_to_node(file);

	if (f->index > node->desc->num_fmts ||
	    f->type != node->dev_q.vbq.type)
		return -EINVAL;

	strscpy(f->description, node->desc->description,
		sizeof(f->description));

	f->pixelformat = node->desc->fmts[f->index].fmt.img.pixelformat;
	f->flags = 0;

	return 0;
}

static int mtk_dip_meta_enum_format(struct file *file,
				    void *fh, struct v4l2_fmtdesc *f)
{
	struct mtk_dip_video_device *node = mtk_dip_file_to_node(file);

	if (f->index > 0 || f->type != node->dev_q.vbq.type)
		return -EINVAL;

	strscpy(f->description, node->desc->description,
		sizeof(f->description));

	f->pixelformat = node->vdev_fmt.fmt.meta.dataformat;

	return 0;
}

static int mtk_dip_videoc_g_meta_fmt(struct file *file,
				     void *fh, struct v4l2_format *f)
{
	struct mtk_dip_video_device *node = mtk_dip_file_to_node(file);
	*f = node->vdev_fmt;

	return 0;
}

static int
mtk_dip_vidioc_subscribe_event(struct v4l2_fh *fh,
			       const struct v4l2_event_subscription *sub)
{
	switch (sub->type) {
	case V4L2_EVENT_CTRL:
		return v4l2_ctrl_subscribe_event(fh, sub);
	default:
		return -EINVAL;
	}
}

/******************** function pointers ********************/

/* subdev internal operations */
static const struct v4l2_subdev_internal_ops mtk_dip_subdev_internal_ops = {
	.open = mtk_dip_subdev_open,
	.close = mtk_dip_subdev_close,
};

static const struct v4l2_subdev_core_ops mtk_dip_subdev_core_ops = {
	.subscribe_event = mtk_dip_subdev_subscribe_event,
	.unsubscribe_event = v4l2_event_subdev_unsubscribe,
};

static const struct v4l2_subdev_video_ops mtk_dip_subdev_video_ops = {
	.s_stream = mtk_dip_subdev_s_stream,
};

static const struct v4l2_subdev_pad_ops mtk_dip_subdev_pad_ops = {
	.link_validate = v4l2_subdev_link_validate_default,
	.get_fmt = mtk_dip_subdev_get_fmt,
	.set_fmt = mtk_dip_subdev_set_fmt,
	.get_selection = mtk_dip_subdev_get_selection,
	.set_selection = mtk_dip_subdev_set_selection,
};

static const struct v4l2_subdev_ops mtk_dip_subdev_ops = {
	.core = &mtk_dip_subdev_core_ops,
	.video = &mtk_dip_subdev_video_ops,
	.pad = &mtk_dip_subdev_pad_ops,
};

static const struct media_entity_operations mtk_dip_media_ops = {
	.link_setup = mtk_dip_link_setup,
	.link_validate = v4l2_subdev_link_validate,
};

static int mtk_dip_request_buf_validate(struct media_request *req,
					int all_enable_node_need_buf)
{
	struct media_request_object *obj;
	struct mtk_dip_pipe *dip_pipe;
	struct mtk_dip_pipe *dip_dev_first;
	struct vb2_buffer *vbs[MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM] = {};
	int count = 0;

	if (!all_enable_node_need_buf)
		return	vb2_request_validate(req);

	list_for_each_entry(obj, &req->objects, list) {
		struct vb2_buffer *vb;

		if (vb2_request_object_is_buffer(obj)) {
			struct mtk_dip_video_device *node;

			vb = container_of(obj, struct vb2_buffer, req_obj);
			node = mtk_dip_vbq_to_node(vb->vb2_queue);
			dip_pipe = vb2_get_drv_priv(vb->vb2_queue);
			vbs[node->desc->id] = vb;

			if (count == 0)
				dip_dev_first = dip_pipe;

			if (dip_dev_first != dip_pipe) {
				pr_err("Req(%p):found buf of different pipes(%p,%p)",
				       req, dip_dev_first, dip_pipe);
				return -EINVAL;
			}
		}
	}

	if (!dip_pipe) {
		pr_debug("No dip dev found for the request\n");
		return -EINVAL;
	}

	for (count = 0; count < MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM; count++) {
		if (dip_pipe->nodes[count].enabled) {
			pr_debug("Node(%d:%s): vb(0x%x)\n",
				 count, dip_pipe->nodes[count].desc->name,
				 vbs[count]);

			if (!vbs[count]) {
				pr_debug("Node(%s) enable and no buf enqueue\n",
					 dip_pipe->nodes[count].desc->name);
				return -EINVAL;
			}
		}
	}

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s: all bufs found, ready for req(%p) enqueue\n",
		__func__, dip_pipe->desc->name, req);

	return vb2_request_validate(req);
}

static int mtk_dip_vb2_request_validate(struct media_request *req)
{
	return mtk_dip_request_buf_validate(req, 0);
}

static void mtk_dip_vb2_request_queue(struct media_request *req)
{
	vb2_request_queue(req);
	mtk_dip_pipe_queue_buffers(req, 0);
}

static const struct media_device_ops mtk_dip_media_req_ops = {
	.req_validate = mtk_dip_vb2_request_validate,
	.req_queue = mtk_dip_vb2_request_queue,
};

static const struct vb2_ops mtk_dip_vb2_ops = {
	.buf_queue = mtk_dip_vb2_buf_queue,
	.queue_setup = mtk_dip_vb2_queue_setup,
	.buf_prepare  = mtk_dip_vb2_buf_prepare,
	.buf_out_validate = mtk_dip_vb2_buf_out_validate,
	.start_streaming = mtk_dip_vb2_start_streaming,
	.stop_streaming = mtk_dip_vb2_stop_streaming,
	.wait_prepare = vb2_ops_wait_prepare,
	.wait_finish = vb2_ops_wait_finish,
	.buf_request_complete = mtk_dip_vb2_request_complete,
};

static const struct v4l2_file_operations mtk_dip_v4l2_fops = {
	.unlocked_ioctl = video_ioctl2,
	.open = v4l2_fh_open,
	.release = vb2_fop_release,
	.poll = vb2_fop_poll,
	.mmap = vb2_fop_mmap,
#ifdef CONFIG_COMPAT
	.compat_ioctl32 = v4l2_compat_ioctl32,
#endif
};

static void mtk_dip_node_to_v4l2(struct mtk_dip_pipe *dip_pipe,
				 u32 idx,
				 struct video_device *vdev,
				 struct v4l2_format *f)
{
	u32 cap;
	struct mtk_dip_video_device *node = &dip_pipe->nodes[idx];

	cap = mtk_dip_node_get_v4l2_cap(dip_pipe, node);
	vdev->ioctl_ops = node->desc->ops;
	vdev->device_caps = V4L2_CAP_STREAMING | cap;
	f->type = node->desc->buf_type;
	mtk_dip_pipe_load_default_fmt(dip_pipe, node, f);
}

int mtk_dip_dev_media_register(struct device *dev,
			       struct media_device *media_dev,
			       const char *model)
{
	int ret = 0;

	media_dev->dev = dev;
	dev_dbg(dev, "setup media_dev.dev: %p\n",
		media_dev->dev);

	strlcpy(media_dev->model, model,
		sizeof(media_dev->model));
	dev_dbg(dev, "setup media_dev.model: %s\n",
		media_dev->model);

	snprintf(media_dev->bus_info, sizeof(media_dev->bus_info),
		 "platform:%s", dev_name(dev));
	dev_dbg(dev, "setup media_dev.bus_info: %s\n",
		media_dev->bus_info);

	media_dev->hw_revision = 0;
	dev_dbg(dev, "setup media_dev.hw_revision: %d\n",
		media_dev->hw_revision);

	media_dev->ops = &mtk_dip_media_req_ops;

	dev_dbg(dev, "media_device_init: media_dev:%p\n",
		media_dev);
	media_device_init(media_dev);

	pr_debug("Register media device: %s, %p",
		 media_dev->model,
		media_dev);

	ret = media_device_register(media_dev);

	if (ret) {
		dev_err(dev, "failed to register media device (%d)\n", ret);
		goto fail_media_dev;
	}
	return 0;

fail_media_dev:
	media_device_unregister(media_dev);
	media_device_cleanup(media_dev);

	return ret;
}

int mtk_dip_dev_v4l2_register(struct device *dev,
			      struct media_device *media_dev,
			      struct v4l2_device *v4l2_dev)
{
	int ret = 0;
	/* Set up v4l2 device */
	v4l2_dev->mdev = media_dev;
	dev_dbg(dev, "setup v4l2_dev->mdev: %p",
		v4l2_dev->mdev);
	v4l2_dev->ctrl_handler = NULL;
	dev_dbg(dev, "setup v4l2_dev->ctrl_handler: %p",
		v4l2_dev->ctrl_handler);

	pr_debug("Register v4l2 device: %p",
		 v4l2_dev);

	ret = v4l2_device_register(dev, v4l2_dev);

	if (ret) {
		dev_err(dev, "failed to register V4L2 device (%d)\n", ret);
		goto fail_v4l2_dev;
	}

	return 0;

fail_v4l2_dev:
	media_device_unregister(media_dev);
	media_device_cleanup(media_dev);

	return ret;
}

int mtk_dip_pipe_v4l2_register(struct mtk_dip_pipe *dip_pipe,
			       struct media_device *media_dev,
			       struct v4l2_device *v4l2_dev)
{
	int i, ret;

	/* Initialize miscellaneous variables */
	dip_pipe->streaming = 0;

	/* Initialize subdev media entity */
	dip_pipe->subdev_pads = kcalloc(dip_pipe->num_nodes,
					sizeof(*dip_pipe->subdev_pads),
					GFP_KERNEL);
	if (!dip_pipe->subdev_pads) {
		ret = -ENOMEM;
		goto fail_subdev_pads;
	}

	ret = media_entity_pads_init(&dip_pipe->subdev.entity,
				     dip_pipe->num_nodes,
				     dip_pipe->subdev_pads);
	if (ret) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"failed initialize subdev media entity (%d)\n", ret);
		goto fail_media_entity;
	}

	/* Initialize subdev */
	v4l2_subdev_init(&dip_pipe->subdev, &mtk_dip_subdev_ops);

	dip_pipe->subdev.entity.function =
		MEDIA_ENT_F_PROC_VIDEO_PIXEL_FORMATTER;

	dip_pipe->subdev.entity.ops = &mtk_dip_media_ops;

	for (i = 0; i < dip_pipe->num_nodes; i++) {
		struct mtk_dip_video_device_desc *desc =
			dip_pipe->nodes[i].desc;

		dip_pipe->subdev_pads[i].flags =
			V4L2_TYPE_IS_OUTPUT(desc->buf_type) ?
			MEDIA_PAD_FL_SINK : MEDIA_PAD_FL_SOURCE;
	}

	dip_pipe->subdev.flags =
		V4L2_SUBDEV_FL_HAS_DEVNODE | V4L2_SUBDEV_FL_HAS_EVENTS;
	snprintf(dip_pipe->subdev.name, sizeof(dip_pipe->subdev.name),
		 "%s", dip_pipe->desc->name);
	v4l2_set_subdevdata(&dip_pipe->subdev, dip_pipe);
	dip_pipe->subdev.ctrl_handler = &dip_pipe->ctrl_handler;
	dip_pipe->subdev.internal_ops = &mtk_dip_subdev_internal_ops;

	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"register subdev: %s, ctrl_handler %p\n",
		 dip_pipe->subdev.name, dip_pipe->subdev.ctrl_handler);
	ret = v4l2_device_register_subdev(&dip_pipe->dip_dev->v4l2_dev,
					  &dip_pipe->subdev);
	if (ret) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"failed initialize subdev (%d)\n", ret);
		goto fail_subdev;
	}

	ret = v4l2_device_register_subdev_nodes(&dip_pipe->dip_dev->v4l2_dev);
	if (ret) {
		dev_err(&dip_pipe->dip_dev->pdev->dev,
			"failed to register subdevs (%d)\n", ret);
		goto fail_subdevs;
	}

	/* Create video nodes and links */
	for (i = 0; i < dip_pipe->num_nodes; i++) {
		struct mtk_dip_video_device *node = &dip_pipe->nodes[i];
		struct video_device *vdev = &node->vdev;
		struct vb2_queue *vbq = &node->dev_q.vbq;
		struct mtk_dip_video_device_desc *desc = node->desc;
		u32 flags;

		/* Initialize miscellaneous variables */
		mutex_init(&node->dev_q.lock);

		/* Initialize formats to default values */
		mtk_dip_node_to_v4l2(dip_pipe, i, vdev, &node->vdev_fmt);

		/* Initialize media entities */
		ret = media_entity_pads_init(&vdev->entity, 1, &node->vdev_pad);
		if (ret) {
			dev_err(&dip_pipe->dip_dev->pdev->dev,
				"failed initialize media entity (%d)\n", ret);
			goto fail_vdev_media_entity;
		}

		node->vdev_pad.flags = V4L2_TYPE_IS_OUTPUT(desc->buf_type) ?
			MEDIA_PAD_FL_SOURCE : MEDIA_PAD_FL_SINK;
		vdev->entity.ops = NULL;

		/* Initialize vbq */
		vbq->type = node->vdev_fmt.type;
		vbq->io_modes = VB2_MMAP | VB2_DMABUF;
		vbq->ops = &mtk_dip_vb2_ops;
		vbq->mem_ops = &vb2_dma_contig_memops;
		vbq->supports_requests = true;
		vbq->buf_struct_size = sizeof(struct mtk_dip_dev_buffer);
		vbq->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
		vbq->min_buffers_needed = 0;
		/* Put the process hub sub device in the vb2 private data*/
		vbq->drv_priv = dip_pipe;
		vbq->lock = &node->dev_q.lock;
		ret = vb2_queue_init(vbq);
		if (ret) {
			dev_err(&dip_pipe->dip_dev->pdev->dev,
				"failed to initialize video queue (%d)\n", ret);
			goto fail_vdev;
		}

		/* Initialize vdev */
		snprintf(vdev->name, sizeof(vdev->name), "%s %s",
			 dip_pipe->desc->name,
			 node->desc->name);
		vdev->release = video_device_release_empty;
		vdev->fops = &mtk_dip_v4l2_fops;
		vdev->lock = &node->dev_q.lock;
		vdev->ctrl_handler = &dip_pipe->nodes[i].ctrl_handler;
		vdev->v4l2_dev = &dip_pipe->dip_dev->v4l2_dev;
		vdev->queue = &node->dev_q.vbq;
		vdev->vfl_dir = V4L2_TYPE_IS_OUTPUT(desc->buf_type) ?
			VFL_DIR_TX : VFL_DIR_RX;
		video_set_drvdata(vdev, dip_pipe);
		pr_debug("register vdev: %s\n", vdev->name);
		ret = video_register_device(vdev, VFL_TYPE_GRABBER, -1);
		if (ret) {
			dev_err(&dip_pipe->dip_dev->pdev->dev,
				"failed to register video device (%d)\n", ret);
			goto fail_vdev;
		}

		/* Create link between video node and the subdev pad */
		flags = 0;
		if (desc->dynamic)
			flags |= MEDIA_LNK_FL_DYNAMIC;
		if (node->enabled)
			flags |= MEDIA_LNK_FL_ENABLED;
		if (node->immutable)
			flags |= MEDIA_LNK_FL_IMMUTABLE;

		if (V4L2_TYPE_IS_OUTPUT(desc->buf_type))
			ret = media_create_pad_link(&vdev->entity, 0,
						    &dip_pipe->subdev.entity,
						    i, flags);
		else
			ret = media_create_pad_link(&dip_pipe->subdev.entity,
						    i, &vdev->entity, 0,
						    flags);

		if (ret)
			goto fail_link;
	}

	return 0;

	for (; i >= 0; i--) {
fail_link:
		video_unregister_device(&dip_pipe->nodes[i].vdev);
fail_vdev:
		vb2_queue_release(&dip_pipe->nodes[i].dev_q.vbq);
		media_entity_cleanup(&dip_pipe->nodes[i].vdev.entity);
fail_vdev_media_entity:
		mutex_destroy(&dip_pipe->nodes[i].dev_q.lock);
	}
fail_subdevs:
	v4l2_device_unregister_subdev(&dip_pipe->subdev);
fail_subdev:
	media_entity_cleanup(&dip_pipe->subdev.entity);
fail_media_entity:
	kfree(dip_pipe->subdev_pads);
fail_subdev_pads:
	v4l2_device_unregister(&dip_pipe->dip_dev->v4l2_dev);
	pr_err("fail_v4l2_dev: media_device_unregister and clenaup:%p",
	       &dip_pipe->dip_dev->mdev);
	media_device_unregister(&dip_pipe->dip_dev->mdev);
	media_device_cleanup(&dip_pipe->dip_dev->mdev);

	return ret;
}

int mtk_dip_pipe_v4l2_unregister(struct mtk_dip_pipe *dip_pipe)
{
	unsigned int i;

	for (i = 0; i < dip_pipe->num_nodes; i++) {
		video_unregister_device(&dip_pipe->nodes[i].vdev);
		vb2_queue_release(&dip_pipe->nodes[i].dev_q.vbq);
		media_entity_cleanup(&dip_pipe->nodes[i].vdev.entity);
		mutex_destroy(&dip_pipe->nodes[i].dev_q.lock);
	}

	v4l2_device_unregister_subdev(&dip_pipe->subdev);
	media_entity_cleanup(&dip_pipe->subdev.entity);
	kfree(dip_pipe->subdev_pads);
	v4l2_device_unregister(&dip_pipe->dip_dev->v4l2_dev);
	media_device_unregister(&dip_pipe->dip_dev->mdev);
	media_device_cleanup(&dip_pipe->dip_dev->mdev);

	return 0;
}

void mtk_dip_v4l2_buffer_done(struct vb2_buffer *vb,
			      enum vb2_buffer_state state)
{
	struct mtk_dip_pipe *dip_pipe;
	struct mtk_dip_video_device *node;

	dip_pipe = vb2_get_drv_priv(vb->vb2_queue);
	node = mtk_dip_vbq_to_node(vb->vb2_queue);
	dev_dbg(&dip_pipe->dip_dev->pdev->dev,
		"%s:%s: return buf, idx(%d), state(%d)\n",
		dip_pipe->desc->name, node->desc->name,
		vb->index, state);
	vb2_buffer_done(vb, state);
}

/********************************************
 * MTK DIP V4L2 Settings *
 ********************************************/

static const struct v4l2_ioctl_ops mtk_dip_v4l2_video_out_ioctl_ops = {
	.vidioc_querycap = mtk_dip_videoc_querycap,
	.vidioc_enum_framesizes = mtk_dip_videoc_enum_framesizes,
	.vidioc_enum_fmt_vid_cap = mtk_dip_videoc_enum_fmt,
	.vidioc_g_fmt_vid_cap_mplane = mtk_dip_videoc_g_fmt,
	.vidioc_s_fmt_vid_cap_mplane = mtk_dip_videoc_s_fmt,
	.vidioc_try_fmt_vid_cap_mplane = mtk_dip_videoc_try_fmt,
	.vidioc_enum_fmt_vid_out = mtk_dip_videoc_enum_fmt,
	.vidioc_g_fmt_vid_out_mplane = mtk_dip_videoc_g_fmt,
	.vidioc_s_fmt_vid_out_mplane = mtk_dip_videoc_s_fmt,
	.vidioc_try_fmt_vid_out_mplane = mtk_dip_videoc_try_fmt,
	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,
	.vidioc_subscribe_event = mtk_dip_vidioc_subscribe_event,
	.vidioc_unsubscribe_event = v4l2_event_unsubscribe,

};

static const struct v4l2_ioctl_ops mtk_dip_v4l2_video_cap_ioctl_ops = {
	.vidioc_querycap = mtk_dip_videoc_querycap,
	.vidioc_enum_framesizes = mtk_dip_videoc_enum_framesizes,
	.vidioc_enum_fmt_vid_cap = mtk_dip_videoc_enum_fmt,
	.vidioc_g_fmt_vid_cap_mplane = mtk_dip_videoc_g_fmt,
	.vidioc_s_fmt_vid_cap_mplane = mtk_dip_videoc_s_fmt,
	.vidioc_try_fmt_vid_cap_mplane = mtk_dip_videoc_try_fmt,
	.vidioc_enum_fmt_vid_out = mtk_dip_videoc_enum_fmt,
	.vidioc_g_fmt_vid_out_mplane = mtk_dip_videoc_g_fmt,
	.vidioc_s_fmt_vid_out_mplane = mtk_dip_videoc_s_fmt,
	.vidioc_try_fmt_vid_out_mplane = mtk_dip_videoc_try_fmt,
	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,
	.vidioc_subscribe_event = mtk_dip_vidioc_subscribe_event,
	.vidioc_unsubscribe_event = v4l2_event_unsubscribe,

};

static const struct v4l2_ioctl_ops mtk_dip_v4l2_meta_out_ioctl_ops = {
	.vidioc_querycap = mtk_dip_videoc_querycap,

	.vidioc_enum_fmt_meta_cap = mtk_dip_meta_enum_format,
	.vidioc_g_fmt_meta_cap = mtk_dip_videoc_g_meta_fmt,
	.vidioc_s_fmt_meta_cap = mtk_dip_videoc_g_meta_fmt,
	.vidioc_try_fmt_meta_cap = mtk_dip_videoc_g_meta_fmt,

	.vidioc_enum_fmt_meta_out = mtk_dip_meta_enum_format,
	.vidioc_g_fmt_meta_out = mtk_dip_videoc_g_meta_fmt,
	.vidioc_s_fmt_meta_out = mtk_dip_videoc_g_meta_fmt,
	.vidioc_try_fmt_meta_out = mtk_dip_videoc_g_meta_fmt,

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

static struct mtk_dip_dev_format fw_param_fmts[] = {
	{
		.fmt.meta = {
			.dataformat = V4L2_META_FMT_MTISP_PARAMS,
			.max_buffer_size = 1024 * (128 + 288),
		},
	},
};

static struct mtk_dip_dev_format lcei_fmts[] = {
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_B8,
			.mdp_color = MDP_COLOR_BAYER8,
			.depth = { 8 },
			.row_depth = { 8 },
			.num_planes = 1,
		},
	},
};

static struct mtk_dip_dev_format in_fmts[] = {
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_B10,
			.mdp_color = MDP_COLOR_BAYER10,
			.colorspace = V4L2_COLORSPACE_SRGB,
			.depth = { 10 },
			.row_depth = { 10 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_F10,
			.mdp_color = MDP_COLOR_FULLG10,
			.colorspace = V4L2_COLORSPACE_RAW,
			.depth = { 15 },
			.row_depth = { 15 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_VYUY,
			.mdp_color = MDP_COLOR_VYUY,
			.colorspace = V4L2_COLORSPACE_BT2020,
			.depth	 = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YUYV,
			.mdp_color = MDP_COLOR_YUYV,
			.colorspace = V4L2_COLORSPACE_BT2020,
			.depth	 = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YVYU,
			.mdp_color = MDP_COLOR_YVYU,
			.colorspace = V4L2_COLORSPACE_BT2020,
			.depth	 = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_NV12,
			.mdp_color = MDP_COLOR_NV12,
			.colorspace = V4L2_COLORSPACE_BT2020,
			.depth = { 12 },
			.row_depth = { 8 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_SBGGR10,
			.mdp_color = MDP_COLOR_BAYER10_BGGR,
			.colorspace = V4L2_COLORSPACE_SRGB,
			.depth = { 10 },
			.row_depth = { 10 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_SGBRG10,
			.mdp_color = MDP_COLOR_BAYER10_GBRG,
			.colorspace = V4L2_COLORSPACE_SRGB,
			.depth = { 10 },
			.row_depth = { 10 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_SGRBG10,
			.mdp_color = MDP_COLOR_BAYER10_GRBG,
			.colorspace = V4L2_COLORSPACE_SRGB,
			.depth = { 10 },
			.row_depth = { 10 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_SRGGB10,
			.mdp_color = MDP_COLOR_BAYER10_RGGB,
			.colorspace = V4L2_COLORSPACE_SRGB,
			.depth = { 10 },
			.row_depth = { 10 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_SBGGR10F,
			.mdp_color = MDP_COLOR_FULLG10_BGGR,
			.colorspace = V4L2_COLORSPACE_RAW,
			.depth = { 15 },
			.row_depth = { 15 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_SGBRG10F,
			.mdp_color = MDP_COLOR_FULLG10_GBRG,
			.colorspace = V4L2_COLORSPACE_RAW,
			.depth = { 15 },
			.row_depth = { 15 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_SGRBG10F,
			.mdp_color = MDP_COLOR_FULLG10_GRBG,
			.colorspace = V4L2_COLORSPACE_RAW,
			.depth = { 15 },
			.row_depth = { 15 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_MTISP_SRGGB10F,
			.mdp_color = MDP_COLOR_FULLG10_RGGB,
			.colorspace = V4L2_COLORSPACE_RAW,
			.depth = { 15 },
			.row_depth = { 15 },
			.num_planes = 1,
		},
	},
};

static struct mtk_dip_dev_format mdp_fmts[] = {
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_VYUY,
			.mdp_color = MDP_COLOR_VYUY,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YUYV,
			.mdp_color = MDP_COLOR_YUYV,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YVYU,
			.mdp_color = MDP_COLOR_YVYU,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YVU420,
			.mdp_color = MDP_COLOR_YV12,
			.depth = { 12 },
			.row_depth = { 8 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_NV12,
			.mdp_color = MDP_COLOR_NV12,
			.depth = { 12 },
			.row_depth = { 8 },
			.num_planes = 1,
		},
	}
};

static struct mtk_dip_dev_format img2_fmts[] = {
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YUYV,
			.mdp_color = MDP_COLOR_YUYV,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
};

static struct mtk_dip_dev_format img3_fmts[] = {
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_VYUY,
			.mdp_color = MDP_COLOR_VYUY,
			.colorspace = MDP_YCBCR_PROFILE_BT601,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YUYV,
			.mdp_color = MDP_COLOR_YUYV,
			.colorspace = MDP_YCBCR_PROFILE_BT601,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YVYU,
			.mdp_color = MDP_COLOR_YVYU,
			.colorspace = MDP_YCBCR_PROFILE_BT601,
			.depth = { 16 },
			.row_depth = { 16 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_YVU420,
			.mdp_color = MDP_COLOR_YV12,
			.colorspace = MDP_YCBCR_PROFILE_BT601,
			.depth = { 12 },
			.row_depth = { 8 },
			.num_planes = 1,
		},
	},
	{
		.fmt.img = {
			.pixelformat = V4L2_PIX_FMT_NV12,
			.mdp_color = MDP_COLOR_NV12,
			.colorspace = MDP_YCBCR_PROFILE_BT601,
			.depth = { 12 },
			.row_depth = { 8 },
			.num_planes = 1,
		},
	}
};

static struct mtk_dip_video_device_desc
	output_queues_setting[MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM] = {
	{
		.id = MTK_DIP_VIDEO_NODE_ID_RAW_OUT,
		.name = "Raw Input",
		.cap = V4L2_CAP_VIDEO_OUTPUT_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE,
		.dynamic = 0,
		.smem_alloc = 0,
		.default_enable = 1,
		.fmts = in_fmts,
		.num_fmts = ARRAY_SIZE(in_fmts),
		.default_fmt_idx = 0,
		.default_width = MTK_DIP_CAPTURE_MAX_WIDTH,
		.default_height = MTK_DIP_CAPTURE_MAX_HEIGHT,
		.ops = &mtk_dip_v4l2_video_out_ioctl_ops,
		.dma_port = 0,
		.description = "Main image source",
	},
	{
		.id = MTK_DIP_VIDEO_NODE_ID_TUNING_OUT,
		.name = "Tuning",
		.cap = V4L2_CAP_META_OUTPUT,
		.buf_type = V4L2_BUF_TYPE_META_OUTPUT,
		.dynamic = 0,
		.smem_alloc = 1,
		.default_enable = 0,
		.fmts = fw_param_fmts,
		.num_fmts = 1,
		.default_fmt_idx = 0,
		.ops = &mtk_dip_v4l2_meta_out_ioctl_ops,
		.dma_port = 0xf,
		.description = "Tuning data",
	},
	{
		.id = MTK_DIP_VIDEO_NODE_ID_VIPI_OUT,
		.name = "Vipi Input",
		.cap = V4L2_CAP_VIDEO_OUTPUT_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE,
		.dynamic = 1,
		.smem_alloc = 0,
		.default_enable = 0,
		.fmts = img3_fmts,
		.num_fmts = ARRAY_SIZE(img3_fmts),
		.default_fmt_idx = 1,
		.default_width = MTK_DIP_CAPTURE_MAX_WIDTH,
		.default_height = MTK_DIP_CAPTURE_MAX_HEIGHT,
		.ops = &mtk_dip_v4l2_video_out_ioctl_ops,
		.dma_port = 1,
		.description = "Vipi image source",
	},
	{
		.id = MTK_DIP_VIDEO_NODE_ID_LCEI_OUT,
		.name = "LCEI Input",
		.cap = V4L2_CAP_VIDEO_OUTPUT_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE,
		.dynamic = 1,
		.smem_alloc = 0,
		.default_enable = 0,
		.fmts = lcei_fmts,
		.num_fmts = ARRAY_SIZE(lcei_fmts),
		.default_fmt_idx = 1,
		.default_width = MTK_DIP_CAPTURE_MAX_WIDTH,
		.default_height = MTK_DIP_CAPTURE_MAX_HEIGHT,
		.ops = &mtk_dip_v4l2_video_out_ioctl_ops,
		.dma_port = 2,
		.description = "Vipi image source",
	},

};

static struct mtk_dip_video_device_desc
	reprocess_output_queues_setting[MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM] = {
	{
		.id = MTK_DIP_VIDEO_NODE_ID_RAW_OUT,
		.name = "Raw Input",
		.cap = V4L2_CAP_VIDEO_OUTPUT_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE,
		.dynamic = 0,
		.smem_alloc = 0,
		.default_enable = 1,
		.fmts = in_fmts,
		.num_fmts = ARRAY_SIZE(in_fmts),
		.default_fmt_idx = 5,
		.default_width = MTK_DIP_CAPTURE_MAX_WIDTH,
		.default_height = MTK_DIP_CAPTURE_MAX_HEIGHT,
		.ops = &mtk_dip_v4l2_video_out_ioctl_ops,
		.dma_port = 0,
		.description = "Source image to be process",

	},
	{
		.id = MTK_DIP_VIDEO_NODE_ID_TUNING_OUT,
		.name = "Tuning",
		.cap = V4L2_CAP_META_OUTPUT,
		.buf_type = V4L2_BUF_TYPE_META_OUTPUT,
		.dynamic = 0,
		.smem_alloc = 1,
		.default_enable = 0,
		.fmts = fw_param_fmts,
		.num_fmts = 1,
		.default_fmt_idx = 0,
		.ops = &mtk_dip_v4l2_meta_out_ioctl_ops,
		.dma_port = 0xf,
		.description = "Tuning data for image enhancement",
	},
	{
		.id = MTK_DIP_VIDEO_NODE_ID_VIPI_OUT,
		.name = "Vipi Input",
		.cap = V4L2_CAP_VIDEO_OUTPUT_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE,
		.dynamic = 1,
		.smem_alloc = 0,
		.default_enable = 0,
		.fmts = img3_fmts,
		.num_fmts = ARRAY_SIZE(img3_fmts),
		.default_fmt_idx = 1,
		.default_width = MTK_DIP_CAPTURE_MAX_WIDTH,
		.default_height = MTK_DIP_CAPTURE_MAX_HEIGHT,
		.ops = &mtk_dip_v4l2_video_out_ioctl_ops,
		.dma_port = 1,
		.description = "Vipi image source",
	},
	{
		.id = MTK_DIP_VIDEO_NODE_ID_LCEI_OUT,
		.name = "LCEI Input",
		.cap = V4L2_CAP_VIDEO_OUTPUT_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE,
		.dynamic = 1,
		.smem_alloc = 0,
		.default_enable = 0,
		.fmts = lcei_fmts,
		.num_fmts = ARRAY_SIZE(lcei_fmts),
		.default_fmt_idx = 1,
		.default_width = MTK_DIP_CAPTURE_MAX_WIDTH,
		.default_height = MTK_DIP_CAPTURE_MAX_HEIGHT,
		.ops = &mtk_dip_v4l2_video_out_ioctl_ops,
		.dma_port = 2,
		.description = "Vipi image source",
	},
};

static struct mtk_dip_video_device_desc
	capture_queues_setting[MTK_DIP_VIDEO_NODE_ID_CAPTURE_TOTAL_NUM] = {
	{
		.id = MTK_DIP_VIDEO_NODE_ID_MDP0_CAPTURE,
		.name = "MDP0",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.dynamic = 1,
		.smem_alloc = 0,
		.fmts = mdp_fmts,
		.num_fmts = ARRAY_SIZE(mdp_fmts),
		.default_fmt_idx = 1,
		.default_width = MTK_DIP_OUTPUT_MAX_WIDTH,
		.default_height = MTK_DIP_OUTPUT_MAX_HEIGHT,
		.ops = &mtk_dip_v4l2_video_cap_ioctl_ops,
		.dma_port = 0,
		.description = "Output quality enhanced image",
	},
	{
		.id = MTK_DIP_VIDEO_NODE_ID_MDP1_CAPTURE,
		.name = "MDP1",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.dynamic = 1,
		.smem_alloc = 0,
		.fmts = mdp_fmts,
		.num_fmts = ARRAY_SIZE(mdp_fmts),
		.default_fmt_idx = 1,
		.default_width = MTK_DIP_OUTPUT_MAX_WIDTH,
		.default_height = MTK_DIP_OUTPUT_MAX_HEIGHT,
		.ops = &mtk_dip_v4l2_video_cap_ioctl_ops,
		.dma_port = 0,
		.description = "Output quality enhanced image",
	},
	{
		.id = MTK_DIP_VIDEO_NODE_ID_IMG2_CAPTURE,
		.name = "IMG2",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.dynamic = 1,
		.smem_alloc = 0,
		.fmts = img2_fmts,
		.num_fmts = ARRAY_SIZE(img2_fmts),
		.default_fmt_idx = 0,
		.default_width = MTK_DIP_OUTPUT_MAX_WIDTH,
		.default_height = MTK_DIP_OUTPUT_MAX_HEIGHT,
		.ops = &mtk_dip_v4l2_video_cap_ioctl_ops,
		.dma_port = 1,
		.description = "Output quality enhanced image",
	},
	{
		.id = MTK_DIP_VIDEO_NODE_ID_IMG3_CAPTURE,
		.name = "IMG3",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.dynamic = 1,
		.smem_alloc = 0,
		.fmts = img3_fmts,
		.num_fmts = ARRAY_SIZE(img3_fmts),
		.default_fmt_idx = 1,
		.default_width = MTK_DIP_OUTPUT_MAX_WIDTH,
		.default_height = MTK_DIP_OUTPUT_MAX_HEIGHT,
		.ops = &mtk_dip_v4l2_video_cap_ioctl_ops,
		.dma_port = 2,
		.description = "Output quality enhanced image",

	},
};

static struct mtk_dip_pipe_desc
	pipe_settings[MTK_DIP_PIPE_ID_TOTAL_NUM] = {
	{
		.name = MTK_DIP_DEV_DIP_PREVIEW_NAME,
		.id = MTK_DIP_PIPE_ID_PREVIEW,
		.master = MTK_DIP_VIDEO_NODE_ID_NO_MASTER,
		.output_queue_descs = output_queues_setting,
		.total_output_queues = MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM,
		.capture_queue_descs = capture_queues_setting,
		.total_capture_queues = MTK_DIP_VIDEO_NODE_ID_CAPTURE_TOTAL_NUM,
	},
	{
		.name = MTK_DIP_DEV_DIP_CAPTURE_NAME,
		.id = MTK_DIP_PIPE_ID_CAPTURE,
		.master = MTK_DIP_VIDEO_NODE_ID_NO_MASTER,
		.output_queue_descs = output_queues_setting,
		.total_output_queues = MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM,
		.capture_queue_descs = capture_queues_setting,
		.total_capture_queues = MTK_DIP_VIDEO_NODE_ID_CAPTURE_TOTAL_NUM,
	},
	{
		.name = MTK_DIP_DEV_DIP_REPROCESS_NAME,
		.id = MTK_DIP_PIPE_ID_REPROCESS,
		.master = MTK_DIP_VIDEO_NODE_ID_NO_MASTER,
		.output_queue_descs = reprocess_output_queues_setting,
		.total_output_queues = MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM,
		.capture_queue_descs = capture_queues_setting,
		.total_capture_queues = MTK_DIP_VIDEO_NODE_ID_CAPTURE_TOTAL_NUM,
	},
};

int mtk_dip_dev_v4l2_init(struct mtk_dip_dev *dip_dev)
{
	struct media_device *media_dev;
	struct v4l2_device *v4l2_dev;
	struct mtk_dip_smem_dev *smem_alloc_dev = &dip_dev->smem_alloc_dev;
	int i;
	int ret = 0;

	media_dev = &dip_dev->mdev;
	v4l2_dev = &dip_dev->v4l2_dev;

	ret = mtk_dip_dev_media_register(&dip_dev->pdev->dev,
					 media_dev,
					 MTK_DIP_DEV_DIP_MEDIA_MODEL_NAME);

	ret = mtk_dip_dev_v4l2_register(&dip_dev->pdev->dev,
					media_dev,
					v4l2_dev);

	ret = mtk_dip_smem_alloc_dev_init(smem_alloc_dev, &dip_dev->pdev->dev);

	for (i = 0; i < MTK_DIP_PIPE_ID_TOTAL_NUM; i++) {
		ret = mtk_dip_pipe_init(&dip_dev->dip_pipe[i], dip_dev,
					&pipe_settings[i],
					media_dev, v4l2_dev, smem_alloc_dev);
		if (ret) {
			dev_err(&dip_dev->pdev->dev,
				"%s: Pipe id(%d) init failed(%d)\n",
				dip_dev->dip_pipe[i].desc->name,
				i, ret);
			return ret;
		}
	}

	return 0;
}

void mtk_dip_dev_v4l2_release(struct mtk_dip_dev *dip_dev)
{
	int i = 0;

	if (dip_dev)
		for (i = 0; i < MTK_DIP_PIPE_ID_TOTAL_NUM; i++)
			mtk_dip_pipe_release(&dip_dev->dip_pipe[i]);

	mtk_dip_smem_alloc_dev_release(&dip_dev->smem_alloc_dev);
}

