// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 Mediatek Corporation.
 * Copyright (c) 2017 Intel Corporation.
 *
 * MTK_CAM-v4l2-util is highly based on Intel IPU3 ImgU driver.
 *
 */

#include <linux/module.h>
#include <linux/pm_runtime.h>
#include <linux/videodev2.h>
#include <media/v4l2-ioctl.h>
#include <media/videobuf2-dma-contig.h>
#include <media/v4l2-subdev.h>
#include <media/v4l2-event.h>
#include <media/v4l2-fwnode.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_graph.h>
#include <media/v4l2-common.h>
#include <media/media-entity.h>
#include <media/v4l2-async.h>

#include "mtk_cam.h"
#include "mtk_cam-ctrl.h"
#include "mtk_cam-dev.h"
#include "mtk_cam-smem.h"
#include "mtk_cam-v4l2-util.h"

#define MTK_CAM_SENINF_PAD_SRC			4
#define MTK_CAM_P1_HUB_PAD_SINK			MTK_CAM_DEV_NODES

static int mtk_cam_subdev_open(struct v4l2_subdev *sd,
			       struct v4l2_subdev_fh *fh)
{
	struct mtk_cam_dev *cam_dev = mtk_cam_subdev_to_dev(sd);

	cam_dev->request_fd = -1;
	cam_dev->request_count = 0;

	return mtk_isp_open(&cam_dev->pdev->dev);
}

static int mtk_cam_subdev_close(struct v4l2_subdev *sd,
				struct v4l2_subdev_fh *fh)
{
	struct mtk_cam_dev *cam_dev = mtk_cam_subdev_to_dev(sd);

	return mtk_isp_release(&cam_dev->pdev->dev);
}

static int mtk_cam_v4l2_get_active_sensor(struct mtk_cam_dev *cam_dev)
{
	struct media_device *mdev = cam_dev->seninf->entity.graph_obj.mdev;
	struct media_entity *entity;
	struct device *dev = &cam_dev->pdev->dev;

	cam_dev->sensor = NULL;
	media_device_for_each_entity(entity, mdev) {
		dev_dbg(dev, "media entity: %s:0x%x\n",
			entity->name, entity->function);
		if (entity->function == MEDIA_ENT_F_CAM_SENSOR &&
		    entity->stream_count > 0) {
			cam_dev->sensor = media_entity_to_v4l2_subdev(entity);
			dev_dbg(dev, "Sensor found: %s\n", entity->name);
			break;
		}
	}

	if (!cam_dev->sensor) {
		dev_err(dev, "Sensor is not connected\n");
		return -EINVAL;
	}

	return 0;
}

static int mtk_cam_cio_stream_on(struct mtk_cam_dev *cam_dev)
{
	struct device *dev = &cam_dev->pdev->dev;
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	int ret;

	/* Align vb2_core_streamon design */
	if (cam_dev->streaming) {
		dev_warn(dev, "already streaming\n", dev);
		return 0;
	}

	if (!cam_dev->seninf) {
		dev_err(dev, "no seninf connected:%d\n", ret);
		return -EPERM;
	}

	/* Get active sensor from graph topology */
	ret = mtk_cam_v4l2_get_active_sensor(cam_dev);
	if (ret)
		return -EPERM;

	ret = mtk_isp_config(dev);
	if (ret)
		return -EPERM;

	/* Seninf must stream on first */
	dev_dbg(dev, "streamed on: %s\n", cam_dev->seninf->entity.name);
	ret = v4l2_subdev_call(cam_dev->seninf, video, s_stream, 1);
	if (ret) {
		dev_err(dev, "%s stream on failed:%d\n",
			cam_dev->seninf->entity.name, ret);
		return -EPERM;
	}

	dev_dbg(dev, "streamed on: %s\n", cam_dev->sensor->entity.name);
	ret = v4l2_subdev_call(cam_dev->sensor, video, s_stream, 1);
	if (ret) {
		dev_err(dev, "%s stream on failed:%d\n",
			cam_dev->sensor->entity.name, ret);
		goto fail_sensor_on;
	}

	cam_dev->streaming = true;
	mtk_cam_dev_queue_req_buffers(cam_dev);
	isp_composer_stream(isp_ctx, 1);
	dev_dbg(dev, "streamed on Pass 1\n");

	return 0;

fail_sensor_on:
	v4l2_subdev_call(cam_dev->seninf, video, s_stream, 0);
	return -EPERM;
}

