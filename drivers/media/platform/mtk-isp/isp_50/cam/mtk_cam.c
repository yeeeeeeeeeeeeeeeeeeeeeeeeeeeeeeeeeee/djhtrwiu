// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2016 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See http://www.gnu.org/licenses/gpl-2.0.html for more details.
 */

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
#include <linux/pm_runtime.h>
#include <linux/sched/clock.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/videodev2.h>
#include <linux/vmalloc.h>

#include "mtk_cam.h"
#include "mtk_cam-regs.h"
#include "mtk_cam-v4l2.h"
#include "mtk_cam-ctx.h"
#include "mtk_vpu.h"

static const struct of_device_id mtk_isp_of_ids[] = {
	{.compatible = "mediatek,mt8183-camisp",},
	{}
};

static struct isp_p1_device *get_p1_device(struct device *dev)
{
	struct mtk_isp_p1_drv_data *drv_data =
		dev_get_drvdata(dev);

	if (drv_data)
		return &drv_data->p1_dev;
	else
		return NULL;
}

static void isp_dumpdmastat(struct isp_p1_device *p1_dev,
				enum isp_irq_type_enum module)
{
	unsigned int dmaerr[MTK_ISP50_DMA_CAM_MAX];
	enum isp_dev_node_enum regmodule;

	regmodule = (module - ISP_IRQ_TYPE_CAMA_ST) + ISP_CAM_A_IDX;

	dmaerr[MTK_ISP50_DMA_IMGO] =
		readl(REG_IMGO_ERR_STAT(p1_dev->isp_devs, regmodule));
	dmaerr[MTK_ISP50_DMA_RRZO] =
		readl(REG_RRZO_ERR_STAT(p1_dev->isp_devs, regmodule));
	dmaerr[MTK_ISP50_DMA_AAO] =
		readl(REG_AAO_ERR_STAT(p1_dev->isp_devs, regmodule));
	dmaerr[MTK_ISP50_DMA_AFO] =
		readl(REG_AFO_ERR_STAT(p1_dev->isp_devs, regmodule));
	dmaerr[MTK_ISP50_DMA_LCSO] =
		readl(REG_LCSO_ERR_STAT(p1_dev->isp_devs, regmodule));
	dmaerr[MTK_ISP50_DMA_BPCI] =
		readl(REG_BPCI_ERR_STAT(p1_dev->isp_devs, regmodule));
	dmaerr[MTK_ISP50_DMA_LSCI] =
		readl(REG_LSCI_ERR_STAT(p1_dev->isp_devs, regmodule));
	dmaerr[MTK_ISP50_DMA_PSO] =
		readl(REG_PSO_ERR_STAT(p1_dev->isp_devs, regmodule));
	dmaerr[MTK_ISP50_DMA_FLKO] =
		readl(REG_FLKO_ERR_STAT(p1_dev->isp_devs, regmodule));

	dev_err(&p1_dev->pdev->dev,
		"IMGO:0x%x, RRZO:0x%x, AAO=0x%x, AFO=0x%x, LCSO=0x%x, PSO=0x%x, FLKO=0x%x, BPCI:0x%x, LSCI=0x%x\n",
		dmaerr[MTK_ISP50_DMA_IMGO],
		dmaerr[MTK_ISP50_DMA_RRZO],
		dmaerr[MTK_ISP50_DMA_AAO],
		dmaerr[MTK_ISP50_DMA_AFO],
		dmaerr[MTK_ISP50_DMA_LCSO],
		dmaerr[MTK_ISP50_DMA_PSO],
		dmaerr[MTK_ISP50_DMA_FLKO],
		dmaerr[MTK_ISP50_DMA_BPCI],
		dmaerr[MTK_ISP50_DMA_LSCI]);
}

static void mtk_isp_notify(struct mtk_isp_p1_ctx *isp_ctx,
			   unsigned int frame_id,
			   unsigned int request_id,
			   enum mtk_cam_ctx_frame_data_state state)
{
	struct mtk_isp_p1_drv_data *drv_data = p1_ctx_to_drv(isp_ctx);
	struct device *dev = &drv_data->p1_dev.pdev->dev;
	struct mtk_cam_ctx_finish_param fram_param;
	int r = 0;

	fram_param.frame_id = frame_id;
	fram_param.state = state;
	fram_param.sequence = request_id;
	dev_dbg(dev, "frame_id(%d) sequence(%d)\n", fram_param.frame_id,
		fram_param.sequence);

	if (drv_data->isp_dev.ctx.ops
			&& drv_data->isp_dev.ctx.ops->finish) {
		r = drv_data->isp_dev.ctx.ops->finish(
			&drv_data->isp_dev.ctx, &fram_param);
		if (r)
			dev_err(dev, "finish op failed: %d\n", r);
	}	else {
		dev_dbg(dev, "No finish op exists\n");
	}
}

static void isp_deque_work_queue(struct work_struct *work)
{
	struct mtk_isp_queue_job *isp_composer_work =
	    container_of(work, struct mtk_isp_queue_job, frame_work);
	struct mtk_isp_p1_ctx *isp_ctx = isp_composer_work->isp_ctx;
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(isp_ctx);
	struct platform_device *pdev = p1_dev->pdev;
	struct device *dev = &pdev->dev;
	struct mtk_cam_dev_stat_event_data event_data;
	struct mtk_isp_queue_job *framejob, *tmp;
	unsigned long flags;

	/* Pull dequeue work of irq event or ready frame */
	spin_lock_irqsave(&isp_ctx->p1_dequeue_list.lock, flags);
	isp_composer_work =
			list_first_entry(&isp_ctx->p1_dequeue_list.queue,
				struct mtk_isp_queue_job,
				list_entry);
	list_del(&isp_composer_work->list_entry);
	isp_ctx->p1_dequeue_list.queue_cnt--;
	spin_unlock_irqrestore(&isp_ctx->p1_dequeue_list.lock, flags);

	/* Notify specific HW events to user space */
	if ((isp_composer_work->irq_status & (VS_INT_ST | SW_PASS1_DON_ST)) |
		(isp_composer_work->dma_status & (AFO_DONE_ST))) {
		struct mtk_isp_p1_drv_data *drv_data =
					p1_ctx_to_drv(isp_ctx);
		event_data.frame_number =
			isp_composer_work->isp_ctx->sof_count[ISP_IRQ_TYPE_CAMB_ST];
		event_data.irq_status_mask = isp_composer_work->irq_status;
		event_data.dma_status_mask = isp_composer_work->dma_status;
		mtk_cam_ctx_queue_event_dev_state(
					&drv_data->isp_dev.ctx,
					&event_data);
		dev_dbg(dev, "event IRQ(0x%x) DMA(0x%x) is sent\n",
			event_data.irq_status_mask,
			event_data.dma_status_mask);
	}

	/* Match dequeue work and enqueue frame */
	spin_lock(&isp_ctx->p1_enqueue_list.lock);
	list_for_each_entry_safe(framejob, tmp, &isp_ctx->p1_enqueue_list.queue,
				list_entry) {
		if (framejob != NULL) {
			dev_dbg(dev, "%s req_num=%d, isp_composer_work->req_num=%d\n",
				__func__, framejob->request_num,
				isp_composer_work->request_num);
			/* Match by the en-queued request number */
			if (framejob->request_num == isp_composer_work->request_num) {
				/* pass ready frame */
				if (isp_composer_work->irq_status & SW_PASS1_DON_ST) {
					/* Pass to user space */
					isp_ctx->ready_frame = framejob->request_num;
					mtk_isp_notify(isp_ctx,
							framejob->frame_id,
							framejob->request_num,
							MTK_CAM_CTX_FRAME_DATA_DONE);
					isp_ctx->p1_enqueue_list.queue_cnt--;
					dev_dbg(dev,
						"frame(request_num=%d) is finished, queue_cnt(%d)\n",
						framejob->request_num,
						isp_ctx->p1_enqueue_list.queue_cnt);

					/* remove only when frame ready */
					list_del(&framejob->list_entry);
					kfree(framejob);
				}
				break;
			} else if (framejob->request_num < isp_ctx->ready_frame) {
				/* Pass to user space for frame drop */
				mtk_isp_notify(isp_ctx,
						framejob->frame_id,
						framejob->request_num,
						MTK_CAM_CTX_FRAME_DATA_ERROR);
				isp_ctx->p1_enqueue_list.queue_cnt--;
				dev_dbg(dev, "frame(request_num=%d) drop, queue_cnt(%d)\n",
					framejob->request_num,
					isp_ctx->p1_enqueue_list.queue_cnt);

				/* remove only drop frame */
				list_del(&framejob->list_entry);
				kfree(framejob);
			}
		}
	}
	kfree(isp_composer_work);
	spin_unlock(&isp_ctx->p1_enqueue_list.lock);
}

