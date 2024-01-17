// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 *
 * Author: Frederic Chen <frederic.chen@mediatek.com>
 *
 */

#include "mtk_imgsys-vnode_id.h"
#include <linux/dma-buf.h>
#include <linux/dma-direction.h>
#include <linux/dma-mapping.h>
#include <linux/platform_device.h>
#include <linux/hashtable.h>
#include <media/videobuf2-dma-contig.h>
#include <media/v4l2-event.h>
#include <dma-iommu.h>
#include "mtk_imgsys-dev.h"
#include "mtk_header_desc.h"

unsigned int nodes_num;

int mtk_imgsys_pipe_init(struct mtk_imgsys_dev *imgsys_dev,
			 struct mtk_imgsys_pipe *pipe,
			 const struct mtk_imgsys_pipe_desc *setting)
{
	int ret;
	u32 i;
	size_t nodes_size;

	pipe->imgsys_dev = imgsys_dev;
	pipe->desc = setting;
	pipe->nodes_enabled = 0ULL;
	pipe->nodes_streaming = 0ULL;

	atomic_set(&pipe->pipe_job_sequence, 0);
	INIT_LIST_HEAD(&pipe->pipe_job_running_list);
	INIT_LIST_HEAD(&pipe->pipe_job_pending_list);

	spin_lock_init(&pipe->pending_job_lock);
	spin_lock_init(&pipe->running_job_lock);
	mutex_init(&pipe->lock);

	nodes_num = pipe->desc->total_queues;
	nodes_size = sizeof(*pipe->nodes) * nodes_num;
	pipe->nodes = devm_kzalloc(imgsys_dev->dev, nodes_size, GFP_KERNEL);
	if (!pipe->nodes)
		return -ENOMEM;

	for (i = 0; i < nodes_num; i++) {
		pipe->nodes[i].desc = &pipe->desc->queue_descs[i];
		pipe->nodes[i].flags = pipe->nodes[i].desc->flags;
		spin_lock_init(&pipe->nodes[i].buf_list_lock);
		INIT_LIST_HEAD(&pipe->nodes[i].buf_list);

		pipe->nodes[i].crop.left = 0;
		pipe->nodes[i].crop.top = 0;
		pipe->nodes[i].crop.width =
			pipe->nodes[i].desc->frmsizeenum->stepwise.max_width;
		pipe->nodes[i].crop.height =
			pipe->nodes[i].desc->frmsizeenum->stepwise.max_height;
		pipe->nodes[i].compose.left = 0;
		pipe->nodes[i].compose.top = 0;
		pipe->nodes[i].compose.width =
			pipe->nodes[i].desc->frmsizeenum->stepwise.max_width;
		pipe->nodes[i].compose.height =
			pipe->nodes[i].desc->frmsizeenum->stepwise.max_height;
	}

	ret = mtk_imgsys_pipe_v4l2_register(pipe, &imgsys_dev->mdev,
					    &imgsys_dev->v4l2_dev);
	if (ret) {
		dev_info(pipe->imgsys_dev->dev,
			 "%s: failed(%d) to create V4L2 devices\n",
			 pipe->desc->name, ret);

		goto err_destroy_pipe_lock;
	}

	return 0;

err_destroy_pipe_lock:
	mutex_destroy(&pipe->lock);

	return ret;
}

int mtk_imgsys_pipe_release(struct mtk_imgsys_pipe *pipe)
{
	mtk_imgsys_pipe_v4l2_unregister(pipe);
	mutex_destroy(&pipe->lock);

	return 0;
}

int mtk_imgsys_pipe_next_job_id(struct mtk_imgsys_pipe *pipe)
{
	int global_job_id = atomic_inc_return(&pipe->pipe_job_sequence);

	return (global_job_id & 0x0000FFFF) | (pipe->desc->id << 16);
}

