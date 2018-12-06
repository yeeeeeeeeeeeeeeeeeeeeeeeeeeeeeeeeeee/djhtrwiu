// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2018 MediaTek Inc.

#include <linux/atomic.h>
#include <linux/kthread.h>
#include <linux/platform_data/mtk_scp.h>
#include <linux/pm_runtime.h>
#include <linux/remoteproc.h>
#include <linux/sched.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/vmalloc.h>

#include "mtk_cam.h"

static void isp_composer_deinit(struct mtk_isp_p1_ctx *isp_ctx)
{
	struct mtk_isp_queue_work *ipi_job, *tmp_ipi_job;

	atomic_set(&isp_ctx->cmd_queued, 0);
	atomic_set(&isp_ctx->composer_txlist.queue_cnt, 0);
	atomic_set(&isp_ctx->composing_frame, 0);
	atomic_set(&isp_ctx->ipi_occupied, 0);

	spin_lock(&isp_ctx->composer_txlist.lock);
	list_for_each_entry_safe(ipi_job, tmp_ipi_job,
				 &isp_ctx->composer_txlist.queue,
				 list_entry) {
		list_del(&ipi_job->list_entry);
		kfree(ipi_job);
	}
	atomic_set(&isp_ctx->composer_txlist.queue_cnt, 0);
	spin_unlock(&isp_ctx->composer_txlist.lock);

	mutex_lock(&isp_ctx->lock);
	if (isp_ctx->composer_tx_thread.thread) {
		kthread_stop(isp_ctx->composer_tx_thread.thread);
		wake_up_interruptible(&isp_ctx->composer_tx_thread.wq);
		isp_ctx->composer_tx_thread.thread = NULL;
	}

	if (isp_ctx->composer_deinit_thread.thread) {
		wake_up(&isp_ctx->composer_deinit_thread.wq);
		isp_ctx->composer_deinit_thread.thread = NULL;
	}
	mutex_unlock(&isp_ctx->lock);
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
			 (atomic_read(&isp_ctx->cmd_queued) > 0 &&
			 atomic_read(&isp_ctx->ipi_occupied)
				< ISP_COMPOSING_MAX_NUM) ||
			 kthread_should_stop());

		if (kthread_should_stop())
			break;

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
			scp_ipi_send
				(p1_dev->scp_pdev,
				 SCP_IPI_ISP_CMD,
				 &isp_composer_work->cmd,
				 sizeof(isp_composer_work->cmd),
				 0);
			atomic_dec(&isp_ctx->cmd_queued);
			atomic_inc(&isp_ctx->ipi_occupied);
			dev_dbg(dev,
				"%s cmd id %d sent, %d ipi buf occupied",
				__func__,
				isp_composer_work->cmd.cmd_id,
				atomic_read(&isp_ctx->ipi_occupied));
		} else if (isp_composer_work->type == SCP_ISP_FRAME) {
			scp_ipi_send
				(p1_dev->scp_pdev,
				 SCP_IPI_ISP_FRAME,
				 &isp_composer_work->frameparams,
				 sizeof(isp_composer_work->frameparams),
				 0);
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
		}
		kfree(isp_composer_work);
	}
	return ret;
}

static int isp_composer_deinit_work(void *data)
{
	struct mtk_isp_p1_ctx *isp_ctx = (struct mtk_isp_p1_ctx *)data;
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(data);
	struct device *dev = &p1_dev->pdev->dev;

	wait_event_interruptible(isp_ctx->composer_deinit_thread.wq,
				 atomic_read(&isp_ctx->scp_state) == SCP_OFF ||
				 kthread_should_stop());

	dev_dbg(dev, "%s run deinit", __func__);
	isp_composer_deinit(isp_ctx);

	return 0;
}