void irq_int_err_check_cam(struct isp_p1_device *p1_dev,
				unsigned int warnstatus,
				unsigned int errstatus,
				unsigned int warntwo,
				enum isp_irq_type_enum module)
{
	/* ERR print */
	if (errstatus) {
		dev_err(&p1_dev->pdev->dev,
			"raw_int_err:0x%x_0x%x, raw_int3_err:0x%x\n",
			warnstatus, errstatus, warntwo);

		/* DMA ERR print */
		if (errstatus & DMA_ERR_ST)
			isp_dumpdmastat(p1_dev, module);
	}
}

static int irq_handle_sof(struct isp_p1_device *p1_dev,
				enum isp_irq_type_enum module,
				unsigned int magic_num,
				unsigned int reg_module)
{
	struct isp_device *isp_devs = p1_dev->isp_devs;
	unsigned int cq_addr_index;
#ifdef NO_VPU_ACK_ISSUE
	int cq_num = atomic_read(&p1_dev->isp_ctx.composed_frame_id);
#else
	int cq_num = readl(REG_CTL_SPARE2(isp_devs, reg_module));
#endif

	if (cq_num > magic_num) {
		if (p1_dev->isp_ctx.last_sof_frame < magic_num) {
			cq_addr_index = p1_dev->isp_ctx.cq_addr_index;
			cq_addr_index += magic_num - p1_dev->isp_ctx.last_sof_frame;
			cq_addr_index %= CQ_BUFFER_COUNT;
		} else {
			cq_addr_index = magic_num % CQ_BUFFER_COUNT;
		}
		writel(p1_dev->isp_ctx.scp_mem_iova +
			(phys_addr_t)(CQ_ADDRESS_OFFSET * cq_addr_index),
			CQ_THR0_BASEADDR(isp_devs, reg_module));
		p1_dev->isp_ctx.last_sof_frame = magic_num;
		p1_dev->isp_ctx.cq_addr_index = cq_addr_index;
		dev_dbg(&p1_dev->pdev->dev,
			"SOF_INT_ST cq_num:%d, magic_num:%d cq_addr:%d",
			cq_num, magic_num, cq_addr_index);
	} else {
		dev_dbg(&p1_dev->pdev->dev,
			"SOF_INT_ST cq_num:%d, magic_num:%d",
			cq_num, magic_num);
	}

	/*
	 * update SOF time stamp for eis user(need match
	 * with the time stamp in image header)
	 */
	p1_dev->isp_ctx.sof_count[module] += 1;

	/* for match vsync cnt */
	if (p1_dev->isp_ctx.sof_count[module] > 255)
		p1_dev->isp_ctx.sof_count[module] -= 256;

	return cq_num;
}

static int irq_handle_notify_event(struct isp_p1_device *p1_dev,
				unsigned int irqstatus,
				unsigned int dmastatus,
				enum isp_irq_type_enum module)
{
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct mtk_isp_queue_job *isp_composer_work = NULL;
	unsigned long flags;

	isp_composer_work = kzalloc(sizeof(*isp_composer_work), GFP_ATOMIC);

	isp_composer_work->isp_ctx = isp_ctx;
	isp_composer_work->request_num = p1_dev->isp_ctx.cur_sof_frame;
	isp_composer_work->irq_status = (irqstatus & INT_ST_MASK_CAM);
	isp_composer_work->dma_status = (dmastatus & DMA_ST_MASK_CAM);

	spin_lock_irqsave(&isp_ctx->p1_dequeue_list.lock, flags);
	list_add_tail(&isp_composer_work->list_entry,
		&isp_ctx->p1_dequeue_list.queue);
	isp_ctx->p1_dequeue_list.queue_cnt++;
	INIT_WORK(&isp_composer_work->frame_work, isp_deque_work_queue);
	queue_work(isp_ctx->p1_dequeue_workq, &isp_composer_work->frame_work);
	spin_unlock_irqrestore(&isp_ctx->p1_dequeue_list.lock, flags);

	dev_dbg(&p1_dev->pdev->dev,
			"%s notify IRQ status (0x%x) DMA status (0x%x) for req_num: %d\n",
			__func__,
			isp_composer_work->irq_status,
			isp_composer_work->dma_status,
			isp_composer_work->request_num);

	return 0;
}

