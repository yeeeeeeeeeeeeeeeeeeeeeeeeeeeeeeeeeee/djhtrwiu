/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Virtio Video Decoder
 *
 * Copyright 2019 Google LLC.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */
#include <linux/delay.h>
#include <linux/dma-buf.h>
#include <linux/fs.h>
#include <linux/module.h>
#include <linux/net.h>
#include <linux/pci_ids.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/videodev2.h>
#include <linux/virtio_config.h>
#include <linux/virtio_ids.h>
#include <linux/virtio_pci.h>
#include <linux/virtio_ring.h>
#include <linux/virtio_vdec.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-event.h>
#include <media/v4l2-ioctl.h>
#include <media/v4l2-mem2mem.h>
#include <media/videobuf2-dma-sg.h>
#include <media/videobuf2-vmalloc.h>
#define VIRTIO_VDEC_NAME "virtio_vdec"
#define VIRTIO_VDEC_DEVELOP

/* TODO(keiichiw): Remove vdec_debug. We should use dev_debug instead. */
#define vdec_debug(fmt, args...)                                               \
	pr_err("%s: %d: " fmt, __func__, __LINE__, ##args)
#define vdec_err(virt_vdev, fmt, args...)                                      \
	dev_err(&virt_vdev->dec_vdev.dev, "%s:%d " fmt, __func__, __LINE__,    \
		##args)

/**
 * Utility functions for debugging
 * TODO(keiichiw): The following functions are only for development.
 * I will remove them after everything starts working.
 */
/* The caller must make sure that str points a 5-bytes consecutive memories */
static char *fourcc2str(u32 fourcc, char *str)
{
	char a = fourcc & 0xFF;
	char b = (fourcc >> 8) & 0xFF;
	char c = (fourcc >> 16) & 0xFF;
	char d = (fourcc >> 24) & 0xFF;

	snprintf(str, 5, "%c%c%c%c", a, b, c, d);
	return str;
}

static void vdec_host_req_print(const struct virtio_vdec_host_req *req)
{
	vdec_debug("host_req: {");
	switch (req->type) {
	case VIRTIO_VDEC_GUEST_REQ_QUERY: {
		int i;
		char fourcc[5] = { 0 };
		const struct virtio_vdec_host_req_query *req_query =
			&req->query;

		vdec_debug("  type : REQ_QUERY");
		vdec_debug("  host_req_query {");
		vdec_debug("    coded_formats:");
		for (i = 0; i < ARRAY_SIZE(req_query->coded_formats); ++i) {
			if (!req_query->coded_formats[i].mask)
				continue;
			fourcc2str(req_query->coded_formats[i].fourcc, fourcc);
			vdec_debug("      (%d): %s", i, fourcc);
		}
		vdec_debug("    raw_formats:");
		for (i = 0; i < ARRAY_SIZE(req_query->raw_formats); ++i) {
			if (!req_query->raw_formats[i].mask)
				continue;
			fourcc2str(req_query->raw_formats[i].fourcc, fourcc);
			vdec_debug("      (%d): %s", i, fourcc);
		}
		vdec_debug("  }");
		break;
	}
	case VIRTIO_VDEC_HOST_REQ_OPEN:
		vdec_debug("  type: REQ_OPEN");
		break;
	case VIRTIO_VDEC_HOST_REQ_CLOSE:
		vdec_debug("  type: REQ_CLOSE");
		break;
	case VIRTIO_VDEC_HOST_REQ_SET_BUFFER_COUNT:
		vdec_debug("  type: REQ_SET_BUFFER_COUNT");
		break;
	case VIRTIO_VDEC_HOST_REQ_REGISTER_BUFFER:
		vdec_debug("  type: REGISTER_BUFFER");
		break;
	default:
		vdec_debug("  type: %u", req->type);
		break;
	}
	vdec_debug("  result: %u", req->result);
	vdec_debug("}");
}

/**
 * struct host_req_subscription - Used to specify a host request to be waited
 * for.
 */
struct host_req_subscription {
	struct list_head list;
	struct completion completion;
	/* Information to identify host requests */
	u32 type;
	u32 instance_id;
	/* For VIRTIO_VDEC_HOST_REQ_SET_BUFFER_COUNT and
	 * VIRTIO_VDEC_HOST_REQ_REGISTER_BUFFER */
	u32 buffer_type;
	/* For VIRTIO_VDEC_HOST_REQ_REGISTER_BUFFER */
	u32 buffer_index;
};

void init_host_req_subscription_query(struct host_req_subscription *sub)
{
	memset(sub, 0, sizeof(*sub));
	sub->type = VIRTIO_VDEC_HOST_REQ_QUERY;
}

void init_host_req_subscription_open(struct host_req_subscription *sub,
				     u32 instance_id)
{
	memset(sub, 0, sizeof(*sub));
	sub->type = VIRTIO_VDEC_HOST_REQ_OPEN;
	sub->instance_id = instance_id;
}

void init_host_req_subscription_close(struct host_req_subscription *sub,
				      u32 instance_id)
{
	memset(sub, 0, sizeof(*sub));
	sub->type = VIRTIO_VDEC_HOST_REQ_CLOSE;
	sub->instance_id = instance_id;
}

void init_host_req_subscription_set_buffer_count(
	struct host_req_subscription *sub, u32 instance_id, u32 buffer_type)
{
	memset(sub, 0, sizeof(*sub));
	sub->type = VIRTIO_VDEC_HOST_REQ_SET_BUFFER_COUNT;
	sub->instance_id = instance_id;
	sub->buffer_type = buffer_type;
}

void init_host_req_subscription_register_buffer(
	struct host_req_subscription *sub, u32 instance_id, u32 buffer_type,
	u32 index)
{
	memset(sub, 0, sizeof(*sub));
	sub->type = VIRTIO_VDEC_HOST_REQ_REGISTER_BUFFER;
	sub->instance_id = instance_id;
	sub->buffer_type = buffer_type;
	sub->buffer_index = index;
}

static bool match_host_req_subscription(struct virtio_vdec_host_req *req,
					struct host_req_subscription *sub)
{
	if (req->type != sub->type)
		return false;
	switch (req->type) {
	case VIRTIO_VDEC_HOST_REQ_QUERY:
		/* No need to check instance_id for VIRTIO_VDEC_HOST_REQ_QUERY.  */
		vdec_debug("HOST_REQ_QUERY arrived");
		return true;
	case VIRTIO_VDEC_HOST_REQ_OPEN:
		vdec_debug("HOST_REQ_OPEN arrived");
		return req->instance_id == sub->instance_id;
	case VIRTIO_VDEC_HOST_REQ_CLOSE:
		vdec_debug("HOST_REQ_CLOSE arrived");
		return req->instance_id == sub->instance_id;
	case VIRTIO_VDEC_HOST_REQ_SET_BUFFER_COUNT:
		vdec_debug("HOST_REQ_SET_BUFFER arrived");
		return req->instance_id == sub->instance_id &&
		       req->register_buffer.type == sub->buffer_type;
	case VIRTIO_VDEC_HOST_REQ_REGISTER_BUFFER:
		vdec_debug("HOST_REGISTER_BUFFER arrived");
		return (req->instance_id == sub->instance_id) &&
		       (req->register_buffer.type == sub->buffer_type) &&
		       (req->register_buffer.index == sub->buffer_index);
	default:
		return false;
	}
}

/**
 * Prototype declarations
 */
struct virtio_vdec_ctx;
struct virtio_vdec;
static int vdec_send_request(struct virtio_vdec *dev,
			     struct virtio_vdec_guest_req *req);
static int vdec_send_request_ack_stream_info(struct virtio_vdec_ctx *ctx);

/**
 * struct virtio_vdec - VirtIO video decode driver data.
 */
struct virtio_vdec {
	struct virtio_device *virt_dev;
	struct video_device dec_vdev;
	struct v4l2_device v4l2_dev;
	struct virtio_vdec_format_desc coded_formats[VIRTIO_VDEC_NUM_FORMATS];
	struct virtio_vdec_format_desc raw_formats[VIRTIO_VDEC_NUM_FORMATS];
	struct mutex qlock; /* lock fpr vb2 queue */
	/* Input Queue: Host -> Guest */
	struct virtqueue *vq_in;
	struct mutex vq_in_lock;
	struct work_struct vq_in_work;
	/* Output Queue: Guest -> Host */
	struct virtqueue *vq_out;
	struct mutex vq_out_lock;
	struct work_struct vq_out_work;

	struct mutex vdec_lock;
	/* List of host_req_subscription */
	struct list_head host_req_subscriptions;
	u32 buffer_count;
#define VIRTIO_VDEC_MAX_INSTANCE_NUM 10
	u32 instance_count;
	struct virtio_vdec_ctx *instance2ctx[VIRTIO_VDEC_MAX_INSTANCE_NUM];
};

/**
 * enum virtio_vdec_state - State of V4L2 stateful video decoder
 */
enum virtio_vdec_state {
	INITIALIZATION,
	CAPTURE_SETUP,
	STOPPED,
	DECODING,
	RES_CHANGE,
	EOS,
	DRAIN,
	SEEK,
	/*
	 * TODO(keiichiw): If the driver gets into the ERROR state,
	 * any operation from the user should be declined.
	 */
	ERROR,
};

void debug_print_state(enum virtio_vdec_state state)
{
	switch (state) {
	case INITIALIZATION:
		vdec_debug("STATE: INITIALIZATION");
		return;
	case CAPTURE_SETUP:
		vdec_debug("STATE: INITIALIZATION");
		return;
	case STOPPED:
		vdec_debug("STATE: STOPPED");
		return;
	case DECODING:
		vdec_debug("STATE: DECODING");
		return;
	case RES_CHANGE:
		vdec_debug("STATE: RES_CHANGE");
		return;
	case EOS:
		vdec_debug("STATE: EOS");
		return;
	case DRAIN:
		vdec_debug("STATE: DRAIN");
		return;
	case SEEK:
		vdec_debug("STATE: SEEK");
		return;
	case ERROR:
		vdec_debug("STATE: ERROR");
		return;
	}
	return;
}

/**
 * struct virtio_vdec_ctx - Context (instance) private data.
 *
 * @fh:		V4L2 file handler.
 * @dev:		Driver data to which the context belongs.
 * @hdl:		Control handler.
 *
 * @src_fmt:		V4L2 pixel format of active source format.
 * @dst_fmt:		V4L2 pixel format of active destination format.
 *
 * @instance_id:	ID for decoder instance_id.
 *
 * TODO(keiichiw): more comments for other members.
 */
struct virtio_vdec_ctx {
	struct v4l2_fh fh;
	struct virtio_vdec *dev;
	struct v4l2_ctrl_handler hdl;
	enum virtio_vdec_state state;
	/* Format info */
	struct v4l2_pix_format_mplane src_fmt;
	struct virtio_vdec_format_desc *vdec_src_fmt;
	struct v4l2_pix_format_mplane dst_fmt;
	struct virtio_vdec_format_desc *vdec_dst_fmt;
	/* Stream info */
	struct v4l2_crop crop;
	u32 fb_width;
	u32 fb_height;
	u32 min_frame_buffer_count;
	u32 max_frame_buffer_count;
	/* For reqbufs */
	u32 bitstream_buffer_count;
	struct mutex *qlock;
	struct vb2_queue src_vbq;
	struct vb2_queue dst_vbq;
	bool has_host_session; // true if open request was already succeeded
	int instance_id;
	u32 coded_fourcc;
};

static struct virtio_vdec_ctx *file2ctx(struct file *file)
{
	return container_of(file->private_data, struct virtio_vdec_ctx, fh);
}
static int initialize_instance_id(struct virtio_vdec_ctx *ctx)
{
	struct virtio_vdec *dev = ctx->dev;

	vdec_debug("Hi");
	if (dev->instance_count > VIRTIO_VDEC_MAX_INSTANCE_NUM) {
		vdec_err(dev, "too many sessions already created");
		return -ENOMEM;
	}
	ctx->instance_id = dev->instance_count;
	dev->instance_count += 1;
	dev->instance2ctx[ctx->instance_id] = ctx;
	return 0;
}

/**
 * Utilities
 */
static struct virtio_vdec_format_desc *
find_format(struct virtio_vdec_ctx *ctx, u32 fourcc, bool coded_format)
{
	struct virtio_vdec *dev = ctx->dev;
	struct virtio_vdec_format_desc *formats;
	struct virtio_vdec_format_desc *fmt;
	int i;

	if (coded_format)
		formats = dev->coded_formats;
	else
		formats = dev->raw_formats;
	for (i = 0; i < VIRTIO_VDEC_NUM_FORMATS; i++) {
		fmt = &formats[i];
		if (fmt->mask == 0)
			continue;
		if (fmt->fourcc == fourcc) {
			if (coded_format)
				return fmt;
			/*
			 * Check if this raw format the format is compatible
			 * with the currently set coded format.
			 */
			if (ctx->vdec_src_fmt->mask & (1 << i))
				return fmt;
		}
	}
	return NULL;
}

/**
 * Utilities for host_req_subscription.
 *
 * These functions are used for synchronous requests.
 */
static void register_subscription(struct virtio_vdec *dev,
				  struct host_req_subscription *sub)
{
	init_completion(&sub->completion);
	mutex_lock(&dev->vq_in_lock);
	list_add_tail(&sub->list, &dev->host_req_subscriptions);
	mutex_unlock(&dev->vq_in_lock);
}

static void wait_for_subscribed_request(struct host_req_subscription *sub)
{
	wait_for_completion(&sub->completion);
}

/**
 * Virtqueue operations
 */
static void process_host_req_query(struct virtio_vdec *dev,
				   struct virtio_vdec_host_req *req)
{
	if (req->result != VIRTIO_VDEC_HOST_REQ_RESULT_SUCCESS) {
		vdec_err(dev, "Failed to query to the host : %d", req->result);
		return;
	}
	mutex_lock(&dev->vq_in_lock);
	memcpy(dev->coded_formats, &req->query.coded_formats,
	       sizeof(dev->coded_formats));
	memcpy(dev->raw_formats, &req->query.raw_formats,
	       sizeof(dev->raw_formats));
	mutex_unlock(&dev->vq_in_lock);
}

/*
// TODO(keiichiw): unused?
static struct virtio_vdec_ctx *get_vdec_context(struct virtio_vdec *dev,
						int instance_id)
{
	struct virtio_vdec_ctx *ctx;
	mutex_lock(&dev->vdec_lock);
	if (instance_id < 0 || VIRTIO_VDEC_MAX_INSTANCE_NUM < instance_id
	    || dev->instance2ctx[instance_id] == NULL) {
		vdec_err(dev, "invalid instance id: %d", instance_id);
		ctx = NULL;
	} else {
		ctx = dev->instance2ctx[instance_id];
	}
	mutex_unlock(&dev->vdec_lock);
	return ctx;
}
*/

static void process_host_req_stream_info(struct virtio_vdec *dev,
					 struct virtio_vdec_host_req *h_req)
{
	struct virtio_vdec_ctx *ctx;
	struct virtio_vdec_host_req_stream_info *info = &h_req->stream_info;
	int ret;

	/* req will be freed in vq_out_work_handler */
	ctx = kzalloc(sizeof(*ctx), GFP_KERNEL);
	if (!ctx) {
		/* TODO(keiichiw): return -ENOMEM? */
		vdec_err(dev, "failed to allocate ctx");
		return;
	}
	/* Store stream information */
	ctx->fb_width = info->fb_width;
	ctx->fb_height = info->fb_height;
	ctx->min_frame_buffer_count = info->min_frame_buffer_count;
	ctx->max_frame_buffer_count = info->max_frame_buffer_count;
	ctx->crop.c.left = info->crop.left;
	ctx->crop.c.top = info->crop.top;
	ctx->crop.c.width = info->crop.width;
	ctx->crop.c.height = info->crop.height;
	/* Ack */
	ret = vdec_send_request_ack_stream_info(ctx);
	if (ret) {
		vdec_err(dev, "failed to send ACK_STREAM_INFO");
		kfree(ctx);
	}
}

static void process_host_req(struct virtio_vdec *dev,
			     struct virtio_vdec_host_req *req)
{
	vdec_debug("process_host_req");
	vdec_host_req_print(req);
	switch (req->type) {
	case VIRTIO_VDEC_HOST_REQ_QUERY:
		process_host_req_query(dev, req);
		break;
	case VIRTIO_VDEC_HOST_REQ_STREAM_INFO:
		process_host_req_stream_info(dev, req);
		break;
	case VIRTIO_VDEC_HOST_REQ_OPEN:
	case VIRTIO_VDEC_HOST_REQ_CLOSE:
	case VIRTIO_VDEC_HOST_REQ_SET_BUFFER_COUNT:
	case VIRTIO_VDEC_HOST_REQ_REGISTER_BUFFER:
		/* Do nothing */
		break;
	default:
		vdec_err(dev, "Got an unknown host request from the host: %d",
			 req->type);
	}
}

/**
 *  check_subscription - Call complete() if the incoming request is subscribed.
 */
static void check_subscription_locked(struct virtio_vdec *dev,
				      struct virtio_vdec_host_req *req)
{
	struct host_req_subscription *sub, *next;

	list_for_each_entry_safe (sub, next, &dev->host_req_subscriptions,
				  list) {
		if (match_host_req_subscription(req, sub)) {
			complete(&sub->completion);
			list_del(&sub->list);
			return;
		}
	}
}

static int vq_add_inbuf_locked(struct virtqueue *vq,
			       struct virtio_vdec_host_req *buffer)
{
	int ret;
	struct scatterlist sg[1];

	sg_init_one(sg, buffer, sizeof(*buffer));
	ret = virtqueue_add_inbuf(vq, sg, ARRAY_SIZE(sg), buffer, GFP_KERNEL);
	if (ret) {
		const struct virtio_vdec *dev = vq->vdev->priv;
		vdec_err(dev, "failed to give inbuf to host: %d", ret);
		return ret;
	}
	return 0;
}

static void vq_in_work_handler(struct work_struct *work)
{
	struct virtio_vdec *dev =
		container_of(work, struct virtio_vdec, vq_in_work);
	struct virtqueue *vq = dev->vq_in;
	struct mutex *vq_lock = &dev->vq_in_lock;
	u32 len;
	struct virtio_vdec_host_req *req;
	bool kick_vq = false;

	vdec_debug("Hi");
	mutex_lock(vq_lock);
	while ((req = virtqueue_get_buf(vq, &len)) != NULL) {
		int ret;
		mutex_unlock(vq_lock);
		process_host_req(dev, req);
		mutex_lock(vq_lock);
		check_subscription_locked(dev, req);
		/* Reuse the inqueue entry */
		ret = vq_add_inbuf_locked(vq, req);
		if (ret) {
			vdec_err(dev, "failed to return inbuf to host: %d\n",
				 ret);
			kfree(req);
			continue;
		}
		kick_vq = true;
	}
	if (kick_vq)
		virtqueue_kick(vq);
	mutex_unlock(vq_lock);
}

static void vq_out_work_handler(struct work_struct *work)
{
	struct virtio_vdec *dev =
		container_of(work, struct virtio_vdec, vq_out_work);
	struct virtqueue *vq = dev->vq_out;
	struct mutex *vq_lock = &dev->vq_out_lock;
	u32 len;
	struct virtio_vdec_guest_req *req;

	vdec_debug("Hi");
	mutex_lock(vq_lock);
	while ((req = virtqueue_get_buf(vq, &len)) != NULL) {
		mutex_unlock(vq_lock);
		kfree(req);
		mutex_lock(vq_lock);
	}
	mutex_unlock(vq_lock);
}

static void vq_in_cb(struct virtqueue *vq)
{
	struct virtio_vdec *dev = vq->vdev->priv;

	vdec_debug("Hi");
	schedule_work(&dev->vq_in_work);
}

/* Expose virtqueue entries to the host as many as possible */
static int init_inqueue_locked(struct virtqueue *vq)
{
	struct virtio_vdec_host_req *buffer;
	int ret = 0;

	while (vq->num_free > 0) {
		buffer = kzalloc(sizeof(*buffer), GFP_KERNEL);
		if (!buffer) {
			ret = -ENOMEM;
			goto clear_queue;
		}
		ret = vq_add_inbuf_locked(vq, buffer);
		if (ret) {
			vdec_debug(
				"virtio_vdec: failed to give inbuf to host: %d\n",
				ret);
			goto clear_queue;
		}
	}
	return 0;
clear_queue:
	while ((buffer = virtqueue_detach_unused_buf(vq)))
		kfree(buffer);
	return ret;
}

/**
 * Send
 */
static int vdec_send_request(struct virtio_vdec *dev,
			     struct virtio_vdec_guest_req *req)
{
	struct scatterlist sg[1];
	struct virtqueue *vq = dev->vq_out;
	struct mutex *vq_lock = &dev->vq_out_lock;
	int ret = 0;

	sg_init_one(sg, req, sizeof(*req));
	mutex_lock(vq_lock);
	ret = virtqueue_add_outbuf(vq, sg, ARRAY_SIZE(sg), req, GFP_KERNEL);
	/* TODO(keiichiw): Don't return -EAGAIN. Defer the queuing instead */
	if (ret == -ENOSPC) {
		mutex_unlock(vq_lock);
		return -EAGAIN;
	}
	if (ret) {
		mutex_unlock(vq_lock);
		return ret;
	}
	virtqueue_kick(vq);
	mutex_unlock(vq_lock);
	schedule_work(&dev->vq_out_work);
	return 0;
}

static int vdec_send_request_query(struct virtio_vdec *dev)
{
	struct virtio_vdec_guest_req *req;
	int ret = 0;

	vdec_debug("Send request: QUERY");
	/* req will be freed in vq_out_work_handler */
	req = kzalloc(sizeof(*req), GFP_KERNEL);
	if (!req)
		return -ENOMEM;
	req->type = VIRTIO_VDEC_GUEST_REQ_QUERY;
	ret = vdec_send_request(dev, req);
	if (ret)
		kfree(req);
	return ret;
}

static int vdec_send_request_open(struct virtio_vdec_ctx *ctx)
{
	struct virtio_vdec_guest_req *req;
	int ret = 0;
	char fourcc[5];

	fourcc2str(ctx->coded_fourcc, fourcc);
	vdec_debug("Send request: OPEN: id=%d, fourcc=%s", ctx->instance_id,
		   fourcc);
	/* req will be freed in vq_out_work_handler */
	req = kzalloc(sizeof(*req), GFP_KERNEL);
	if (!req)
		return -ENOMEM;
	req->type = VIRTIO_VDEC_GUEST_REQ_OPEN;
	req->instance_id = ctx->instance_id;
	req->open.coded_fourcc = ctx->coded_fourcc;
	ret = vdec_send_request(ctx->dev, req);
	if (ret)
		kfree(req);
	return ret;
}

static int vdec_send_request_close(const struct virtio_vdec_ctx *ctx)
{
	struct virtio_vdec_guest_req *req;
	int ret;

	vdec_debug("Send request: CLOSE: id=%d", ctx->instance_id);
	/* req will be freed in vq_out_work_handler */
	req = kzalloc(sizeof(*req), GFP_KERNEL);
	if (!req)
		return -ENOMEM;
	req->type = VIRTIO_VDEC_GUEST_REQ_CLOSE;
	req->instance_id = ctx->instance_id;
	ret = vdec_send_request(ctx->dev, req);
	if (ret)
		kfree(req);
	return ret;
}

#ifndef VIRTIO_VDEC_DEVELOP

static int vdec_send_request_set_buffer_count(struct virtio_vdec_ctx *ctx,
					      int buffer_type, int buffer_count)
{
	struct virtio_vdec_guest_req *req;
	struct virtio_vdec_guest_req_set_buffer_count *req_set_bc;

	int ret;
	vdec_debug("Send request: SET_BUFFER_COUNT: id=%d, type=%d, count=%d",
		   ctx->instance_id, buffer_type, buffer_count);
	/* req will be freed in vq_out_work_handler */
	req = kzalloc(sizeof(*req), GFP_KERNEL);
	if (!req)
		return -ENOMEM;
	req->type = VIRTIO_VDEC_GUEST_REQ_SET_BUFFER_COUNT;
	req->instance_id = ctx->instance_id;
	req_set_bc = &req->set_buffer_count;
	req_set_bc->type = buffer_type;
	req_set_bc->buffer_count = buffer_count;
	ret = vdec_send_request(ctx->dev, req);
	if (ret)
		kfree(req);
	return ret;
}

static int
vdec_send_request_register_buffer_bitstream(struct virtio_vdec_ctx *ctx,
					    int index)
{
	struct virtio_vdec_guest_req *req;
	struct virtio_vdec_guest_req_register_buffer *req_buf;
	int ret;

	vdec_debug("Send request: REGISTER_BUFFER_BITSTREAM: id=%d, index=%d",
		   ctx->instance_id, index);
	/* req will be freed in vq_out_work_handler */
	req = kzalloc(sizeof(*req), GFP_KERNEL);
	if (!req)
		return -ENOMEM;
	req->type = VIRTIO_VDEC_GUEST_REQ_REGISTER_BUFFER;
	req->instance_id = ctx->instance_id;
	req_buf = &req->register_buffer;
	req_buf->type = VIRTIO_VDEC_GUEST_REQ_BUFFER_TYPE_BITSTREAM;
	req_buf->index = index;
	/*
	 * TODO(keiichiw): Support multiple planes.
	 */
	req_buf->num_planes = 1;
	req_buf->planes[0].handle = 0; /* TODO: Is it okay to set 0? */
	req_buf->planes[0].offset = 0;
	req_buf->planes[0].length = 0;
	ret = vdec_send_request(ctx->dev, req);
	if (ret)
		kfree(req);
	return ret;
}

static int vdec_send_request_register_buffer_frame(struct virtio_vdec_ctx *ctx,
						   int index)
{
	struct virtio_vdec_guest_req *req;
	struct virtio_vdec_guest_req_register_buffer *req_buf;
	int ret;

	vdec_debug("Send request: REGISTER_BUFFER_FRAME: id=%d, index=%d",
		   ctx->instance_id, index);
	/* req will be freed in vq_out_work_handler */
	req = kzalloc(sizeof(*req), GFP_KERNEL);
	if (!req)
		return -ENOMEM;
	req->type = VIRTIO_VDEC_GUEST_REQ_REGISTER_BUFFER;
	req->instance_id = ctx->instance_id;
	req_buf = &req->register_buffer;
	req_buf->type = VIRTIO_VDEC_GUEST_REQ_BUFFER_TYPE_FRAME;
	req_buf->index = index;
	ret = vdec_send_request(ctx->dev, req);
	if (ret)
		kfree(req);
	return ret;
}
#endif

static int vdec_send_request_ack_stream_info(struct virtio_vdec_ctx *ctx)
{
	struct virtio_vdec_guest_req *req;
	int ret = 0;

	vdec_debug("Send request: ACK_STREAM_INFO: id=%d", ctx->instance_id);
	/* req will be freed in vq_out_work_handler */
	req = kzalloc(sizeof(*req), GFP_KERNEL);
	if (!req)
		return -ENOMEM;
	req->type = VIRTIO_VDEC_GUEST_REQ_ACK_STREAM_INFO;
	req->instance_id = ctx->instance_id;
	ret = vdec_send_request(ctx->dev, req);
	if (ret)
		kfree(req);
	return ret;
}

/**
 * Video decoding controls
 */
static struct virtio_vdec_format_desc *
get_default_format(struct virtio_vdec *dev, bool coded_format)
{
	struct virtio_vdec_format_desc *formats;
	int i;

	if (coded_format)
		formats = dev->coded_formats;
	else
		formats = dev->raw_formats;
	for (i = 0; i < VIRTIO_VDEC_NUM_FORMATS; ++i) {
		if (formats[i].mask)
			return &formats[i];
	}
	vdec_debug("default format not find: %d", coded_format);
	return NULL;
}

static int vidioc_querycap(struct file *file, void *priv,
			   struct v4l2_capability *cap)
{
	vdec_debug("Hi");
	strlcpy(cap->driver, VIRTIO_VDEC_NAME, sizeof(cap->driver));
	strlcpy(cap->card, "virtio video decoder", sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info), "PCI: virtio-vdec");
	return 0;
}

static int vidioc_enum_framesizes(struct file *file, void *prov,
				  struct v4l2_frmsizeenum *fsize)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	struct virtio_vdec_format_desc *fmt;

	vdec_debug("Hi");
	if (fsize->index != 0) {
		vdec_debug("invalid frame size index (expected 0, got %d)\n",
			   fsize->index);
		return -EINVAL;
	}
	fmt = find_format(ctx, fsize->pixel_format, true);
	if (!fmt) {
		vdec_debug("unsupported bitstream format (%08x)\n",
			   fsize->pixel_format);
		return -EINVAL;
	}
	fsize->type = V4L2_FRMSIZE_TYPE_STEPWISE;
	fsize->stepwise.min_width = fmt->width.min;
	fsize->stepwise.max_width = fmt->width.max;
	fsize->stepwise.step_width = fmt->width.step;
	fsize->stepwise.min_height = fmt->height.min;
	fsize->stepwise.max_height = fmt->height.max;
	fsize->stepwise.step_height = fmt->height.step;
	return 0;
}