static void isp_composer_handler(void *data, unsigned int len, void *priv)
{
	struct mtk_isp_p1_ctx *isp_ctx = (struct mtk_isp_p1_ctx *)priv;
	struct isp_p1_device *p1_dev = p1_ctx_to_dev(isp_ctx);
	struct device *dev = &p1_dev->pdev->dev;
	struct mtk_isp_scp_p1_cmd *ipi_msg;

	ipi_msg = (struct mtk_isp_scp_p1_cmd *)data;

	if (ipi_msg->cmd_id != ISP_CMD_ACK)
		return;

	if (ipi_msg->ack_info.cmd_id == ISP_CMD_FRAME_ACK) {
		atomic_set(&isp_ctx->composed_frame_id,
			   ipi_msg->ack_info.frame_seq_no);
		dev_dbg(dev, "ack frame_num:%d",
			ipi_msg->ack_info.frame_seq_no);
	} else if (ipi_msg->ack_info.cmd_id == ISP_CMD_DEINIT) {
		dev_dbg(dev, "ISP_CMD_DEINIT is acked");
		atomic_set(&isp_ctx->scp_state, SCP_OFF);
		wake_up_interruptible(&isp_ctx->composer_deinit_thread.wq);
	}

	atomic_dec_return(&isp_ctx->ipi_occupied);
	wake_up_interruptible(&isp_ctx->composer_tx_thread.wq);
}

int isp_composer_init(struct device *dev)
{
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	int ret;

	ret = scp_ipi_register(p1_dev->scp_pdev,
			       SCP_IPI_ISP_CMD,
			       isp_composer_handler,
			       isp_ctx);
	if (ret)
		return ret;

	atomic_set(&isp_ctx->cmd_queued, 0);
	atomic_set(&isp_ctx->composer_txlist.queue_cnt, 0);
	atomic_set(&isp_ctx->composing_frame, 0);
	atomic_set(&isp_ctx->ipi_occupied, 0);
	atomic_set(&isp_ctx->scp_state, SCP_ON);

	mutex_lock(&isp_ctx->lock);
	if (!isp_ctx->composer_tx_thread.thread) {
		init_waitqueue_head(&isp_ctx->composer_tx_thread.wq);
		INIT_LIST_HEAD(&isp_ctx->composer_txlist.queue);
		spin_lock_init(&isp_ctx->composer_txlist.lock);
		isp_ctx->composer_tx_thread.thread =
			kthread_run(isp_composer_tx_work, isp_ctx,
				    "isp_composer_tx");
		if (IS_ERR(isp_ctx->composer_tx_thread.thread)) {
			dev_err(dev, "unable to start kthread\n");
			isp_ctx->composer_tx_thread.thread = NULL;
			goto nomem;
		}
	} else {
		dev_warn(dev, "old tx thread is existed\n");
	}

	if (!isp_ctx->composer_deinit_thread.thread) {
		init_waitqueue_head(&isp_ctx->composer_deinit_thread.wq);
		isp_ctx->composer_deinit_thread.thread =
			kthread_run(isp_composer_deinit_work, isp_ctx,
				    "isp_composer_deinit_work");
		if (IS_ERR(isp_ctx->composer_deinit_thread.thread)) {
			dev_err(dev, "unable to start kthread\n");
			isp_ctx->composer_deinit_thread.thread = NULL;
			goto nomem;
		}
	} else {
		dev_warn(dev, "old rx thread is existed\n");
	}
	mutex_unlock(&isp_ctx->lock);

	return 0;

nomem:
	mutex_unlock(&isp_ctx->lock);

	return -ENOMEM;
}

void isp_composer_enqueue(struct device *dev,
			  void *data,
			  enum mtk_isp_scp_type type)
{
	struct mtk_isp_queue_work *isp_composer_work;
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;

	isp_composer_work = kzalloc(sizeof(*isp_composer_work), GFP_KERNEL);
	isp_composer_work->type = type;