irqreturn_t isp_irq_cam(enum isp_irq_type_enum irq_module, void *data)
{
	struct mtk_isp_p1_ctx *isp_ctx = data;
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(isp_ctx);
	struct platform_device *pdev = p1_dev->pdev;
	struct isp_device *isp_devs = p1_dev->isp_devs;
	struct device *dev = &pdev->dev;
	unsigned int module = irq_module;
	unsigned int reg_module = ISP_CAM_A_IDX;
	unsigned int cardinalnum = 0, cq_num = 0, magic_num = 0;
	unsigned int irqstatus, irqenstatus, errstatus, warnstatus, dmastatus;
	unsigned int warnstatus_2, cur_v_cnt = 0;
	unsigned long flags;
	int stream_on = atomic_read(&isp_ctx->isp_stream_cnt);

	/* Check the streaming is off or not */
	if (stream_on == 0)
		return IRQ_HANDLED;

	reg_module = (irq_module - ISP_IRQ_TYPE_CAMA_ST) + ISP_CAM_A_IDX;
	cardinalnum = (irq_module - ISP_IRQ_TYPE_CAMA_ST);

	spin_lock_irqsave(&(p1_dev->ispinfo.spinlockirq[module]), flags);
	irqstatus =
		readl(REG_CTL_RAW_INT_STAT(isp_devs, reg_module));
	dmastatus =
		readl(REG_CTL_RAW_INT2_STAT(isp_devs, reg_module));
	warnstatus_2 =
		readl(REG_CTL_RAW_INT3_STAT(isp_devs, reg_module));
	irqenstatus =
		readl(REG_CTL_EN(isp_devs, reg_module));
	magic_num =
		readl(REG_MAGIC_NUM(isp_devs, reg_module));

	if ((irqstatus & HW_PASS1_DON_ST) || (irqstatus & SOF_INT_ST))
		cur_v_cnt = ISP_RD32_TG_CAM_FRM_CNT(p1_dev, module, reg_module);
	spin_unlock_irqrestore(&(p1_dev->ispinfo.spinlockirq[module]), flags);

	if (irqstatus == 0)
		return IRQ_HANDLED;

	errstatus = irqstatus & INT_ST_MASK_CAM_ERR;
	warnstatus = irqstatus & INT_ST_MASK_CAM_WARN;
	irqstatus = irqstatus & INT_ST_MASK_CAM;

	irq_int_err_check_cam(p1_dev, warnstatus, errstatus, warnstatus_2, module);

	/* sof , done order chech . */
	spin_lock_irqsave(&(p1_dev->ispinfo.spinlockirq[module]), flags);
	if ((irqstatus & HW_PASS1_DON_ST) && (irqstatus & SOF_INT_ST)) {
		dev_warn(dev,
			"isp sof_don block, %d_%d\n",
			cur_v_cnt, p1_dev->isp_ctx.sof_count[module]);
		/* notify IRQ event and enque ready frame */
		if ((irqstatus & INT_ST_MASK_CAM) ||
				(dmastatus & DMA_ST_MASK_CAM))
			irq_handle_notify_event(p1_dev, irqstatus, dmastatus, module);

		if (irqstatus & SOF_INT_ST)
			p1_dev->isp_ctx.cur_sof_frame = magic_num;
	} else {
		if (irqstatus & SOF_INT_ST)
			p1_dev->isp_ctx.cur_sof_frame = magic_num;

		if ((irqstatus & INT_ST_MASK_CAM) ||
				(dmastatus & DMA_ST_MASK_CAM))
			irq_handle_notify_event(p1_dev, irqstatus, dmastatus, module);
	}
	spin_unlock_irqrestore(&(p1_dev->ispinfo.spinlockirq[module]), flags);

	if (irqstatus & SOF_INT_ST)
		cq_num = irq_handle_sof(p1_dev, module, magic_num, reg_module);

	if (irqstatus & SW_PASS1_DON_ST) {
		int num = atomic_read(&isp_ctx->num_frame_composing);

		dev_dbg(dev, "SW_PASS1_DON_ST queued frame:%d\n", num);
		if (num > 0) {
			num = atomic_dec_return(&isp_ctx->num_frame_composing);
			wake_up_interruptible(&isp_ctx->composer_tx_thread.wq);
		}
	}

	if (irqstatus & INT_ST_LOG_MASK_CAM)
		dev_dbg(dev, IRQ_STAT_STR,
			'A' + cardinalnum,
			p1_dev->isp_ctx.sof_count[module],
			cur_v_cnt,
			irqstatus,
			dmastatus,
			magic_num,
			cq_num);
	return IRQ_HANDLED;
}

irqreturn_t isp_irq_cam_a(int irq, void *data)
{
	return isp_irq_cam(ISP_IRQ_TYPE_CAMA_ST, data);
}

irqreturn_t isp_irq_cam_b(int irq, void *data)
{
	return isp_irq_cam(ISP_IRQ_TYPE_CAMB_ST, data);
}

const struct isr_table irq_cb_tbl[ISP_IRQ_TYPE_MAX] = {
	{isp_irq_cam_a, 0, "cam2"},
	{isp_irq_cam_b, 0, "cam3"}
};

static int enable_sys_clock(struct isp_p1_device *p1_dev)
{
	struct device *dev = &p1_dev->pdev->dev;
	int ret, i;

	dev_dbg(dev, "- %s:%d\n", __func__, dev->id);

	for (i = 0 ; i < ARRAY_SIZE(p1_dev->isp_ctx.isp_clk.isp_cam_clk) ; i++) {
		ret = clk_prepare_enable(p1_dev->isp_ctx.isp_clk.isp_cam_clk[i]);
		if (ret < 0)
			goto clk_err;
	}
	return 0;
clk_err:
	dev_err(dev, "cannot pre-en isp_cam clock\n");
	for (--i; i >= 0; --i)
		clk_disable_unprepare(p1_dev->isp_ctx.isp_clk.isp_cam_clk[i]);
	return ret;
}

static void disable_sys_clock(struct isp_p1_device *p1_dev)
{
	struct device *dev = &p1_dev->pdev->dev;
	int i;

	dev_dbg(dev, "- %s:%d\n", __func__, dev->id);

	for (i = 0 ; i < ARRAY_SIZE(p1_dev->isp_ctx.isp_clk.isp_cam_clk) ; i++)
		clk_disable_unprepare(p1_dev->isp_ctx.isp_clk.isp_cam_clk[i]);
}

static struct mtk_cam_ctx_desc mtk_cam_ctx_desc_p1
	= {"proc_device_camisp", mtk_cam_ctx_p1_init,};

static int mtk_isp_probe(struct platform_device *pdev)
{
	struct mtk_isp_p1_drv_data *drv_data;
	struct isp_p1_device *p1_dev = NULL;
	struct mtk_isp_p1_ctx *isp_ctx;
	struct isp_device *isp_dev = NULL;
	struct device *dev = &pdev->dev;
	struct resource *res = NULL;
	int ret = 0;
	int i = 0;

	/* Allocate context */
	drv_data = devm_kzalloc(dev, sizeof(*drv_data), GFP_KERNEL);
	if (!drv_data)
		return -ENOMEM;

	dev_set_drvdata(dev, drv_data);
	p1_dev = &drv_data->p1_dev;
	isp_ctx = &p1_dev->isp_ctx;
	p1_dev->pdev = pdev;
	p1_dev->isp_devs =
	    krealloc(p1_dev->isp_devs,
			sizeof(struct isp_device) * ISP_DEV_NODE_NUM, GFP_KERNEL);
	if (!p1_dev->isp_devs)
		return -ENOMEM;

	/* iomap registers */
	for (i = ISP_CAMSYS_CONFIG_IDX; i < ISP_DEV_NODE_NUM; i++) {
		p1_dev->isp_devs[i].dev = dev;
		res = platform_get_resource(pdev, IORESOURCE_MEM, i);
		p1_dev->isp_devs[i].regs = devm_ioremap_resource(dev, res);

		dev_dbg(dev, "cam%u, map_addr=0x%lx\n",
			i, (unsigned long)p1_dev->isp_devs[i].regs);

		if (!p1_dev->isp_devs[i].regs)
			return PTR_ERR(p1_dev->isp_devs[i].regs);
	}

	/* get IRQ ID and request IRQ */
	for (i = 0; i < ARRAY_SIZE(irq_cb_tbl); i++) {
		unsigned int trigger_type;

		isp_dev = &(p1_dev->isp_devs[i + 1]);
		isp_dev->irq = platform_get_irq(pdev, (i + 1));
		trigger_type = irq_get_trigger_type(isp_dev->irq);

		if (isp_dev->irq > 0 && (irq_cb_tbl[i].isr_fp != NULL)) {
			ret = devm_request_irq(dev, isp_dev->irq,
					(irq_handler_t) irq_cb_tbl[i].isr_fp,
					trigger_type,
					(const char *)irq_cb_tbl[i].device_name,
					isp_ctx);
			if (ret) {
				dev_err(dev,
					"request_irq fail, devnode(%s)\n",
					dev->of_node->name);
				dev_err(dev, "irq=%d, ISR: %s\n",
					isp_dev->irq,
					irq_cb_tbl[i].device_name);
				return ret;
			}

			dev_dbg(dev,
				"Registered irq=%d, ISR: %s\n",
				isp_dev->irq, irq_cb_tbl[i].device_name);
		} else {
			dev_err(dev,
				"No IRQ!!: irq=%d, ISR: %s\n",
				isp_dev->irq, irq_cb_tbl[i].device_name);
		}
	}

	p1_dev->isp_ctx.isp_clk.isp_cam_clk[0] =
		devm_clk_get(dev, "CAMSYS_CAM_CGPDN");
	p1_dev->isp_ctx.isp_clk.isp_cam_clk[1] =
		devm_clk_get(dev, "CAMSYS_CAMTG_CGPDN");

	for (i = 0 ; i < ARRAY_SIZE(p1_dev->isp_ctx.isp_clk.isp_cam_clk) ; i++) {
		if (IS_ERR(p1_dev->isp_ctx.isp_clk.isp_cam_clk[i])) {
			dev_err(dev, "cannot get isp_cam_clk %d\n", i);
			return PTR_ERR(p1_dev->isp_ctx.isp_clk.isp_cam_clk[i]);
		}
	}

	/* initialize the v4l2 common part */
	ret = mtk_cam_dev_core_init(pdev, &drv_data->isp_dev, &mtk_cam_ctx_desc_p1);
	if (ret)
		return ret;

	atomic_set(&p1_dev->isp_ctx.isp_user_cnt, 0);
	pm_runtime_enable(dev);

	return 0;
}