static int mtk_cam_cio_stream_off(struct mtk_cam_dev *cam_dev)
{
	struct device *dev = &cam_dev->pdev->dev;
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	int ret;

	if (!cam_dev->streaming) {
		dev_warn(dev, "already stream off");
		return 0;
	}

	dev_dbg(dev, "stream off: %s\n", cam_dev->sensor->entity.name);
	ret = v4l2_subdev_call(cam_dev->sensor, video, s_stream, 0);
	if (ret) {
		dev_err(dev, "%s stream off failed:%d\n",
			cam_dev->sensor->entity.name, ret);
		return -EPERM;
	}

	dev_dbg(dev, "stream off: %s\n", cam_dev->seninf->entity.name);
	ret = v4l2_subdev_call(cam_dev->seninf, video, s_stream, 0);
	if (ret) {
		dev_err(dev, "%s stream off failed:%d\n",
			cam_dev->seninf->entity.name, ret);
		goto fail_sensor_off;
	}

	isp_composer_stream(isp_ctx, 0);
	cam_dev->streaming = false;
	dev_dbg(dev, "streamed off Pass 1\n");

	return 0;

fail_sensor_off:
	v4l2_subdev_call(cam_dev->seninf, video, s_stream, 1);
	return -EPERM;
}

static int mtk_cam_subdev_s_stream(struct v4l2_subdev *sd,
				   int enable)
{
	struct mtk_cam_dev *cam_dev = mtk_cam_subdev_to_dev(sd);

	if (enable)
		return mtk_cam_cio_stream_on(cam_dev);
	else
		return mtk_cam_cio_stream_off(cam_dev);
}

static int mtk_cam_subdev_subscribe_event(struct v4l2_subdev *subdev,
					  struct v4l2_fh *fh,
					  struct v4l2_event_subscription *sub)
{
	switch (sub->type) {
	case V4L2_EVENT_FRAME_SYNC:
		return v4l2_event_subscribe(fh, sub, 0, NULL);
	default:
		return -EINVAL;
	}
}

static int mtk_cam_link_setup(struct media_entity *entity,
			      const struct media_pad *local,
	const struct media_pad *remote, u32 flags)
{
	struct mtk_cam_dev *cam_dev =
		container_of(entity, struct mtk_cam_dev, subdev.entity);
	u32 pad = local->index;

	dev_dbg(&cam_dev->pdev->dev, "link setup: %d -> %d\n",
		pad, remote->index);

	if (pad < cam_dev->dev_node_num)
		cam_dev->mem2mem2_nodes[pad].enabled =
			!!(flags & MEDIA_LNK_FL_ENABLED);

	return 0;
}

static void mtk_cam_vb2_buf_queue(struct vb2_buffer *vb)
{
	struct mtk_cam_dev *mtk_cam_dev = vb2_get_drv_priv(vb->vb2_queue);
	struct mtk_cam_video_device *node = mtk_cam_vbq_to_vdev(vb->vb2_queue);
	struct device *dev = &mtk_cam_dev->pdev->dev;
	struct mtk_cam_dev_buffer *buf;
	struct vb2_v4l2_buffer *v4l2_buf;

	buf = mtk_cam_vb2_buf_to_dev_buf(vb);
	v4l2_buf = to_vb2_v4l2_buffer(vb);

	dev_dbg(dev, "%s: node:%d fd:%d idx:%d\n",
		__func__,
		node->id,
		v4l2_buf->request_fd,
		v4l2_buf->vb2_buf.index);

	if (v4l2_buf->request_fd < 0) {
		mtk_isp_enqueue(dev, node->desc.dma_port, buf);
		return;
	}

	if (mtk_cam_dev->request_fd != v4l2_buf->request_fd) {
		mtk_cam_dev->request_fd = v4l2_buf->request_fd;
		mtk_cam_dev->request_count =
			vb->req_obj.req->num_incomplete_objects;
		dev_dbg(dev, "init  mtk_cam_dev_buf, fd(%d) count(%d)\n",
			v4l2_buf->request_fd,
			vb->req_obj.req->num_incomplete_objects);
	}

	/* Added the buffer into the tracking list */
	spin_lock(&node->slock);
	list_add_tail(&buf->list, &node->pending_list);
	spin_unlock(&node->slock);

	mtk_cam_dev->request_count--;

	if (!mtk_cam_dev->request_count) {
		mtk_cam_dev->request_fd = -1;
		mtk_cam_dev_queue_req_buffers(mtk_cam_dev);
	}
}

static int mtk_cam_vb2_buf_init(struct vb2_buffer *vb)
{
	struct mtk_cam_dev *cam_dev = vb2_get_drv_priv(vb->vb2_queue);
	struct device *smem_dev = cam_dev->smem_dev;
	struct mtk_cam_video_device *node = mtk_cam_vbq_to_vdev(vb->vb2_queue);
	struct mtk_cam_dev_buffer *buf;

	buf = mtk_cam_vb2_buf_to_dev_buf(vb);
	buf->daddr = vb2_dma_contig_plane_dma_addr(&buf->vbb.vb2_buf, 0);
	buf->scp_addr = 0;

	/* scp address is only valid for meta input buffer */
	if (node->desc.smem_alloc)
		buf->scp_addr = mtk_cam_smem_iova_to_scp_addr(smem_dev,
							      buf->daddr);

	return 0;
}

