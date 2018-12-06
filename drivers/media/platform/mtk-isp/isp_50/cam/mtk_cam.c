// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2018 MediaTek Inc.

#include <linux/atomic.h>
#include <linux/cdev.h>
#include <linux/compat.h>
#include <linux/fs.h>
#include <linux/interrupt.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/ktime.h>
#include <linux/module.h>
#include <linux/of_platform.h>
#include <linux/of_irq.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/platform_data/mtk_scp.h>
#include <linux/pm_runtime.h>
#include <linux/remoteproc.h>
#include <linux/sched/clock.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/videodev2.h>
#include <linux/vmalloc.h>
#include <media/v4l2-event.h>

#include "mtk_cam.h"
#include "mtk_cam-regs.h"
#include "mtk_cam-smem.h"

static const struct of_device_id mtk_isp_of_ids[] = {
	{.compatible = "mediatek,mt8183-camisp",},
	{}
};
MODULE_DEVICE_TABLE(of, mtk_isp_of_ids);

/* List of clocks required by isp cam */
static const char * const mtk_isp_clks[] = {
	"camsys_cam_cgpdn", "camsys_camtg_cgpdn"
};

static void isp_dump_dma_status(struct isp_device *isp_dev)
{
	dev_err(isp_dev->dev,
		"IMGO:0x%x, RRZO:0x%x, AAO=0x%x, AFO=0x%x, LMVO=0x%x\n",
		readl(isp_dev->regs + REG_IMGO_ERR_STAT),
		readl(isp_dev->regs + REG_RRZO_ERR_STAT),
		readl(isp_dev->regs + REG_AAO_ERR_STAT),
		readl(isp_dev->regs + REG_AFO_ERR_STAT),
		readl(isp_dev->regs + REG_LMVO_ERR_STAT));
	dev_err(isp_dev->dev,
		"LCSO=0x%x, PSO=0x%x, FLKO=0x%x, BPCI:0x%x, LSCI=0x%x\n",
		readl(isp_dev->regs + REG_LCSO_ERR_STAT),
		readl(isp_dev->regs + REG_PSO_ERR_STAT),
		readl(isp_dev->regs + REG_FLKO_ERR_STAT),
		readl(isp_dev->regs + REG_BPCI_ERR_STAT),
		readl(isp_dev->regs + REG_LSCI_ERR_STAT));
}

static void mtk_cam_dev_event_frame_sync(struct mtk_cam_dev *cam_dev,
					 __u32 frame_seq_no)
{
	struct v4l2_event event;

	memset(&event, 0, sizeof(event));
	event.type = V4L2_EVENT_FRAME_SYNC;
	event.u.frame_sync.frame_sequence = frame_seq_no;
	v4l2_event_queue(cam_dev->subdev.devnode, &event);
}

static void mtk_cam_dev_job_finish(struct mtk_isp_p1_ctx *isp_ctx,
				   unsigned int request_fd,
				   unsigned int frame_seq_no,
				   struct list_head *list_buf,
				   enum vb2_buffer_state state)
{
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(isp_ctx);
	struct mtk_cam_dev *cam_dev = &p1_dev->cam_dev;
	struct mtk_cam_dev_buffer *buf, *b0;
	u64    timestamp;

	if (!cam_dev->streaming)
		return;

	dev_dbg(&p1_dev->pdev->dev, "%s request fd:%d frame_seq:%d state:%d\n",
		__func__, request_fd, frame_seq_no, state);

	/*
	 * Set the buffer's VB2 status so that the user can dequeue
	 * the buffer.
	 */
	timestamp = ktime_get_ns();
	list_for_each_entry_safe(buf, b0, list_buf, list) {
		list_del(&buf->list);
		buf->vbb.vb2_buf.timestamp = timestamp;
		buf->vbb.sequence = frame_seq_no;
		if (buf->vbb.vb2_buf.state == VB2_BUF_STATE_ACTIVE)
			vb2_buffer_done(&buf->vbb.vb2_buf, state);
	}
}

static void isp_deque_frame(struct isp_p1_device *p1_dev,
			    unsigned int node_id, int vb2_index,
			    int frame_seq_no)
{
	struct mtk_cam_dev *cam_dev = &p1_dev->cam_dev;
	struct device *dev = &p1_dev->pdev->dev;
	struct mtk_cam_video_device *node = &cam_dev->vdev_nodes[node_id];
	struct mtk_cam_dev_buffer *b, *b0;
	struct vb2_buffer *vb;

	if (!cam_dev->vdev_nodes[node_id].enabled || !cam_dev->streaming)
		return;

	spin_lock(&node->slock);
	b = list_first_entry(&node->pending_list,
			     struct mtk_cam_dev_buffer,
			     list);
	list_for_each_entry_safe(b, b0, &node->pending_list, list) {
		vb = &b->vbb.vb2_buf;
		if (!vb->vb2_queue->uses_requests &&
		    vb->index == vb2_index &&
		    vb->state == VB2_BUF_STATE_ACTIVE) {
			dev_dbg(dev, "%s:%d:%d", __func__, node_id, vb2_index);
			vb->timestamp = ktime_get_ns();
			b->vbb.sequence = frame_seq_no;
			vb2_buffer_done(vb, VB2_BUF_STATE_DONE);
			list_del(&b->list);
			break;
		}
	}
	spin_unlock(&node->slock);
}

