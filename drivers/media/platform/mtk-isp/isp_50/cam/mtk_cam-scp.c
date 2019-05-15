// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2018 MediaTek Inc.

#include <linux/atomic.h>
#include <linux/kthread.h>
#include <linux/platform_data/mtk_scp.h>
#include <linux/remoteproc.h>
#include <linux/sched.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/vmalloc.h>

#include "mtk_cam.h"

static int isp_composer_dma_sg_init(struct mtk_isp_p1_ctx *isp_ctx)
{
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(isp_ctx);
	struct device *dev = &p1_dev->pdev->dev;
	u32 size, size_align;
	struct sg_table *sgt;
	struct page **pages;
	unsigned int n_pages, i;
	int ret;

	isp_ctx->scp_mem_pa = scp_get_reserve_mem_phys(SCP_ISP_MEM_ID);
	size = scp_get_reserve_mem_size(SCP_ISP_MEM_ID);

	dev_dbg(dev, "scp mem addr:%pad size:%u MiB\n", &isp_ctx->scp_mem_pa,
		(size / SZ_1M));

	/* get iova address */
	sgt = &isp_ctx->sgtable;
	sg_alloc_table(sgt, 1, GFP_KERNEL);

	size_align = PAGE_ALIGN(size);
	n_pages = size_align >> PAGE_SHIFT;

	pages = kmalloc_array(n_pages, sizeof(struct page *), GFP_KERNEL);
	if (!pages)
		goto fail_pages_alloc;

	for (i = 0; i < n_pages; i++)
		pages[i] = phys_to_page(isp_ctx->scp_mem_pa + i * PAGE_SIZE);

	ret = sg_alloc_table_from_pages(sgt, pages, n_pages,
					0, size_align, GFP_KERNEL);
	if (ret) {
		dev_err(dev, "failed to allocate sg table:%d\n", ret);
		goto fail_table_alloc;
	}
	sgt->nents = dma_map_sg_attrs(dev, sgt->sgl, sgt->orig_nents,
				      DMA_BIDIRECTIONAL,
				      DMA_ATTR_SKIP_CPU_SYNC);
	if (!sgt->nents) {
		dev_err(dev, "failed to dma sg map\n");
		goto fail_map;
	}

	isp_ctx->scp_mem_iova = sg_dma_address(sgt->sgl);

	return 0;

fail_map:
	sg_free_table(sgt);
fail_table_alloc:
	while (n_pages--)
		__free_page(pages[n_pages]);
	kfree(pages);
fail_pages_alloc:
	return -ENOMEM;
}

static void isp_composer_deinit(struct mtk_isp_p1_ctx *isp_ctx)
{
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(isp_ctx);
	struct mtk_isp_queue_work *ipi_job, *tmp_ipi_job;

	list_for_each_entry_safe(ipi_job, tmp_ipi_job,
				 &isp_ctx->composer_txlist.queue,
				 list_entry) {
		list_del(&ipi_job->list_entry);
		kfree(ipi_job);
		atomic_dec(&isp_ctx->composer_txlist.queue_cnt);
	}

	atomic_set(&isp_ctx->ipi_occupied, 0);
	atomic_set(&isp_ctx->composing_frame, 0);
	mutex_destroy(&isp_ctx->composer_tx_lock);

	dma_unmap_sg_attrs(&p1_dev->pdev->dev, isp_ctx->sgtable.sgl,
			   isp_ctx->sgtable.orig_nents,
			   DMA_BIDIRECTIONAL, DMA_ATTR_SKIP_CPU_SYNC);
	sg_free_table(&isp_ctx->sgtable);

	if (!IS_ERR(isp_ctx->composer_tx_thread.thread)) {
		kthread_stop(isp_ctx->composer_tx_thread.thread);
		wake_up_interruptible(&isp_ctx->composer_tx_thread.wq);
		isp_ctx->composer_tx_thread.thread = NULL;
	}

	isp_ctx->composer_deinit_donecb(isp_ctx);
}