static int mtk_cam_vb2_queue_setup(struct vb2_queue *vq,
				   unsigned int *num_buffers,
				   unsigned int *num_planes,
				   unsigned int sizes[],
				   struct device *alloc_devs[])
{
	struct mtk_cam_video_device *node = mtk_cam_vbq_to_vdev(vq);
	unsigned int max_buffer_count = node->desc.max_buf_count;
	const struct v4l2_format *fmt = &node->vdev_fmt;
	unsigned int size;

	/* Check the limitation of buffer size */
	if (max_buffer_count > 0)
		*num_buffers = clamp_val(*num_buffers, 1, max_buffer_count);

	vq->dma_attrs |= DMA_ATTR_NON_CONSISTENT;

	if (vq->type == V4L2_BUF_TYPE_META_OUTPUT ||
	    vq->type == V4L2_BUF_TYPE_META_CAPTURE)
		size = fmt->fmt.meta.buffersize;
	else
		size = fmt->fmt.pix_mp.plane_fmt[0].sizeimage;

	/* Validate initialized num_planes & size[0] */
	if (!*num_planes) {
		*num_planes = 1;
		sizes[0] = size;
	}

	/* Initialize buffer queue & locks */
	INIT_LIST_HEAD(&node->pending_list);
	mutex_init(&node->lock);
	spin_lock_init(&node->slock);

	return 0;
}

static bool
mtk_cam_all_nodes_streaming(struct mtk_cam_dev *cam_dev,
			    struct mtk_cam_video_device *except)
{
	unsigned int i;

	for (i = 0; i < cam_dev->dev_node_num; i++) {
		struct mtk_cam_video_device *node = &cam_dev->mem2mem2_nodes[i];

		if (node == except)
			continue;
		if (node->enabled && !vb2_start_streaming_called(&node->vbq))
			return false;
	}

	return true;
}

static void mtk_cam_return_all_buffers(struct mtk_cam_dev *cam_dev,
				       struct mtk_cam_video_device *node,
				       enum vb2_buffer_state state)
{
	struct mtk_cam_dev_buffer *b, *b0;
	unsigned int i;

	dev_dbg(&cam_dev->pdev->dev, "%s: node:%s", __func__, node->vdev.name);

	/* Return all buffers */
	spin_lock(&node->slock);
	list_for_each_entry_safe(b, b0, &node->pending_list, list) {
		list_del(&b->list);
	}
	spin_unlock(&node->slock);

	for (i = 0; i < node->vbq.num_buffers; ++i)
		if (node->vbq.bufs[i]->state == VB2_BUF_STATE_ACTIVE)
			vb2_buffer_done(node->vbq.bufs[i], state);
}

static int mtk_cam_vb2_start_streaming(struct vb2_queue *vq,
				       unsigned int count)
{
	struct mtk_cam_dev *cam_dev = vb2_get_drv_priv(vq);
	struct mtk_cam_video_device *node = mtk_cam_vbq_to_vdev(vq);
	int ret;

	if (!node->enabled) {
		dev_err(&cam_dev->pdev->dev, "Node:%d is not enable\n",
			node->id);
		ret = -ENOLINK;
		goto fail_return_bufs;
	}

	if (!mtk_cam_all_nodes_streaming(cam_dev, node))
		return 0;

	ret = media_pipeline_start(&node->vdev.entity, &cam_dev->pipeline);
	if (ret < 0) {
		dev_err(&cam_dev->pdev->dev, "Node:%d %s failed\n",
			node->id, __func__);
		goto fail_return_bufs;
	}

	/* Start streaming of the whole pipeline now */
	ret = v4l2_subdev_call(&cam_dev->subdev, video, s_stream, 1);
	if (ret < 0) {
		dev_err(&cam_dev->pdev->dev, "Node:%d s_stream failed\n",
			node->id);
		goto fail_stop_pipeline;
	}
	return 0;

fail_stop_pipeline:
	media_pipeline_stop(&node->vdev.entity);
fail_return_bufs:
	mtk_cam_return_all_buffers(cam_dev, node, VB2_BUF_STATE_QUEUED);
	return ret;
}

static void mtk_cam_vb2_stop_streaming(struct vb2_queue *vq)
{
	struct mtk_cam_dev *cam_dev = vb2_get_drv_priv(vq);
	struct mtk_cam_video_device *node = mtk_cam_vbq_to_vdev(vq);

	/* Was this the first node with streaming disabled? */
	if (mtk_cam_all_nodes_streaming(cam_dev, node)) {
		/* Yes, really stop streaming now */
		if (v4l2_subdev_call(&cam_dev->subdev, video, s_stream, 0))
			dev_err(&cam_dev->pdev->dev,
				"failed to stop streaming\n");
		media_pipeline_stop(&node->vdev.entity);
	}
	mtk_cam_return_all_buffers(cam_dev, node, VB2_BUF_STATE_ERROR);
}