static void isp_deque_request_frame(struct isp_p1_device *p1_dev,
				    int frame_seq_no)
{
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct device *dev = &p1_dev->pdev->dev;
	struct mtk_isp_queue_job *framejob, *tmp;
	struct isp_queue *p1_enqueue_list = &isp_ctx->p1_enqueue_list;

	/* Match dequeue work and enqueue frame */
	spin_lock(&p1_enqueue_list->lock);
	list_for_each_entry_safe(framejob, tmp, &p1_enqueue_list->queue,
				 list_entry) {
		dev_dbg(dev,
			"%s frame_seq_no:%d, target frame_seq_no:%d\n",
			__func__,
			framejob->frame_seq_no, frame_seq_no);
		/* Match by the en-queued request number */
		if (framejob->frame_seq_no == frame_seq_no) {
			/* Pass to user space */
			mtk_cam_dev_job_finish(isp_ctx,
					       framejob->request_fd,
					       framejob->frame_seq_no,
					       &framejob->list_buf,
					       VB2_BUF_STATE_DONE);
			atomic_dec(&p1_enqueue_list->queue_cnt);
			dev_dbg(dev,
				"frame_seq_no:%d is done, queue_cnt:%d\n",
				framejob->frame_seq_no,
				atomic_read(&p1_enqueue_list->queue_cnt));

			/* Remove only when frame ready */
			list_del(&framejob->list_entry);
			kfree(framejob);
			break;
		} else if (framejob->frame_seq_no < frame_seq_no) {
			/* Pass to user space for frame drop */
			mtk_cam_dev_job_finish(isp_ctx,
					       framejob->request_fd,
					       framejob->frame_seq_no,
					       &framejob->list_buf,
					       VB2_BUF_STATE_ERROR);
			atomic_dec(&p1_enqueue_list->queue_cnt);
			dev_warn(dev,
				 "frame_seq_no:%d drop, queue_cnt:%d\n",
				 framejob->frame_seq_no,
				 atomic_read(&p1_enqueue_list->queue_cnt));

			/* Remove only drop frame */
			list_del(&framejob->list_entry);
			kfree(framejob);
		} else {
			break;
		}
	}
	spin_unlock(&p1_enqueue_list->lock);
}

static int isp_deque_work(void *data)
{
	struct isp_p1_device *p1_dev = (struct isp_p1_device *)data;
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct mtk_cam_dev_stat_event_data event_data;
	atomic_t *irq_data_end = &isp_ctx->irq_data_end;
	atomic_t *irq_data_start = &isp_ctx->irq_data_start;
	unsigned long flags;
	int ret, i;

	while (1) {
		ret = wait_event_interruptible(isp_ctx->isp_deque_thread.wq,
					       (atomic_read(irq_data_end) !=
					       atomic_read(irq_data_start)) ||
					       kthread_should_stop());

		if (kthread_should_stop())
			break;

		spin_lock_irqsave(&isp_ctx->irq_dequeue_lock, flags);
		i = atomic_read(&isp_ctx->irq_data_start);
		memcpy(&event_data, &isp_ctx->irq_event_datas[i],
		       sizeof(event_data));
		atomic_set(&isp_ctx->irq_data_start, ++i & 0x3);
		spin_unlock_irqrestore(&isp_ctx->irq_dequeue_lock, flags);

		if (event_data.irq_status_mask & HW_PASS1_DON_ST &&
		    event_data.dma_status_mask & AAO_DONE_ST) {
			isp_deque_frame(p1_dev,
					MTK_CAM_P1_META_OUT_0,
					event_data.meta0_vb2_index,
					event_data.frame_seq_no);
		}
		if (event_data.dma_status_mask & AFO_DONE_ST) {
			isp_deque_frame(p1_dev,
					MTK_CAM_P1_META_OUT_1,
					event_data.meta1_vb2_index,
					event_data.frame_seq_no);
		}
		if (event_data.irq_status_mask & SW_PASS1_DON_ST) {
			isp_deque_frame(p1_dev,
					MTK_CAM_P1_META_OUT_0,
					event_data.meta0_vb2_index,
					event_data.frame_seq_no);
			isp_deque_request_frame(p1_dev,
						event_data.frame_seq_no);
		}
	}

	return 0;
}

static int irq_handle_sof(struct isp_device *isp_dev,
			  dma_addr_t base_addr,
			  unsigned int frame_num,
			  unsigned int meta0_vb2_index,
			  unsigned int meta1_vb2_index)
{
	unsigned int addr_offset;
	struct isp_p1_device *p1_dev = get_p1_device(isp_dev->dev);
	int cq_num = atomic_read(&p1_dev->isp_ctx.composed_frame_id);

	isp_dev->sof_count += 1;
	isp_dev->current_frame = frame_num;
	isp_dev->meta0_vb2_index = meta0_vb2_index;
	isp_dev->meta1_vb2_index = meta1_vb2_index;

	if (cq_num <= frame_num) {
		dev_dbg(isp_dev->dev,
			"SOF_INT_ST, wait next, cq_num:%d, frame_num:%d",
			cq_num, frame_num);
		atomic_set(&p1_dev->isp_ctx.composing_frame, 0);
		return cq_num;
	}
	atomic_set(&p1_dev->isp_ctx.composing_frame, cq_num - frame_num);

	addr_offset = CQ_ADDRESS_OFFSET * (frame_num % CQ_BUFFER_COUNT);
	writel(base_addr + addr_offset, isp_dev->regs + REG_CQ_THR0_BASEADDR);
	dev_dbg(isp_dev->dev,
		"SOF_INT_ST, update next, cq_num:%d, frame_num:%d cq_addr:0x%x",
		cq_num, frame_num, addr_offset);

	return cq_num;
}