static int vidioc_enum_fmt(struct file *file, struct v4l2_fmtdesc *f,
			   bool coded_format)
{
	struct virtio_vdec *dev = file2ctx(file)->dev;
	const struct virtio_vdec_format_desc *formats;
	const struct virtio_vdec_format_desc *fmt;
	int i, j = 0;

	vdec_debug("Hi");
	if (coded_format)
		formats = dev->coded_formats;
	else
		formats = dev->raw_formats;
	for (i = 0; i < VIRTIO_VDEC_NUM_FORMATS; ++i) {
		if (!formats[i].mask)
			continue;
		if (j == f->index) {
			fmt = &formats[i];
			f->pixelformat = fmt->fourcc;
			f->flags = 0;
			if (coded_format)
				f->flags |= V4L2_FMT_FLAG_COMPRESSED;
			return 0;
		}
		++j;
	}
	return -EINVAL;
}

static int vidioc_enum_fmt_vid_cap_mplane(struct file *file, void *priv,
					  struct v4l2_fmtdesc *f)
{
	vdec_debug("Hi");
	return vidioc_enum_fmt(file, f, false);
}

static int vidioc_enum_fmt_vid_out_mplane(struct file *file, void *priv,
					  struct v4l2_fmtdesc *f)
{
	vdec_debug("Hi");
	return vidioc_enum_fmt(file, f, true);
}

