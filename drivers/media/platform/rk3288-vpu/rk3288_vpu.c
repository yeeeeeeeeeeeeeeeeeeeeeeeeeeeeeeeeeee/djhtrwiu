/*
 ** RockChip Video Process Unit For V4L2
 *
 * Copyright (c) 2014 RockChip Electronics Co., Ltd.
 * Alpha Lin, <Alpha.Lin@Rock-Chips.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/videodev2.h>
#include <media/v4l2-event.h>
#include <linux/workqueue.h>
#include <linux/of.h>
#include <media/videobuf2-core.h>
#include <media/videobuf2-dma-contig.h>
#include "rk3288_vpu_common.h"
#include "rk3288_vpu_enc.h"
#include "vpu/vcodec_service.h"

#define RK3288_VPU_NAME		"rk3288-vpu"
#define RK3288_VPU_DEC_NAME	"rk3288-vpu-dec"
#define RK3288_VPU_ENC_NAME	"rk3288-vpu-enc"

int debug;
module_param(debug, int, S_IRUGO | S_IWUSR);
MODULE_PARM_DESC(debug,
		 "Debug level - higher value produces more verbose messages");

/* Open an VPU node */
static int rk3288_vpu_open(struct file *filp)
{
	struct video_device *vdev = video_devdata(filp);
	struct rk3288_vpu_dev *dev = video_drvdata(filp);
	struct rk3288_vpu_ctx *ctx = NULL;
	struct vb2_queue *q;
	int ret = 0;

	vpu_debug_enter();
	ret = mutex_lock_interruptible(&dev->vpu_mutex);
	if (ret)
		return -ERESTARTSYS;

	/* Allocate memory for context */
	ctx = kzalloc(sizeof(*ctx), GFP_KERNEL);
	if (!ctx) {
		ret = -ENOMEM;
		goto err_alloc;
	}
	v4l2_fh_init(&ctx->fh, video_devdata(filp));
	filp->private_data = &ctx->fh;
	v4l2_fh_add(&ctx->fh);
	ctx->dev = dev;
	INIT_LIST_HEAD(&ctx->src_queue);
	INIT_LIST_HEAD(&ctx->dst_queue);
	ctx->src_queue_cnt = 0;
	ctx->dst_queue_cnt = 0;
	tsem_init(&ctx->dst_queue_sem, 0);

	if (vdev == dev->vfd_enc) {
		/* only for encoder */
		rk3288_vpu_enc_init(ctx);
		/* Setup ctrl handler */
		ret = rk3288_vpu_enc_ctrls_setup(ctx);
		if (ret) {
			vpu_err("Failed to setup mfc controls\n");
			goto err_queue_init;
		}
	} else {
		ret = -ENOENT;
		goto err_queue_init;
	}
	ctx->fh.ctrl_handler = &ctx->ctrl_handler;

	/* Init videobuf2 queue for CAPTURE */
	q = &ctx->vq_dst;
	q->type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	q->drv_priv = &ctx->fh;
	if (vdev == dev->vfd_enc) {
		q->io_modes = VB2_MMAP | VB2_USERPTR;
		q->ops = get_enc_queue_ops();
	} else {
		ret = -ENOENT;
		goto err_queue_init;
	}
	q->mem_ops = &vb2_dma_contig_memops;
	q->timestamp_type = V4L2_BUF_FLAG_TIMESTAMP_COPY;
	ret = vb2_queue_init(q);
	if (ret) {
		vpu_err("Failed to initialize videobuf2 queue(capture)\n");
		goto err_queue_init;
	}
	/* Init videobuf2 queue for OUTPUT */
	q = &ctx->vq_src;
	q->type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;

	/* use default size */
	/* q->buf_struct_size = 0; */
	q->drv_priv = &ctx->fh;
	if (vdev == dev->vfd_enc) {
		q->io_modes = VB2_MMAP | VB2_USERPTR;
		q->ops = get_enc_queue_ops();
	} else {
		ret = -ENOENT;
		goto err_queue_init;
	}
	q->mem_ops = (struct vb2_mem_ops *)&vb2_dma_contig_memops;
	q->timestamp_type = V4L2_BUF_FLAG_TIMESTAMP_COPY;
	ret = vb2_queue_init(q);
	if (ret) {
		vpu_err("Failed to initialize videobuf2 queue(output)\n");
		goto err_queue_init;
	}

	mutex_unlock(&dev->vpu_mutex);
	vpu_debug_leave();
	return ret;
	/* Deinit when failure occured */
err_queue_init:
	v4l2_fh_del(&ctx->fh);
	v4l2_fh_exit(&ctx->fh);
	kfree(ctx);
err_alloc:
	mutex_unlock(&dev->vpu_mutex);
	vpu_debug_leave();
	return ret;
}