/*
 * Two kinds of flow control in isp_composer_tx_work.
 *
 * Case 1: IPI commands flow control. The maximum number of command queues is 3.
 * There are two types of IPI commands (SCP_ISP_CMD/SCP_ISP_FRAME) in P1 driver.
 * It is controlled by ipi_occupied.
 * The priority of SCP_ISP_CMD is higher than SCP_ISP_FRAME.
 *
 * Case 2: Frame buffers flow control. The maximum number of frame buffers is 3.
 * It is controlled by composing_frame.
 * Frame buffer is sent by SCP_ISP_FRAME command.
 */
static int isp_composer_tx_work(void *data)
{
	struct mtk_isp_p1_ctx *isp_ctx = (struct mtk_isp_p1_ctx *)data;
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(isp_ctx);
	struct device *dev = &p1_dev->pdev->dev;
	struct mtk_isp_queue_work *isp_composer_work, *tmp_ipi_job;
	struct isp_queue *composer_txlist = &isp_ctx->composer_txlist;
	int ret;

	while (1) {
		ret = wait_event_interruptible
			(isp_ctx->composer_tx_thread.wq,
			 (atomic_read(&composer_txlist->queue_cnt) > 0 &&
			 atomic_read(&isp_ctx->ipi_occupied)
				< ISP_COMPOSING_MAX_NUM &&
			 atomic_read(&isp_ctx->composing_frame)
				< ISP_FRAME_COMPOSING_MAX_NUM) ||
			 atomic_read(&isp_ctx->cmd_queued) > 0 &&
			 atomic_read(&isp_ctx->ipi_occupied)
				< ISP_COMPOSING_MAX_NUM ||
			 kthread_should_stop());

		if (kthread_should_stop())
			break;

		if (ret == ERESTARTSYS) {
			dev_err(dev, "interrupted by a signal!\n");
			continue;
		}

		spin_lock(&composer_txlist->lock);
		if (atomic_read(&isp_ctx->cmd_queued) > 0) {
			list_for_each_entry_safe(isp_composer_work, tmp_ipi_job,
						 &composer_txlist->queue,
						 list_entry) {
				if (isp_composer_work->type == SCP_ISP_CMD) {
					dev_dbg(dev, "Found a cmd\n");
					break;
				}
			}
		} else {
			if (atomic_read(&isp_ctx->composing_frame) >=
				ISP_FRAME_COMPOSING_MAX_NUM) {
				spin_unlock(&composer_txlist->lock);
				continue;
			}
			isp_composer_work =
			    list_first_entry_or_null
				(&composer_txlist->queue,
				 struct mtk_isp_queue_work,
				 list_entry);
		}

		list_del(&isp_composer_work->list_entry);
		atomic_dec(&composer_txlist->queue_cnt);
		spin_unlock(&composer_txlist->lock);

		if (isp_composer_work->type == SCP_ISP_CMD) {
			mutex_lock(&isp_ctx->composer_tx_lock);
			scp_ipi_send
				(p1_dev->scp_pdev,
				 SCP_IPI_ISP_CMD,
				 &isp_composer_work->cmd,
				 sizeof(isp_composer_work->cmd),
				 0);
			mutex_unlock(&isp_ctx->composer_tx_lock);
			atomic_dec(&isp_ctx->cmd_queued);
			atomic_inc(&isp_ctx->ipi_occupied);
			dev_dbg(dev,
				"%s cmd id %d sent, %d ipi buf occupied",
				__func__,
				isp_composer_work->cmd.cmd_id,
				atomic_read(&isp_ctx->ipi_occupied));
		} else if (isp_composer_work->type == SCP_ISP_FRAME) {
			mutex_lock(&isp_ctx->composer_tx_lock);
			scp_ipi_send
				(p1_dev->scp_pdev,
				 SCP_IPI_ISP_FRAME,
				 &isp_composer_work->frameparams,
				 sizeof(isp_composer_work->frameparams),
				 0);
			mutex_unlock(&isp_ctx->composer_tx_lock);
			atomic_inc(&isp_ctx->ipi_occupied);
			atomic_inc(&isp_ctx->composing_frame);
			dev_dbg(dev,
				"%s frame %d sent, %d ipi, %d CQ bufs occupied",
				__func__,
				isp_composer_work->frameparams.frame_seq_no,
				atomic_read(&isp_ctx->ipi_occupied),
				atomic_read(&isp_ctx->composing_frame));
		} else {
			dev_err(dev,
				"ignore IPI type: %d!\n",
				isp_composer_work->type);
			kfree(isp_composer_work);
			continue;
		}
		kfree(isp_composer_work);
	}
	return ret;
}