static int mtk_isp_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_drv_data *drv_data = p1_dev_to_drv(p1_dev);
	int irqnum;

	mtk_cam_dev_core_release(pdev, &drv_data->isp_dev);

	/* Release IRQ */
	disable_irq(p1_dev->ispinfo.irqnum);
	irqnum = platform_get_irq(pdev, 0);
	free_irq(irqnum, NULL);

	kfree(p1_dev);

	pm_runtime_disable(dev);

	return 0;
}

static int mtk_isp_suspend(struct device *dev)
{
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	unsigned int reg_val;
	int usercount, module, irqtype;

	module = p1_dev->isp_ctx.isp_hw_module;
	usercount = atomic_read(&p1_dev->isp_ctx.isp_user_cnt);

	dev_dbg(dev, "- %s:%d\n", __func__, usercount);

	/* If no user count, no further action */
	if (!usercount)
		return 0;

	irqtype = (module - ISP_CAM_A_IDX) + ISP_IRQ_TYPE_CAMA_ST;
	reg_val = readl(REG_TG_VF_CON(p1_dev->isp_devs, module));
	if (reg_val & VFDATA_EN_BIT) {
		dev_dbg(dev, "Cam:%d suspend, disable VF\n", module);
		/* disable VF */
		writel((reg_val & (~VFDATA_EN_BIT)),
			REG_TG_VF_CON(p1_dev->isp_devs, module));
		/*
		 * save current TG frame counter
		 * After VF enable, The TG frame count will be reset to 0;
		 */
		reg_val = ISP_RD32_TG_CAM_FRM_CNT(p1_dev, irqtype, module);
		p1_dev->isp_ctx.cam_tg_inter_st[irqtype] = reg_val;
		reg_val = readl(REG_TG_SEN_MODE(p1_dev->isp_devs, module));
		writel((reg_val & (~CMOS_EN_BIT)),
			REG_TG_SEN_MODE(p1_dev->isp_devs, module));
	}

	disable_sys_clock(p1_dev);

	return 0;
}

static int mtk_isp_resume(struct device *dev)
{
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	unsigned int reg_val;
	int irqtype, module, usercount, streamon;

	module = p1_dev->isp_ctx.isp_hw_module;
	usercount = atomic_read(&p1_dev->isp_ctx.isp_user_cnt);

	dev_dbg(dev, "- %s:%d\n", __func__, usercount);

	/* If no user count, no further action */
	if (!usercount)
		return 0;

	enable_sys_clock(p1_dev);

	streamon = atomic_read(&p1_dev->isp_ctx.isp_stream_cnt);
	if (streamon) {
		irqtype = (module - ISP_CAM_A_IDX) + ISP_IRQ_TYPE_CAMA_ST;
		dev_dbg(dev, "Cam:%d resume,enable VF\n", module);
		/* Enable CMOS */
		reg_val = readl(REG_TG_SEN_MODE(p1_dev->isp_devs, module));
		writel((reg_val | CMOS_EN_BIT),
			REG_TG_SEN_MODE(p1_dev->isp_devs, module));
		/* Enable VF */
		reg_val = readl(REG_TG_VF_CON(p1_dev->isp_devs, module));
		writel((reg_val | VFDATA_EN_BIT),
			REG_TG_VF_CON(p1_dev->isp_devs, module));
	}
	return 0;
}

static int isp_open_context(struct isp_p1_device *p1_dev)
{
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	int ret = 0, i;

	isp_ctx->p1_dequeue_workq = create_singlethread_workqueue("isp_dequeue");
	if (!isp_ctx->p1_dequeue_workq) {
		ret = -ENOMEM;
		destroy_workqueue(isp_ctx->p1_dequeue_workq);
		return ret;

	}

	INIT_LIST_HEAD(&isp_ctx->p1_enqueue_list.queue);
	isp_ctx->p1_enqueue_list.queue_cnt = 0;

	INIT_LIST_HEAD(&isp_ctx->p1_dequeue_list.queue);
	isp_ctx->p1_dequeue_list.queue_cnt = 0;

	for (i = 0; i < ISP_IRQ_TYPE_MAX; i++)
		spin_lock_init(&(p1_dev->ispinfo.spinlockirq[i]));

	spin_lock_init(&isp_ctx->p1_enqueue_list.lock);
	spin_lock_init(&isp_ctx->p1_dequeue_list.lock);
	spin_lock_init(&isp_ctx->composer_txlist.lock);
	spin_lock_init(&isp_ctx->composer_eventlist.lock);

	return ret;
}

static int isp_release_context(struct isp_p1_device *p1_dev)
{
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct mtk_isp_queue_job *framejob, *tmp_framejob;
	unsigned long flags;

	flush_workqueue(isp_ctx->p1_dequeue_workq);
	destroy_workqueue(isp_ctx->p1_dequeue_workq);
	isp_ctx->p1_dequeue_workq = NULL;

	spin_lock_irq(&isp_ctx->p1_enqueue_list.lock);
	list_for_each_entry_safe(framejob, tmp_framejob,
				 &isp_ctx->p1_enqueue_list.queue, list_entry) {

		list_del(&framejob->list_entry);
		kfree(framejob);
	}
	isp_ctx->p1_enqueue_list.queue_cnt = 0;
	spin_unlock_irq(&isp_ctx->p1_enqueue_list.lock);

	spin_lock_irqsave(&isp_ctx->p1_dequeue_list.lock, flags);
	list_for_each_entry_safe(framejob, tmp_framejob,
				 &isp_ctx->p1_dequeue_list.queue, list_entry) {

		list_del(&framejob->list_entry);
		kfree(tmp_framejob);
	}
	isp_ctx->p1_dequeue_list.queue_cnt = 0;
	spin_unlock_irqrestore(&isp_ctx->p1_dequeue_list.lock, flags);

	atomic_set(&isp_ctx->isp_user_cnt, 0);
	atomic_set(&isp_ctx->isp_stream_cnt, 0);

	return 0;
}

