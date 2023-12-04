// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright 2023 Google LLC.
 * Author: Paweł Anikiel <panikiel@google.com>
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/of.h>

#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/interrupt.h>

#include <linux/videodev2.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-dv-timings.h>
#include <media/v4l2-event.h>
#include <media/v4l2-ioctl.h>
#include <media/videobuf2-dma-contig.h>

#include "chv3-fb.h"

#define FB_EN		0x00
#define FB_HEIGHT	0x04
#define FB_WIDTH	0x08
#define FB_BUFFERA	0x0c
#define FB_BUFFERB	0x10
#define FB_BUFFERSIZE	0x14
#define FB_RESET	0x18
#define FB_ERRORSTATUS	0x1c
#define FB_IOCOLOR	0x20
#define FB_IODATARATE	0x24
#define FB_IOPIXELMODE	0x28
#define FB_SYNCPOLARITY	0x2c
#define FB_DMAFORMAT	0x30
#define FB_DMAFORMAT_8BPC		0x0
#define FB_DMAFORMAT_10BPC_UPPER	0x1
#define FB_DMAFORMAT_10BPC_LOWER	0x2
#define FB_DMAFORMAT_12BPC_UPPER	0x3
#define FB_DMAFORMAT_12BPC_LOWER	0x4
#define FB_DMAFORMAT_16BPC		0x5
#define FB_DMAFORMAT_RAW		0x6
#define FB_DMAFORMAT_8BPC_LEGACY	0x7
#define FB_VERSION	0x34
#define FB_VERSION_CURRENT	0xc0fb0001
#define FB_IRQ_MASK	0x8
#define FB_IRQ_CLR	0xc
#define FB_IRQ_ALL	0xf
#define FB_IRQ_BUFF0		(1 << 0)
#define FB_IRQ_BUFF1		(1 << 1)
#define FB_IRQ_RESOLUTION	(1 << 2)
#define FB_IRQ_ERROR		(1 << 3)

struct chv3_fb_buffer {
	struct vb2_v4l2_buffer vb;
	struct list_head link;
};

static void fb_set_format_resolution(struct chv3_fb *fb, u32 width, u32 height)
{
	int bytes_per_pixel;

	if (fb->fmt.pixelformat == V4L2_PIX_FMT_RGB24)
		bytes_per_pixel = 3;
	else
		bytes_per_pixel = 4;

	fb->fmt.width = width;
	fb->fmt.height = height;
	fb->fmt.bytesperline = width * bytes_per_pixel;
	fb->fmt.sizeimage = fb->fmt.bytesperline * height;
}

/*
 * The video interface has hardware counters which expose the width and
 * height of the current video stream. It can't reliably detect if the stream
 * is present or not, so this is only used as a fallback in the case where
 * we don't have access to the decoder hardware.
 */

static int fb_query_dv_timings_fallback(struct chv3_fb *fb, struct v4l2_dv_timings *timings)
{
	u32 width, height;

	width  = readl(fb->iobase + FB_WIDTH);
	height = readl(fb->iobase + FB_HEIGHT);
	if (width == 0 || height == 0)
		return -ENOLINK;

	memset(timings, 0, sizeof(*timings));
	timings->type = V4L2_DV_BT_656_1120;
	timings->bt.width  = width;
	timings->bt.height = height;

	return 0;
}

static int fb_query_dv_timings(struct chv3_fb *fb, struct v4l2_dv_timings *timings)
{
	struct chv3_fb_receiver *rec = &fb->receiver;

	if (rec->ops->query_dv_timings)
		return rec->ops->query_dv_timings(rec->priv, rec->index, timings);
	else
		return fb_query_dv_timings_fallback(fb, timings);
}

static void fb_set_current_dv_timings(struct chv3_fb *fb)
{
	struct v4l2_dv_timings timings;
	int res;

	res = fb_query_dv_timings(fb, &timings);
	if (res)
		return;

	fb->timings = timings;
	fb_set_format_resolution(fb, timings.bt.width, timings.bt.height);
}

