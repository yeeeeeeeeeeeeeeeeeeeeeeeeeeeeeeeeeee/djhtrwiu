/*
 * Virtio Video Decode Driver
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 */

#include <linux/pci_ids.h>
#include <linux/module.h>
#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/nsproxy.h>
#include <linux/net.h>

#include <linux/socket.h>
#include <linux/vm_sockets.h>

#include <linux/videodev2.h>
#include <media/v4l2-ioctl.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-mem2mem.h>
#include <media/v4l2-device.h>
#include <media/v4l2-event.h>
#include <media/videobuf2-vmalloc.h>

#include <linux/virtio_ids.h>
#include <linux/virtio_config.h>
#include <linux/virtio_ring.h>
#include <linux/virtio_pci.h>
#include <linux/virtio_vdec.h>

#define VIRTIO_VDEC_NAME     "virtio_vdec"

#define vdec_debug(fmt, args...)				\
	pr_err("%s: %d: " fmt,					\
	       __func__, __LINE__, ##args)			\

struct virtio_vdec {
	struct virtio_device *virt_dev;
	struct video_device dec_vdev;
	struct v4l2_device v4l2_dev;

	struct virtio_vdec_format_desc coded_formats[VIRTIO_VDEC_NUM_FORMATS];
	struct virtio_vdec_format_desc raw_formats[VIRTIO_VDEC_NUM_FORMATS];


	struct mutex vq_locks[VIRTIO_VDEC_QUEUE_COUNT];
	struct virtqueue *vqs[VIRTIO_VDEC_QUEUE_COUNT];
	struct work_struct in_vq_work;
	struct work_struct out_vq_work;

	wait_queue_head_t out_waitq;

	struct mutex vdec_lock;
};

static inline struct virtio_vdec *to_vd_device(struct virtio_device *virt_dev)
{
	return container_of(virt_dev, struct virtio_vdec, virt_dev);
}

struct virtio_vdec_ctx {
	struct v4l2_fh			fh;
	struct virtio_vdec	*dev;
	struct v4l2_ctrl_handler	hdl;
};

static inline struct virtio_vdec_ctx *file2ctx(struct file *file)
{
	return container_of(file->private_data, struct virtio_vdec_ctx, fh);
}

static int virtio_vdec_open(struct file *file)
{
	struct video_device *vfd = video_devdata(file);
	struct virtio_vdec *vd_dev = video_drvdata(file);
	struct virtio_vdec_ctx *ctx = NULL;
	struct v4l2_ctrl_handler *hdl;
	int rc = 0;

	vdec_debug("Hi");

	if (mutex_lock_interruptible(vfd->lock))
		return -ERESTARTSYS;

	ctx = kzalloc(sizeof(*ctx), GFP_KERNEL);
	if (!ctx) {
		rc = -ENOMEM;
		goto open_unlock;
	}

	v4l2_fh_init(&ctx->fh, video_devdata(file));
	file->private_data = &ctx->fh;

	ctx->dev = vd_dev;
	hdl = &ctx->hdl;
	v4l2_ctrl_handler_init(hdl, 4);
	if (hdl->error) {
		rc = hdl->error;
		v4l2_ctrl_handler_free(hdl);
		kfree(ctx);
		goto open_unlock;
	}

	ctx->fh.ctrl_handler = hdl;
	v4l2_ctrl_handler_setup(hdl);
	v4l2_fh_add(&ctx->fh);

open_unlock:
	mutex_unlock(vfd->lock);
	return rc;
}

static void vq_in_cb(struct virtqueue *vq)
{
	vdec_debug("Hi");
}

static void vq_out_cb(struct virtqueue *vq)
{
	struct virtio_vdec *vd = vq->vdev->priv;

	vdec_debug("Hi");
	schedule_work(&vd->out_vq_work);

}


static void vq_in_work_handler(struct work_struct *work)
{
	vdec_debug("Hi");
}

static void vq_out_work_handler(struct work_struct *work)
{
	struct virtio_vdec *vd = container_of(work, struct virtio_vdec,
					       out_vq_work);
	struct virtqueue *vq = vd->vqs[VIRTIO_VDEC_VQ_OUT];
	struct mutex *vq_lock = &vd->vq_locks[VIRTIO_VDEC_VQ_OUT];
	unsigned int len;
	struct completion *finish_completion;
	bool wake_waitq = false;

	vdec_debug("Hi");

	mutex_lock(vq_lock);
	while ((finish_completion = virtqueue_get_buf(vq, &len)) != NULL) {
		vdec_debug("virtqueue_get_buf: len = %d\n", len);
		wake_waitq = true;
		complete(finish_completion);
	}
	mutex_unlock(vq_lock);

	if (wake_waitq)
		wake_up_interruptible_all(&vd->out_waitq);
}

static int vq_return_inbuf_locked(struct virtqueue *vq, void *buffer)
{
	int ret;
	struct scatterlist sg[1];

	sg_init_one(sg, buffer, PAGE_SIZE);

	ret = virtqueue_add_inbuf(vq, sg, 1, buffer, GFP_KERNEL);
	if (ret) {
		vdec_debug("virtio_vdec: failed to give inbuf to host: %d\n",
			   ret);
		return ret;
	}

	return 0;
}

static int vq_fill_locked(struct virtqueue *vq)
{
	void *buffer;
	int ret = 0;

	while (vq->num_free > 0) {
		buffer = kmalloc(PAGE_SIZE, GFP_KERNEL);
		if (!buffer) {
			ret = -ENOMEM;
			goto clear_queue;
		}

		ret = vq_return_inbuf_locked(vq, buffer);
		if (ret)
			goto clear_queue;
	}

	return 0;

clear_queue:
	while ((buffer = virtqueue_detach_unused_buf(vq)))
		kfree(buffer);
	return ret;
}

static const struct v4l2_file_operations virtio_vdec_fops = {
	.owner = THIS_MODULE,
	.open = virtio_vdec_open,
	//.release = virtio_vdec_release,
	.unlocked_ioctl = video_ioctl2,
	//.poll = virtio_vdec_poll,
	//.mmap = virtio_vdec_mmap,
};

// Send (copy-n-paste from virtio_wl and simplified)
static int vq_queue_out(struct virtio_vdec *vd,
			struct scatterlist *out_sg,
			struct scatterlist *in_sg,
			struct completion *finish_completion,
			bool nonblock)
{
	struct virtqueue *vq = vd->vqs[VIRTIO_VDEC_VQ_OUT];
	struct mutex *vq_lock = &vd->vq_locks[VIRTIO_VDEC_VQ_OUT];
	struct scatterlist *sgs[] = { out_sg, in_sg };
	int ret = 0;

	vdec_debug("Hi");

	mutex_lock(vq_lock);
	while ((ret = virtqueue_add_sgs(vq, sgs, 1, 1, finish_completion,
					GFP_KERNEL)) == -ENOSPC) {
		vdec_debug("failed to add_sgs");
		mutex_unlock(vq_lock);
		if (nonblock)
			return -EAGAIN;
		if (!wait_event_timeout(vd->out_waitq, vq->num_free > 0, HZ))
			return -EBUSY;
		mutex_lock(vq_lock);
	}

	vdec_debug("kick");
	if (!ret)
		virtqueue_kick(vq);
	mutex_unlock(vq_lock);

	return ret;
}

static int vdec_send_request(struct virtio_vdec *vd_dev, u32 req_type,
			     struct virtio_vdec_resp *vdec_resp)
{
	int ret;
	struct completion finish_completion;
	struct virtio_vdec_req *vdec_req;
	struct scatterlist out_sg;
	struct scatterlist in_sg;

	vdec_req = kzalloc(sizeof(*vdec_req), GFP_KERNEL);
	if (!vdec_req)
		return -1;

	vdec_req->type = req_type;

	init_completion(&finish_completion);
	sg_init_one(&out_sg, vdec_req, sizeof(*vdec_req));

	sg_init_one(&in_sg, vdec_resp, sizeof(*vdec_resp));
	ret = vq_queue_out(vd_dev, &out_sg, &in_sg, &finish_completion,
			   false /* blocking */);
	wait_for_completion(&finish_completion);

	kfree(vdec_req);
	return 0;
}

static int vidioc_querycap(struct file *file, void *priv,
			   struct v4l2_capability *cap)
{
	strlcpy(cap->driver, VIRTIO_VDEC_NAME, sizeof(cap->driver));
	strlcpy(cap->card, "virtio video codec", sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info), "PCI: virtio-vdec");

	cap->device_caps = V4L2_CAP_VIDEO_M2M_MPLANE | V4L2_CAP_STREAMING;
	cap->capabilities = cap->device_caps | V4L2_CAP_DEVICE_CAPS;

	return 0;
}