struct mtk_imgsys_request *
mtk_imgsys_pipe_get_running_job(struct mtk_imgsys_pipe *pipe, int id)
{
	struct mtk_imgsys_request *req;
	unsigned long flag;

	spin_lock_irqsave(&pipe->running_job_lock, flag);
	list_for_each_entry(req,
			    &pipe->pipe_job_running_list, list) {
		if (req->id == id) {
			spin_unlock_irqrestore(&pipe->running_job_lock, flag);
			return req;
		}
	}
	spin_unlock_irqrestore(&pipe->running_job_lock, flag);

	return NULL;
}

void mtk_imgsys_pipe_remove_job(struct mtk_imgsys_request *req)
{
	unsigned long flag;
	struct list_head *entry;
#ifdef JOB_RUN
	struct list_head *prev, *next;
#endif

	entry = &req->list;
#ifdef JOB_RUN
	prev = entry->prev;
	next = entry->next;
#endif

	spin_lock_irqsave(&req->imgsys_pipe->running_job_lock, flag);
#ifdef JOB_RUN
	if (req->list.next == LIST_POISON1 ||
	    req->list.prev == LIST_POISON2) {
		dev_info(req->imgsys_pipe->imgsys_dev->dev, "%s: req-fd %d already deleted, prev(0x%lx), next(0x%lx, entry(0x%lx))",
			 __func__, req->request_fd, req->list.prev, req->list.next, entry);
		spin_unlock_irqrestore(&req->imgsys_pipe->running_job_lock, flag);
		return;
	}

	if (prev->next != entry || next->prev != entry) {
		dev_info(req->imgsys_pipe->imgsys_dev->dev, "%s: req-fd %d not in list, prev->next(0x%lx), next->prev(0x%lx), entry(0x%lx)",
			 __func__, req->request_fd, prev->next, next->prev, entry);
		spin_unlock_irqrestore(&req->imgsys_pipe->running_job_lock, flag);
		return;
	}

	list_del(&req->list);
#endif
	req->imgsys_pipe->num_jobs--;
	spin_unlock_irqrestore(&req->imgsys_pipe->running_job_lock, flag);

	dev_dbg(req->imgsys_pipe->imgsys_dev->dev,
		"%s:%s:req->id(%d),num of running jobs(%d) entry(%p)\n", __func__,
		req->imgsys_pipe->desc->name, req->id,
		req->imgsys_pipe->num_jobs, entry);
}

void mtk_imgsys_pipe_debug_job(struct mtk_imgsys_pipe *pipe,
			       struct mtk_imgsys_request *req)
{
	int i;

	dev_dbg(pipe->imgsys_dev->dev, "%s:%s: pipe-job(%p),id(%d)\n",
		__func__, pipe->desc->name, req, req->id);

	for (i = 0; i < pipe->desc->total_queues ; i++) {
		if (req->buf_map[i])
			dev_dbg(pipe->imgsys_dev->dev, "%s:%s:buf(%p)\n",
				pipe->desc->name, pipe->nodes[i].desc->name,
				req->buf_map[i]);
	}
}

void mtk_imgsys_pipe_job_finish(struct mtk_imgsys_request *req,
				enum vb2_buffer_state vbf_state)
{
	struct mtk_imgsys_pipe *pipe = req->imgsys_pipe;
	struct mtk_imgsys_dev_buffer *ctrl_meta_buf;
	int req_id = req->id;
	unsigned int vb2_buffer_index;
	int i;

	if (req->req.state != MEDIA_REQUEST_STATE_QUEUED) {
		dev_info(pipe->imgsys_dev->dev, "%s: req %d 0x%lx flushed in state(%d)", __func__,
			 req->request_fd, (unsigned long)&req->req, req->req.state);
		goto done;
	}

	ctrl_meta_buf = req->buf_map[MTK_IMGSYS_VIDEO_NODE_ID_CTRLMETA_OUT];
	if (!ctrl_meta_buf)
		return;