/* v4l2 ioctls */

static int vidioc_querycap(struct file *file, void *fh,
			   struct v4l2_capability *cap)
{
	strscpy(cap->driver, "chv3-video", sizeof(cap->driver));
	strscpy(cap->card, "Chameleon v3 video", sizeof(cap->card));

	return 0;
}

static int vidioc_g_fmt_vid_cap(struct file *file, void *fh,
				struct v4l2_format *fmt)
{
	struct chv3_fb *fb = video_drvdata(file);

	fmt->fmt.pix = fb->fmt;

	return 0;
}

static int vidioc_enum_fmt_vid_cap(struct file *file, void *fh,
				   struct v4l2_fmtdesc *fmt)
{
	struct chv3_fb *fb = video_drvdata(file);

	if (fmt->index != 0)
		return -EINVAL;

	fmt->flags = 0;
	fmt->pixelformat = fb->fmt.pixelformat;

	return 0;
}

static int vidioc_enum_framesizes(struct file *file, void *fh,
				  struct v4l2_frmsizeenum *frm)
{
	struct chv3_fb *fb = video_drvdata(file);

	if (frm->index != 0)
		return -EINVAL;

	if (frm->pixel_format != fb->fmt.pixelformat)
		return -EINVAL;

	frm->type = V4L2_FRMSIZE_TYPE_DISCRETE;
	frm->discrete.width  = fb->fmt.width;
	frm->discrete.height = fb->fmt.height;

	return 0;
}

static int vidioc_g_input(struct file *file, void *fh, unsigned int *index)
{
	*index = 0;

	return 0;
}

static int vidioc_s_input(struct file *file, void *fh, unsigned int index)
{
	if (index != 0)
		return -EINVAL;

	return 0;
}

static int vidioc_enum_input(struct file *file, void *fh,
			     struct v4l2_input *input)
{
	if (input->index != 0)
		return -EINVAL;

	strscpy(input->name, "input0", sizeof(input->name));
	input->type = V4L2_INPUT_TYPE_CAMERA;
	input->capabilities = V4L2_IN_CAP_DV_TIMINGS;

	return 0;
}

static int vidioc_g_edid(struct file *file, void *fh,
			 struct v4l2_edid *edid)
{
	struct chv3_fb *fb = video_drvdata(file);
	struct chv3_fb_receiver *rec = &fb->receiver;

	if (rec->ops->g_edid)
		return rec->ops->g_edid(rec->priv, rec->index, edid);
	else
		return -ENOTTY;
}

static int vidioc_s_edid(struct file *file, void *fh,
			 struct v4l2_edid *edid)
{
	struct chv3_fb *fb = video_drvdata(file);
	struct chv3_fb_receiver *rec = &fb->receiver;

	if (rec->ops->s_edid)
		return rec->ops->s_edid(rec->priv, rec->index, edid);
	else
		return -ENOTTY;
}

static int vidioc_s_dv_timings(struct file *file, void *fh,
			       struct v4l2_dv_timings *timings)
{
	struct chv3_fb *fb = video_drvdata(file);

	if (timings->bt.width == fb->timings.bt.width &&
	    timings->bt.height == fb->timings.bt.height)
		return 0;

	if (vb2_is_busy(&fb->queue))
		return -EBUSY;

	fb->timings = *timings;
	fb_set_format_resolution(fb, timings->bt.width, timings->bt.height);

	return 0;
}

static int vidioc_g_dv_timings(struct file *file, void *fh,
			       struct v4l2_dv_timings *timings)
{
	struct chv3_fb *fb = video_drvdata(file);

	*timings = fb->timings;

	return 0;
}

static int vidioc_query_dv_timings(struct file *file, void *fh,
				   struct v4l2_dv_timings *timings)
{
	struct chv3_fb *fb = video_drvdata(file);

	return fb_query_dv_timings(fb, timings);
}

static int vidioc_enum_dv_timings(struct file *file, void *fh,
				  struct v4l2_enum_dv_timings *timings)
{
	struct chv3_fb *fb = video_drvdata(file);
	struct chv3_fb_receiver *rec = &fb->receiver;