/******* Utility ***********/
static unsigned int get_sensor_pixel_id(unsigned int fmt)
{
	switch (fmt) {
	case MEDIA_BUS_FMT_SBGGR8_1X8:
	case MEDIA_BUS_FMT_SBGGR10_1X10:
	case MEDIA_BUS_FMT_SBGGR12_1X12:
	case MEDIA_BUS_FMT_SBGGR14_1X14:
		return raw_pxl_id_b;
	case MEDIA_BUS_FMT_SGBRG8_1X8:
	case MEDIA_BUS_FMT_SGBRG10_1X10:
	case MEDIA_BUS_FMT_SGBRG12_1X12:
	case MEDIA_BUS_FMT_SGBRG14_1X14:
		return raw_pxl_id_gb;
	case MEDIA_BUS_FMT_SGRBG8_1X8:
	case MEDIA_BUS_FMT_SGRBG10_1X10:
	case MEDIA_BUS_FMT_SGRBG12_1X12:
	case MEDIA_BUS_FMT_SGRBG14_1X14:
		return raw_pxl_id_gr;
	case MEDIA_BUS_FMT_SRGGB8_1X8:
	case MEDIA_BUS_FMT_SRGGB10_1X10:
	case MEDIA_BUS_FMT_SRGGB12_1X12:
	case MEDIA_BUS_FMT_SRGGB14_1X14:
		return raw_pxl_id_r;
	default:
		return raw_pxl_id_b;
	}
}

static unsigned int get_sensor_fmt(unsigned int fmt)
{
	switch (fmt) {
	case MEDIA_BUS_FMT_SBGGR8_1X8:
	case MEDIA_BUS_FMT_SGBRG8_1X8:
	case MEDIA_BUS_FMT_SGRBG8_1X8:
	case MEDIA_BUS_FMT_SRGGB8_1X8:
		return img_fmt_bayer8;
	case MEDIA_BUS_FMT_SBGGR10_1X10:
	case MEDIA_BUS_FMT_SGBRG10_1X10:
	case MEDIA_BUS_FMT_SGRBG10_1X10:
	case MEDIA_BUS_FMT_SRGGB10_1X10:
		return img_fmt_bayer10;
	case MEDIA_BUS_FMT_SBGGR12_1X12:
	case MEDIA_BUS_FMT_SGBRG12_1X12:
	case MEDIA_BUS_FMT_SGRBG12_1X12:
	case MEDIA_BUS_FMT_SRGGB12_1X12:
		return img_fmt_bayer12;
	case MEDIA_BUS_FMT_SBGGR14_1X14:
	case MEDIA_BUS_FMT_SGBRG14_1X14:
	case MEDIA_BUS_FMT_SGRBG14_1X14:
	case MEDIA_BUS_FMT_SRGGB14_1X14:
		return img_fmt_bayer14;
	default:
		return img_fmt_unknown;
	}
}

static unsigned int get_img_fmt(unsigned int fourcc)
{
	switch (fourcc) {
	case V4L2_PIX_FMT_MTISP_B8:
		return img_fmt_bayer8;
	case V4L2_PIX_FMT_MTISP_F8:
		return img_fmt_fg_bayer8;
	case V4L2_PIX_FMT_MTISP_B10:
		return img_fmt_bayer10;
	case V4L2_PIX_FMT_MTISP_F10:
		return img_fmt_fg_bayer10;
	case V4L2_PIX_FMT_MTISP_B12:
		return img_fmt_bayer12;
	case V4L2_PIX_FMT_MTISP_F12:
		return img_fmt_fg_bayer12;
	case V4L2_PIX_FMT_MTISP_B14:
		return img_fmt_bayer14;
	case V4L2_PIX_FMT_MTISP_F14:
		return img_fmt_fg_bayer14;
	default:
		return img_fmt_unknown;
	}
}

static unsigned int get_pixel_byte(unsigned int fourcc)
{
	switch (fourcc) {
	case V4L2_PIX_FMT_MTISP_U8:
	case V4L2_PIX_FMT_MTISP_B8:
	case V4L2_PIX_FMT_MTISP_F8:
		return 8;
	case V4L2_PIX_FMT_MTISP_U10:
	case V4L2_PIX_FMT_MTISP_B10:
	case V4L2_PIX_FMT_MTISP_F10:
		return 10;
	case V4L2_PIX_FMT_MTISP_U12:
	case V4L2_PIX_FMT_MTISP_B12:
	case V4L2_PIX_FMT_MTISP_F12:
		return 12;
	case V4L2_PIX_FMT_MTISP_U14:
	case V4L2_PIX_FMT_MTISP_B14:
	case V4L2_PIX_FMT_MTISP_F14:
		return 14;
	default:
		return 10;
	}
}

static unsigned int query_fg_constraint(unsigned int size)
{
	return (size & 0x3) ? 0 : 1;
}

static unsigned int query_fg_align_size(unsigned int size)
{
	return ((size + 0x3) & ~0x3);
}

static unsigned int query_p2_constraint(unsigned int size)
{
	return (size & 0x1) ? 0 : 1;
}

static unsigned int query_p2_stride_constraint(unsigned int stride)
{
	return (stride + 0x3) & (~0x3);
}

static unsigned int query_pix_mode_constraint(struct platform_device *pdev,
				unsigned int size, unsigned int pix_mode)
{
	/*
	 *1 pix mode => 2n
	 *2 pix mode => 4n
	 *but current flow , user have no pix mode information, so fix 4n for safety
	 */
	unsigned int divisor = 0x3;

	switch (pix_mode) {
	case default_pixel_mode:
	case four_pixel_mode:
		divisor = 0x7;
		break;
	case two_pixel_mode:
		divisor = 0x3;
		break;
	case one_pixel_mode:
		divisor = 0x1;
		break;
	default:
		dev_err(&pdev->dev, "pix mode error(%d)", pix_mode);
		break;
	}
	if (size & divisor)
		return 0;
	else
		return 1;
}

static unsigned int query_pix_mode_align_size(struct platform_device *pdev,
				unsigned int size, unsigned int pix_mode)
{
	unsigned int divisor = 0x7, align_size = size;

	switch (pix_mode) {
	case default_pixel_mode:
	case four_pixel_mode:
		divisor = 0x7;
		break;
	case two_pixel_mode:
		divisor = 0x3;
		break;
	case one_pixel_mode:
		divisor = 0x1;
		break;
	default:
		dev_err(&pdev->dev, "pix mode error(%d)", pix_mode);
		break;
	}
	align_size = ((align_size + divisor) & ~divisor);
	return align_size;
}

static bool query_imgo_constraint(struct platform_device *pdev, unsigned int img_width,
				unsigned int img_format, u8 pix_mode,
				unsigned int *stride, unsigned int *xsize)
{
	if (img_width & 0x3)
		img_width += (4 - (img_width & 0x3));

	switch (img_format) {
	case img_fmt_bayer10:
		/* width need 4 alignment to make sure xsize is 8-alignment */
		if (img_width & 0x2) {
			dev_dbg(&pdev->dev,
				"WARNING: constraint: 4 align for img_width(%d)\n",
				img_width);
			img_width -= 2;
		}
		*xsize = (img_width * 10 + 7) / 8;
		*xsize += (*xsize & 0x1);

		/* expand stride, instead of shrink width */
		if (!((query_pix_mode_constraint(pdev, *xsize, pix_mode)
				&& query_p2_constraint(*xsize)))) {
			unsigned int aligned = query_pix_mode_align_size(pdev, *xsize,
								pix_mode);
			if (query_p2_constraint(aligned))
				dev_dbg(&pdev->dev,
					"constraint: align xsize(%d/%d)\n",
					*xsize, aligned);
			else
				dev_dbg(&pdev->dev,
					"cannot pass p2 constraint(%d)\n",
					*xsize);
			*xsize = aligned;
		}
		break;
	default:
		*xsize = img_width = 0;
		dev_err(&pdev->dev, "NOT SUPPORT img_format(%d)", img_format);
		return false;
	}

	*xsize = query_p2_stride_constraint(*xsize);
	*stride = *xsize;
	dev_dbg(&pdev->dev,
		"%s: img_width(%d), img_format(%d), pix_mode(%d), xsize(%d)\n",
		__func__, img_width, img_format, pix_mode, *xsize);
	return true;
}