static void irq_handle_notify_event(struct isp_device *isp_dev,
				    unsigned int irq_status,
				    unsigned int dma_status,
				    bool sof_only)
{
	struct isp_p1_device *p1_dev = get_p1_device(isp_dev->dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct device *dev = isp_dev->dev;
	unsigned long flags;
	int i;

	if (irq_status & VS_INT_ST) {
		/* Notify specific HW events to user space */
		mtk_cam_dev_event_frame_sync(&p1_dev->cam_dev,
					     isp_dev->current_frame);
		dev_dbg(dev,
			"frame sync is sent:%d:%d\n",
			isp_dev->sof_count,
			isp_dev->current_frame);
		if (sof_only)
			return;
	}

	/* Notify TX thread to send if TX frame is blocked */
	if (irq_status & SW_PASS1_DON_ST)
		wake_up_interruptible(&isp_ctx->composer_tx_thread.wq);

	spin_lock_irqsave(&isp_ctx->irq_dequeue_lock, flags);
	i = atomic_read(&isp_ctx->irq_data_end);
	isp_ctx->irq_event_datas[i].frame_seq_no = isp_dev->current_frame;
	isp_ctx->irq_event_datas[i].meta0_vb2_index = isp_dev->meta0_vb2_index;
	isp_ctx->irq_event_datas[i].meta1_vb2_index = isp_dev->meta1_vb2_index;
	isp_ctx->irq_event_datas[i].irq_status_mask =
		(irq_status & INT_ST_MASK_CAM);
	isp_ctx->irq_event_datas[i].dma_status_mask =
		(dma_status & DMA_ST_MASK_CAM);
	atomic_set(&isp_ctx->irq_data_end, ++i & 0x3);
	spin_unlock_irqrestore(&isp_ctx->irq_dequeue_lock, flags);

	wake_up_interruptible(&isp_ctx->isp_deque_thread.wq);

	dev_dbg(dev,
		"%s IRQ:0x%x DMA:0x%x seq:%d idx0:%d idx1:%d\n",
		__func__,
		(irq_status & INT_ST_MASK_CAM),
		(dma_status & DMA_ST_MASK_CAM),
		isp_dev->current_frame,
		isp_dev->meta0_vb2_index,
		isp_dev->meta1_vb2_index);
}

irqreturn_t isp_irq_cam(int irq, void *data)
{
	struct isp_device *isp_dev = (struct isp_device *)data;
	struct isp_p1_device *p1_dev = get_p1_device(isp_dev->dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct device *dev = isp_dev->dev;
	unsigned int cam_idx, cq_num, hw_frame_num;
	unsigned int meta0_vb2_index, meta1_vb2_index;
	unsigned int irq_status, err_status, dma_status;
	unsigned int aao_fbc, afo_fbc;
	unsigned long flags;

	/* Check the streaming is off or not */
	if (!p1_dev->cam_dev.streaming)
		return IRQ_HANDLED;

	cam_idx = isp_dev->isp_hw_module - ISP_CAM_A_IDX;
	cq_num = 0;

	spin_lock_irqsave(&isp_dev->spinlock_irq, flags);
	irq_status = readl(isp_dev->regs + REG_CTL_RAW_INT_STAT);
	dma_status = readl(isp_dev->regs + REG_CTL_RAW_INT2_STAT);
	hw_frame_num = readl(isp_dev->regs + REG_HW_FRAME_NUM);
	meta0_vb2_index = readl(isp_dev->regs + REG_META0_VB2_INDEX);
	meta1_vb2_index = readl(isp_dev->regs + REG_META1_VB2_INDEX);
	aao_fbc = readl(isp_dev->regs + REG_AAO_FBC_STATUS);
	afo_fbc = readl(isp_dev->regs + REG_AFO_FBC_STATUS);
	spin_unlock_irqrestore(&isp_dev->spinlock_irq, flags);

	/* Ignore unnecessary IRQ */
	if (!irq_status && !(dma_status & DMA_ST_MASK_CAM))
		return IRQ_HANDLED;

	err_status = irq_status & INT_ST_MASK_CAM_ERR;

	/* Sof, done order check */
	if ((irq_status & SOF_INT_ST) && (irq_status & HW_PASS1_DON_ST)) {
		dev_dbg(dev, "sof_done block cnt:%d\n", isp_dev->sof_count);

		/* Notify IRQ event and enqueue frame */
		irq_handle_notify_event(isp_dev, irq_status, dma_status, 0);
	} else {
		irq_handle_notify_event(isp_dev, irq_status, dma_status, 1);
	}

	if (irq_status & SOF_INT_ST)
		cq_num = irq_handle_sof(isp_dev, isp_ctx->scp_mem_iova,
					hw_frame_num, meta0_vb2_index,
					meta1_vb2_index);

	/* Check ISP error status */
	if (err_status) {
		dev_err(dev,
			"raw_int_err:0x%x/0x%x\n",
			irq_status, err_status);
		/* Show DMA errors in detail */
		if (err_status & DMA_ERR_ST)
			isp_dump_dma_status(isp_dev);
	}

	if (irq_status & INT_ST_LOG_MASK_CAM)
		dev_dbg(dev, IRQ_STAT_STR,
			'A' + cam_idx,
			isp_dev->sof_count,
			irq_status,
			dma_status,
			hw_frame_num,
			cq_num,
			aao_fbc,
			afo_fbc);

	return IRQ_HANDLED;
}

static int isp_setup_scp_rproc(struct isp_p1_device *p1_dev)
{
	phandle rproc_phandle;
	struct device *dev = &p1_dev->pdev->dev;
	int ret;

	p1_dev->scp_pdev = scp_get_pdev(p1_dev->pdev);
	if (!p1_dev->scp_pdev) {
		dev_err(dev, "Failed to get scp device\n");
		return -ENODEV;
	}

	ret = of_property_read_u32(dev->of_node, "mediatek,scp",
				   &rproc_phandle);
	if (ret) {
		dev_err(dev, "fail to get rproc_phandle:%d\n", ret);
		return -EINVAL;
	}

	p1_dev->rproc_handle = rproc_get_by_phandle(rproc_phandle);
	dev_dbg(dev, "p1 rproc_phandle: 0x%pK\n\n", p1_dev->rproc_handle);
	if (!p1_dev->rproc_handle) {
		dev_err(dev, "fail to get rproc_handle\n");
		return -EINVAL;
	}

	ret = rproc_boot(p1_dev->rproc_handle);
	if (ret) {
		/*
		 * Return 0 if downloading firmware successfully,
		 * otherwise it is failed
		 */
		return -ENODEV;
	}

	return 0;
}

static int isp_init_context(struct isp_p1_device *p1_dev)
{
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct device *dev = &p1_dev->pdev->dev;
	unsigned int i;

	dev_dbg(dev, "init irq work thread\n");
	if (!isp_ctx->isp_deque_thread.thread) {
		init_waitqueue_head(&isp_ctx->isp_deque_thread.wq);
		isp_ctx->isp_deque_thread.thread =
			kthread_run(isp_deque_work, (void *)p1_dev,
				    "isp_deque_work");
		if (IS_ERR(isp_ctx->isp_deque_thread.thread)) {
			dev_err(dev, "unable to alloc kthread\n");
			isp_ctx->isp_deque_thread.thread = NULL;
			return -ENOMEM;
		}
	}
	spin_lock_init(&isp_ctx->irq_dequeue_lock);
	mutex_init(&isp_ctx->lock);

	INIT_LIST_HEAD(&isp_ctx->p1_enqueue_list.queue);
	atomic_set(&isp_ctx->p1_enqueue_list.queue_cnt, 0);

	for (i = 0; i < ISP_DEV_NODE_NUM; i++)
		spin_lock_init(&p1_dev->isp_devs[i].spinlock_irq);

	spin_lock_init(&isp_ctx->p1_enqueue_list.lock);
	spin_lock_init(&isp_ctx->composer_txlist.lock);

	atomic_set(&isp_ctx->irq_data_end, 0);
	atomic_set(&isp_ctx->irq_data_start, 0);

	return 0;
}

static int isp_uninit_context(struct device *dev)
{
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct mtk_isp_queue_job *framejob, *tmp_framejob;

	spin_lock_irq(&isp_ctx->p1_enqueue_list.lock);
	list_for_each_entry_safe(framejob, tmp_framejob,
				 &isp_ctx->p1_enqueue_list.queue, list_entry) {
		list_del(&framejob->list_entry);
		kfree(framejob);
	}
	spin_unlock_irq(&isp_ctx->p1_enqueue_list.lock);

	if (isp_ctx->isp_deque_thread.thread) {
		kthread_stop(isp_ctx->isp_deque_thread.thread);
		wake_up_interruptible(&isp_ctx->isp_deque_thread.wq);
		isp_ctx->isp_deque_thread.thread = NULL;
	}

	mutex_destroy(&isp_ctx->lock);

	return 0;
}

static unsigned int get_enabled_dma_ports(struct mtk_cam_dev *cam_dev)
{
	unsigned int enabled_dma_ports, i;

	/* Get the enabled meta DMA ports */
	enabled_dma_ports = 0;

	for (i = 0; i < MTK_CAM_P1_TOTAL_NODES; i++)
		if (cam_dev->vdev_nodes[i].enabled)
			enabled_dma_ports |=
				cam_dev->vdev_nodes[i].desc.dma_port;

	dev_dbg(cam_dev->dev, "%s :0x%x", __func__, enabled_dma_ports);

	return enabled_dma_ports;
}

/* Utility functions */
static unsigned int get_sensor_pixel_id(unsigned int fmt)
{
	switch (fmt) {
	case MEDIA_BUS_FMT_SBGGR8_1X8:
	case MEDIA_BUS_FMT_SBGGR10_1X10:
	case MEDIA_BUS_FMT_SBGGR12_1X12:
	case MEDIA_BUS_FMT_SBGGR14_1X14:
		return RAW_PXL_ID_B;
	case MEDIA_BUS_FMT_SGBRG8_1X8:
	case MEDIA_BUS_FMT_SGBRG10_1X10:
	case MEDIA_BUS_FMT_SGBRG12_1X12:
	case MEDIA_BUS_FMT_SGBRG14_1X14:
		return RAW_PXL_ID_GB;
	case MEDIA_BUS_FMT_SGRBG8_1X8:
	case MEDIA_BUS_FMT_SGRBG10_1X10:
	case MEDIA_BUS_FMT_SGRBG12_1X12:
	case MEDIA_BUS_FMT_SGRBG14_1X14:
		return RAW_PXL_ID_GR;
	case MEDIA_BUS_FMT_SRGGB8_1X8:
	case MEDIA_BUS_FMT_SRGGB10_1X10:
	case MEDIA_BUS_FMT_SRGGB12_1X12:
	case MEDIA_BUS_FMT_SRGGB14_1X14:
		return RAW_PXL_ID_R;
	default:
		return RAW_PXL_ID_B;
	}
}

static unsigned int get_sensor_fmt(unsigned int fmt)
{
	switch (fmt) {
	case MEDIA_BUS_FMT_SBGGR8_1X8:
	case MEDIA_BUS_FMT_SGBRG8_1X8:
	case MEDIA_BUS_FMT_SGRBG8_1X8:
	case MEDIA_BUS_FMT_SRGGB8_1X8:
		return IMG_FMT_BAYER8;
	case MEDIA_BUS_FMT_SBGGR10_1X10:
	case MEDIA_BUS_FMT_SGBRG10_1X10:
	case MEDIA_BUS_FMT_SGRBG10_1X10:
	case MEDIA_BUS_FMT_SRGGB10_1X10:
		return IMG_FMT_BAYER10;
	case MEDIA_BUS_FMT_SBGGR12_1X12:
	case MEDIA_BUS_FMT_SGBRG12_1X12:
	case MEDIA_BUS_FMT_SGRBG12_1X12:
	case MEDIA_BUS_FMT_SRGGB12_1X12:
		return IMG_FMT_BAYER12;
	case MEDIA_BUS_FMT_SBGGR14_1X14:
	case MEDIA_BUS_FMT_SGBRG14_1X14:
	case MEDIA_BUS_FMT_SGRBG14_1X14:
	case MEDIA_BUS_FMT_SRGGB14_1X14:
		return IMG_FMT_BAYER14;
	default:
		return IMG_FMT_UNKNOWN;
	}
}

static unsigned int get_img_fmt(unsigned int fourcc)
{
	switch (fourcc) {
	case V4L2_PIX_FMT_MTISP_B8:
	case V4L2_PIX_FMT_MTISP_SBGGR8:
	case V4L2_PIX_FMT_MTISP_SGBRG8:
	case V4L2_PIX_FMT_MTISP_SGRBG8:
	case V4L2_PIX_FMT_MTISP_SRGGB8:
		return IMG_FMT_BAYER8;
	case V4L2_PIX_FMT_MTISP_F8:
	case V4L2_PIX_FMT_MTISP_SBGGR8F:
	case V4L2_PIX_FMT_MTISP_SGBRG8F:
	case V4L2_PIX_FMT_MTISP_SGRBG8F:
	case V4L2_PIX_FMT_MTISP_SRGGB8F:
		return IMG_FMT_FG_BAYER8;
	case V4L2_PIX_FMT_MTISP_B10:
	case V4L2_PIX_FMT_MTISP_SBGGR10:
	case V4L2_PIX_FMT_MTISP_SGBRG10:
	case V4L2_PIX_FMT_MTISP_SGRBG10:
	case V4L2_PIX_FMT_MTISP_SRGGB10:
		return IMG_FMT_BAYER10;
	case V4L2_PIX_FMT_MTISP_F10:
	case V4L2_PIX_FMT_MTISP_SBGGR10F:
	case V4L2_PIX_FMT_MTISP_SGBRG10F:
	case V4L2_PIX_FMT_MTISP_SGRBG10F:
	case V4L2_PIX_FMT_MTISP_SRGGB10F:
		return IMG_FMT_FG_BAYER10;
	case V4L2_PIX_FMT_MTISP_B12:
	case V4L2_PIX_FMT_MTISP_SBGGR12:
	case V4L2_PIX_FMT_MTISP_SGBRG12:
	case V4L2_PIX_FMT_MTISP_SGRBG12:
	case V4L2_PIX_FMT_MTISP_SRGGB12:
		return IMG_FMT_BAYER12;
	case V4L2_PIX_FMT_MTISP_F12:
	case V4L2_PIX_FMT_MTISP_SBGGR12F:
	case V4L2_PIX_FMT_MTISP_SGBRG12F:
	case V4L2_PIX_FMT_MTISP_SGRBG12F:
	case V4L2_PIX_FMT_MTISP_SRGGB12F:
		return IMG_FMT_FG_BAYER12;
	case V4L2_PIX_FMT_MTISP_B14:
	case V4L2_PIX_FMT_MTISP_SBGGR14:
	case V4L2_PIX_FMT_MTISP_SGBRG14:
	case V4L2_PIX_FMT_MTISP_SGRBG14:
	case V4L2_PIX_FMT_MTISP_SRGGB14:
		return IMG_FMT_BAYER14;
	case V4L2_PIX_FMT_MTISP_F14:
	case V4L2_PIX_FMT_MTISP_SBGGR14F:
	case V4L2_PIX_FMT_MTISP_SGBRG14F:
	case V4L2_PIX_FMT_MTISP_SGRBG14F:
	case V4L2_PIX_FMT_MTISP_SRGGB14F:
		return IMG_FMT_FG_BAYER14;
	default:
		return IMG_FMT_UNKNOWN;
	}
}

static unsigned int get_pixel_byte(unsigned int fourcc)
{
	switch (fourcc) {
	case V4L2_PIX_FMT_MTISP_B8:
	case V4L2_PIX_FMT_MTISP_F8:
	case V4L2_PIX_FMT_MTISP_SBGGR8:
	case V4L2_PIX_FMT_MTISP_SGBRG8:
	case V4L2_PIX_FMT_MTISP_SGRBG8:
	case V4L2_PIX_FMT_MTISP_SRGGB8:
	case V4L2_PIX_FMT_MTISP_SBGGR8F:
	case V4L2_PIX_FMT_MTISP_SGBRG8F:
	case V4L2_PIX_FMT_MTISP_SGRBG8F:
	case V4L2_PIX_FMT_MTISP_SRGGB8F:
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
	case V4L2_PIX_FMT_MTISP_SBGGR12:
	case V4L2_PIX_FMT_MTISP_SGBRG12:
	case V4L2_PIX_FMT_MTISP_SGRBG12:
	case V4L2_PIX_FMT_MTISP_SRGGB12:
	case V4L2_PIX_FMT_MTISP_SBGGR12F:
	case V4L2_PIX_FMT_MTISP_SGBRG12F:
	case V4L2_PIX_FMT_MTISP_SGRBG12F:
	case V4L2_PIX_FMT_MTISP_SRGGB12F:
		return 12;
	case V4L2_PIX_FMT_MTISP_B14:
	case V4L2_PIX_FMT_MTISP_F14:
	case V4L2_PIX_FMT_MTISP_SBGGR14:
	case V4L2_PIX_FMT_MTISP_SGBRG14:
	case V4L2_PIX_FMT_MTISP_SGRBG14:
	case V4L2_PIX_FMT_MTISP_SRGGB14:
	case V4L2_PIX_FMT_MTISP_SBGGR14F:
	case V4L2_PIX_FMT_MTISP_SGBRG14F:
	case V4L2_PIX_FMT_MTISP_SGRBG14F:
	case V4L2_PIX_FMT_MTISP_SRGGB14F:
		return 14;
	default:
		return 10;
	}
}

static void config_img_fmt(struct device *dev, struct p1_img_output *out_fmt,
			   const struct v4l2_format *in_fmt,
			   const struct v4l2_subdev_format *sd_format)
{
	out_fmt->img_fmt = get_img_fmt(in_fmt->fmt.pix_mp.pixelformat);
	out_fmt->pixel_byte = get_pixel_byte(in_fmt->fmt.pix_mp.pixelformat);
	out_fmt->size.w = in_fmt->fmt.pix_mp.width;
	out_fmt->size.h = in_fmt->fmt.pix_mp.height;

	out_fmt->size.stride = in_fmt->fmt.pix_mp.plane_fmt[0].bytesperline;
	out_fmt->size.xsize = in_fmt->fmt.pix_mp.plane_fmt[0].bytesperline;

	out_fmt->crop.left = 0x0;
	out_fmt->crop.top = 0x0;

	out_fmt->crop.width = sd_format->format.width;
	out_fmt->crop.height = sd_format->format.height;

	WARN_ONCE(in_fmt->fmt.pix_mp.width > out_fmt->crop.width ||
		  in_fmt->fmt.pix_mp.height > out_fmt->crop.height,
		  "img out:%d:%d in:%d:%d",
		  in_fmt->fmt.pix_mp.width, in_fmt->fmt.pix_mp.height,
		  out_fmt->crop.width, out_fmt->crop.height);

	dev_dbg(dev, "pixel_byte:%d img_fmt:0x%x\n",
		out_fmt->pixel_byte,
		out_fmt->img_fmt);
	dev_dbg(dev,
		"param:size=%0dx%0d, stride:%d, xsize:%d, crop=%0dx%0d\n",
		out_fmt->size.w, out_fmt->size.h,
		out_fmt->size.stride, out_fmt->size.xsize,
		out_fmt->crop.width, out_fmt->crop.height);
}

/* ISP P1 interface functions */
int mtk_isp_power_init(struct mtk_cam_dev *cam_dev)
{
	struct device *dev = cam_dev->dev;
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	int ret;

	ret = isp_setup_scp_rproc(p1_dev);
	if (ret)
		return ret;

	ret = isp_init_context(p1_dev);
	if (ret)
		return ret;

	ret = isp_composer_init(dev);
	if (ret)
		goto composer_err;

	pm_runtime_get_sync(dev);

	/* ISP HW INIT */
	isp_ctx->isp_hw_module = ISP_CAM_B_IDX;
	/* Use pure RAW as default HW path */
	isp_ctx->isp_raw_path = ISP_PURE_RAW_PATH;
	atomic_set(&p1_dev->cam_dev.streamed_node_count, 0);

	isp_composer_hw_init(dev);
	/* Check enabled DMAs which is configured by media setup */
	isp_composer_meta_config(dev, get_enabled_dma_ports(cam_dev));

	dev_dbg(dev, "%s done\n", __func__);

	return 0;

composer_err:
	isp_uninit_context(dev);

	return ret;
}

int mtk_isp_power_release(struct device *dev)
{
	isp_composer_hw_deinit(dev);
	pm_runtime_put_sync(dev);
	isp_uninit_context(dev);

	dev_dbg(dev, "%s done\n", __func__);

	return 0;
}

int mtk_isp_config(struct device *dev)
{
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct p1_config_param config_param;
	struct mtk_cam_dev *cam_dev = &p1_dev->cam_dev;
	struct v4l2_subdev_format sd_fmt;
	unsigned int enabled_dma_ports;
	struct v4l2_format *img_fmt;
	int ret;

	p1_dev->isp_devs[isp_ctx->isp_hw_module].current_frame = 0;
	p1_dev->isp_devs[isp_ctx->isp_hw_module].sof_count = 0;

	isp_ctx->frame_seq_no = 1;
	atomic_set(&isp_ctx->composed_frame_id, 0);

	/* Get the enabled DMA ports */
	enabled_dma_ports = get_enabled_dma_ports(cam_dev);
	dev_dbg(dev, "%s enable_dma_ports:0x%x", __func__, enabled_dma_ports);

	/* Sensor config */
	sd_fmt.which = V4L2_SUBDEV_FORMAT_ACTIVE;
	ret = v4l2_subdev_call(cam_dev->sensor, pad, get_fmt, NULL, &sd_fmt);

	if (ret) {
		dev_dbg(dev, "sensor g_fmt on failed:%d\n", ret);
		return -EPERM;
	}

	dev_dbg(dev,
		"get_fmt ret=%d, w=%d, h=%d, code=0x%x, field=%d, color=%d\n",
		ret, sd_fmt.format.width, sd_fmt.format.height,
		sd_fmt.format.code, sd_fmt.format.field,
		sd_fmt.format.colorspace);

	config_param.cfg_in_param.continuous = 0x1;
	config_param.cfg_in_param.subsample = 0x0;
	/* Fix to one pixel mode in default */
	config_param.cfg_in_param.pixel_mode = 0x1;
	/* Support normal pattern in default */
	config_param.cfg_in_param.data_pattern = 0x0;

	config_param.cfg_in_param.crop.left = 0x0;
	config_param.cfg_in_param.crop.top = 0x0;

	config_param.cfg_in_param.raw_pixel_id =
		get_sensor_pixel_id(sd_fmt.format.code);
	config_param.cfg_in_param.img_fmt = get_sensor_fmt(sd_fmt.format.code);
	config_param.cfg_in_param.crop.width = sd_fmt.format.width;
	config_param.cfg_in_param.crop.height = sd_fmt.format.height;

	config_param.cfg_main_param.bypass = 1;
	img_fmt = &cam_dev->vdev_nodes[MTK_CAM_P1_MAIN_STREAM_OUT].vdev_fmt;
	if ((enabled_dma_ports & R_IMGO) == R_IMGO) {
		config_param.cfg_main_param.bypass = 0;
		config_param.cfg_main_param.pure_raw = isp_ctx->isp_raw_path;
		config_param.cfg_main_param.pure_raw_pack = 1;
		config_img_fmt(dev, &config_param.cfg_main_param.output,
			       img_fmt, &sd_fmt);
	}

	config_param.cfg_resize_param.bypass = 1;
	img_fmt = &cam_dev->vdev_nodes[MTK_CAM_P1_PACKED_BIN_OUT].vdev_fmt;
	if ((enabled_dma_ports & R_RRZO) == R_RRZO) {
		config_param.cfg_resize_param.bypass = 0;
		config_img_fmt(dev, &config_param.cfg_resize_param.output,
			       img_fmt, &sd_fmt);
	}

	/* Configure meta DMAs info. */
	config_param.cfg_meta_param.enabled_meta_dmas = enabled_dma_ports;

	isp_composer_hw_config(dev, &config_param);

	dev_dbg(dev, "%s done\n", __func__);

	return 0;
}

void mtk_isp_enqueue(struct device *dev, unsigned int dma_port,
		     struct mtk_cam_dev_buffer *buffer)
{
	struct mtk_isp_scp_p1_cmd frameparams;

	memset(&frameparams, 0, sizeof(frameparams));
	frameparams.cmd_id = ISP_CMD_ENQUEUE_META;
	frameparams.meta_frame.enabled_dma = dma_port;
	frameparams.meta_frame.vb_index = buffer->vbb.vb2_buf.index;
	frameparams.meta_frame.meta_addr.iova = buffer->daddr;
	frameparams.meta_frame.meta_addr.scp_addr = buffer->scp_addr;

	isp_composer_enqueue(dev, &frameparams, SCP_ISP_CMD);
}

void mtk_isp_req_flush_buffers(struct device *dev)
{
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_queue_job *job, *j0;
	struct mtk_cam_dev_buffer *buf, *b0;
	struct isp_queue *p1_list = &p1_dev->isp_ctx.p1_enqueue_list;

	if (!atomic_read(&p1_list->queue_cnt))
		return;

	spin_lock(&p1_list->lock);
	list_for_each_entry_safe(job, j0, &p1_list->queue, list_entry) {
		list_for_each_entry_safe(buf, b0, &job->list_buf, list) {
			list_del(&buf->list);
			if (buf->vbb.vb2_buf.state == VB2_BUF_STATE_ACTIVE)
				vb2_buffer_done(&buf->vbb.vb2_buf,
						VB2_BUF_STATE_ERROR);
		}
		list_del(&job->list_entry);
		atomic_dec(&p1_list->queue_cnt);
		kfree(job);
	}
	spin_unlock(&p1_list->lock);
}

void mtk_isp_req_enqueue(struct device *dev, struct media_request *req)
{
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct p1_frame_param frameparams;
	struct mtk_isp_queue_job *framejob;
	struct media_request_object *obj, *obj_safe;
	struct vb2_buffer *vb;
	struct mtk_cam_dev_buffer *buf;

	framejob = kzalloc(sizeof(*framejob), GFP_ATOMIC);
	memset(framejob, 0, sizeof(*framejob));
	memset(&frameparams, 0, sizeof(frameparams));
	INIT_LIST_HEAD(&framejob->list_buf);

	frameparams.frame_seq_no = isp_ctx->frame_seq_no++;
	frameparams.sof_idx =
		p1_dev->isp_devs[isp_ctx->isp_hw_module].sof_count;
	framejob->frame_seq_no = frameparams.frame_seq_no;

	list_for_each_entry_safe(obj, obj_safe, &req->objects, list) {
		vb = container_of(obj, struct vb2_buffer, req_obj);
		buf = container_of(vb, struct mtk_cam_dev_buffer, vbb.vb2_buf);
		framejob->request_fd = buf->vbb.request_fd;
		frameparams.dma_buffers[buf->node_id].iova = buf->daddr;
		frameparams.dma_buffers[buf->node_id].scp_addr = buf->scp_addr;
		list_add_tail(&buf->list, &framejob->list_buf);
	}

	spin_lock(&isp_ctx->p1_enqueue_list.lock);
	list_add_tail(&framejob->list_entry, &isp_ctx->p1_enqueue_list.queue);
	atomic_inc(&isp_ctx->p1_enqueue_list.queue_cnt);
	spin_unlock(&isp_ctx->p1_enqueue_list.lock);

	isp_composer_enqueue(dev, &frameparams, SCP_ISP_FRAME);
	dev_dbg(dev, "request fd:%d frame_seq_no:%d is queued cnt:%d\n",
		framejob->request_fd,
		frameparams.frame_seq_no,
		atomic_read(&isp_ctx->p1_enqueue_list.queue_cnt));
}

static int enable_sys_clock(struct isp_p1_device *p1_dev)
{
	struct device *dev = &p1_dev->pdev->dev;
	int ret;

	dev_info(dev, "- %s\n", __func__);

	ret = clk_bulk_prepare_enable(p1_dev->isp_ctx.num_clks,
				      p1_dev->isp_ctx.clk_list);
	if (ret)
		goto clk_err;

	return 0;

clk_err:
	dev_err(dev, "cannot pre-en isp_cam clock:%d\n", ret);
	clk_bulk_disable_unprepare(p1_dev->isp_ctx.num_clks,
				   p1_dev->isp_ctx.clk_list);
	return ret;
}

static void disable_sys_clock(struct isp_p1_device *p1_dev)
{
	dev_info(&p1_dev->pdev->dev, "- %s\n", __func__);
	clk_bulk_disable_unprepare(p1_dev->isp_ctx.num_clks,
				   p1_dev->isp_ctx.clk_list);
}

static int mtk_isp_suspend(struct device *dev)
{
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	int module = p1_dev->isp_ctx.isp_hw_module;
	struct isp_device *isp_dev = &p1_dev->isp_devs[module];
	unsigned int reg_val;

	dev_dbg(dev, "- %s\n", __func__);

	if (pm_runtime_suspended(dev))
		return 0;

	isp_dev = &p1_dev->isp_devs[module];
	reg_val = readl(isp_dev->regs + REG_TG_VF_CON);
	if (reg_val & VFDATA_EN_BIT) {
		dev_dbg(dev, "Cam:%d suspend, disable VF\n", module);
		/* Disable view finder */
		writel((reg_val & (~VFDATA_EN_BIT)),
		       isp_dev->regs + REG_TG_VF_CON);
		/*
		 * After VF enable, the TG frame count will be reset to 0;
		 */
		reg_val = readl(isp_dev->regs + REG_TG_SEN_MODE);
		writel((reg_val & (~CMOS_EN_BIT)),
		       isp_dev->regs +  + REG_TG_SEN_MODE);
	}

	disable_sys_clock(p1_dev);

	return 0;
}

static int mtk_isp_resume(struct device *dev)
{
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	int module = p1_dev->isp_ctx.isp_hw_module;
	struct isp_device *isp_dev = &p1_dev->isp_devs[module];
	unsigned int reg_val;

	dev_dbg(dev, "- %s\n", __func__);

	if (pm_runtime_suspended(dev))
		return 0;

	enable_sys_clock(p1_dev);

	/* V4L2 stream-on phase & restore HW stream-on status */
	if (p1_dev->cam_dev.streaming) {
		dev_dbg(dev, "Cam:%d resume,enable VF\n", module);
		/* Enable CMOS */
		reg_val = readl(isp_dev->regs + REG_TG_SEN_MODE);
		writel((reg_val | CMOS_EN_BIT),
		       isp_dev->regs + REG_TG_SEN_MODE);
		/* Enable VF */
		reg_val = readl(isp_dev->regs + REG_TG_VF_CON);
		writel((reg_val | VFDATA_EN_BIT),
		       isp_dev->regs + REG_TG_VF_CON);
	}

	return 0;
}

static int mtk_isp_probe(struct platform_device *pdev)
{
	struct isp_p1_device *p1_dev;
	struct mtk_isp_p1_ctx *isp_ctx;
	struct isp_device *isp_dev;
	struct device *dev = &pdev->dev;
	struct resource *res;
	int irq;
	int ret;
	unsigned int i;

	p1_dev = devm_kzalloc(dev, sizeof(*p1_dev), GFP_KERNEL);
	if (!p1_dev)
		return -ENOMEM;

	dev_set_drvdata(dev, p1_dev);
	isp_ctx = &p1_dev->isp_ctx;
	p1_dev->pdev = pdev;

	for (i = ISP_CAMSYS_CONFIG_IDX; i < ISP_DEV_NODE_NUM; i++) {
		isp_dev = &p1_dev->isp_devs[i];
		isp_dev->isp_hw_module = i;
		isp_dev->dev = dev;
		res = platform_get_resource(pdev, IORESOURCE_MEM, i);
		isp_dev->regs = devm_ioremap_resource(dev, res);

		dev_dbg(dev, "cam%u, map_addr=0x%lx\n",
			i, (unsigned long)isp_dev->regs);

		if (!isp_dev->regs)
			return PTR_ERR(isp_dev->regs);

		/* Support IRQ from ISP_CAM_A_IDX */
		if (i >= ISP_CAM_A_IDX) {
			/* Reg & interrupts index is shifted with 1  */
			irq = platform_get_irq(pdev, i - 1);
			if (irq) {
				ret = devm_request_irq(dev, irq,
						       isp_irq_cam,
						       IRQF_SHARED,
						       dev_driver_string(dev),
						       (void *)isp_dev);
				if (ret) {
					dev_err(dev,
						"req_irq fail, dev:%s irq=%d\n",
						dev->of_node->name,
						irq);
					return ret;
				}
				dev_dbg(dev, "Registered irq=%d, ISR:%s\n",
					irq, dev_driver_string(dev));
			}
		}
		spin_lock_init(&isp_dev->spinlock_irq);
	}

	p1_dev->isp_ctx.num_clks = ARRAY_SIZE(mtk_isp_clks);
	p1_dev->isp_ctx.clk_list =
		devm_kcalloc(dev,
			     p1_dev->isp_ctx.num_clks,
			     sizeof(*p1_dev->isp_ctx.clk_list),
			     GFP_KERNEL);
	if (!p1_dev->isp_ctx.clk_list)
		return -ENOMEM;

	for (i = 0; i < p1_dev->isp_ctx.num_clks; ++i)
		p1_dev->isp_ctx.clk_list->id = mtk_isp_clks[i];

	ret = devm_clk_bulk_get(dev,
				p1_dev->isp_ctx.num_clks,
				p1_dev->isp_ctx.clk_list);
	if (ret) {
		dev_err(dev, "cannot get isp cam clock:%d\n", ret);
		return ret;
	}

	/* Initialize reserved DMA memory */
	ret = mtk_cam_reserved_memory_init(p1_dev);
	if (ret) {
		dev_err(dev, "failed to configure DMA memory:%d\n", ret);
		goto err_init;
	}

	/* Initialize the v4l2 common part */
	ret = mtk_cam_dev_init(pdev, &p1_dev->cam_dev);
	if (ret)
		goto err_init;

	spin_lock_init(&isp_ctx->p1_enqueue_list.lock);
	pm_runtime_enable(dev);

	return 0;

err_init:
	if (p1_dev->cam_dev.smem_dev)
		device_unregister(p1_dev->cam_dev.smem_dev);

	return ret;
}

static int mtk_isp_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct isp_p1_device *p1_dev = dev_get_drvdata(dev);

	mtk_cam_dev_release(pdev, &p1_dev->cam_dev);
	pm_runtime_disable(dev);

	return 0;
}

static const struct dev_pm_ops mtk_isp_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(mtk_isp_suspend, mtk_isp_resume)
	SET_RUNTIME_PM_OPS(mtk_isp_suspend, mtk_isp_resume, NULL)
};

static struct platform_driver mtk_isp_driver = {
	.probe   = mtk_isp_probe,
	.remove  = mtk_isp_remove,
	.driver  = {
		.name  = "mtk-cam",
		.of_match_table = of_match_ptr(mtk_isp_of_ids),
		.pm     = &mtk_isp_pm_ops,
	}
};

module_platform_driver(mtk_isp_driver);

MODULE_DESCRIPTION("Camera ISP driver");
MODULE_LICENSE("GPL");