	return rec->ops->enum_dv_timings(rec->priv, timings);
}

static int vidioc_dv_timings_cap(struct file *file, void *fh,
				 struct v4l2_dv_timings_cap *cap)
{
	struct chv3_fb *fb = video_drvdata(file);
	struct chv3_fb_receiver *rec = &fb->receiver;

	return rec->ops->dv_timings_cap(rec->priv, cap);
}


static int vidioc_subscribe_event(struct v4l2_fh *fh,
				  const struct v4l2_event_subscription *sub)
{
	switch (sub->type) {
	case V4L2_EVENT_SOURCE_CHANGE:
		return v4l2_src_change_event_subscribe(fh, sub);
	}

	return v4l2_ctrl_subscribe_event(fh, sub);
}

static const struct v4l2_ioctl_ops fb_v4l2_ioctl_ops = {
	.vidioc_querycap = vidioc_querycap,

	.vidioc_enum_fmt_vid_cap = vidioc_enum_fmt_vid_cap,
	.vidioc_g_fmt_vid_cap = vidioc_g_fmt_vid_cap,
	.vidioc_s_fmt_vid_cap = vidioc_g_fmt_vid_cap,
	.vidioc_try_fmt_vid_cap = vidioc_g_fmt_vid_cap,

	.vidioc_enum_framesizes = vidioc_enum_framesizes,

	.vidioc_enum_input = vidioc_enum_input,
	.vidioc_g_input = vidioc_g_input,
	.vidioc_s_input = vidioc_s_input,
	.vidioc_g_edid = vidioc_g_edid,
	.vidioc_s_edid = vidioc_s_edid,

	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_expbuf = vb2_ioctl_expbuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,

	.vidioc_s_dv_timings = vidioc_s_dv_timings,
	.vidioc_g_dv_timings = vidioc_g_dv_timings,
	.vidioc_query_dv_timings = vidioc_query_dv_timings,
	.vidioc_enum_dv_timings = vidioc_enum_dv_timings,
	.vidioc_dv_timings_cap = vidioc_dv_timings_cap,

	.vidioc_subscribe_event = vidioc_subscribe_event,
	.vidioc_unsubscribe_event = v4l2_event_unsubscribe,

};

/* videobuf2 operations */

static int fb_queue_setup(struct vb2_queue *q,
		       unsigned int *nbuffers, unsigned int *nplanes,
		       unsigned int sizes[], struct device *alloc_devs[])
{
	struct chv3_fb *fb = vb2_get_drv_priv(q);

	if (*nplanes) {
		if (sizes[0] < fb->fmt.sizeimage)
			return -EINVAL;
		return 0;
	}
	*nplanes = 1;
	sizes[0] = fb->fmt.sizeimage;

	return 0;
}

/*
 * There are two address registers: BUFFERA and BUFFERB. The framebuffer
 * alternates writing between them (i.e. even frames go to BUFFERA, odd
 * ones to BUFFERB).
 *
 *  (buffer queue) >     QUEUED ---> QUEUED ---> QUEUED ---> ...
 *                       BUFFERA     BUFFERB
 *  (hw writing to this) ^
 *                (and then to this) ^
 *
 * The buffer swapping happens at irq time. When an irq comes, the next
 * frame is already assigned an address in the buffer queue. This gives
 * the irq handler a whole frame's worth of time to update the buffer
 * address register.
 */

static dma_addr_t fb_buffer_dma_addr(struct chv3_fb_buffer *buf)
{
	return vb2_dma_contig_plane_dma_addr(&buf->vb.vb2_buf, 0);
}

static void fb_start_frame(struct chv3_fb *fb, struct chv3_fb_buffer *buf)
{
	fb->writing_to_a = 1;
	writel(fb_buffer_dma_addr(buf), fb->iobase + FB_BUFFERA);
	writel(1, fb->iobase + FB_EN);
}