	for (i = 0; i < pipe->desc->total_queues; i++) {
		struct mtk_imgsys_dev_buffer *dev_buf = req->buf_map[i];
		struct mtk_imgsys_video_device *node;

		if (!dev_buf)
			continue;

		if (dev_buf != ctrl_meta_buf)
			dev_buf->vbb.vb2_buf.timestamp =
				ctrl_meta_buf->vbb.vb2_buf.timestamp;

		vb2_buffer_index = dev_buf->vbb.vb2_buf.index;
		node = mtk_imgsys_vbq_to_node(dev_buf->vbb.vb2_buf.vb2_queue);

		spin_lock(&node->buf_list_lock);
		list_del(&dev_buf->list);
		spin_unlock(&node->buf_list_lock);

		/*  vb2_buf is changed after below function  */
		vb2_buffer_done(&dev_buf->vbb.vb2_buf, vbf_state);

		dev_dbg(pipe->imgsys_dev->dev,
			"%s:%s:%s: return buf, idx(%d), state(%d)\n",
			__func__, pipe->desc->name, node->desc->name,
			vb2_buffer_index, vbf_state);
	}
done:
	dev_dbg(pipe->imgsys_dev->dev,
		"%s:%s: finished job id(%d), vbf_state(%d)\n",
		__func__, pipe->desc->name, req_id, vbf_state);
}

static unsigned int mtk_imgsys_get_stride(struct v4l2_pix_format_mplane *fmt)
{
	switch (fmt->pixelformat) {
	case V4L2_PIX_FMT_GREY:
		return ALIGN(fmt->width, 64);
	case V4L2_PIX_FMT_NV12:
	case V4L2_PIX_FMT_NV21:
		return ALIGN(fmt->width, 2);
	case V4L2_PIX_FMT_YUV_2P012P:
		return DIV_ROUND_UP(fmt->width, 64) * 96;
	case V4L2_PIX_FMT_YUV_2P010P:
	case V4L2_PIX_FMT_MTISP_SGBRG10:
		return DIV_ROUND_UP(fmt->width, 64) * 80;
	case V4L2_PIX_FMT_MTISP_Y32:
		return fmt->width * 4;
	case V4L2_PIX_FMT_MTISP_Y16:
		return fmt->width * 2;
	case V4L2_PIX_FMT_MTISP_Y8:
		return fmt->width;
	case V4L2_PIX_FMT_WARP2P:
		return 1168;
	default:
		return 0;
	}
}

void mtk_imgsys_pipe_try_fmt(struct mtk_imgsys_pipe *pipe,
			     struct mtk_imgsys_video_device *node,
			     struct v4l2_format *fmt,
			     const struct v4l2_format *ufmt,
			     const struct mtk_imgsys_dev_format *dfmt)
{
	int i;

	fmt->type = ufmt->type;
	fmt->fmt.pix_mp.width =
		clamp_val(ufmt->fmt.pix_mp.width,
			  node->desc->frmsizeenum->stepwise.min_width,
			  node->desc->frmsizeenum->stepwise.max_width);
	fmt->fmt.pix_mp.height =
		clamp_val(ufmt->fmt.pix_mp.height,
			  node->desc->frmsizeenum->stepwise.min_height,
			  node->desc->frmsizeenum->stepwise.max_height);
	fmt->fmt.pix_mp.quantization = ufmt->fmt.pix_mp.quantization;
	fmt->fmt.pix_mp.colorspace = ufmt->fmt.pix_mp.colorspace;
	fmt->fmt.pix_mp.field = V4L2_FIELD_NONE;

	fmt->fmt.pix_mp.pixelformat = dfmt->format;
	fmt->fmt.pix_mp.num_planes = dfmt->num_planes;
	fmt->fmt.pix_mp.ycbcr_enc = V4L2_YCBCR_ENC_DEFAULT;
	fmt->fmt.pix_mp.field = V4L2_FIELD_NONE;

	for (i = 0; i < fmt->fmt.pix_mp.num_planes; ++i) {
		struct v4l2_plane_pix_format *pfmt =
			&fmt->fmt.pix_mp.plane_fmt[i];

		if (dfmt->buffer_size) {
			pfmt->sizeimage = dfmt->buffer_size;
		} else {
			pfmt->bytesperline =
				mtk_imgsys_get_stride(&fmt->fmt.pix_mp);
			/* TODO: Remove this after we are able to calculate all sizes correctly. */
			if (pfmt->bytesperline != ufmt->fmt.pix_mp.plane_fmt[i].bytesperline &&
			    ufmt->fmt.pix_mp.plane_fmt[i].bytesperline > 0) {
				dev_dbg(pipe->imgsys_dev->dev,
					"%s size mismatch %d plane %d %d*%d %d %d\n",
					node->desc->name, ufmt->fmt.pix_mp.pixelformat,
					i, fmt->fmt.pix_mp.width, fmt->fmt.pix_mp.height,
					pfmt->bytesperline,
					ufmt->fmt.pix_mp.plane_fmt[0].bytesperline);
				pfmt->bytesperline = ufmt->fmt.pix_mp.plane_fmt[i].bytesperline;
			}
			pfmt->sizeimage =
				pfmt->bytesperline * fmt->fmt.pix_mp.height;
		}
	}
}