static int isp_composer_rx_work(void *data)
{
	struct mtk_isp_p1_ctx *isp_ctx = (struct mtk_isp_p1_ctx *)data;
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(data);
	struct device *dev = &p1_dev->pdev->dev;
	struct mtk_isp_scp_p1_cmd ipi_msg;
	int ret;
	unsigned int i;
	unsigned long flags;
	atomic_t *evts_end = &isp_ctx->composer_evts_end;
	atomic_t *evts_start = &isp_ctx->composer_evts_start;
	u8 ack_cmd_id;

	while (1) {
		ret = wait_event_interruptible(isp_ctx->composer_rx_thread.wq,
					       (atomic_read(evts_end) !=
					       atomic_read(evts_start)) ||
					       kthread_should_stop());

		if (kthread_should_stop())
			break;

		if (ret == ERESTARTSYS) {
			dev_err(dev, "interrupted by a signal!\n");
			continue;
		}

		spin_lock_irqsave(&isp_ctx->composer_evts_lock, flags);
		i = atomic_read(evts_start);
		memcpy(&ipi_msg, &isp_ctx->composer_evts[i], sizeof(ipi_msg));
		atomic_set(evts_start, ++i & 0x3);
		spin_unlock_irqrestore(&isp_ctx->composer_evts_lock, flags);

		switch (ipi_msg.cmd_id) {
		case ISP_CMD_ACK:
			ack_cmd_id = ipi_msg.ack_info.cmd_id;
			if (ack_cmd_id == ISP_CMD_FRAME_ACK) {
				dev_dbg(dev,
					"%s frame %d ack\n",
					__func__,
					ipi_msg.ack_info.frame_seq_no);
				atomic_set(&isp_ctx->composed_frame_id,
					   ipi_msg.ack_info.frame_seq_no);
			} else {
				dev_dbg(dev, "%s cmd id: %d",
					__func__,
					ack_cmd_id);
				if (ack_cmd_id == ISP_CMD_DEINIT) {
					isp_composer_deinit(isp_ctx);
					isp_ctx->composer_rx_thread.thread =
						NULL;
					return -1;
				}
			}
			break;
		default:
			break;
		};
	}
	return ret;
}

static void isp_composer_handler(void *data, unsigned int len, void *priv)
{
	struct mtk_isp_p1_ctx *isp_ctx;
	struct mtk_isp_scp_p1_cmd *ipi_msg_ptr;
	unsigned long flags;
	unsigned int i;

	ipi_msg_ptr = (struct mtk_isp_scp_p1_cmd *)data;
	isp_ctx = (struct mtk_isp_p1_ctx *)priv;

	atomic_dec_return(&isp_ctx->ipi_occupied);

	spin_lock_irqsave(&isp_ctx->composer_evts_lock, flags);
	i = atomic_read(&isp_ctx->composer_evts_end);
	memcpy(&isp_ctx->composer_evts[i], data, sizeof(*ipi_msg_ptr));
	atomic_set(&isp_ctx->composer_evts_end, ++i & 0x3);
	spin_unlock_irqrestore(&isp_ctx->composer_evts_lock, flags);

	wake_up_interruptible(&isp_ctx->composer_rx_thread.wq);
	wake_up_interruptible(&isp_ctx->composer_tx_thread.wq);
}