static void fb_next_frame(struct chv3_fb *fb, struct chv3_fb_buffer *buf)
{
	u32 reg = fb->writing_to_a ? FB_BUFFERB : FB_BUFFERA;

	writel(fb_buffer_dma_addr(buf), fb->iobase + reg);
}

static int fb_start_streaming(struct vb2_queue *q, unsigned int count)
{
	struct chv3_fb *fb = vb2_get_drv_priv(q);
	struct chv3_fb_buffer *buf;
	unsigned long flags;

	fb->sequence = 0;
	writel(fb->fmt.sizeimage, fb->iobase + FB_BUFFERSIZE);

	spin_lock_irqsave(&fb->bufs_lock, flags);
	buf = list_first_entry_or_null(&fb->bufs, struct chv3_fb_buffer, link);
	if (buf) {
		fb_start_frame(fb, buf);
		if (!list_is_last(&buf->link, &fb->bufs))
			fb_next_frame(fb, list_next_entry(buf, link));
	}
	spin_unlock_irqrestore(&fb->bufs_lock, flags);

	return 0;
}

static void fb_stop_streaming(struct vb2_queue *q)
{
	struct chv3_fb *fb = vb2_get_drv_priv(q);
	struct chv3_fb_buffer *buf;
	unsigned long flags;

	writel(0, fb->iobase + FB_EN);

	spin_lock_irqsave(&fb->bufs_lock, flags);
	list_for_each_entry(buf, &fb->bufs, link)
		vb2_buffer_done(&buf->vb.vb2_buf, VB2_BUF_STATE_ERROR);
	INIT_LIST_HEAD(&fb->bufs);
	spin_unlock_irqrestore(&fb->bufs_lock, flags);
}

static struct chv3_fb_buffer *to_chv3_fb_buffer(struct vb2_v4l2_buffer *b)
{
	return container_of(b, struct chv3_fb_buffer, vb);
}

static void fb_buf_queue(struct vb2_buffer *vb)
{
	struct chv3_fb *fb = vb2_get_drv_priv(vb->vb2_queue);
	struct vb2_v4l2_buffer *v4l2_buf = to_vb2_v4l2_buffer(vb);
	struct chv3_fb_buffer *buf = to_chv3_fb_buffer(v4l2_buf);
	bool first, second;
	unsigned long flags;

	spin_lock_irqsave(&fb->bufs_lock, flags);
	first = list_empty(&fb->bufs);
	second = list_is_singular(&fb->bufs);
	list_add_tail(&buf->link, &fb->bufs);
	if (vb2_is_streaming(vb->vb2_queue)) {
		if (first)
			fb_start_frame(fb, buf);
		else if (second)
			fb_next_frame(fb, buf);
	}
	spin_unlock_irqrestore(&fb->bufs_lock, flags);
}

static const struct vb2_ops fb_vb2_ops = {
	.queue_setup = fb_queue_setup,
	.wait_prepare = vb2_ops_wait_prepare,
	.wait_finish = vb2_ops_wait_finish,
	.start_streaming = fb_start_streaming,
	.stop_streaming = fb_stop_streaming,
	.buf_queue = fb_buf_queue,
};

/* file operations */

static int fb_open(struct file *file)
{
	struct chv3_fb *fb = video_drvdata(file);
	int res;

	mutex_lock(&fb->fb_lock);
	res = v4l2_fh_open(file);
	if (!res) {
		if (v4l2_fh_is_singular_file(file))
			fb_set_current_dv_timings(fb);
	}
	mutex_unlock(&fb->fb_lock);

	return res;
}

static const struct v4l2_file_operations fb_v4l2_fops = {
	.owner = THIS_MODULE,
	.open = fb_open,
	.release = vb2_fop_release,
	.unlocked_ioctl = video_ioctl2,
	.mmap = vb2_fop_mmap,
	.poll = vb2_fop_poll,
};

/* irq handling */