static bool query_rrzo_constraint(struct platform_device *pdev, unsigned int img_width,
				unsigned int img_format, u8 pix_mode,
				unsigned int *stride, unsigned int *xsize)
{
	if (img_width&0x3)
		img_width += (4 - (img_width & 0x3));

	switch (img_format) {
	case img_fmt_fg_bayer10:
		*xsize = img_width*3>>1;
		*xsize = (*xsize*10 + 7) / 8;

		switch (pix_mode) {
		case default_pixel_mode:
		case four_pixel_mode:
			*xsize = (*xsize + 0xf) & (~0xf);
			break;
		case two_pixel_mode:
			*xsize = (*xsize + 0x7) & (~0x7);
			break;
		case one_pixel_mode:
		default:
			*xsize = (*xsize + 0x3) & (~0x3);
			break;
		}

		/* expand stride, instead of shrink width */
		if (!query_fg_constraint(*xsize)) {
			unsigned int aligned = query_fg_align_size(*xsize);

			dev_dbg(&pdev->dev, "align fg xsize(%d/%d)\n",
				*xsize, aligned);
			*xsize = aligned;
		}
		break;
	default:
		*xsize = img_width = 0;
		dev_dbg(&pdev->dev, "rrzo NOT SUPPORT img_format(%d)",
			img_format);
		return false;
	}

	*stride = *xsize;
	dev_dbg(&pdev->dev,
		"%s: img_width(%d), img_format(%d), pix_mode(%d), xsize(%d)\n",
		__func__, img_width, img_format, pix_mode, *xsize);
	return true;
}

static void composer_deinit_done_cb(void *data)
{
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(data);

	disable_sys_clock(p1_dev);
	/* Notify PM */
	pm_runtime_put_sync(&p1_dev->pdev->dev);
}

/******* ISP P1 Interface ***********/
int mtk_isp_open(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	s32 usercount = atomic_inc_return(&isp_ctx->isp_user_cnt);
	int ret = 0;

	dev_dbg(&pdev->dev,
		"%s, open isp_dev = 0x%p, usercount=%d\n",
		__func__, p1_dev, usercount);

	if (usercount == 1) {
		p1_dev->vpu_pdev = vpu_get_plat_device(p1_dev->pdev);
		if (!p1_dev->vpu_pdev) {
			dev_err(&p1_dev->pdev->dev,
				"Failed to get VPU device\n");
			return -EINVAL;
		}

		ret = vpu_load_firmware(p1_dev->vpu_pdev);
		if (ret < 0) {
			/*
			 * Return 0 if downloading firmware successfully,
			 * otherwise it is failed
			 */
			dev_err(&p1_dev->pdev->dev,
				"vpu_load_firmware failed!");
			return -EINVAL;
		}

		isp_open_context(p1_dev);
		/* Notify PM */
		pm_runtime_get_sync(&pdev->dev);

		if (isp_composer_init(isp_ctx) < 0) {
			dev_err(&pdev->dev, "isp_composer_init fail\n");
			return -1;
		}

		/*ISP HW INIT */
		isp_ctx->isp_hw_module = ISP_CAM_B_IDX;
		isp_composer_hw_init(isp_ctx);
	}
	dev_dbg(&pdev->dev, "usercount = %d\n", usercount);
	return ret;
}
EXPORT_SYMBOL(mtk_isp_open);

int mtk_isp_release(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	int ret = 0;

	if (atomic_dec_and_test(&p1_dev->isp_ctx.isp_user_cnt)) {
		isp_composer_hw_deinit(isp_ctx, composer_deinit_done_cb);
		isp_release_context(p1_dev);
	}
	dev_dbg(dev, "%s usercount = %d\n", __func__,
		atomic_read(&p1_dev->isp_ctx.isp_user_cnt));

	return ret;
}
EXPORT_SYMBOL(mtk_isp_release);

int mtk_isp_prepare(struct platform_device *pdev,
				struct mtk_cam_ctx_open_param *param)
{
	struct device *dev = &pdev->dev;
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	int ret = 0;

	isp_ctx->enabled_dma_ports = param->enabled_dma_ports;

	dev_dbg(dev, "%s, enabled_dma_ports(0x%x)\n", __func__,
		isp_ctx->enabled_dma_ports);
	return ret;
}
EXPORT_SYMBOL(mtk_isp_prepare);