static int vidioc_g_fmt_vid_cap_mplane(struct file *file, void *priv,
				       struct v4l2_format *f)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);

	vdec_debug("Hi");
	if (ctx->state == INITIALIZATION)
		return -EACCES;
	vdec_debug("f->type = %d\n", f->type);
	f->fmt.pix_mp = ctx->dst_fmt;
	return 0;
}

static int vidioc_g_fmt_vid_out_mplane(struct file *file, void *priv,
				       struct v4l2_format *f)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);

	vdec_debug("Hi");
	vdec_debug("f->type = %d\n", f->type);
	f->fmt.pix_mp = ctx->src_fmt;
	return 0;
}

static void calculate_plane_sizes(const struct virtio_vdec_format_desc *src_fmt,
				  const struct virtio_vdec_format_desc *dst_fmt,
				  struct v4l2_pix_format_mplane *pix_fmt_mp)
{
	/*
	 * TODO(keiichiw):
	 * This implementation is just a copy&paste from rockchip's driver.
	 * So, this is definitely incorrect.
	 * Calculation here should be similar to one in minigbm.
	 * e.g. i915_bo_create
	 */
	int i;
	int num_planes, depth, align;
	u32 dim_width = DIV_ROUND_UP(pix_fmt_mp->width, src_fmt->width.step);
	u32 dim_height = DIV_ROUND_UP(pix_fmt_mp->height, src_fmt->height.step);