/* Release VPU context */
static int rk3288_vpu_release(struct file *filp)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(filp->private_data);
	struct rk3288_vpu_dev *dev = ctx->dev;

	vpu_debug_enter();
	mutex_lock(&dev->vpu_mutex);

	vb2_queue_release(&ctx->vq_src);
	vb2_queue_release(&ctx->vq_dst);

	tsem_deinit(&ctx->dst_queue_sem);

	v4l2_fh_del(&ctx->fh);
	v4l2_fh_exit(&ctx->fh);

	kfree(ctx);
	mutex_unlock(&dev->vpu_mutex);
	vpu_debug_leave();

	return 0;
}

/* Poll */
static unsigned int rk3288_vpu_poll(struct file *filp,
				    struct poll_table_struct *wait)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(filp->private_data);
	struct rk3288_vpu_dev *dev = ctx->dev;
	struct vb2_queue *src_q, *dst_q;
	struct vb2_buffer *src_vb = NULL, *dst_vb = NULL;
	unsigned int rc = 0;
	unsigned long flags;

	vpu_debug_enter();

	mutex_lock(&dev->vpu_mutex);
	src_q = &ctx->vq_src;
	dst_q = &ctx->vq_dst;
	/*
	 * There has to be at least one buffer queued on each queued_list, which
	 * means either in driver already or waiting for driver to claim it
	 * and start processing.
	 */
	if ((!src_q->streaming || list_empty(&src_q->queued_list)) &&
	    (!dst_q->streaming || list_empty(&dst_q->queued_list))) {
		pr_err("src q streaming %d, dst q streaming %d, src list empty(%d), dst list empty(%d)\n",
			src_q->streaming, dst_q->streaming, list_empty(&src_q->queued_list), list_empty(&dst_q->queued_list));
		rc = POLLERR;
		goto end;
	}
	mutex_unlock(&dev->vpu_mutex);
	poll_wait(filp, &ctx->fh.wait, wait);
	poll_wait(filp, &src_q->done_wq, wait);
	poll_wait(filp, &dst_q->done_wq, wait);
	mutex_lock(&dev->vpu_mutex);
	if (v4l2_event_pending(&ctx->fh))
		rc |= POLLPRI;
	spin_lock_irqsave(&src_q->done_lock, flags);
	if (!list_empty(&src_q->done_list))
		src_vb = list_first_entry(&src_q->done_list, struct vb2_buffer,
					  done_entry);
	if (src_vb && (src_vb->state == VB2_BUF_STATE_DONE ||
		       src_vb->state == VB2_BUF_STATE_ERROR))
		rc |= POLLOUT | POLLWRNORM;
	spin_unlock_irqrestore(&src_q->done_lock, flags);
	spin_lock_irqsave(&dst_q->done_lock, flags);
	if (!list_empty(&dst_q->done_list))
		dst_vb = list_first_entry(&dst_q->done_list, struct vb2_buffer,
					  done_entry);
	if (dst_vb && (dst_vb->state == VB2_BUF_STATE_DONE ||
		       dst_vb->state == VB2_BUF_STATE_ERROR))
		rc |= POLLIN | POLLRDNORM;
	spin_unlock_irqrestore(&dst_q->done_lock, flags);
end:
	mutex_unlock(&dev->vpu_mutex);
	return rc;
}

/* Mmap */
static int rk3288_vpu_mmap(struct file *filp, struct vm_area_struct *vma)
{
	struct rk3288_vpu_ctx *ctx = fh_to_ctx(filp->private_data);
	struct rk3288_vpu_dev *dev = ctx->dev;
	unsigned long offset = vma->vm_pgoff << PAGE_SHIFT;
	int ret;

	vpu_debug_enter();

	if (mutex_lock_interruptible(&dev->vpu_mutex))
		return -ERESTARTSYS;
	if (offset < DST_QUEUE_OFF_BASE) {
		vpu_debug(2, "mmaping source\n");
		ret = vb2_mmap(&ctx->vq_src, vma);
	} else {		/* capture */
		vpu_debug(2, "mmaping destination\n");
		vma->vm_pgoff -= (DST_QUEUE_OFF_BASE >> PAGE_SHIFT);
		ret = vb2_mmap(&ctx->vq_dst, vma);
	}
	mutex_unlock(&dev->vpu_mutex);

	vpu_debug_leave();
	return ret;
}

/* v4l2 ops */
static const struct v4l2_file_operations rk3288_vpu_fops = {
	.owner = THIS_MODULE,
	.open = rk3288_vpu_open,
	.release = rk3288_vpu_release,
	.poll = rk3288_vpu_poll,
	.unlocked_ioctl = video_ioctl2,
	.mmap = rk3288_vpu_mmap,
};