static struct virtio_vdec_format_desc *find_format(struct virtio_vdec *dev,
						   u32 fourcc)
{
	struct virtio_vdec_format_desc *fmt;
	int i;

	for (i = 0; i < VIRTIO_VDEC_NUM_FORMATS; i++) {
		fmt = &dev->coded_formats[i];
		if (fmt->mask == 0)
			continue;
		if (fmt->fourcc == fourcc)
			return fmt;
	}

	return NULL;
}

static int vidioc_enum_framesizes(struct file *file, void *prov,
				  struct v4l2_frmsizeenum *fsize)
{
	struct virtio_vdec *vd_dev = file2ctx(file)->dev;
	struct virtio_vdec_format_desc *fmt;

	if (fsize->index != 0) {
		vdec_debug("invalid frame size index (expected 0, got %d)\n",
			   fsize->index);
		return -EINVAL;
	}

	fmt = find_format(vd_dev, fsize->pixel_format);
	if (!fmt) {
		vdec_debug("unsupported bitstream format (%08x)\n",
			   fsize->pixel_format);
		return -EINVAL;
	}

	fsize->type = V4L2_FRMSIZE_TYPE_STEPWISE;

	fsize->stepwise.min_width  = fmt->width.min;
	fsize->stepwise.max_width  = fmt->width.max;
	fsize->stepwise.step_width = fmt->width.step;