	vdec_debug("fmt - w: %d, h: %d, block - w: %d, h: %d\n",
		   pix_fmt_mp->width, pix_fmt_mp->height, dim_width,
		   dim_height);
	/*  TODO(keiichiw): Should we get these values from host-size? */
	num_planes = 1;
	depth = 1;
	align = dst_fmt->width.step;
	for (i = 0; i < num_planes; ++i) {
		pix_fmt_mp->plane_fmt[i].bytesperline =
			dim_width * align * depth / 8;
		pix_fmt_mp->plane_fmt[i].sizeimage =
			pix_fmt_mp->plane_fmt[i].bytesperline * dim_height *
			align;
		if (i != 0)
			pix_fmt_mp->plane_fmt[i].sizeimage /= 2;
	}
}

static int vidioc_try_fmt_vid_cap_mplane(struct file *file, void *priv,
					 struct v4l2_format *f)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	const struct virtio_vdec_format_desc *fmt;
	struct v4l2_pix_format_mplane *pix_fmt_mp = &f->fmt.pix_mp;
	char str[5];

	vdec_debug("Hi");
	if (ctx->state == INITIALIZATION)
		return -EACCES;
	vdec_debug("%s\n", fourcc2str(f->fmt.pix_mp.pixelformat, str));
	fmt = find_format(ctx, pix_fmt_mp->pixelformat, false);
	if (!fmt) {
		vdec_err(ctx->dev, "failed to try capture format\n");
		/*
		 * TODO(keiichiw):
		 * it's not allowed to return an error here.
		 * The received format struct must be adjusted to
		 * something that is valid, ideally as close a
		 * possible to what was given.
		 */
		return -EINVAL;
	}
	/* TODO(keiichiw): Do we want a check for num_planes?
	 *
	 * if (fmt->num_planes != pix_fmt_mp->num_planes) {
	 *      vdec_err("plane number mismatches on capture format\n");
	 *      return -EINVAL;
	 * }
	 */
	/* Limit to hardware min/max. */
	pix_fmt_mp->width =
		clamp(pix_fmt_mp->width, ctx->vdec_src_fmt->width.min,
		      ctx->vdec_src_fmt->width.max);
	pix_fmt_mp->height =
		clamp(pix_fmt_mp->height, ctx->vdec_src_fmt->height.min,
		      ctx->vdec_src_fmt->height.max);
	/* Round up to macroblocks. */
	pix_fmt_mp->width =
		round_up(pix_fmt_mp->width, ctx->vdec_src_fmt->width.step);
	pix_fmt_mp->height =
		round_up(pix_fmt_mp->height, ctx->vdec_src_fmt->height.step);
	/* Fill in remaining fields. */
	calculate_plane_sizes(ctx->vdec_src_fmt, ctx->vdec_dst_fmt, pix_fmt_mp);
	return 0;
}