int mtk_isp_streamon(struct platform_device *pdev, u16 id)
{
	struct device *dev = &pdev->dev;
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct mtk_cam_ctx *dev_ctx = &(p1_ctx_to_drv(isp_ctx))->isp_dev.ctx;
	struct p1_config_param config_param;
	struct mtk_cam_dev *isp_dev = mtk_cam_ctx_to_dev(dev_ctx);
	struct mtk_cam_io_connection *cio = &isp_dev->cio;
	struct v4l2_subdev_format sd_format;
	int sensor_ret = 0;
	s32 count;
	int enable_dma = 0, i = 0;

	isp_ctx->sof_count[ISP_IRQ_TYPE_CAMB_ST] = 0;
	isp_ctx->ready_frame = 0;
	isp_ctx->cur_sof_frame = 1;
	isp_ctx->last_sof_frame = 0;
	isp_ctx->cq_addr_index = 0;
	isp_ctx->isp_frame_cnt = 1;
	atomic_set(&isp_ctx->composed_frame_id, 0);

	/* Config CQ */
	enable_dma = isp_ctx->enabled_dma_ports;

	/* sensor config */
	sd_format.which = V4L2_SUBDEV_FORMAT_ACTIVE;
	sensor_ret = v4l2_subdev_call(cio->sensor, pad, get_fmt, NULL, &sd_format);

	if (sensor_ret) {
		dev_dbg(dev, "sensor(%s) g_fmt on failed(%d)\n",
			cio->sensor->entity.name, sensor_ret);
		return -EPERM;
	}

	dev_dbg(dev,
		"sensor get_fmt ret=%d, width=%d, height=%d, code=0x%x, field=%d, colorspace=%d\n",
		sensor_ret, sd_format.format.width, sd_format.format.height,
		sd_format.format.code, sd_format.format.field,
		sd_format.format.colorspace);

	config_param.cfg_in_param.continuous = 0x1;	/* fixed */
	config_param.cfg_in_param.subsample = 0x0;	/* no subsample */
	config_param.cfg_in_param.pixel_mode = one_pixel_mode;/* _1_pix_, fixed */
	config_param.cfg_in_param.data_pattern = 0x0;	/* normal, fixed */

	config_param.cfg_in_param.crop.left = 0x0;
	config_param.cfg_in_param.crop.top = 0x0;

	config_param.cfg_in_param.raw_pixel_id =
		get_sensor_pixel_id(sd_format.format.code);
	config_param.cfg_in_param.img_fmt =
		get_sensor_fmt(sd_format.format.code);
	config_param.cfg_in_param.crop.width = sd_format.format.width;
	config_param.cfg_in_param.crop.height = sd_format.format.height;

	if ((enable_dma & R_IMGO) == R_IMGO) {
		unsigned int stride = 0, xsize = 0;
		struct mtk_cam_ctx_queue imgo_ctx_queue =
			dev_ctx->queue[MTK_CAM_CTX_P1_MAIN_STREAM_OUT];

		config_param.cfg_main_param.pure_raw = 1;
		config_param.cfg_main_param.pure_raw_pack = 1;
		config_param.cfg_main_param.bypass = 0;
		/* EPortIndex_IMGO */
		config_param.cfg_main_param.output.dma_port = 6;
		config_param.cfg_main_param.output.img_fmt =
			get_img_fmt(imgo_ctx_queue.fmt.pix_mp.pixelformat);
		config_param.cfg_main_param.output.pixel_byte =
			get_pixel_byte(imgo_ctx_queue.fmt.pix_mp.pixelformat);
		config_param.cfg_main_param.output.size.w =
						imgo_ctx_queue.fmt.pix_mp.width;
		config_param.cfg_main_param.output.size.h =
						imgo_ctx_queue.fmt.pix_mp.height;

		query_imgo_constraint(pdev,
				config_param.cfg_main_param.output.size.w,
				config_param.cfg_main_param.output.img_fmt,
				config_param.cfg_in_param.pixel_mode,
				&stride, &xsize);
		config_param.cfg_main_param.output.size.stride = stride;
		config_param.cfg_main_param.output.size.xsize = xsize;

		config_param.cfg_main_param.output.crop.left = 0x0;
		config_param.cfg_main_param.output.crop.top = 0x0;

		config_param.cfg_main_param.output.crop.width =
				config_param.cfg_main_param.output.size.w;
		config_param.cfg_main_param.output.crop.height =
				config_param.cfg_main_param.output.size.h;

		dev_dbg(dev,
			"imgo pixel_byte:%d img_fmt:0x%x\n",
			config_param.cfg_main_param.output.pixel_byte,
			config_param.cfg_main_param.output.img_fmt);
		dev_dbg(dev,
			"imgo param:size=(%0dx%0d),stride:%d,xsize:%d,crop=(%0dx%0d)\n",
			config_param.cfg_main_param.output.size.w,
			config_param.cfg_main_param.output.size.h,
			config_param.cfg_main_param.output.size.stride,
			config_param.cfg_main_param.output.size.xsize,
			config_param.cfg_main_param.output.crop.width,
			config_param.cfg_main_param.output.crop.height);
	} else {
		config_param.cfg_main_param.bypass = 1;
	}

	if ((enable_dma & R_RRZO) == R_RRZO) {
		unsigned int stride = 0, xsize = 0;
		struct mtk_cam_ctx_queue rrzo_ctx_queue =
			dev_ctx->queue[MTK_CAM_CTX_P1_PACKED_BIN_OUT];

		config_param.cfg_resize_param.bypass = 0;
		/* EPortIndex_RRZO */
		config_param.cfg_resize_param.output.dma_port = 8;
		config_param.cfg_resize_param.output.img_fmt =
			get_img_fmt(rrzo_ctx_queue.fmt.pix_mp.pixelformat);
		config_param.cfg_resize_param.output.pixel_byte =
			get_pixel_byte(rrzo_ctx_queue.fmt.pix_mp.pixelformat);
		config_param.cfg_resize_param.output.size.w =
					rrzo_ctx_queue.fmt.pix_mp.width;
		config_param.cfg_resize_param.output.size.h =
					rrzo_ctx_queue.fmt.pix_mp.height;

		query_rrzo_constraint(pdev,
				config_param.cfg_resize_param.output.size.w,
				config_param.cfg_resize_param.output.img_fmt,
				config_param.cfg_in_param.pixel_mode,
				&stride, &xsize);
		config_param.cfg_resize_param.output.size.stride = stride;
		config_param.cfg_resize_param.output.size.xsize = xsize;

		config_param.cfg_resize_param.output.crop.left = 0x0;
		config_param.cfg_resize_param.output.crop.top = 0x0;
		config_param.cfg_resize_param.output.crop.width =
				config_param.cfg_resize_param.output.size.w;
		config_param.cfg_resize_param.output.crop.height =
				config_param.cfg_resize_param.output.size.h;

		dev_dbg(dev, "rrzo pixel_byte:%d img_fmt:0x%x\n",
			config_param.cfg_resize_param.output.pixel_byte,
			config_param.cfg_resize_param.output.img_fmt);
		dev_dbg(dev,
			"rrzo param:size:=(%0dx%0d),stride:%d,xsize:%d,crop=(%0dx%0d)\n",
			config_param.cfg_resize_param.output.size.w,
			config_param.cfg_resize_param.output.size.h,
			config_param.cfg_resize_param.output.size.stride,
			config_param.cfg_resize_param.output.size.xsize,
			config_param.cfg_resize_param.output.crop.width,
			config_param.cfg_resize_param.output.crop.height);
	} else {
		config_param.cfg_resize_param.bypass = 1;
	}

	if ((enable_dma & R_AAO) == R_AAO)
		config_param.cfg_meta_param.meta_dmas[i++] = PORT_AAO;

	if ((enable_dma & R_FLKO) == R_FLKO)
		config_param.cfg_meta_param.meta_dmas[i++] = PORT_FLKO;

	if ((enable_dma & R_PSO) == R_PSO)
		config_param.cfg_meta_param.meta_dmas[i++] = PORT_PSO;

	config_param.cfg_meta_param.meta_dmas[i] = PORT_UNKNOWN;

	isp_composer_hw_config(isp_ctx, &config_param);

	/* Stream on */
	count = atomic_inc_return(&isp_ctx->isp_stream_cnt);
	dev_dbg(dev, "%s count:%d\n", __func__, count);
	isp_composer_stream(isp_ctx, 1);
	return 0;
}
EXPORT_SYMBOL(mtk_isp_streamon);

int mtk_isp_streamoff(struct platform_device *pdev, u16 id)
{
	struct device *dev = &pdev->dev;
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	s32 count;

	count = atomic_dec_return(&isp_ctx->isp_stream_cnt);
	dev_dbg(dev, "%s stream count:%d\n", __func__, count);
	isp_composer_stream(isp_ctx, 0);

	return 0;

}
EXPORT_SYMBOL(mtk_isp_streamoff);

int mtk_isp_enqueue(struct platform_device *pdev,
				struct mtk_cam_ctx_start_param *frameparamsbase)
{
	struct device *dev = &pdev->dev;
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	struct p1_frame_param frameparams;
	struct mtk_isp_queue_job *framejob;
	struct mtk_cam_ctx_buffer **bundle_buffers;
	struct mtk_cam_ctx_buffer *pbuf = NULL;
	struct mtk_cam_dev_buffer *dbuf = NULL;

	framejob = kzalloc(sizeof(*framejob), GFP_ATOMIC);
	memset(framejob, 0, sizeof(*framejob));
	bundle_buffers = &frameparamsbase->frame_bundle->buffers[0];
	memset(&frameparams, 0, sizeof(frameparams));