int mtk_cam_videoc_querycap(struct file *file, void *fh,
			    struct v4l2_capability *cap)
{
	struct mtk_cam_dev *cam_dev = video_drvdata(file);

	strscpy(cap->driver, MTK_CAM_DEV_P1_NAME, sizeof(cap->driver));
	strscpy(cap->card, MTK_CAM_DEV_P1_NAME, sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info), "platform:%s",
		 dev_name(cam_dev->media_dev.dev));

	return 0;
}

int mtk_cam_videoc_enum_fmt(struct file *file, void *fh,
			    struct v4l2_fmtdesc *f)
{
	struct mtk_cam_video_device *node = file_to_mtk_cam_node(file);

	if (f->index >= node->desc.num_fmts)
		return -EINVAL;

	f->pixelformat = node->desc.fmts[f->index].fmt.pix_mp.pixelformat;
	f->flags = 0;

	return 0;
}

int mtk_cam_videoc_g_fmt(struct file *file, void *fh, struct v4l2_format *f)
{
	struct mtk_cam_video_device *node = file_to_mtk_cam_node(file);

	if (!node->desc.num_fmts)
		return -EINVAL;

	f->fmt = node->vdev_fmt.fmt;

	return 0;
}

int mtk_cam_videoc_try_fmt(struct file *file, void *fh,
			   struct v4l2_format *in_fmt)
{
	struct mtk_cam_dev *cam_dev = video_drvdata(file);
	struct mtk_cam_video_device *node = file_to_mtk_cam_node(file);
	const struct v4l2_format *dev_fmt;
	__u32  width, height;

	dev_dbg(&cam_dev->pdev->dev, "%s: fmt:%c%c%c%c, w*h:%u*%u\n",
		__func__,
		(in_fmt->fmt.pix_mp.pixelformat & 0xFF),
		(in_fmt->fmt.pix_mp.pixelformat >> 8) & 0xFF,
		(in_fmt->fmt.pix_mp.pixelformat >> 16) & 0xFF,
		(in_fmt->fmt.pix_mp.pixelformat >> 24) & 0xFF,
		in_fmt->fmt.pix_mp.width, in_fmt->fmt.pix_mp.height);

	width = in_fmt->fmt.pix_mp.width;
	height = in_fmt->fmt.pix_mp.height;

	dev_fmt = mtk_cam_dev_find_fmt(&node->desc,
				       in_fmt->fmt.pix_mp.pixelformat);
	if (dev_fmt) {
		mtk_cam_dev_fmt_set_img(&cam_dev->pdev->dev,
					&in_fmt->fmt.pix_mp,
					&dev_fmt->fmt.pix_mp,
					node->id);
	} else {
		mtk_cam_dev_load_default_fmt(&cam_dev->pdev->dev,
					     &node->desc,
					     in_fmt);
	}
	in_fmt->fmt.pix_mp.width = clamp_t(u32,
					   width,
					   CAM_MIN_WIDTH,
					   in_fmt->fmt.pix_mp.width);
	in_fmt->fmt.pix_mp.height = clamp_t(u32,
					    height,
					    CAM_MIN_HEIGHT,
					    in_fmt->fmt.pix_mp.height);
	mtk_cam_dev_cal_mplane_pix_fmt(&cam_dev->pdev->dev,
				       &in_fmt->fmt.pix_mp,
				       node->id);

	return 0;
}

int mtk_cam_videoc_s_fmt(struct file *file, void *fh, struct v4l2_format *f)
{
	struct mtk_cam_dev *cam_dev = video_drvdata(file);
	struct mtk_cam_video_device *node = file_to_mtk_cam_node(file);

	if (cam_dev->streaming)
		return -EBUSY;

	/* Get the valid format */
	mtk_cam_videoc_try_fmt(file, fh, f);

	/* Configure to video device */
	mtk_cam_dev_fmt_set_img(&cam_dev->pdev->dev,
				&node->vdev_fmt.fmt.pix_mp,
				&f->fmt.pix_mp,
				node->id);

	return 0;
}

int mtk_cam_vidioc_enum_input(struct file *file, void *fh,
			      struct v4l2_input *input)
{
	if (input->index > 0)
		return -EINVAL;

	strscpy(input->name, "camera", sizeof(input->name));
	input->type = V4L2_INPUT_TYPE_CAMERA;

	return 0;
}

int mtk_cam_vidioc_g_input(struct file *file, void *fh, unsigned int *input)
{
	*input = 0;

	return 0;
}

int mtk_cam_vidioc_s_input(struct file *file, void *fh, unsigned int input)
{
	return input == 0 ? 0 : -EINVAL;
}