static int vidioc_try_fmt_vid_out_mplane(struct file *file, void *priv,
					 struct v4l2_format *f)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	const struct virtio_vdec_format_desc *fmt;
	struct v4l2_pix_format_mplane *pix_fmt_mp = &f->fmt.pix_mp;
	char str[5];

	vdec_debug("Hi");
	vdec_debug("%s\n", fourcc2str(f->fmt.pix_mp.pixelformat, str));
	fmt = find_format(ctx, pix_fmt_mp->pixelformat, true);
	if (!fmt) {
		vdec_err(ctx->dev, "failed to try output format\n");
		return -EINVAL;
	}
	if (pix_fmt_mp->plane_fmt[0].sizeimage == 0) {
		vdec_err(ctx->dev,
			 "sizeimage of output format must be given\n");
		return -EINVAL;
	}
	pix_fmt_mp->plane_fmt[0].bytesperline = 0;
	return 0;
}

static void reset_dst_fmt(struct virtio_vdec_ctx *ctx)
{
	struct virtio_vdec *dev = ctx->dev;
	struct virtio_vdec_format_desc *vdec_src_fmt = ctx->vdec_src_fmt;
	struct v4l2_pix_format_mplane *dst_fmt = &ctx->dst_fmt;

	ctx->vdec_dst_fmt = get_default_format(dev, false);
	memset(dst_fmt, 0, sizeof(*dst_fmt));
	dst_fmt->width = vdec_src_fmt->width.min;
	dst_fmt->height = vdec_src_fmt->height.min;
	dst_fmt->pixelformat = ctx->vdec_dst_fmt->fourcc;
	dst_fmt->num_planes = 1; /*  TODO(keiichiw): dummy */
	calculate_plane_sizes(vdec_src_fmt, ctx->vdec_dst_fmt, dst_fmt);
}