	if (bundle_buffers[MTK_CAM_CTX_P1_META_IN_0]) {
		frameparams.tuning_addr.iova =
			bundle_buffers[MTK_CAM_CTX_P1_META_IN_0]->daddr;
		frameparams.tuning_addr.pa =
			bundle_buffers[MTK_CAM_CTX_P1_META_IN_0]->paddr;
		dev_dbg(dev, "frameparams.tuning_addr.pa:0x%x iova:0x%x\n",
			frameparams.tuning_addr.pa, frameparams.tuning_addr.iova);

		/* In P1, we use the user sequence number as the */
		/* sequence number of the buffer */
		pbuf = bundle_buffers[MTK_CAM_CTX_P1_META_IN_0];
		dbuf = mtk_cam_ctx_buf_to_dev_buf(pbuf);
		dbuf->m2m2_buf.vbb.sequence = pbuf->user_sequence;
	}

	/* Image output */
	if (bundle_buffers[MTK_CAM_CTX_P1_MAIN_STREAM_OUT]) {
		int user_sequence = isp_ctx->isp_frame_cnt++;

		frameparams.magic_num = user_sequence;
		frameparams.sof_idx =
			isp_ctx->sof_count[ISP_IRQ_TYPE_CAMB_ST];

		dev_dbg(dev, "sof(%d), user_sequence/magic_num(%d)\n",
			frameparams.sof_idx,
			frameparams.magic_num);

		frameparams.img_dma_buffers[0].buffer.iova =
			bundle_buffers[MTK_CAM_CTX_P1_MAIN_STREAM_OUT]->daddr;
		frameparams.img_dma_buffers[0].buffer.pa =
			bundle_buffers[MTK_CAM_CTX_P1_MAIN_STREAM_OUT]->paddr;
		dev_dbg(dev, "main stream address pa:0x%x iova:0x%x\n",
			frameparams.img_dma_buffers[0].buffer.pa,
			frameparams.img_dma_buffers[0].buffer.iova);

		/* FIXME: test data */
		frameparams.img_dma_buffers[0].img_fmt = 0x2201;
		/* TODO: IMGO image format */
		dev_dbg(dev, "main stream image format:0x%x\n",
			frameparams.img_dma_buffers[0].img_fmt);

		/* FIXME: test data */
		frameparams.img_dma_buffers[0].pixel_byte = 10;
		/* TODO: IMGO pixel byte */
		dev_dbg(dev, "main stream pixel byte:%d\n",
			frameparams.img_dma_buffers[0].pixel_byte);

		/* In P1, we use the user sequence number as the */
		/* sequence number of the buffer */
		pbuf = bundle_buffers[MTK_CAM_CTX_P1_MAIN_STREAM_OUT];
		dbuf = mtk_cam_ctx_buf_to_dev_buf(pbuf);
		dbuf->m2m2_buf.vbb.sequence = pbuf->user_sequence;
	}

	framejob->frame_id = frameparamsbase->frame_bundle->id;
	framejob->request_num = frameparams.magic_num;

	spin_lock(&isp_ctx->p1_enqueue_list.lock);
	list_add_tail(&framejob->list_entry, &isp_ctx->p1_enqueue_list.queue);
	isp_ctx->p1_enqueue_list.queue_cnt++;
	spin_unlock(&isp_ctx->p1_enqueue_list.lock);

	/* Resize output */
	if (bundle_buffers[MTK_CAM_CTX_P1_PACKED_BIN_OUT]) {
		frameparams.img_dma_buffers[1].buffer.iova =
			bundle_buffers[MTK_CAM_CTX_P1_PACKED_BIN_OUT]->daddr;
		frameparams.img_dma_buffers[1].buffer.pa =
			bundle_buffers[MTK_CAM_CTX_P1_PACKED_BIN_OUT]->paddr;
		dev_dbg(dev, "packed out address:0x%x iova:0x%x\n",
			frameparams.img_dma_buffers[1].buffer.pa,
			frameparams.img_dma_buffers[1].buffer.iova);


		/* FIXME: test data */
		frameparams.img_dma_buffers[1].img_fmt = 0x2205;
		/* TODO: RRZO image format */
		dev_dbg(dev, "packed out image format:0x%x\n",
			frameparams.img_dma_buffers[1].img_fmt);

		/* FIXME: test data */
		frameparams.img_dma_buffers[1].pixel_byte = 10;
		/* TODO: RRZO pixel byte */
		dev_dbg(dev, "packed out pixel byte:%d\n",
			frameparams.img_dma_buffers[1].pixel_byte);

		/* In P1, we use the user sequence number as the */
		/* sequence number of the buffer */
		pbuf = bundle_buffers[MTK_CAM_CTX_P1_PACKED_BIN_OUT];
		dbuf = mtk_cam_ctx_buf_to_dev_buf(pbuf);
		dbuf->m2m2_buf.vbb.sequence = pbuf->user_sequence;

	}

	if (bundle_buffers[MTK_CAM_CTX_P1_META_OUT_0]) {
		frameparams.meta1_addr.iova =
			bundle_buffers[MTK_CAM_CTX_P1_META_OUT_0]->daddr;
		frameparams.meta1_addr.pa =
			bundle_buffers[MTK_CAM_CTX_P1_META_OUT_0]->paddr;

		/* In P1, we use the user sequence number as the */
		/* sequence number of the buffer */
		pbuf = bundle_buffers[MTK_CAM_CTX_P1_META_OUT_0];
		dbuf = mtk_cam_ctx_buf_to_dev_buf(pbuf);
		dbuf->m2m2_buf.vbb.sequence = pbuf->user_sequence;
	}

	if (bundle_buffers[MTK_CAM_CTX_P1_META_OUT_1]) {
		frameparams.meta2_addr.iova =
			bundle_buffers[MTK_CAM_CTX_P1_META_OUT_1]->daddr;
		frameparams.meta2_addr.pa =
			bundle_buffers[MTK_CAM_CTX_P1_META_OUT_1]->paddr;

		/* In P1, we use the user sequence number as the */
		/* sequence number of the buffer */
		pbuf = bundle_buffers[MTK_CAM_CTX_P1_META_OUT_1];
		dbuf = mtk_cam_ctx_buf_to_dev_buf(pbuf);
		dbuf->m2m2_buf.vbb.sequence = pbuf->user_sequence;
	}

	isp_composer_enqueue(isp_ctx, &frameparams, VPU_ISP_FRAME);
	dev_dbg(dev, "frame_no(0x%x)/frame_bundle id(0x%x) is queued\n"
		"magic_num(%d) (user sequence) is queued, queue_cnt(%d)\n",
		frameparamsbase->frame_bundle->id,
		framejob->frame_id,
		frameparams.magic_num,
		isp_ctx->p1_enqueue_list.queue_cnt);

	return 0;
}
EXPORT_SYMBOL(mtk_isp_enqueue);

static const struct dev_pm_ops mtk_isp_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(mtk_isp_suspend, mtk_isp_resume)
	SET_RUNTIME_PM_OPS(mtk_isp_suspend, mtk_isp_resume, NULL)
};

static struct platform_driver mtk_isp_driver = {
	.probe   = mtk_isp_probe,
	.remove  = mtk_isp_remove,
	.driver  = {
		.name  = ISP_DEV_NAME,
		.owner = THIS_MODULE,
		.of_match_table = mtk_isp_of_ids,
		.pm     = &mtk_isp_pm_ops,
	}
};

module_platform_driver(mtk_isp_driver);


MODULE_DESCRIPTION("Camera ISP driver");
MODULE_LICENSE("GPL");