int mtk_cam_enum_framesizes(struct file *filp, void *priv,
			    struct v4l2_frmsizeenum *sizes)
{
	struct mtk_cam_video_device *node = file_to_mtk_cam_node(filp);
	const struct v4l2_format *dev_fmt;

	dev_fmt = mtk_cam_dev_find_fmt(&node->desc, sizes->pixel_format);
	if (!dev_fmt || sizes->index)
		return -EINVAL;

	sizes->type = node->desc.frmsizes->type;
	sizes->stepwise.max_width = node->desc.frmsizes->stepwise.max_width;
	sizes->stepwise.min_width = node->desc.frmsizes->stepwise.min_width;
	sizes->stepwise.max_height = node->desc.frmsizes->stepwise.max_height;
	sizes->stepwise.min_height = node->desc.frmsizes->stepwise.min_height;
	sizes->stepwise.step_height = node->desc.frmsizes->stepwise.step_height;
	sizes->stepwise.step_width = node->desc.frmsizes->stepwise.step_width;

	return 0;
}

int mtk_cam_meta_enum_format(struct file *file, void *fh,
			     struct v4l2_fmtdesc *f)
{
	struct mtk_cam_video_device *node = file_to_mtk_cam_node(file);

	/* This function is used for vidioc_enum_fmt_meta_cap & out */
	if (f->index > 0 || f->type != node->vbq.type)
		return -EINVAL;

	strscpy(f->description, node->desc.description,
		sizeof(node->desc.description));
	f->pixelformat = node->vdev_fmt.fmt.meta.dataformat;
	f->flags = 0;

	return 0;
}

int mtk_cam_videoc_g_meta_fmt(struct file *file, void *fh,
			      struct v4l2_format *f)
{
	struct mtk_cam_video_device *node = file_to_mtk_cam_node(file);

	/* This function is used for vidioc_enum_fmt_meta_cap & out */
	if (f->type != node->vbq.type)
		return -EINVAL;

	f->fmt.meta.dataformat = node->vdev_fmt.fmt.meta.dataformat;
	f->fmt.meta.buffersize = node->vdev_fmt.fmt.meta.buffersize;

	return 0;
}

/* subdev internal operations */
static const struct v4l2_subdev_internal_ops mtk_cam_subdev_internal_ops = {
	.open = mtk_cam_subdev_open,
	.close = mtk_cam_subdev_close,
};

static const struct v4l2_subdev_core_ops mtk_cam_subdev_core_ops = {
	.subscribe_event = mtk_cam_subdev_subscribe_event,
	.unsubscribe_event = v4l2_event_subdev_unsubscribe,
};

static const struct v4l2_subdev_video_ops mtk_cam_subdev_video_ops = {
	.s_stream = mtk_cam_subdev_s_stream,
};

static const struct v4l2_subdev_ops mtk_cam_subdev_ops = {
	.core = &mtk_cam_subdev_core_ops,
	.video = &mtk_cam_subdev_video_ops,
};

static const struct media_entity_operations mtk_cam_media_ops = {
	.link_setup = mtk_cam_link_setup,
	.link_validate = v4l2_subdev_link_validate,
};

static void mtk_cam_vb2_buf_request_complete(struct vb2_buffer *vb)
{
	struct mtk_cam_dev *dev = vb2_get_drv_priv(vb->vb2_queue);

	v4l2_ctrl_request_complete(vb->req_obj.req,
				   dev->v4l2_dev.ctrl_handler);
}

static const struct vb2_ops mtk_cam_vb2_ops = {
	.queue_setup = mtk_cam_vb2_queue_setup,
	.wait_prepare = vb2_ops_wait_prepare,
	.wait_finish = vb2_ops_wait_finish,
	.buf_init = mtk_cam_vb2_buf_init,
	.start_streaming = mtk_cam_vb2_start_streaming,
	.stop_streaming = mtk_cam_vb2_stop_streaming,
	.buf_queue = mtk_cam_vb2_buf_queue,
	.buf_request_complete = mtk_cam_vb2_buf_request_complete,
};

static const struct v4l2_file_operations mtk_cam_v4l2_fops = {
	.unlocked_ioctl = video_ioctl2,
	.open = v4l2_fh_open,
	.release = vb2_fop_release,
	.poll = vb2_fop_poll,
	.mmap = vb2_fop_mmap,
#ifdef CONFIG_COMPAT
	.compat_ioctl32 = v4l2_compat_ioctl32,
#endif
};

static const struct media_device_ops mtk_cam_media_req_ops = {
	.req_validate = vb2_request_validate,
	.req_queue = vb2_request_queue,
};