	switch (type) {
	case SCP_ISP_CMD:
		memcpy(&isp_composer_work->cmd, data,
		       sizeof(isp_composer_work->cmd));
		dev_dbg(dev, "Enq ipi cmd id:%d\n",
			isp_composer_work->cmd.cmd_id);

		spin_lock(&isp_ctx->composer_txlist.lock);
		list_add_tail(&isp_composer_work->list_entry,
			      &isp_ctx->composer_txlist.queue);
		atomic_inc(&isp_ctx->composer_txlist.queue_cnt);
		spin_unlock(&isp_ctx->composer_txlist.lock);

		atomic_inc(&isp_ctx->cmd_queued);
		wake_up_interruptible(&isp_ctx->composer_tx_thread.wq);
		break;
	case SCP_ISP_FRAME:
		memcpy(&isp_composer_work->frameparams, data,
		       sizeof(isp_composer_work->frameparams));
		dev_dbg(dev, "Enq ipi frame_num:%d\n",
			isp_composer_work->frameparams.frame_seq_no);

		spin_lock(&isp_ctx->composer_txlist.lock);
		list_add_tail(&isp_composer_work->list_entry,
			      &isp_ctx->composer_txlist.queue);
		atomic_inc(&isp_ctx->composer_txlist.queue_cnt);
		spin_unlock(&isp_ctx->composer_txlist.lock);

		wake_up_interruptible(&isp_ctx->composer_tx_thread.wq);
		break;
	default:
		break;
	}
}

void isp_composer_hw_init(struct device *dev)
{
	struct mtk_isp_scp_p1_cmd composer_tx_cmd;
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;

	memset(&composer_tx_cmd, 0, sizeof(composer_tx_cmd));
	composer_tx_cmd.cmd_id = ISP_CMD_INIT;
	composer_tx_cmd.frameparam.hw_module = isp_ctx->isp_hw_module;
	composer_tx_cmd.frameparam.cq_addr.iova = isp_ctx->scp_mem_iova;
	composer_tx_cmd.frameparam.cq_addr.scp_addr = isp_ctx->scp_mem_pa;
	isp_composer_enqueue(dev, &composer_tx_cmd, SCP_ISP_CMD);
}

void isp_composer_meta_config(struct device *dev,
			      unsigned int dma)
{
	struct mtk_isp_scp_p1_cmd composer_tx_cmd;

	memset(&composer_tx_cmd, 0, sizeof(composer_tx_cmd));
	composer_tx_cmd.cmd_id = ISP_CMD_CONFIG_META;
	composer_tx_cmd.cfg_meta_out_param.enabled_meta_dmas = dma;
	isp_composer_enqueue(dev, &composer_tx_cmd, SCP_ISP_CMD);
}

void isp_composer_hw_config(struct device *dev,
			    struct p1_config_param *config_param)
{
	struct mtk_isp_scp_p1_cmd composer_tx_cmd;

	memset(&composer_tx_cmd, 0, sizeof(composer_tx_cmd));
	composer_tx_cmd.cmd_id = ISP_CMD_CONFIG;
	memcpy(&composer_tx_cmd.config_param, config_param,
	       sizeof(*config_param));
	isp_composer_enqueue(dev, &composer_tx_cmd, SCP_ISP_CMD);
}

void isp_composer_stream(struct device *dev, int on)
{
	struct mtk_isp_scp_p1_cmd composer_tx_cmd;

	memset(&composer_tx_cmd, 0, sizeof(composer_tx_cmd));
	composer_tx_cmd.cmd_id = ISP_CMD_STREAM;
	composer_tx_cmd.is_stream_on = on;
	isp_composer_enqueue(dev, &composer_tx_cmd, SCP_ISP_CMD);
}

void isp_composer_hw_deinit(struct device *dev)
{
	struct mtk_isp_scp_p1_cmd composer_tx_cmd;
	struct isp_p1_device *p1_dev = get_p1_device(dev);
	struct mtk_isp_p1_ctx *isp_ctx = &p1_dev->isp_ctx;
	int ret;

	memset(&composer_tx_cmd, 0, sizeof(composer_tx_cmd));
	composer_tx_cmd.cmd_id = ISP_CMD_DEINIT;
	isp_composer_enqueue(dev, &composer_tx_cmd, SCP_ISP_CMD);

	/* Wait for ISP_CMD_DEINIT command is handled done */
	ret = wait_event_timeout(isp_ctx->composer_deinit_thread.wq,
				 atomic_read(&isp_ctx->scp_state) == SCP_OFF,
				 msecs_to_jiffies(2000));
	if (ret)
		return;

	dev_warn(dev, "Timeout & local de-init\n");
	isp_composer_deinit(isp_ctx);
}