/*extern struct device rockchip_ion_cma_dev;*/
/* VPU V4L2 probe function */
static int rk3288_vpu_probe(struct platform_device *pdev)
{
	struct rk3288_vpu_dev *dev = NULL;
	struct video_device *vfd;
	int ret = 0;

	vpu_debug_enter();

	dev = devm_kzalloc(&pdev->dev, sizeof(*dev), GFP_KERNEL);
	if (!dev)
		return -ENOMEM;

	dev->plat_dev = pdev;
	mutex_init(&dev->vpu_mutex);

	//ret = vcodec_hw_probe(pdev);
	if (ret) {
		dev_err(&pdev->dev, "vcodec_hw_probe failed\n");
		goto err_hw_probe;
	}

	dev->alloc_ctx = vb2_dma_contig_init_ctx(&pdev->dev);
	if (IS_ERR(dev->alloc_ctx)) {
		ret = PTR_ERR(dev->alloc_ctx);
		goto err_dma_contig;
	}

	ret = v4l2_device_register(&pdev->dev, &dev->v4l2_dev);
	if (ret)
		goto err_v4l2_dev_reg;

	/*dev->vpu_ops_impl = rk_vpu_get_ops();*/

	/* encoder */
	vfd = video_device_alloc();
	if (!vfd) {
		v4l2_err(&dev->v4l2_dev, "Failed to allocate video device\n");
		ret = -ENOMEM;
		goto err_enc_alloc;
	}

	vfd->fops = &rk3288_vpu_fops;
	vfd->ioctl_ops = get_enc_v4l2_ioctl_ops();
	vfd->release = video_device_release;
	vfd->lock = &dev->vpu_mutex;
	vfd->v4l2_dev = &dev->v4l2_dev;
	vfd->vfl_dir = VFL_DIR_M2M;
	snprintf(vfd->name, sizeof(vfd->name), "%s", RK3288_VPU_ENC_NAME);
	dev->vfd_enc = vfd;

	v4l2_info(&dev->v4l2_dev,
		  "encoder registered as /dev/video%d\n", vfd->num);
	video_set_drvdata(vfd, dev);
	platform_set_drvdata(pdev, dev);

	ret = video_register_device(vfd, VFL_TYPE_GRABBER, 0);
	if (ret) {
		v4l2_err(&dev->v4l2_dev, "Failed to register video device\n");
		video_device_release(vfd);
		goto err_enc_reg;
	}

	v4l2_info(&dev->v4l2_dev, "Rockchip v4l2 devices register success\n");

	return 0;

err_enc_reg:
	video_device_release(dev->vfd_enc);
err_enc_alloc:
	v4l2_device_unregister(&dev->v4l2_dev);
err_v4l2_dev_reg:
	vb2_dma_contig_cleanup_ctx(dev->alloc_ctx);
err_dma_contig:
	vcodec_hw_remove(pdev);
err_hw_probe:
	devm_kfree(&pdev->dev, dev);
	pr_debug("%s-- with error\n", __func__);
	return ret;
}

/* Remove the driver */
static int rk3288_vpu_remove(struct platform_device *pdev)
{
	struct rk3288_vpu_dev *dev = platform_get_drvdata(pdev);
	vpu_debug_enter();
	v4l2_info(&dev->v4l2_dev, "Removing %s\n", pdev->name);

	//vcodec_hw_remove(pdev);
	vb2_dma_contig_cleanup_ctx(dev->alloc_ctx);

	video_unregister_device(dev->vfd_enc);
	v4l2_device_unregister(&dev->v4l2_dev);

	vpu_debug_leave();

	return 0;
}

static struct platform_device_id vpu_driver_ids[] = {
	{ .name = "rk3288-vpu", },
	{ 0, }
};

MODULE_DEVICE_TABLE(platform, vpu_driver_ids);

#ifdef CONFIG_OF
static const struct of_device_id of_rk3288_vpu_match[] = {
	{ .compatible = "rockchip,rk3288-vpu", },
	{ 0, }
};
MODULE_DEVICE_TABLE(of, of_rk3288_vpu_match);
#endif

static struct platform_driver rk3288_vpu_driver = {
	.probe = rk3288_vpu_probe,
	.remove = rk3288_vpu_remove,
	.id_table = vpu_driver_ids,
	.driver = {
		   .name = RK3288_VPU_NAME,
		   .owner = THIS_MODULE,
		   .of_match_table = of_match_ptr(of_rk3288_vpu_match),
	},
};

module_platform_driver(rk3288_vpu_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Alpha Lin <Alpha.Lin@Rock-Chips.com>");
MODULE_DESCRIPTION("Rockchip RK3288 Video Process Unit V4L2 driver");