static void fb_frame_irq(struct chv3_fb *fb)
{
	struct chv3_fb_buffer *buf;

	spin_lock(&fb->bufs_lock);

	buf = list_first_entry_or_null(&fb->bufs, struct chv3_fb_buffer, link);
	if (!buf)
		goto empty;
	list_del(&buf->link);

	vb2_set_plane_payload(&buf->vb.vb2_buf, 0, fb->fmt.sizeimage);
	buf->vb.vb2_buf.timestamp = ktime_get_ns();
	buf->vb.sequence = fb->sequence++;
	buf->vb.field = V4L2_FIELD_NONE;
	vb2_buffer_done(&buf->vb.vb2_buf, VB2_BUF_STATE_DONE);

	buf = list_first_entry_or_null(&fb->bufs, struct chv3_fb_buffer, link);
	if (buf) {
		fb->writing_to_a = !fb->writing_to_a;
		if (!list_is_last(&buf->link, &fb->bufs))
			fb_next_frame(fb, list_next_entry(buf, link));
	} else {
		writel(0, fb->iobase + FB_EN);
	}
empty:
	spin_unlock(&fb->bufs_lock);
}

static void fb_resolution_irq(struct chv3_fb *fb)
{
	static const struct v4l2_event event = {
		.type = V4L2_EVENT_SOURCE_CHANGE,
		.u.src_change.changes = V4L2_EVENT_SRC_CH_RESOLUTION,
	};

	v4l2_event_queue(&fb->vdev, &event);
	if (vb2_is_streaming(&fb->queue))
		vb2_queue_error(&fb->queue);
}

static irqreturn_t fb_isr(int irq, void *data)
{
	struct chv3_fb *fb = data;
	unsigned int reg;

	reg = readl(fb->iobase_irq + FB_IRQ_CLR);
	if (!reg)
		return IRQ_NONE;

	if (reg & (FB_IRQ_BUFF0 | FB_IRQ_BUFF1))
		fb_frame_irq(fb);
	if (reg & FB_IRQ_RESOLUTION)
		fb_resolution_irq(fb);
	if (reg & FB_IRQ_ERROR) {
		dev_warn(fb->dev, "framebuffer error: 0x%x\n",
		       readl(fb->iobase + FB_ERRORSTATUS));
	}

	writel(reg, fb->iobase_irq + FB_IRQ_CLR);

	return IRQ_HANDLED;
}

void chv3_fb_runtime_reset(struct chv3_fb *fb)
{
	unsigned long flags;
	u32 en;
	u32 buffera;
	u32 bufferb;
	u32 buffersize;
	u32 dmaformat;

	spin_lock_irqsave(&fb->bufs_lock, flags);

	en = readl(fb->iobase + FB_EN);
	buffera = readl(fb->iobase + FB_BUFFERA);
	bufferb = readl(fb->iobase + FB_BUFFERB);
	buffersize = readl(fb->iobase + FB_BUFFERSIZE);
	dmaformat = readl(fb->iobase + FB_DMAFORMAT);

	writel(0, fb->iobase + FB_EN);
	writel(1, fb->iobase + FB_RESET);
	writel(1, fb->iobase + FB_IODATARATE);
	writel(1, fb->iobase + FB_IOPIXELMODE);
	writel(dmaformat, fb->iobase + FB_DMAFORMAT);
	writel(buffersize, fb->iobase + FB_BUFFERSIZE);
	writel(buffera, fb->iobase + FB_BUFFERA);
	writel(bufferb, fb->iobase + FB_BUFFERB);
	writel(en, fb->iobase + FB_EN);

	spin_unlock_irqrestore(&fb->bufs_lock, flags);
}

/* driver probe & remove */

static int fb_check_version(struct chv3_fb *fb)
{
	u32 version;

	version = readl(fb->iobase + FB_VERSION);
	if (version != FB_VERSION_CURRENT) {
		dev_warn(fb->dev,
			 "wrong framebuffer version: expected %x, got %x\n",
			 FB_VERSION_CURRENT, version);
		return -ENODEV;
	}
	return 0;
}