static int mtk_cam_media_register(struct device *dev,
				  struct media_device *media_dev)
{
	media_dev->dev = dev;
	strscpy(media_dev->model, MTK_CAM_DEV_P1_NAME,
		sizeof(media_dev->model));
	snprintf(media_dev->bus_info, sizeof(media_dev->bus_info),
		 "platform:%s", dev_name(dev));
	media_dev->hw_revision = 0;
	media_device_init(media_dev);
	media_dev->ops = &mtk_cam_media_req_ops;

	return media_device_register(media_dev);
}

static int mtk_cam_video_register(struct mtk_cam_dev *cam_dev, unsigned int i)
{
	struct device *dev = &cam_dev->pdev->dev;
	struct mtk_cam_video_device *node = &cam_dev->mem2mem2_nodes[i];
	struct video_device *vdev = &node->vdev;
	struct vb2_queue *vbq = &node->vbq;
	u32 output = !cam_dev->mem2mem2_nodes[i].desc.capture;
	u32 link_flags = cam_dev->mem2mem2_nodes[i].desc.link_flags;
	int ret;

	cam_dev->subdev_pads[i].flags = output ?
		MEDIA_PAD_FL_SINK : MEDIA_PAD_FL_SOURCE;

	/* Initialize miscellaneous variables */
	mutex_init(&node->lock);
	spin_lock_init(&node->slock);
	INIT_LIST_HEAD(&node->pending_list);

	/* Initialize media entities */
	ret = media_entity_pads_init(&vdev->entity, 1, &node->vdev_pad);
	if (ret) {
		dev_err(dev, "failed initialize media pad:%d\n", ret);
		goto fail_media_pad;
	}
	node->enabled = false;
	node->id = i;
	node->vdev_pad.flags = cam_dev->subdev_pads[i].flags;
	mtk_cam_dev_load_default_fmt(&cam_dev->pdev->dev,
				     &node->desc,
				     &node->vdev_fmt);

	/* Initialize vbq */
	vbq->type = node->vdev_fmt.type;
	if (vbq->type == V4L2_BUF_TYPE_META_OUTPUT)
		vbq->io_modes = VB2_MMAP;
	else
		vbq->io_modes = VB2_MMAP | VB2_DMABUF;

	if (node->desc.smem_alloc) {
		vbq->bidirectional = 1;
		vbq->dev = cam_dev->smem_dev;
	} else {
		vbq->dev = &cam_dev->pdev->dev;
	}

	if (vbq->type == V4L2_BUF_TYPE_META_CAPTURE)
		vdev->entity.function =
			MEDIA_ENT_F_PROC_VIDEO_STATISTICS;
	vbq->ops = &mtk_cam_vb2_ops;
	vbq->mem_ops = &vb2_dma_contig_memops;
	vbq->buf_struct_size = sizeof(struct mtk_cam_dev_buffer);
	vbq->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
	vbq->min_buffers_needed = 0;	/* Can streamon w/o buffers */
	/* Put the process hub sub device in the vb2 private data */
	vbq->drv_priv = cam_dev;
	vbq->lock = &node->lock;
	vbq->supports_requests = true;

	ret = vb2_queue_init(vbq);
	if (ret) {
		dev_err(dev, "failed to init. vb2 queue:%d\n", ret);
		goto fail_vb2_queue;
	}

	/* Initialize vdev */
	snprintf(vdev->name, sizeof(vdev->name), "%s %s",
		 MTK_CAM_DEV_P1_NAME, node->desc.name);
	/* set cap/type/ioctl_ops of the video device */
	vdev->device_caps = node->desc.cap | V4L2_CAP_STREAMING;
	vdev->ioctl_ops = node->desc.ioctl_ops;
	vdev->release = video_device_release_empty;
	vdev->fops = &mtk_cam_v4l2_fops;
	vdev->lock = &node->lock;
	vdev->v4l2_dev = &cam_dev->v4l2_dev;
	vdev->queue = &node->vbq;
	vdev->vfl_dir = output ? VFL_DIR_TX : VFL_DIR_RX;
	vdev->entity.ops = NULL;
	/* Enable private control for image video devices */
	if (node->desc.image) {
		mtk_cam_ctrl_init(cam_dev, &node->ctrl_handler);
		vdev->ctrl_handler = &node->ctrl_handler;
	}
	video_set_drvdata(vdev, cam_dev);
	dev_dbg(dev, "register vdev:%d:%s\n", i, vdev->name);

	ret = video_register_device(vdev, VFL_TYPE_GRABBER, -1);
	if (ret) {
		dev_err(dev, "failed to register vde:%d\n", ret);
		goto fail_vdev;
	}

	/* Create link between video node and the subdev pad */
	if (output) {
		ret = media_create_pad_link(&vdev->entity, 0,
					    &cam_dev->subdev.entity,
					    i, link_flags);
	} else {
		ret = media_create_pad_link(&cam_dev->subdev.entity,
					    i, &vdev->entity, 0,
					    link_flags);
	}
	if (ret)
		goto fail_link;

	return 0;

fail_link:
	video_unregister_device(vdev);
fail_vdev:
	vb2_queue_release(vbq);
fail_vb2_queue:
	media_entity_cleanup(&vdev->entity);
fail_media_pad:
	mutex_destroy(&node->lock);

	return ret;
}