int isp_composer_init(struct mtk_isp_p1_ctx *isp_ctx)
{
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(isp_ctx);
	struct device *dev = &p1_dev->pdev->dev;
	int ret;

	ret = scp_ipi_register(p1_dev->scp_pdev,
			       SCP_IPI_ISP_CMD,
			       isp_composer_handler,
			       isp_ctx);
	if (ret)
		return ret;

	if (!isp_ctx->composer_tx_thread.thread) {
		mutex_init(&isp_ctx->composer_tx_lock);
		init_waitqueue_head(&isp_ctx->composer_tx_thread.wq);
		INIT_LIST_HEAD(&isp_ctx->composer_txlist.queue);
		spin_lock_init(&isp_ctx->composer_txlist.lock);
		isp_ctx->composer_tx_thread.thread =
			kthread_run(isp_composer_tx_work, (void *)isp_ctx,
				    "isp_composer_tx");
		if (IS_ERR(isp_ctx->composer_tx_thread.thread)) {
			dev_err(dev, "unable to start kthread\n");
			isp_ctx->composer_tx_thread.thread = NULL;
			return -ENOMEM;
		}
	}
	atomic_set(&isp_ctx->composer_txlist.queue_cnt, 0);

	if (!isp_ctx->composer_rx_thread.thread) {
		init_waitqueue_head(&isp_ctx->composer_rx_thread.wq);
		isp_ctx->composer_rx_thread.thread =
			kthread_run(isp_composer_rx_work, (void *)isp_ctx,
				    "isp_composer_rx");
		if (IS_ERR(isp_ctx->composer_rx_thread.thread)) {
			dev_err(dev, "unable to start kthread\n");
			isp_ctx->composer_rx_thread.thread = NULL;
			return -ENOMEM;
		}
	}

	atomic_set(&isp_ctx->composer_evts_start, 0);
	atomic_set(&isp_ctx->composer_evts_end, 0);
	spin_lock_init(&isp_ctx->composer_evts_lock);

	atomic_set(&isp_ctx->ipi_occupied, 0);
	atomic_set(&isp_ctx->composing_frame, 0);
	atomic_set(&isp_ctx->cmd_queued, 0);

	return 0;
}

void isp_composer_enqueue(struct mtk_isp_p1_ctx *isp_ctx,
			  void *data,
			  enum mtk_isp_scp_ipi_type type)
{
	struct mtk_isp_queue_work *isp_composer_work;
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(isp_ctx);
	struct device *dev = &p1_dev->pdev->dev;

	isp_composer_work = kzalloc(sizeof(*isp_composer_work), GFP_KERNEL);
	isp_composer_work->type = type;
	switch (type) {
	case SCP_ISP_CMD:
		memcpy(&isp_composer_work->cmd, data,
		       sizeof(isp_composer_work->cmd));

		spin_lock(&isp_ctx->composer_txlist.lock);
		list_add_tail(&isp_composer_work->list_entry,
			      &isp_ctx->composer_txlist.queue);
		atomic_inc(&isp_ctx->composer_txlist.queue_cnt);
		spin_unlock(&isp_ctx->composer_txlist.lock);

		dev_dbg(dev, "Enq ipi cmd id:%d\n",
			isp_composer_work->cmd.cmd_id);
		atomic_inc(&isp_ctx->cmd_queued);
		wake_up_interruptible(&isp_ctx->composer_tx_thread.wq);
		break;
	case SCP_ISP_FRAME:
		memcpy(&isp_composer_work->frameparams, data,
		       sizeof(isp_composer_work->frameparams));

		spin_lock(&isp_ctx->composer_txlist.lock);
		list_add_tail(&isp_composer_work->list_entry,
			      &isp_ctx->composer_txlist.queue);
		atomic_inc(&isp_ctx->composer_txlist.queue_cnt);
		spin_unlock(&isp_ctx->composer_txlist.lock);

		dev_dbg(dev, "Enq ipi frame_num:%d\n",
			isp_composer_work->frameparams.frame_seq_no);
		wake_up_interruptible(&isp_ctx->composer_tx_thread.wq);
		break;
	default:
		break;
	}
}