static int vidioc_s_fmt_vid_cap_mplane(struct file *file, void *priv,
				       struct v4l2_format *f)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	struct v4l2_pix_format_mplane *pix_fmt_mp = &f->fmt.pix_mp;
	int ret;

	vdec_debug("Hi");
	/*  TODO(keiichiw): Change not allowed if this queue is streaming */
	/*
	 * TODO(keiichiw): Pixel format change is not allowed when the
	 * other queue has buffers allocated.
	 */
	ret = vidioc_try_fmt_vid_cap_mplane(file, priv, f);
	if (ret)
		return ret;
	/* TODO(keiichiw): How to notify the new pixel format to the host? */
	ctx->vdec_dst_fmt = find_format(ctx, pix_fmt_mp->pixelformat, false);
	ctx->dst_fmt = *pix_fmt_mp;
	return 0;
}

static int vidioc_s_fmt_vid_out_mplane(struct file *file, void *priv,
				       struct v4l2_format *f)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	struct v4l2_pix_format_mplane *pix_fmt_mp = &f->fmt.pix_mp;
	int ret;

	vdec_debug("Hi");
	/*  TODO(keiichiw): Change not allowed if any queue is streaming. */
	/*
	 * TODO(keiichiw): Pixel format change is not allowed when the
	 * other queue has buffers allocated.
	 */
	ret = vidioc_try_fmt_vid_out_mplane(file, priv, f);
	if (ret)
		return ret;
	ctx->vdec_src_fmt = find_format(ctx, pix_fmt_mp->pixelformat, true);
	ctx->src_fmt = *pix_fmt_mp;
	/*
	 * TODO(keiichiw): The following comment was copied from
	 * rockchip_vpu_dec.c.
	 * Is it valid also on our driver?
	 *
	 * Current raw format might have become invalid with newly
	 * selected codec, so reset it to default just to be safe and
	 * keep internal driver state sane. User is mandated to set
	 * the raw format again after we return, so we don't need
	 * anything smarter.
	 *
	 */
	reset_dst_fmt(ctx);
	return 0;
}

static int vidioc_g_crop(struct file *file, void *fh, struct v4l2_crop *c)
{
	/* TODO(keiichiw): Implement */
	struct virtio_vdec_ctx *ctx = file2ctx(file);

	vdec_debug("Hi");
	if (ctx->state == INITIALIZATION) {
		vdec_err(ctx->dev, "Frame info not ready");
		return -EINVAL;
	}
	c->c = ctx->crop.c;
	vdec_debug("Crop: (%d, %d) -> (%u, %u)", c->c.left, c->c.top,
		   c->c.width, c->c.height);
	return 0;
}

static int vdec_open_session(struct virtio_vdec_ctx *ctx)
{
	struct virtio_vdec *dev = ctx->dev;
	struct host_req_subscription sub;
	int ret;

	vdec_debug("Hi");
	if (ctx->has_host_session) {
		vdec_debug("decoder session is already started");
		return 0;
	}
	/* Open host-side decoder session */
	ret = initialize_instance_id(ctx);
	if (ret)
		return ret;
	vdec_debug("instance_id = %d", ctx->instance_id);
	/* TODO(keiichiw): Only support H.264 for now. */
	ctx->coded_fourcc = 'H' | '2' << 8 | '6' << 16 | '4' << 24;
	init_host_req_subscription_open(&sub, ctx->instance_id);
	register_subscription(dev, &sub);
	vdec_debug("Send open request");
	ret = vdec_send_request_open(ctx);
	if (ret)
		return ret;
	wait_for_subscribed_request(&sub);
	ctx->has_host_session = true;
	return 0;
}

static int vidioc_reqbufs_out(struct virtio_vdec_ctx *ctx,
			      struct v4l2_requestbuffers *rb)
{
	/*
	 * For reqbufs_out, we should not need VirtIO-vdec communication, IIUC.
	 * The following code should be wrong.
	 */
	int ret;

	vdec_debug("Hi");
	debug_print_state(ctx->state);
	if (ctx->state != INITIALIZATION)
		return -EAGAIN;
	/* Open host-side decoder session if necessary */
	if (!ctx->has_host_session) {
		ret = vdec_open_session(ctx);
		if (ret)
			return ret;
	}
	return vb2_reqbufs(&ctx->src_vbq, rb);
}

static int vidioc_reqbufs_cap(struct virtio_vdec_ctx *ctx,
			      struct v4l2_requestbuffers *rb)
{
	int ret;

	vdec_debug("Hi");
	vdec_debug("reqbuf: {count: %u, memory: %u}", rb->count, rb->memory);
	/* Open host-side decoder session if necessary */
	if (!ctx->has_host_session) {
		ret = vdec_open_session(ctx);
		if (ret)
			return ret;
	}
	return vb2_reqbufs(&ctx->dst_vbq, rb);
}

static int vidioc_reqbufs(struct file *file, void *priv,
			  struct v4l2_requestbuffers *rb)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	int ret;

	vdec_debug("Hi");
	vdec_debug("rb->type: %u", rb->type);
	if (V4L2_TYPE_IS_OUTPUT(rb->type))
		ret = vidioc_reqbufs_out(ctx, rb);
	else
		ret = vidioc_reqbufs_cap(ctx, rb);

	if (ret)
		vdec_err(ctx->dev, "REQBUFS for type %d failed\n", rb->type);
	else
		vdec_debug("Allocated %d buffers for type %d\n", rb->count,
			   rb->type);
	return ret;
}

static int vidioc_querybuf(struct file *file, void *priv,
			   struct v4l2_buffer *buf)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	int ret;

	vdec_debug("Hi");
	if (V4L2_TYPE_IS_OUTPUT(buf->type)) {
		ret = vb2_querybuf(&ctx->src_vbq, buf);
	} else {
		ret = vb2_querybuf(&ctx->dst_vbq, buf);
	}
	if (ret)
		vdec_err(ctx->dev, "QUERYBUF for type %d failed\n", buf->type);
	return ret;
}

static int vidioc_qbuf(struct file *file, void *priv, struct v4l2_buffer *buf)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	struct media_device *mdev = ctx->dev->dec_vdev.v4l2_dev->mdev;
	int ret;

	vdec_debug("Hi");
	if (ctx->state != INITIALIZATION && ctx->state != DECODING) {
		dev_err(&ctx->dev->virt_dev->dev,
			"cannot qbuf in this state: %d\n", ctx->state);
		return -EAGAIN;
	}

	/*
	 * TODO(keiichiw): implement
	 * Send
	 * - VIRTIO_VDEC_GUEST_REQ_BITSTREAM_BUFFER (OUTPUT)
	 * - VIRTIO_VDEC_GUEST_REQ_FRAME_BUFFER (CAPTURE)
	 */

	if (V4L2_TYPE_IS_OUTPUT(buf->type)) {
		ret = vb2_qbuf(&ctx->src_vbq, mdev, buf);
	} else {
		ret = vb2_qbuf(&ctx->dst_vbq, mdev, buf);
	}
	if (ret)
		vdec_err(ctx->dev, "QBUF for type %d failed\n", buf->type);
	return ret;
}