	fsize->stepwise.min_height  = fmt->height.min;
	fsize->stepwise.max_height  = fmt->height.max;
	fsize->stepwise.step_height = fmt->height.step;

	return 0;
}

static const struct v4l2_ioctl_ops virtio_vdec_ioctl_dec_ops = {
	.vidioc_querycap = vidioc_querycap,
	.vidioc_enum_framesizes = vidioc_enum_framesizes,
};

static int virtvdec_probe(struct virtio_device *virt_dev)
{
	int i;
	int ret;
	struct virtio_vdec *vd;
	struct video_device *vid_dev;
	vq_callback_t *vq_callbacks[] = { vq_in_cb, vq_out_cb };
	static const char * const vq_names[] = { "in", "out" };

	struct virtio_vdec_resp *vdec_resp;

	if (!virt_dev->config->get) {
		dev_err(&virt_dev->dev, "%s failure: config access disabled\n",
			__func__);
		return -EINVAL;
	}

	vd = kzalloc(sizeof(struct virtio_vdec), GFP_KERNEL);
	if (!vd)
		return -ENOMEM;

	virt_dev->priv = vd;
	vd->virt_dev = virt_dev;

	// Initialize video device
	// mimic go2001 driver in v3.14
	mutex_init(&vd->vdec_lock);

	vid_dev = &vd->dec_vdev;
	strlcpy(vid_dev->name, "virtio-vdec-dec", sizeof(vid_dev->name));
	vid_dev->v4l2_dev = &vd->v4l2_dev;
	//vid_dev->vfl_dir = TODO;
	vid_dev->fops = &virtio_vdec_fops;
	vid_dev->ioctl_ops = &virtio_vdec_ioctl_dec_ops;
	vid_dev->lock = &vd->vdec_lock;
	vid_dev->release = video_device_release_empty;
	video_set_drvdata(vid_dev, vd);
	ret = video_register_device(vid_dev, VFL_TYPE_GRABBER, 0);
	if (ret)
		goto unregister_v4l2_device;
	v4l2_info(&vd->v4l2_dev,
		  "Device registered as /dev/video%d\n", vid_dev->num);

	// Initialize Virtio device (mimic virtio_wl)
	for (i = 0; i < VIRTIO_VDEC_QUEUE_COUNT; i++)
		mutex_init(&vd->vq_locks[i]);

	ret = virtio_find_vqs(virt_dev, 2, vd->vqs, vq_callbacks,
			      vq_names, NULL);
	if (ret) {
		pr_warn("virtio_vdec: failed to find virtio vdec queues: %d\n",
			ret);
		goto unregister_video_device_dec;
	}

	INIT_WORK(&vd->in_vq_work, vq_in_work_handler);
	INIT_WORK(&vd->out_vq_work, vq_out_work_handler);
	init_waitqueue_head(&vd->out_waitq);


	/* lock is unneeded as we have unique ownership
	 * TODO(keiichiw): Is this correct?
	 */
	ret = vq_fill_locked(vd->vqs[VIRTIO_VDEC_VQ_IN]);
	if (ret) {
		pr_warn("virtio_vdec: failed to fill in virtqueue: %d", ret);
		goto unregister_video_device_dec;
	}

	virtio_device_ready(virt_dev);
	virtqueue_kick(vd->vqs[VIRTIO_VDEC_VQ_IN]);


	// Request query
	vdec_resp = kzalloc(sizeof(*vdec_resp), GFP_KERNEL);
	if (!vdec_resp)
		return -1;

	vdec_send_request(vd, VIRTIO_VDEC_REQ_QUERY, vdec_resp);

	memcpy(vd->coded_formats, &vdec_resp->query.coded_formats,
	       sizeof(vd->coded_formats));
	memcpy(vd->raw_formats, &vdec_resp->query.raw_formats,
	       sizeof(vd->raw_formats));

	kfree(vdec_resp);

	return 0;

unregister_video_device_dec:
	video_unregister_device(&vd->dec_vdev);
unregister_v4l2_device:
	v4l2_device_unregister(&vd->v4l2_dev);
	return ret;
}

static void virtvdec_remove(struct virtio_device *virt_dev)
{
}

static struct virtio_device_id id_table[] = {
	{ VIRTIO_ID_VDEC, VIRTIO_DEV_ANY_ID },
	{ 0 },
};

static struct virtio_driver virtio_vdec_driver = {
	.driver.name =	KBUILD_MODNAME,
	.driver.owner =	THIS_MODULE,
	.id_table =	id_table,
	.probe =	virtvdec_probe,
	.remove =	virtvdec_remove,
};

module_virtio_driver(virtio_vdec_driver);
MODULE_DEVICE_TABLE(virtio, id_table);
MODULE_DESCRIPTION("Virtio video decode driver");
MODULE_AUTHOR("Keiichi Watanabe <keiichiw@chromium.org>");
MODULE_LICENSE("GPL");