int isp_composer_hw_init(struct mtk_isp_p1_ctx *isp_ctx)
{
	struct mtk_isp_scp_p1_cmd composer_tx_cmd;
	int ret;

	ret = isp_composer_dma_sg_init(isp_ctx);
	if (ret)
		return ret;

	memset(&composer_tx_cmd, 0, sizeof(composer_tx_cmd));
	composer_tx_cmd.cmd_id = ISP_CMD_INIT;
	composer_tx_cmd.frameparam.hw_module = isp_ctx->isp_hw_module;
	composer_tx_cmd.frameparam.cq_addr.iova = isp_ctx->scp_mem_iova;
	composer_tx_cmd.frameparam.cq_addr.scp_addr = isp_ctx->scp_mem_pa;
	isp_composer_enqueue(isp_ctx, &composer_tx_cmd, SCP_ISP_CMD);

	return 0;
}

void isp_composer_meta_config(struct mtk_isp_p1_ctx *isp_ctx,
			      unsigned int dma)
{
	struct mtk_isp_scp_p1_cmd composer_tx_cmd;

	memset(&composer_tx_cmd, 0, sizeof(composer_tx_cmd));
	composer_tx_cmd.cmd_id = ISP_CMD_CONFIG_META;
	composer_tx_cmd.cfg_meta_out_param.enabled_meta_dmas = dma;
	isp_composer_enqueue(isp_ctx, &composer_tx_cmd, SCP_ISP_CMD);
}

void isp_composer_hw_config(struct mtk_isp_p1_ctx *isp_ctx,
			    struct p1_config_param *config_param)
{
	struct mtk_isp_scp_p1_cmd composer_tx_cmd;

	memset(&composer_tx_cmd, 0, sizeof(composer_tx_cmd));
	composer_tx_cmd.cmd_id = ISP_CMD_CONFIG;
	memcpy(&composer_tx_cmd.config_param, config_param,
	       sizeof(*config_param));
	isp_composer_enqueue(isp_ctx, &composer_tx_cmd, SCP_ISP_CMD);
}

void isp_composer_stream_off(struct mtk_isp_p1_ctx *isp_ctx)
{
	struct mtk_isp_queue_work *isp_composer_work, *tmp_ipi_job;
	struct isp_queue *composer_txlist = &isp_ctx->composer_txlist;

	if (!atomic_read(&isp_ctx->cmd_queued))
		return;

	spin_lock(&composer_txlist->lock);
	list_for_each_entry_safe(isp_composer_work, tmp_ipi_job,
				 &composer_txlist->queue,
				 list_entry) {
		if (isp_composer_work->type == SCP_ISP_CMD &&
			isp_composer_work->cmd.cmd_id == ISP_CMD_ENQUEUE_META) {
			list_del(&isp_composer_work->list_entry);
			atomic_dec(&isp_ctx->cmd_queued);
			atomic_dec(&composer_txlist->queue_cnt);
			kfree(isp_composer_work);
		}
	}
	spin_unlock(&composer_txlist->lock);
}

void isp_composer_stream(struct mtk_isp_p1_ctx *isp_ctx, int on)
{
	struct mtk_isp_scp_p1_cmd composer_tx_cmd;

	memset(&composer_tx_cmd, 0, sizeof(composer_tx_cmd));
	composer_tx_cmd.cmd_id = ISP_CMD_STREAM;
	composer_tx_cmd.is_stream_on = on;

	isp_composer_enqueue(isp_ctx, &composer_tx_cmd, SCP_ISP_CMD);

	/* Remove ISP_CMD_ENQUEUE_META commands due to stream-off */
	if (!on)
		isp_composer_stream_off(isp_ctx);
}

void isp_composer_hw_deinit(struct mtk_isp_p1_ctx *isp_ctx,
			    void (*donecb)(void *data))
{
	struct mtk_isp_scp_p1_cmd composer_tx_cmd;

	memset(&composer_tx_cmd, 0, sizeof(composer_tx_cmd));
	composer_tx_cmd.cmd_id = ISP_CMD_DEINIT;
	isp_ctx->composer_deinit_donecb = donecb;
	isp_composer_enqueue(isp_ctx, &composer_tx_cmd, SCP_ISP_CMD);
}