int mtk_cam_mem2mem2_v4l2_register(struct mtk_cam_dev *cam_dev)
{
	struct device *dev = &cam_dev->pdev->dev;
	unsigned int num_nodes = cam_dev->dev_node_num;
	/* Total pad numbers is video devices + one seninf pad */
	unsigned int num_subdev_pads = MTK_CAM_DEV_NODES + 1;
	unsigned int i;
	int ret;

	ret = mtk_cam_media_register(dev,
				     &cam_dev->media_dev);
	if (ret) {
		dev_err(dev, "failed to register media device:%d\n", ret);
		return ret;
	}
	dev_info(dev, "Register media device: %s, 0x%pK",
		 MTK_CAM_DEV_P1_NAME, cam_dev->media_dev);

	/* Set up v4l2 device */
	cam_dev->v4l2_dev.mdev = &cam_dev->media_dev;
	ret = v4l2_device_register(dev, &cam_dev->v4l2_dev);
	if (ret) {
		dev_err(dev, "failed to register V4L2 device:%d\n", ret);
		goto fail_v4l2_dev;
	}
	dev_info(dev, "Register v4l2 device: 0x%pK", cam_dev->v4l2_dev);

	/* Initialize subdev media entity */
	cam_dev->subdev_pads = devm_kcalloc(dev, num_subdev_pads,
					    sizeof(*cam_dev->subdev_pads),
					    GFP_KERNEL);
	if (!cam_dev->subdev_pads) {
		ret = -ENOMEM;
		goto fail_subdev_pads;
	}

	ret = media_entity_pads_init(&cam_dev->subdev.entity,
				     num_subdev_pads,
				     cam_dev->subdev_pads);
	if (ret) {
		dev_err(dev, "failed initialize media pads:%d:\n", ret);
		goto fail_subdev_pads;
	}

	/* Initialize all pads with MEDIA_PAD_FL_SOURCE */
	for (i = 0; i < num_subdev_pads; i++)
		cam_dev->subdev_pads[i].flags = MEDIA_PAD_FL_SOURCE;

	/* Customize the last one pad as CIO sink pad. */
	cam_dev->subdev_pads[MTK_CAM_DEV_NODES].flags = MEDIA_PAD_FL_SINK;

	/* Initialize subdev */
	v4l2_subdev_init(&cam_dev->subdev, &mtk_cam_subdev_ops);
	cam_dev->subdev.entity.function = MEDIA_ENT_F_PROC_VIDEO_STATISTICS;
	cam_dev->subdev.entity.ops = &mtk_cam_media_ops;
	cam_dev->subdev.flags = V4L2_SUBDEV_FL_HAS_DEVNODE |
				V4L2_SUBDEV_FL_HAS_EVENTS;
	snprintf(cam_dev->subdev.name, sizeof(cam_dev->subdev.name),
		 "%s", MTK_CAM_DEV_P1_NAME);
	v4l2_set_subdevdata(&cam_dev->subdev, cam_dev);
	cam_dev->subdev.internal_ops = &mtk_cam_subdev_internal_ops;

	ret = v4l2_device_register_subdev(&cam_dev->v4l2_dev, &cam_dev->subdev);
	if (ret) {
		dev_err(dev, "failed initialize subdev:%d\n", ret);
		goto fail_subdev;
	}
	dev_info(dev, "register subdev: %s\n", cam_dev->subdev.name);

	/* Create video nodes and links */
	for (i = 0; i < num_nodes; i++) {
		ret = mtk_cam_video_register(cam_dev, i);
		if (ret)
			goto fail_video_register;
	}

	vb2_dma_contig_set_max_seg_size(dev, DMA_BIT_MASK(32));

	return 0;

fail_video_register:
	i--;
	for (; i >= 0; i--) {
		video_unregister_device(&cam_dev->mem2mem2_nodes[i].vdev);
		media_entity_cleanup(&cam_dev->mem2mem2_nodes[i].vdev.entity);
		mutex_destroy(&cam_dev->mem2mem2_nodes[i].lock);
	}
fail_subdev:
	media_entity_cleanup(&cam_dev->subdev.entity);
fail_subdev_pads:
	v4l2_device_unregister(&cam_dev->v4l2_dev);
fail_v4l2_dev:
	dev_err(dev, "fail_v4l2_dev mdev: 0x%pK:%d", &cam_dev->media_dev, ret);
	media_device_unregister(&cam_dev->media_dev);
	media_device_cleanup(&cam_dev->media_dev);

	return ret;
}