static int vidioc_dqbuf(struct file *file, void *priv, struct v4l2_buffer *buf)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	int ret;

	vdec_debug("Hi");
	if (V4L2_TYPE_IS_OUTPUT(buf->type)) {
		ret = vb2_dqbuf(&ctx->src_vbq, buf, file->f_flags & O_NONBLOCK);
	} else {
		ret = vb2_dqbuf(&ctx->dst_vbq, buf, file->f_flags & O_NONBLOCK);
	}
	if (ret)
		vdec_err(ctx->dev, "DQBUF for type %d failed\n", buf->type);
	return ret;
}

static int vidioc_expbuf(struct file *file, void *priv,
			 struct v4l2_exportbuffer *eb)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	int ret;

	vdec_debug("Hi");
	if (V4L2_TYPE_IS_OUTPUT(eb->type)) {
		ret = vb2_expbuf(&ctx->src_vbq, eb);
	} else {
		ret = vb2_expbuf(&ctx->dst_vbq, eb);
	}
	if (ret)
		vdec_err(ctx->dev, "EXPBUF for type %d failed\n", eb->type);
	return ret;
}

static int vidioc_streamon(struct file *file, void *priv,
			   enum v4l2_buf_type type)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	int ret;

	vdec_debug("Hi");
	if (ctx->state == CAPTURE_SETUP)
		ctx->state = DECODING;

	if (V4L2_TYPE_IS_OUTPUT(type)) {
		ret = vb2_streamon(&ctx->src_vbq, type);
	} else {
		ret = vb2_streamon(&ctx->dst_vbq, type);
	}
	if (ret)
		vdec_err(ctx->dev, "STREAMON for type %d failed\n", type);
	return ret;
}

static int vidioc_streamoff(struct file *file, void *priv,
			    enum v4l2_buf_type type)
{
	struct virtio_vdec_ctx *ctx = file2ctx(file);
	int ret;

	vdec_debug("Hi");
	if (ctx->state == CAPTURE_SETUP)
		ctx->state = DECODING;

	if (V4L2_TYPE_IS_OUTPUT(type)) {
		ret = vb2_streamoff(&ctx->src_vbq, type);
	} else {
		ret = vb2_streamoff(&ctx->dst_vbq, type);
	}
	if (ret)
		vdec_err(ctx->dev, "STREAMOFF for type %d failed\n", type);
	return ret;
}

static const struct v4l2_ioctl_ops virtio_vdec_ioctl_dec_ops = {
	.vidioc_querycap = vidioc_querycap,
	.vidioc_enum_framesizes = vidioc_enum_framesizes,
	.vidioc_enum_fmt_vid_cap_mplane = vidioc_enum_fmt_vid_cap_mplane,
	.vidioc_enum_fmt_vid_out_mplane = vidioc_enum_fmt_vid_out_mplane,
	.vidioc_g_fmt_vid_cap_mplane = vidioc_g_fmt_vid_cap_mplane,
	.vidioc_g_fmt_vid_out_mplane = vidioc_g_fmt_vid_out_mplane,
	.vidioc_try_fmt_vid_cap_mplane = vidioc_try_fmt_vid_cap_mplane,
	.vidioc_try_fmt_vid_out_mplane = vidioc_try_fmt_vid_out_mplane,
	.vidioc_s_fmt_vid_cap_mplane = vidioc_s_fmt_vid_cap_mplane,
	.vidioc_s_fmt_vid_out_mplane = vidioc_s_fmt_vid_out_mplane,
	.vidioc_g_crop = vidioc_g_crop,
	.vidioc_reqbufs = vidioc_reqbufs,
	.vidioc_querybuf = vidioc_querybuf,
	.vidioc_qbuf = vidioc_qbuf,
	.vidioc_dqbuf = vidioc_dqbuf,
	.vidioc_expbuf = vidioc_expbuf,
	.vidioc_streamon = vidioc_streamon,
	.vidioc_streamoff = vidioc_streamoff,
};

/**
 * Device operations
 */
static int virtio_vdec_queue_setup(struct vb2_queue *vq,
				   unsigned int *num_buffers,
				   unsigned int *num_planes,
				   unsigned int sizes[],
				   struct device *alloc_devs[])
{
	vdec_debug("Hi");
	/* TODO(keiichiw): Set size */
	*num_planes = 1;
	sizes[0] = SZ_1M;
	return 0;
}

static int virtio_vdec_buf_prepare(struct vb2_buffer *vb)
{
	vdec_debug("Hi");
	/* TODO(keiichiw) */
	return 0;
}

static void virtio_vdec_buf_queue(struct vb2_buffer *vb)
{
	// struct vb2_v4l2_buffer *vbuf = to_vb2_v4l2_buffer(vb);
	// struct virtio_vdec_ctx *ctx = vb2_get_drv_priv(vb->vb2_queue);
	vdec_debug("Hi");
	//v4l2_m2m_buf_queue(ctx->fh.m2m_ctx, vbuf);
}

static int virtio_vdec_start_streaming(struct vb2_queue *q, unsigned int count)
{
	vdec_debug("Hi");
	/* TODO(keiichiw): Implement */
	return 0;
}

static void virtio_vdec_stop_streaming(struct vb2_queue *q)
{
	vdec_debug("Hi");
	/* TODO(keiichiw): Implement */
}

static const struct vb2_ops virtio_vdec_qops = {
	.queue_setup = virtio_vdec_queue_setup,
	.buf_prepare = virtio_vdec_buf_prepare,
	.buf_queue = virtio_vdec_buf_queue,
	.start_streaming = virtio_vdec_start_streaming,
	.stop_streaming = virtio_vdec_stop_streaming,
	.wait_prepare = vb2_ops_wait_prepare,
	.wait_finish = vb2_ops_wait_finish,
};

struct virtio_vdec_buffer {
	struct vb2_v4l2_buffer vb;
	struct list_head list;
};

#define to_virtio_vdec_buffer(ptr)                                             \
	container_of(ptr, struct virtio_vdec_buffer, vb)

static int virtio_vdec_init_vb2_queue(struct vb2_queue *q,
				      struct virtio_vdec_ctx *ctx,
				      enum v4l2_buf_type type)
{
	q->type = type;
	q->io_modes = VB2_MMAP | VB2_DMABUF;
	q->lock = ctx->qlock;
	q->ops = &virtio_vdec_qops;
	q->mem_ops = &vb2_dma_sg_memops;
	q->drv_priv = ctx;
	q->buf_struct_size = sizeof(struct virtio_vdec_buffer);
	q->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_COPY;
	q->dev = &ctx->dev->virt_dev->dev;
	return vb2_queue_init(q);
}

static int virtio_vdec_init_ctx(struct virtio_vdec *dev,
				struct virtio_vdec_ctx *ctx)
{
	int ret = 0;

	vdec_debug("Hi");
	ctx->state = INITIALIZATION;
	ctx->qlock = &dev->qlock;
	/* Initialize src/dst formats */
	ctx->vdec_src_fmt = get_default_format(dev, true);
	ctx->vdec_dst_fmt = get_default_format(dev, false);
	ctx->has_host_session = false;
	ret = virtio_vdec_init_vb2_queue(&ctx->src_vbq, ctx,
					 V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE);
	if (ret) {
		vdec_err(dev, "failed to initialize OUTPUT buffer");
		return ret;
	}
	ret = virtio_vdec_init_vb2_queue(&ctx->dst_vbq, ctx,
					 V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE);
	if (ret) {
		vdec_err(dev, "failed to initialize CAPTURE buffer");
		return ret;
	}
	return 0;
}