static void fb_set_default_format(struct chv3_fb *fb, int legacy)
{
	struct v4l2_pix_format *pix = &fb->fmt;

	if (legacy)
		pix->pixelformat = V4L2_PIX_FMT_BGRX32;
	else
		pix->pixelformat = V4L2_PIX_FMT_RGB24;
	pix->field = V4L2_FIELD_NONE;
	pix->colorspace = V4L2_COLORSPACE_SRGB;

	fb_set_format_resolution(fb, 1920, 1080);
}

static void fb_set_default_timings(struct chv3_fb *fb)
{
	memset(&fb->timings, 0, sizeof(fb->timings));
	fb->timings.type = V4L2_DV_BT_656_1120;
	fb->timings.bt.width  = 1920;
	fb->timings.bt.height = 1080;
}

int chv3_fb_register(struct chv3_fb *fb,
		     struct chv3_fb_receiver *receiver,
		     struct chv3_fb_config *config,
		     struct platform_device *pdev,
		     struct v4l2_device *v4l2_dev)
{
	int res;
	int irq;

	/* map register space */
	fb->iobase = devm_platform_ioremap_resource_byname(pdev, config->reg_core_name);
	if (IS_ERR(fb->iobase))
		return -ENOMEM;

	fb->iobase_irq = devm_platform_ioremap_resource_byname(pdev, config->reg_irq_name);
	if (IS_ERR(fb->iobase_irq))
		return -ENOMEM;

	/* check hw version */
	res = fb_check_version(fb);
	if (res)
		return res;

	/* setup interrupts */
	irq = platform_get_irq_byname(pdev, config->irq_name);
	if (irq < 0)
		return -ENXIO;
	res = devm_request_irq(&pdev->dev, irq, fb_isr, 0, config->irq_name, fb);
	if (res)
		return res;

	/* initialize vb2 queue */
	fb->queue.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	fb->queue.io_modes = VB2_MMAP | VB2_DMABUF;
	fb->queue.dev = &pdev->dev;
	fb->queue.lock = &fb->fb_lock;
	fb->queue.ops = &fb_vb2_ops;
	fb->queue.mem_ops = &vb2_dma_contig_memops;
	fb->queue.drv_priv = fb;
	fb->queue.buf_struct_size = sizeof(struct chv3_fb_buffer);
	fb->queue.timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
	res = vb2_queue_init(&fb->queue);
	if (res)
		return res;

	/* register video_device */
	strscpy(fb->vdev.name, config->reg_core_name, sizeof(fb->vdev.name));
	fb->vdev.fops = &fb_v4l2_fops;
	fb->vdev.ioctl_ops = &fb_v4l2_ioctl_ops;
	fb->vdev.lock = &fb->fb_lock;
	fb->vdev.release = video_device_release_empty;
	fb->vdev.device_caps =
		V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_STREAMING;
	fb->vdev.v4l2_dev = v4l2_dev;
	fb->vdev.queue = &fb->queue;
	video_set_drvdata(&fb->vdev, fb);
	res = video_register_device(&fb->vdev, VFL_TYPE_VIDEO, -1);
	if (res)
		return res;

	/* initialize rest of driver struct */
	fb->dev = &pdev->dev;
	fb->receiver = *receiver;
	INIT_LIST_HEAD(&fb->bufs);
	spin_lock_init(&fb->bufs_lock);
	mutex_init(&fb->fb_lock);

	fb_set_default_format(fb, config->legacy);
	fb_set_default_timings(fb);

	/* initialize hw */
	writel(1, fb->iobase + FB_RESET);
	writel(1, fb->iobase + FB_IODATARATE);
	writel(1, fb->iobase + FB_IOPIXELMODE);
	if (config->legacy)
		writel(FB_DMAFORMAT_8BPC_LEGACY, fb->iobase + FB_DMAFORMAT);
	else
		writel(FB_DMAFORMAT_8BPC, fb->iobase + FB_DMAFORMAT);

	writel(FB_IRQ_ALL, fb->iobase_irq + FB_IRQ_MASK);

	return 0;
}

void chv3_fb_unregister(struct chv3_fb *fb)
{
	video_unregister_device(&fb->vdev);
}