int mtk_cam_v4l2_unregister(struct mtk_cam_dev *cam_dev)
{
	unsigned int i;
	struct mtk_cam_video_device *dev;

	for (i = 0; i < cam_dev->dev_node_num; i++) {
		dev = &cam_dev->mem2mem2_nodes[i];
		video_unregister_device(&dev->vdev);
		media_entity_cleanup(&dev->vdev.entity);
		mutex_destroy(&dev->lock);
		if (dev->desc.image)
			v4l2_ctrl_handler_free(&dev->ctrl_handler);
	}

	vb2_dma_contig_clear_max_seg_size(&cam_dev->pdev->dev);
	v4l2_device_unregister_subdev(&cam_dev->subdev);
	media_entity_cleanup(&cam_dev->subdev.entity);
	kfree(cam_dev->subdev_pads);
	v4l2_device_unregister(&cam_dev->v4l2_dev);
	media_device_unregister(&cam_dev->media_dev);
	media_device_cleanup(&cam_dev->media_dev);

	return 0;
}

static int mtk_cam_dev_complete(struct v4l2_async_notifier *notifier)
{
	struct mtk_cam_dev *cam_dev =
		container_of(notifier, struct mtk_cam_dev, notifier);
	struct device *dev = &cam_dev->pdev->dev;
	int ret;

	ret = media_create_pad_link(&cam_dev->seninf->entity,
				    MTK_CAM_SENINF_PAD_SRC,
				    &cam_dev->subdev.entity,
				    MTK_CAM_P1_HUB_PAD_SINK,
				    0);
	if (ret)
		dev_err(dev, "fail to create pad link %s %s err:%d\n",
			cam_dev->seninf->entity.name,
			cam_dev->subdev.entity.name,
			ret);

	dev_info(dev, "Complete the v4l2 registration\n");

	ret = v4l2_device_register_subdev_nodes(&cam_dev->v4l2_dev);
	if (ret) {
		dev_err(dev, "failed initialize subdev nodes:%d\n", ret);
		return ret;
	}

	return ret;
}

static int mtk_cam_dev_notifier_bound(struct v4l2_async_notifier *notifier,
				      struct v4l2_subdev *sd,
				      struct v4l2_async_subdev *asd)
{
	struct mtk_cam_dev *cam_dev =
		container_of(notifier, struct mtk_cam_dev, notifier);

	cam_dev->seninf = sd;
	dev_info(&cam_dev->pdev->dev, "%s is bounded\n", sd->entity.name);
	return 0;
}

static void mtk_cam_dev_notifier_unbind(struct v4l2_async_notifier *notifier,
					struct v4l2_subdev *sd,
					struct v4l2_async_subdev *asd)
{
	struct mtk_cam_dev *cam_dev =
		container_of(notifier, struct mtk_cam_dev, notifier);

	dev_dbg(&cam_dev->pdev->dev, "%s is unbounded\n", sd->entity.name);
}

static int mtk_cam_dev_notifier_complete(struct v4l2_async_notifier *notifier)
{
	return mtk_cam_dev_complete(notifier);
}

static const struct v4l2_async_notifier_operations mtk_cam_async_ops = {
	.bound = mtk_cam_dev_notifier_bound,
	.unbind = mtk_cam_dev_notifier_unbind,
	.complete = mtk_cam_dev_notifier_complete,
};

static int mtk_cam_dev_fwnode_parse(struct device *dev,
				    struct v4l2_fwnode_endpoint *vep,
				    struct v4l2_async_subdev *asd)
{
	return 0;
}

int mtk_cam_v4l2_async_register(struct mtk_cam_dev *cam_dev)
{
	int ret;

	ret = v4l2_async_notifier_parse_fwnode_endpoints(
		&cam_dev->pdev->dev, &cam_dev->notifier,
		sizeof(struct v4l2_async_subdev),
		mtk_cam_dev_fwnode_parse);
	if (ret < 0)
		return ret;

	if (!cam_dev->notifier.num_subdevs)
		return -ENODEV;

	cam_dev->notifier.ops = &mtk_cam_async_ops;
	dev_info(&cam_dev->pdev->dev, "mtk_cam v4l2_async_notifier_register\n");
	ret = v4l2_async_notifier_register(&cam_dev->v4l2_dev,
					   &cam_dev->notifier);
	if (ret) {
		dev_err(&cam_dev->pdev->dev,
			"failed to register async notifier : %d\n", ret);
		v4l2_async_notifier_cleanup(&cam_dev->notifier);
	}

	return ret;
}

void mtk_cam_v4l2_async_unregister(struct mtk_cam_dev *cam_dev)
{
	v4l2_async_notifier_unregister(&cam_dev->notifier);
	v4l2_async_notifier_cleanup(&cam_dev->notifier);
}