static int virtio_vdec_open(struct file *file)
{
	struct virtio_vdec *dev = video_drvdata(file);
	struct virtio_vdec_ctx *ctx = NULL;
	struct v4l2_ctrl_handler *hdl;
	int ret;

	/* Initialize ctx */
	ctx = kzalloc(sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;
	v4l2_fh_init(&ctx->fh, video_devdata(file));
	file->private_data = &ctx->fh;
	/*  hdl */
	ctx->dev = dev;
	hdl = &ctx->hdl;
	v4l2_ctrl_handler_init(hdl, 4);
	if (hdl->error) {
		v4l2_ctrl_handler_free(hdl);
		kfree(ctx);
		return hdl->error;
	}
	ctx->fh.ctrl_handler = hdl;
	v4l2_ctrl_handler_setup(hdl);
	v4l2_fh_add(&ctx->fh);
	ret = virtio_vdec_init_ctx(dev, ctx);
	if (ret) {
		vdec_err(dev, "failed to initialize ctx");
		return ret;
	}
	return 0;
}

static int virtio_vdec_release(struct file *file)
{
	const struct virtio_vdec_ctx *ctx = file2ctx(file);
	struct virtio_vdec *dev = ctx->dev;
	struct host_req_subscription sub;
	int ret;

	vdec_debug("Hi");

	/**
	 * TODO(keiichiw): free all allocated memories
	 **/

	if (!ctx->has_host_session)
		return 0;

	/* Close host-side instance */
	init_host_req_subscription_close(&sub, ctx->instance_id);
	register_subscription(dev, &sub);
	ret = vdec_send_request_close(ctx);
	if (ret)
		return ret;
	wait_for_subscribed_request(&sub);
	return 0;
}

static int virtio_vdec_mmap(struct file *file, struct vm_area_struct *vma)
{
	/*
	 * TODO(keiichiw):
	 * Use v4l2_m2m_fop_mmap, which causes NULL pointer dereference in
	 * the current implementation.
	 */
	vdec_debug("Hi");
	return 0;
}

static const struct v4l2_file_operations virtio_vdec_fops = {
	.owner = THIS_MODULE,
	.open = virtio_vdec_open,
	.release = virtio_vdec_release,
	.unlocked_ioctl = video_ioctl2,
	.poll = v4l2_m2m_fop_poll,
	.mmap = virtio_vdec_mmap,
};

static int fill_supported_format(struct virtio_vdec *dev)
{
	struct host_req_subscription sub;
	int ret;

	init_host_req_subscription_query(&sub);
	register_subscription(dev, &sub);
	ret = vdec_send_request_query(dev);
	if (ret)
		return ret;
	wait_for_subscribed_request(&sub);
	return 0;
}

static int init_virtqueues(struct virtio_device *vdev, struct virtio_vdec *dev)
{
	vq_callback_t *callbacks[] = { vq_in_cb, NULL };
	static const char *const names[] = { "in", "out" };
	struct virtqueue *vqs[2];
	int ret;

	/* Initialize virtqueues */
	ret = virtio_find_vqs(vdev, 2, vqs, callbacks, names, NULL);
	if (ret) {
		dev_err(&vdev->dev, "failed to find virtio vdec queues: %d",
			ret);
		return ret;
	}
	dev->vq_in = vqs[0];
	dev->vq_out = vqs[1];

	mutex_init(&dev->vq_in_lock);
	mutex_init(&dev->vq_out_lock);

	INIT_WORK(&dev->vq_in_work, vq_in_work_handler);
	INIT_WORK(&dev->vq_out_work, vq_out_work_handler);

	return 0;
}

static int virtvdec_probe(struct virtio_device *virt_dev)
{
	int i;
	int ret;
	struct virtio_vdec *dev;
	struct video_device *vid_dev;

	dev = devm_kzalloc(&virt_dev->dev, sizeof(*dev), GFP_KERNEL);
	if (!dev)
		return -ENOMEM;
	virt_dev->priv = dev;
	dev->virt_dev = virt_dev;
	/* Initialize counters */
	dev->buffer_count = 0;
	dev->instance_count = 0;
	for (i = 0; i < VIRTIO_VDEC_MAX_INSTANCE_NUM; ++i)
		dev->instance2ctx[i] = NULL;
	/*  Initialize video device (mimic go2001 driver in v3.14) */
	mutex_init(&dev->vdec_lock);
	mutex_init(&dev->qlock);
	vid_dev = &dev->dec_vdev;
	strlcpy(vid_dev->name, "virtio-vdec", sizeof(vid_dev->name));
	vid_dev->v4l2_dev = &dev->v4l2_dev;
	vid_dev->fops = &virtio_vdec_fops;
	vid_dev->device_caps = V4L2_CAP_VIDEO_M2M_MPLANE | V4L2_CAP_STREAMING;
	vid_dev->vfl_dir = VFL_DIR_M2M;
	vid_dev->ioctl_ops = &virtio_vdec_ioctl_dec_ops;
	vid_dev->lock = &dev->vdec_lock;
	vid_dev->release = video_device_release_empty;
	video_set_drvdata(vid_dev, dev);

	/*  Initialize Virtio device */
	ret = init_virtqueues(virt_dev, dev);
	if (ret)
		return ret;

	INIT_LIST_HEAD(&dev->host_req_subscriptions);

	/* Query capability via virtio */
	/* lock is unneeded as we have unique ownership here */
	ret = init_inqueue_locked(dev->vq_in);
	if (ret) {
		dev_err(&virt_dev->dev, "failed to fill in virtqueue: %d", ret);
		return ret;
	}
	virtio_device_ready(virt_dev);
	virtqueue_kick(dev->vq_in);
	ret = fill_supported_format(dev);
	if (ret)
		return ret;

	dma_coerce_mask_and_coherent(&virt_dev->dev, DMA_BIT_MASK(64));

	/* Register */
	ret = v4l2_device_register(&virt_dev->dev, &dev->v4l2_dev);
	if (ret) {
		dev_err(&virt_dev->dev, "failed registering V4L2 device\n");
		return ret;
	}

	ret = video_register_device(vid_dev, VFL_TYPE_GRABBER, 0);
	if (ret) {
		dev_err(&virt_dev->dev, "failed registering video device: %d\n",
			ret);
		goto unregister_v4l2_device;
	}

	v4l2_info(&dev->v4l2_dev, "Device registered as /dev/video%d\n",
		  vid_dev->num);

	return 0;
unregister_v4l2_device:
	v4l2_device_unregister(&dev->v4l2_dev);
	mutex_destroy(&dev->vdec_lock);
	return ret;
}

static void virtvdec_remove(struct virtio_device *virt_dev)
{
	/* TODO(keiichiw): implement */
}

static struct virtio_device_id id_table[] = {
	{ VIRTIO_ID_VDEC, VIRTIO_DEV_ANY_ID },
	{ 0 },
};

static struct virtio_driver virtio_vdec_driver = {
	.driver.name = KBUILD_MODNAME,
	.driver.owner = THIS_MODULE,
	.id_table = id_table,
	.probe = virtvdec_probe,
	.remove = virtvdec_remove,
};

module_virtio_driver(virtio_vdec_driver);
MODULE_DEVICE_TABLE(virtio, id_table);
MODULE_DESCRIPTION("Virtio video decoder driver");
MODULE_AUTHOR("Keiichi Watanabe <keiichiw@chromium.org>");
MODULE_LICENSE("GPL v2");