static void set_meta_fmt(struct mtk_imgsys_pipe *pipe,
			 struct v4l2_meta_format *fmt,
			 const struct mtk_imgsys_dev_format *dev_fmt)
{
	fmt->dataformat = dev_fmt->format;
	fmt->buffersize = dev_fmt->buffer_size;
}

void mtk_imgsys_pipe_load_default_fmt(struct mtk_imgsys_pipe *pipe,
				      struct mtk_imgsys_video_device *node,
				      struct v4l2_format *fmt)
{
	fmt->type = node->desc->buf_type;
	if (mtk_imgsys_buf_is_meta(node->desc->buf_type)) {
		set_meta_fmt(pipe, &fmt->fmt.meta,
			     &node->desc->fmts[0]);
	} else {
		fmt->fmt.pix_mp.width = node->desc->default_width;
		fmt->fmt.pix_mp.height = node->desc->default_height;
		mtk_imgsys_pipe_try_fmt(pipe, node, fmt, fmt,
					&node->desc->fmts[0]);
	}
}

const struct mtk_imgsys_dev_format*
mtk_imgsys_pipe_find_fmt(struct mtk_imgsys_pipe *pipe,
			 struct mtk_imgsys_video_device *node,
			 u32 format)
{
	int i;

	for (i = 0; i < node->desc->num_fmts; i++) {
		if (node->desc->fmts[i].format == format)
			return &node->desc->fmts[i];
	}

	return NULL;
}

void mtk_imgsys_pipe_try_enqueue(struct mtk_imgsys_pipe *pipe)
{
	struct mtk_imgsys_request *req = NULL;
	unsigned long flag;

	if (!pipe->streaming)
		return;

	spin_lock_irqsave(&pipe->pending_job_lock, flag);
	if (list_empty(&pipe->pipe_job_pending_list)) {
		spin_unlock_irqrestore(&pipe->pending_job_lock, flag);
		return;
	}

	req = list_first_entry(&pipe->pipe_job_pending_list, struct mtk_imgsys_request, list);
	list_del(&req->list);
	pipe->num_pending_jobs--;
	spin_unlock_irqrestore(&pipe->pending_job_lock, flag);

	spin_lock_irqsave(&pipe->running_job_lock, flag);
#ifdef JOB_RUN
	list_add_tail(&req->list,
		      &pipe->pipe_job_running_list);
#endif
	pipe->num_jobs++;
	spin_unlock_irqrestore(&pipe->running_job_lock, flag);

	mtk_imgsys_hw_enqueue(pipe->imgsys_dev, req);
	dev_dbg(pipe->imgsys_dev->dev,
		"%s:%s: pending jobs(%d), running jobs(%d)\n",
		__func__, pipe->desc->name, pipe->num_pending_jobs,
		pipe->num_jobs);
}
