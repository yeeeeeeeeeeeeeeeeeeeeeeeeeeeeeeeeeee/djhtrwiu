// SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Holmes Chiou <holmes.chiou@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/device.h>
#include <linux/dma-iommu.h>
#include <linux/kthread.h>
#include <linux/module.h>
#include <linux/of_device.h>
#include <linux/platform_data/mtk_scp.h>
#include <linux/pm_runtime.h>
#include <linux/remoteproc.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include "mtk-mdp3-cmdq.h"
#include "mtk_dip-dev.h"
#include "mtk_dip-hw.h"

#define DIP_DEV_NAME			"camera-dip"

#define DIP_COMPOSER_THREAD_TIMEOUT	16U
#define DIP_COMPOSING_WQ_TIMEOUT	16U
#define DIP_COMPOSING_MAX_NUM		3
#define DIP_FLUSHING_WQ_TIMEOUT		16U
#define DIP_MAX_ERR_COUNT		188U

#define DIP_FRM_SZ			(84 * 1024)
#define DIP_SUB_FRM_SZ			(20 * 1024)
#define DIP_TUNING_SZ			(32 * 1024)
#define DIP_COMP_SZ			(28 * 1024)
#define DIP_FRAMEPARAM_SZ		(4 * 1024)

#define DIP_TUNING_OFFSET		DIP_SUB_FRM_SZ
#define DIP_COMP_OFFSET			(DIP_TUNING_OFFSET + DIP_TUNING_SZ)
#define DIP_FRAMEPARAM_OFFSET		(DIP_COMP_OFFSET + DIP_COMP_SZ)
#define DIP_SUB_FRM_DATA_NUM		32
#define DIP_SCP_WORKINGBUF_OFFSET	(5 * 1024 * 1024)

static inline struct mtk_dip_hw *get_dip_device(struct device *dev)
{
	struct mtk_dip_dev *dip_dev = dev_get_drvdata(dev);

	if (dip_dev)
		return &dip_dev->dip_hw;
	else
		return NULL;
}

static struct img_frameparam *dip_create_framejob(int sequence)
{
	struct mtk_dip_hw_frame_job *fjob;

	fjob = kzalloc(sizeof(*fjob), GFP_ATOMIC);

	if (!fjob)
		return NULL;

	fjob->sequence = sequence;

	return &fjob->fparam;
}

static void dip_free_framejob(struct img_frameparam *fparam)
{
	struct mtk_dip_hw_frame_job *fjob;

	fjob = mtk_dip_fparam_to_job(fparam);
	fjob->sequence = -1;

	kfree(fjob);
}

static int dip_send(struct platform_device *pdev, enum scp_ipi_id id,
		    void *buf, unsigned int  len, unsigned int wait)
{
	return scp_ipi_send(pdev, id, buf, len, wait);
}

static struct mtk_dip_pipe *get_mtk_dip_pipe(struct mtk_dip_dev *dip_dev,
					     unsigned int pipe_id)
{
	if (pipe_id < 0 && pipe_id >= MTK_DIP_PIPE_ID_TOTAL_NUM)
		return NULL;
	return &dip_dev->dip_pipe[pipe_id];
}

static void call_mtk_dip_pipe_finish(struct mtk_dip_hw *dip_hw,
				     struct img_ipi_frameparam *iparam)
{
	struct mtk_dip_dev *dip_dev;
	struct mtk_dip_pipe *dip_pipe;
	enum vb2_buffer_state vbf_state;
	int pipe_id;
	int ret;

	if (!dip_hw) {
		pr_err("%s: can't update buffer status, dip_hw is NULL\n",
		       __func__);
		return;
	}

	dip_dev = mtk_dip_hw_to_dev(dip_hw);

	if (!iparam) {
		dev_dbg(&dip_dev->pdev->dev, "%s: iparam can't be NULL\n",
			__func__);
		return;
	}

	pipe_id = mtk_dip_pipe_get_pipe_from_job_id(iparam->index);
	dip_pipe = get_mtk_dip_pipe(dip_dev, pipe_id);
	if (!dip_pipe) {
		dev_dbg(&dip_dev->pdev->dev,
			"%s: unknown pipe id(%d)\n", __func__, pipe_id);
		return;
	}

	if (iparam->state == FRAME_STATE_ERROR)
		vbf_state = VB2_BUF_STATE_ERROR;
	else
		vbf_state = VB2_BUF_STATE_DONE;

	dev_dbg(&dip_dev->pdev->dev,
		"%s: ready to return buffers,pipe(%d),pipe_job_id(%d)\n",
		__func__, pipe_id, iparam->index);

	ret = mtk_dip_pipe_job_finish(dip_pipe, iparam->index, vbf_state);
	if (ret)
		dev_dbg(&dip_dev->pdev->dev, "%s: finish CB failed(%d)\n",
			__func__, ret);
}

static void mtk_dip_notify(void *data)
{
	struct mtk_dip_hw *dip_hw;
	struct mtk_dip_dev *dip_dev;
	struct img_frameparam *framejob;
	struct mtk_dip_hw_user_id *user_id;
	struct mtk_dip_hw_subframe *buf, *tmpbuf;
	struct img_ipi_frameparam *frameparam;
	struct img_ipi_param ipi_param;
	u32 num;
	bool found = false;

	frameparam = (struct img_ipi_frameparam *)data;
	dip_hw = (struct mtk_dip_hw *)frameparam->drv_data;
	dip_dev = mtk_dip_hw_to_dev(dip_hw);
	framejob = container_of(frameparam,
				struct img_frameparam,
				frameparam);
	if (frameparam->state == FRAME_STATE_HW_TIMEOUT) {
		ipi_param.usage = IMG_IPI_DEBUG;
		dip_send(dip_hw->scp_pdev, SCP_IPI_DIP,
			 (void *)&ipi_param, sizeof(ipi_param), 0);
		dev_err(&dip_dev->pdev->dev, "%s: frame no(%d) HW timeout\n",
			__func__, frameparam->frame_no);
	}

	mutex_lock(&dip_hw->dip_usedbufferlist.queuelock);
	list_for_each_entry_safe(buf, tmpbuf,
				 &dip_hw->dip_usedbufferlist.queue,
				 list_entry) {
		if (buf->buffer.pa == frameparam->subfrm_data.pa) {
			list_del(&buf->list_entry);
			dip_hw->dip_usedbufferlist.queue_cnt--;
			found = true;
			dev_dbg(&dip_dev->pdev->dev,
				"%s: Found used buffer(%x)\n",
				__func__, buf->buffer.pa);
			break;
		}
	}
	mutex_unlock(&dip_hw->dip_usedbufferlist.queuelock);

	if (!found) {
		dev_err(&dip_dev->pdev->dev,
			"%s: frame_no(%d), buf(%x), used buf cnt(%d)\n",
			__func__, frameparam->frame_no,
			frameparam->subfrm_data.pa,
			dip_hw->dip_usedbufferlist.queue_cnt);

		frameparam->state = FRAME_STATE_ERROR;

	} else {
		mutex_lock(&dip_hw->dip_freebufferlist.queuelock);
		list_add_tail(&buf->list_entry,
			      &dip_hw->dip_freebufferlist.queue);
		dip_hw->dip_freebufferlist.queue_cnt++;
		mutex_unlock(&dip_hw->dip_freebufferlist.queuelock);

		frameparam->state = FRAME_STATE_DONE;
	}

	call_mtk_dip_pipe_finish(dip_hw, frameparam);

	found = false;
	mutex_lock(&dip_hw->dip_useridlist.queuelock);
	list_for_each_entry(user_id,
			    &dip_hw->dip_useridlist.queue,
			    list_entry) {
		if (mtk_dip_pipe_get_pipe_from_job_id(frameparam->index)
			== user_id->id) {
			user_id->num--;
			dev_dbg(&dip_dev->pdev->dev,
				"%s: user_id(%x) found, cnt(%d)\n",
				__func__, user_id->id, user_id->num);
			found = true;
			break;
		}
	}
	mutex_unlock(&dip_hw->dip_useridlist.queuelock);
	wake_up(&dip_hw->flushing_wq);
	dev_dbg(&dip_dev->pdev->dev,
		"%s: frame_no(%d) is finished\n",
		__func__, framejob->frameparam.frame_no);
	dip_free_framejob(framejob);
	clk_bulk_disable_unprepare(MTK_DIP_CLK_NUM, dip_hw->clks);

	num = atomic_dec_return(&dip_hw->num_running);
	dev_dbg(&dip_dev->pdev->dev, "%s: running cnt(%d)\n", __func__, num);
}

static void mdp_cb_worker(struct work_struct *work)
{
	struct mtk_dip_hw_mdpcb_work *mdpcb_work;

	mdpcb_work = container_of(work, struct mtk_dip_hw_mdpcb_work,
				  frame_work);
	mtk_dip_notify(mdpcb_work->frameparams);
	kfree(mdpcb_work);
}

static struct img_ipi_frameparam *convert_to_fparam(struct cmdq_cb_data *data)
{
	struct mtk_dip_hw *dip_hw;
	struct mtk_dip_dev *dip_dev;
	struct mtk_dip_hw_frame_job *fjob;
	struct img_ipi_frameparam *ipi_fparam;

	if (!data) {
		pr_err("%s: cmdq_cb_data can't be NULL\n",
		       __func__);
		return NULL;
	}

	if (data->sta != CMDQ_CB_NORMAL)
		pr_debug("%s: got CMDQ CB(%d) without CMDQ_CB_NORMAL\n",
			 __func__, data->sta);

	if (!data->data) {
		pr_err("%s: got NULL in cmdq_cb_data\n",
		       __func__);
		return NULL;
	}

	fjob = mtk_dip_ipi_fparam_to_job(data->data);
	if (fjob->sequence == -1) {
		pr_err("%s: Invalid cmdq_cb_data(%p)\n",
		       __func__, data);
		ipi_fparam = NULL;
	} else {
		ipi_fparam = &fjob->fparam.frameparam;
		dip_hw = (struct mtk_dip_hw *)ipi_fparam->drv_data;
		dip_dev = mtk_dip_hw_to_dev(dip_hw);
	}

	dev_dbg(&dip_dev->pdev->dev, "%s: framejob(%p), seq(%d)\n",
		__func__, fjob, fjob->sequence);
	dev_dbg(&dip_dev->pdev->dev, "%s: idx(%d), no(%d), s(%d), n_in(%d), n_out(%d), drv(%p)\n",
		__func__,
		fjob->fparam.frameparam.index,
		fjob->fparam.frameparam.frame_no,
		fjob->fparam.frameparam.state,
		fjob->fparam.frameparam.num_inputs,
		fjob->fparam.frameparam.num_outputs,
		fjob->fparam.frameparam.drv_data
	);

	return ipi_fparam;
}

/* Maybe in IRQ context of cmdq */
static void dip_mdp_cb_func(struct cmdq_cb_data data)
{
	struct img_ipi_frameparam *frameparam;
	struct mtk_dip_hw *dip_hw;
	struct mtk_dip_dev *dip_dev;
	struct mtk_dip_hw_mdpcb_work *mdpcb_work;

	frameparam = convert_to_fparam(&data);
	if (!frameparam) {
		pr_err("%s: return due to NULL cmdq_cb_data)",
		       __func__, &data);
		return;
	}

	dip_hw = (struct mtk_dip_hw *)frameparam->drv_data;
	dip_dev = mtk_dip_hw_to_dev(dip_hw);

	mdpcb_work = kzalloc(sizeof(*mdpcb_work), GFP_ATOMIC);

	if (WARN_ONCE(!mdpcb_work, "%s: frame_no(%d) is lost",
		      __func__, frameparam->frame_no))
		return;

	INIT_WORK(&mdpcb_work->frame_work, mdp_cb_worker);
	mdpcb_work->frameparams = frameparam;
	if (data.sta != CMDQ_CB_NORMAL)
		mdpcb_work->frameparams->state = FRAME_STATE_HW_TIMEOUT;

	queue_work(dip_hw->mdpcb_workqueue, &mdpcb_work->frame_work);
}

static void dip_scp_handler(void *data, unsigned int len, void *priv)
{
	struct img_frameparam *framejob;
	struct img_ipi_frameparam *frameparam;
	struct mtk_dip_dev *dip_dev = (struct mtk_dip_dev *)priv;
	struct mtk_dip_hw *dip_hw = &dip_dev->dip_hw;
	struct img_ipi_param *ipi_param;
	unsigned long flags;
	u32 num;

	if (WARN_ONCE(!data, "%s: failed due to NULL data\n", __func__))
		return;

	ipi_param = (struct img_ipi_param *)data;
	if (ipi_param->usage != IMG_IPI_FRAME) {
		dev_dbg(&dip_dev->pdev->dev,
			"%s: recevied SCP_IPI_DIP ACK, ipi_param.usage(%d)\n",
			__func__, ipi_param->usage);
		return;
	}

	frameparam = (struct img_ipi_frameparam *)ipi_param->frm_param.va;
	framejob = dip_create_framejob(frameparam->index);
	if (WARN_ONCE(!framejob, "%s: frame_no(%d) is lost\n",
		      __func__, frameparam->frame_no))
		return;

	memcpy(&framejob->frameparam, frameparam, sizeof(framejob->frameparam));
	num = atomic_dec_return(&dip_hw->num_composing);
	wake_up(&dip_hw->composing_wq);

	spin_lock_irqsave(&dip_hw->dip_gcejoblist.queuelock, flags);
	list_add_tail(&framejob->list_entry, &dip_hw->dip_gcejoblist.queue);
	dip_hw->dip_gcejoblist.queue_cnt++;
	spin_unlock_irqrestore(&dip_hw->dip_gcejoblist.queuelock, flags);

	dev_dbg(&dip_dev->pdev->dev,
		"%s: frame_no(%d) is back, composing num(%d)\n",
		__func__, frameparam->frame_no, num);

	wake_up(&dip_hw->dip_runner_thread.wq);
}

static int dip_runner_func(void *data)
{
	struct img_frameparam *framejob;
	struct mtk_dip_hw *dip_hw;
	struct mtk_dip_dev *dip_dev;
	struct mtk_dip_hw_user_id *user_id;
	unsigned long flags;
	bool found;
	u32 queuecnt, num;
	int ret;

	dip_hw = (struct mtk_dip_hw *)data;
	dip_dev = mtk_dip_hw_to_dev(dip_hw);

	while (1) {
		spin_lock_irqsave(&dip_hw->dip_gcejoblist.queuelock, flags);
		queuecnt = dip_hw->dip_gcejoblist.queue_cnt;
		spin_unlock_irqrestore(&dip_hw->dip_gcejoblist.queuelock,
				       flags);

		ret = wait_event_interruptible_timeout
			(dip_hw->dip_runner_thread.wq,
			 queuecnt || kthread_should_stop(),
			 msecs_to_jiffies(DIP_COMPOSER_THREAD_TIMEOUT));

		if (kthread_should_stop())
			break;

		if (!ret) {
			/* Timeout */
			ret = -ETIME;
		} else if (ret == -ERESTARTSYS) {
			dev_err(&dip_dev->pdev->dev,
				"%s: interrupted by a signal\n", __func__);
		}

		if (queuecnt > 0) {
			spin_lock_irqsave(&dip_hw->dip_gcejoblist.queuelock,
					  flags);
			framejob = list_first_entry
				(&dip_hw->dip_gcejoblist.queue,
				 struct img_frameparam, list_entry);

			dip_hw->dip_gcejoblist.queue_cnt--;
			list_del(&framejob->list_entry);
			spin_unlock_irqrestore
				(&dip_hw->dip_gcejoblist.queuelock, flags);

			found = false;
			mutex_lock(&dip_hw->dip_useridlist.queuelock);
			list_for_each_entry(user_id,
					    &dip_hw->dip_useridlist.queue,
					    list_entry) {
				int id = framejob->frameparam.index;

				if (mtk_dip_pipe_get_pipe_from_job_id(id) ==
					user_id->id) {
					found = true;
					break;
				}
			}
			mutex_unlock(&dip_hw->dip_useridlist.queuelock);

			if (!found) {
				dev_err(&dip_dev->pdev->dev,
					"%s: frame_no(%d), idx(0x%x) is abnormal\n",
					__func__,
					framejob->frameparam.frame_no,
					framejob->frameparam.index);
				/*
				 * Due to error index, DIP driver could NOT
				 * notify the V4L2 common driver to
				 * return buffer
				 */
				dip_free_framejob(framejob);
				continue;
			}

			mutex_lock(&dip_hw->dip_useridlist.queuelock);
			if (user_id->state == DIP_STATE_STREAMOFF) {
				user_id->num--;
				mutex_unlock
					(&dip_hw->dip_useridlist.queuelock);
				framejob->frameparam.state =
					FRAME_STATE_STREAMOFF;
				call_mtk_dip_pipe_finish(dip_hw,
							 &framejob->frameparam);

				dev_dbg(&dip_dev->pdev->dev,
					"%s: user_id(%x) streamoff, current num(%d); frame_no(%d) flushed\n",
					__func__, user_id->id, user_id->num,
					framejob->frameparam.frame_no);

				dip_free_framejob(framejob);
				continue;
			}
			mutex_unlock(&dip_hw->dip_useridlist.queuelock);

			dev_dbg(&dip_dev->pdev->dev,
				"%s: MDP run frame_no(%d) and the rest joblist cnt(%d)\n",
				__func__, framejob->frameparam.frame_no,
				dip_hw->dip_gcejoblist.queue_cnt);

			/*
			 * Call MDP/GCE API to do HW excecution
			 * Pass the framejob to MDP driver
			 */
			framejob->frameparam.state = FRAME_STATE_COMPOSING;

			ret = clk_bulk_prepare_enable(MTK_DIP_CLK_NUM,
						      dip_hw->clks);
			if (ret)
				dev_err(&dip_dev->pdev->dev, "failed to enable dip clks\n");

			mdp_cmdq_sendtask
				(dip_hw->mdp_pdev,
				 (struct img_config *)
					framejob->frameparam.config_data.va,
				 &framejob->frameparam, NULL, false,
				 dip_mdp_cb_func,
				 (void *)&framejob->frameparam);

			num = atomic_inc_return(&dip_hw->num_running);
			dev_dbg(&dip_dev->pdev->dev,
				"%s,MDP running num(%d)\n", __func__, num);
		}

	};
	dev_dbg(&dip_dev->pdev->dev,
		"%s: runner thread terminated\n", __func__);

	return 0;
}

static void dip_submit_worker(struct work_struct *work)
{
	struct mtk_dip_hw_submit_work *dip_submit_work =
		container_of(work, struct mtk_dip_hw_submit_work, frame_work);
	struct mtk_dip_hw  *dip_hw = dip_submit_work->dip_hw;
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(dip_hw);
	struct mtk_dip_hw_work *dip_work;
	struct mtk_dip_hw_subframe *buf;
	struct img_ipi_param ipi_param;
	u32 len, num;
	int ret;

	num  = atomic_read(&dip_hw->num_composing);

	mutex_lock(&dip_hw->dip_worklist.queuelock);
	dip_work = list_first_entry(&dip_hw->dip_worklist.queue,
				    struct mtk_dip_hw_work, list_entry);
	list_del(&dip_work->list_entry);
	dip_hw->dip_worklist.queue_cnt--;
	len = dip_hw->dip_worklist.queue_cnt;
	mutex_unlock(&dip_hw->dip_worklist.queuelock);

	mutex_lock(&dip_hw->dip_useridlist.queuelock);
	if (dip_work->user_id->state == DIP_STATE_STREAMOFF) {
		dip_work->user_id->num--;
		mutex_unlock(&dip_hw->dip_useridlist.queuelock);

		dip_work->frameparams.state = FRAME_STATE_STREAMOFF;
		call_mtk_dip_pipe_finish(dip_hw, &dip_work->frameparams);

		dev_dbg(&dip_dev->pdev->dev,
			"%s: user_id(%x) is streamoff,num(%d),frame_no(%d),idx:0x%x\n",
			 __func__, dip_work->user_id->id,
			 dip_work->user_id->num,
			dip_work->frameparams.frame_no,
			dip_work->frameparams.index);

		goto free_work_list;
	}
	mutex_unlock(&dip_hw->dip_useridlist.queuelock);

	while (num >= DIP_COMPOSING_MAX_NUM) {
		ret = wait_event_interruptible_timeout
			(dip_hw->composing_wq,
			 (num < DIP_COMPOSING_MAX_NUM),
			 msecs_to_jiffies(DIP_COMPOSING_WQ_TIMEOUT));
		if (ret == -ERESTARTSYS)
			dev_err(&dip_dev->pdev->dev,
				"%s: interrupted by a signal\n", __func__);
		else if (ret == 0)
			dev_dbg(&dip_dev->pdev->dev,
				"%s: timeout frame_no(%d),num(%d)\n",
				__func__, dip_work->frameparams.frame_no,
				num);
		else
			dev_dbg(&dip_dev->pdev->dev,
				"%s: wakeup frame_no(%d),num(%d)\n",
				__func__, dip_work->frameparams.frame_no, num);

		num = atomic_read(&dip_hw->num_composing);
	};

	mutex_lock(&dip_hw->dip_freebufferlist.queuelock);
	if (list_empty(&dip_hw->dip_freebufferlist.queue)) {
		mutex_unlock(&dip_hw->dip_freebufferlist.queuelock);

		dev_err(&dip_dev->pdev->dev,
			"%s: frame_no(%d), idx(0x%x), no free buffer(%d)\n",
			__func__, dip_work->frameparams.frame_no,
			dip_work->frameparams.index,
			dip_hw->dip_freebufferlist.queue_cnt);

		/*
		 * Call callback to notify V4L2 common framework
		 * for failure of enqueue
		 */
		dip_work->frameparams.state = FRAME_STATE_ERROR;
		call_mtk_dip_pipe_finish(dip_hw, &dip_work->frameparams);

		mutex_lock(&dip_hw->dip_useridlist.queuelock);
		dip_work->user_id->num--;
		mutex_unlock(&dip_hw->dip_useridlist.queuelock);

		goto free_work_list;
	}

	buf = list_first_entry(&dip_hw->dip_freebufferlist.queue,
			       struct mtk_dip_hw_subframe,
			       list_entry);
	list_del(&buf->list_entry);
	dip_hw->dip_freebufferlist.queue_cnt--;
	mutex_unlock(&dip_hw->dip_freebufferlist.queuelock);

	mutex_lock(&dip_hw->dip_usedbufferlist.queuelock);
	list_add_tail(&buf->list_entry, &dip_hw->dip_usedbufferlist.queue);
	dip_hw->dip_usedbufferlist.queue_cnt++;
	mutex_unlock(&dip_hw->dip_usedbufferlist.queuelock);

	memcpy(&dip_work->frameparams.subfrm_data,
	       &buf->buffer, sizeof(buf->buffer));
	memset((char *)buf->buffer.va, 0, DIP_SUB_FRM_SZ);
	memcpy(&dip_work->frameparams.config_data,
	       &buf->config_data, sizeof(buf->config_data));
	memset((char *)buf->config_data.va, 0, DIP_COMP_SZ);

	if (dip_work->frameparams.tuning_data.pa == 0) {
		dev_dbg(&dip_dev->pdev->dev,
			"%s: frame_no(%d) has no tuning_data\n",
			__func__, dip_work->frameparams.frame_no);

		memcpy(&dip_work->frameparams.tuning_data,
		       &buf->tuning_buf, sizeof(buf->tuning_buf));
		memset((char *)buf->tuning_buf.va, 0, DIP_TUNING_SZ);
		/*
		 * When user enqueued without tuning buffer,
		 * it would use driver internal buffer.
		 * So, tuning_data.va should be 0
		 */
		dip_work->frameparams.tuning_data.va = 0;
	}

	dip_work->frameparams.drv_data = (u64)dip_hw;
	dip_work->frameparams.state = FRAME_STATE_COMPOSING;

	dip_work->frameparams.self_data.va = buf->frameparam.va;
	dip_work->frameparams.self_data.pa = buf->frameparam.pa;

	memcpy((void *)buf->frameparam.va, &dip_work->frameparams,
	       sizeof(dip_work->frameparams));

	ipi_param.usage = IMG_IPI_FRAME;
	ipi_param.frm_param.va = buf->frameparam.va;
	ipi_param.frm_param.pa = buf->frameparam.pa;
	ret = dip_send(dip_hw->scp_pdev, SCP_IPI_DIP,
		       (void *)&ipi_param, sizeof(ipi_param), 0);
	if (ret)
		dev_err(&dip_dev->pdev->dev, "%s: send SCP_IPI_DIP_FRAME failed %d\n",
			__func__, ret);

	num = atomic_inc_return(&dip_hw->num_composing);

free_work_list:

	dev_dbg(&dip_dev->pdev->dev,
		"%s, free: frame_no(%d),idx(0x%x),worklist cnt(%d),composing num(%d)\n",
		__func__, dip_work->frameparams.frame_no,
		dip_work->frameparams.index, len, num);

	kfree(dip_work);
	kfree(work);
}

static int mtk_dip_hw_res_init(struct mtk_dip_hw *dip_hw)
{
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(dip_hw);
	u32 i;
	dma_addr_t scp_daddr;
	u64 scp_mem_va;
	int ret;

	init_waitqueue_head(&dip_hw->dip_runner_thread.wq);

	/*  All lists in DIP initialization */
	INIT_LIST_HEAD(&dip_hw->dip_gcejoblist.queue);
	spin_lock_init(&dip_hw->dip_gcejoblist.queuelock);
	dip_hw->dip_gcejoblist.queue_cnt = 0;

	INIT_LIST_HEAD(&dip_hw->dip_freebufferlist.queue);
	mutex_init(&dip_hw->dip_freebufferlist.queuelock);
	dip_hw->dip_freebufferlist.queue_cnt = 0;

	INIT_LIST_HEAD(&dip_hw->dip_usedbufferlist.queue);
	mutex_init(&dip_hw->dip_usedbufferlist.queuelock);
	dip_hw->dip_usedbufferlist.queue_cnt = 0;

	dip_hw->mdpcb_workqueue =
		create_singlethread_workqueue("mdp_callback");
	if (!dip_hw->mdpcb_workqueue) {
		dev_err(&dip_dev->pdev->dev,
			"%s: unable to alloc mdpcb workqueue\n", __func__);
		ret = -ENOMEM;
		goto err_alloc_mdpcb_wq;
	}

	dip_hw->composer_wq =
		create_singlethread_workqueue("dip_composer");
	if (!dip_hw->composer_wq) {
		dev_err(&dip_dev->pdev->dev,
			"%s: unable to alloc composer workqueue\n", __func__);
		ret = -ENOMEM;
		goto err_alloc_composer_wq;
	}
	init_waitqueue_head(&dip_hw->composing_wq);
	init_waitqueue_head(&dip_hw->flushing_wq);

	INIT_LIST_HEAD(&dip_hw->dip_worklist.queue);
	mutex_init(&dip_hw->dip_worklist.queuelock);
	dip_hw->dip_worklist.queue_cnt = 0;

	INIT_LIST_HEAD(&dip_hw->dip_useridlist.queue);
	mutex_init(&dip_hw->dip_useridlist.queuelock);
	dip_hw->dip_useridlist.queue_cnt = 0;

	dip_hw->dip_runner_thread.thread =
		kthread_run(dip_runner_func, (void *)dip_hw, "dip_runner");
	if (IS_ERR(dip_hw->dip_runner_thread.thread)) {
		dev_err(&dip_dev->pdev->dev, "%s: unable to alloc workqueue\n",
			__func__);
		ret = PTR_ERR(dip_hw->dip_runner_thread.thread);
		dip_hw->dip_runner_thread.thread = NULL;
		goto err_create_thread;
	}

	scp_mem_va = scp_get_reserve_mem_virt(SCP_DIP_MEM_ID);
	scp_daddr = scp_get_reserve_mem_phys(SCP_DIP_MEM_ID);
	dip_hw->scp_workingbuf_addr = scp_daddr + DIP_SCP_WORKINGBUF_OFFSET;
	dev_dbg(&dip_dev->pdev->dev,
		"%s: scp_mem_va(%llx) ,pa(%pad)\n", __func__, scp_mem_va,
		&scp_daddr);

	for (i = 0; i < DIP_SUB_FRM_DATA_NUM; i++) {
		u32 size_align;
		struct mtk_dip_hw_subframe *buf;
		struct sg_table *sgt;
		struct page **pages;
		u32 npages, j;

		buf = kzalloc(sizeof(*buf), GFP_KERNEL);
		if (!buf) {
			ret = -ENOMEM;
			goto err_create_thread;
		}

		/*
		 * Total: 0 ~ 72 KB
		 * SubFrame: 0 ~ 16 KB
		 */
		buf->buffer.pa = scp_daddr + i * DIP_FRM_SZ;
		buf->buffer.va = scp_mem_va + i * DIP_FRM_SZ;

		/* Tuning: 16 ~ 48 KB */
		buf->tuning_buf.pa = buf->buffer.pa + DIP_TUNING_OFFSET;
		buf->tuning_buf.va = buf->buffer.va + DIP_TUNING_OFFSET;

		/* Config_data: 48 ~ 72 KB */
		buf->config_data.pa = buf->buffer.pa + DIP_COMP_OFFSET;
		buf->config_data.va = buf->buffer.va + DIP_COMP_OFFSET;

		/* Frame parameters: 72 ~ 76 KB */
		buf->frameparam.pa = buf->buffer.pa + DIP_FRAMEPARAM_OFFSET;
		buf->frameparam.va = buf->buffer.va + DIP_FRAMEPARAM_OFFSET;

		/* get iova */
		npages = (DIP_SUB_FRM_SZ + DIP_TUNING_SZ) >> PAGE_SHIFT;
		pages = kmalloc_array(npages,
				      sizeof(struct page *),
				      GFP_KERNEL);
		if (!pages) {
			kfree(buf);
			ret = -ENOMEM;
			goto err_create_thread;
		}

		sgt = &buf->table;
		for (j = 0; j < npages; j++)
			pages[j] =
				phys_to_page(buf->buffer.pa + j * PAGE_SIZE);

		size_align = round_up(DIP_SUB_FRM_SZ + DIP_TUNING_SZ,
				      PAGE_SIZE);
		ret = sg_alloc_table_from_pages(sgt, pages, npages,
						0, size_align, GFP_KERNEL);
		if (ret < 0) {
			dev_err(&dip_dev->pdev->dev,
				"%s: failed to get sgt from pages\n", __func__);
			ret = -ENOMEM;
			kfree(pages);
			kfree(buf);
			goto err_create_thread;
		}

		dma_map_sg_attrs(&dip_dev->pdev->dev, sgt->sgl, sgt->nents,
				 DMA_BIDIRECTIONAL, DMA_ATTR_SKIP_CPU_SYNC);
		buf->buffer.iova = sg_dma_address(buf->table.sgl);
		buf->tuning_buf.iova = buf->buffer.iova +
			DIP_TUNING_OFFSET;

		dev_dbg(&dip_dev->pdev->dev,
			"%s: buf(%d), pa(%x), iova(%llx)\n",
			__func__, i, buf->buffer.pa, buf->buffer.iova);

		dev_dbg(&dip_dev->pdev->dev,
			"%s: config_data(%d), pa(%x), va(%llx)\n",
			__func__, i, buf->config_data.pa, buf->config_data.va);

		dev_dbg(&dip_dev->pdev->dev,
			"%s: tuning_buf(%d), pa(%x), iova(%llx)\n",
			__func__, i, buf->tuning_buf.pa, buf->tuning_buf.iova);

		dev_dbg(&dip_dev->pdev->dev,
			"%s: frameparam(%d), pa(%x), va(%llx)\n",
			__func__, i, buf->frameparam.pa, buf->frameparam.va);

		list_add_tail(&buf->list_entry,
			      &dip_hw->dip_freebufferlist.queue);
		dip_hw->dip_freebufferlist.queue_cnt++;
		kfree(pages);
	}

	atomic_set(&dip_hw->dip_state, DIP_STATE_OPENED);
	return 0;

err_create_thread:
	mutex_destroy(&dip_hw->dip_useridlist.queuelock);
	mutex_destroy(&dip_hw->dip_worklist.queuelock);
	mutex_destroy(&dip_hw->dip_usedbufferlist.queuelock);
	mutex_destroy(&dip_hw->dip_freebufferlist.queuelock);

err_alloc_composer_wq:
	destroy_workqueue(dip_hw->composer_wq);

err_alloc_mdpcb_wq:
	destroy_workqueue(dip_hw->mdpcb_workqueue);

	return ret;
}

static int mtk_dip_hw_res_release(struct mtk_dip_hw *dip_hw)
{
	u32 i;
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(dip_hw);
	struct mtk_dip_hw_subframe *buf, *tmpbuf;
	struct mtk_dip_hw_work *dip_work, *tmp_work;
	struct mtk_dip_hw_user_id  *dip_userid, *tmp_id;

	dev_dbg(&dip_dev->pdev->dev, "%s: composer work queue(%d)\n",
		__func__, dip_hw->dip_worklist.queue_cnt);

	mutex_lock(&dip_hw->dip_worklist.queuelock);
	list_for_each_entry_safe(dip_work, tmp_work,
				 &dip_hw->dip_worklist.queue,
				 list_entry) {
		list_del(&dip_work->list_entry);
		dev_dbg(&dip_dev->pdev->dev, "%s: dip work frame no(%d)\n",
			__func__, dip_work->frameparams.frame_no);
		kfree(dip_work);
		dip_hw->dip_worklist.queue_cnt--;
	}
	mutex_unlock(&dip_hw->dip_worklist.queuelock);

	if (dip_hw->dip_worklist.queue_cnt != 0)
		dev_dbg(&dip_dev->pdev->dev,
			"%s: dip_worklist is not empty(%d)\n",
			__func__, dip_hw->dip_worklist.queue_cnt);

	mutex_lock(&dip_hw->dip_useridlist.queuelock);
	list_for_each_entry_safe(dip_userid, tmp_id,
				 &dip_hw->dip_useridlist.queue,
				 list_entry) {
		list_del(&dip_userid->list_entry);
		dev_dbg(&dip_dev->pdev->dev, "%s: dip user id(0x%x)\n",
			__func__, dip_userid->id);
		kfree(dip_userid);
		dip_hw->dip_useridlist.queue_cnt--;
	}
	mutex_unlock(&dip_hw->dip_useridlist.queuelock);

	if (dip_hw->dip_useridlist.queue_cnt != 0)
		dev_dbg(&dip_dev->pdev->dev,
			"%s: dip_useridlist is not empty(%d)\n",
			__func__, dip_hw->dip_useridlist.queue_cnt);

	flush_workqueue(dip_hw->mdpcb_workqueue);
	destroy_workqueue(dip_hw->mdpcb_workqueue);
	dip_hw->mdpcb_workqueue = NULL;

	flush_workqueue(dip_hw->composer_wq);
	destroy_workqueue(dip_hw->composer_wq);
	dip_hw->composer_wq = NULL;

	atomic_set(&dip_hw->num_composing, 0);
	atomic_set(&dip_hw->num_running, 0);

	kthread_stop(dip_hw->dip_runner_thread.thread);
	dip_hw->dip_runner_thread.thread = NULL;

	atomic_set(&dip_hw->dip_user_cnt, 0);
	atomic_set(&dip_hw->dip_stream_cnt, 0);
	atomic_set(&dip_hw->dip_enque_cnt, 0);
	atomic_set(&dip_hw->dip_state, 0);

	/* All the buffer should be in the freebufferlist when release */
	i = 0;
	list_for_each_entry_safe(buf, tmpbuf,
				 &dip_hw->dip_freebufferlist.queue,
				 list_entry) {
		struct sg_table *sgt = &buf->table;

		dev_dbg(&dip_dev->pdev->dev,
			"%s: buf(%d) pa(%llx)\n", __func__, i,
			buf->buffer.pa);
		dip_hw->dip_freebufferlist.queue_cnt--;
		dma_unmap_sg_attrs(&dip_dev->pdev->dev, sgt->sgl,
				   sgt->orig_nents,
				   DMA_BIDIRECTIONAL, DMA_ATTR_SKIP_CPU_SYNC);
		sg_free_table(sgt);
		list_del(&buf->list_entry);
		kfree(buf);
		buf = NULL;
		i++;
	}

	if (dip_hw->dip_freebufferlist.queue_cnt != 0 &&
	    i != DIP_SUB_FRM_DATA_NUM)
		dev_err(&dip_dev->pdev->dev,
			"%s: dip_freebufferlist is not empty (%d/%d)\n",
			__func__, dip_hw->dip_freebufferlist.queue_cnt, i);

	mutex_destroy(&dip_hw->dip_useridlist.queuelock);
	mutex_destroy(&dip_hw->dip_worklist.queuelock);
	mutex_destroy(&dip_hw->dip_usedbufferlist.queuelock);
	mutex_destroy(&dip_hw->dip_freebufferlist.queuelock);

	return 0;
}

static bool
mtk_dip_pipe_running_job_list_empty(struct mtk_dip_hw *dip_hw,
				    struct mtk_dip_hw_user_id *user_id,
				    int *num)
{
	mutex_lock(&dip_hw->dip_useridlist.queuelock);
	*num = user_id->num;
	mutex_unlock(&dip_hw->dip_useridlist.queuelock);

	return !(*num);
}

static int mtk_dip_hw_flush_by_id(struct mtk_dip_hw *dip_hw,
				  u16 id,
				  struct mtk_dip_hw_user_id *user_id)
{
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(dip_hw);
	int num, ret;

	ret = wait_event_timeout
		(dip_hw->flushing_wq,
		 mtk_dip_pipe_running_job_list_empty(dip_hw, user_id, &num),
		 msecs_to_jiffies(1000 / 30 * 48 * 3));
	if (!ret && num) {
		dev_err(&dip_dev->pdev->dev,
			"%s: User(%d) flushing is aborted, num(%d), timeout(%d)\n",
			__func__, user_id->id, num, (1000 / 30 * 48 * 2));
		return -EINVAL;
	}

	dev_dbg(&dip_dev->pdev->dev, "User(%d) flushing is done num: %d\n",
		user_id->id, num);

	return 0;
}

int mtk_dip_hw_connect(struct mtk_dip_hw *dip_hw)
{
	int ret;
	s32 usercount;
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(dip_hw);
	struct img_ipi_param ipi_param;

	mutex_lock(&dip_hw->hw_op_lock);
	usercount = atomic_read(&dip_hw->dip_user_cnt);
	if (!usercount) {
		int ret;
		struct img_ipi_frameparam frameparam;

		dip_hw->mdp_pdev = mdp_get_plat_device(dip_dev->pdev);
		if (!dip_hw->mdp_pdev) {
			dev_err(&dip_dev->pdev->dev,
				"%s: failed to get MDP device\n", __func__);
			return -EINVAL;
		}

		/* Power up DIP */
		ret = pm_runtime_get_sync(&dip_dev->pdev->dev);
		if (ret < 0)
			dev_err(&dip_dev->pdev->dev,
				"Failed to increment the dip's usage counter (%d)\n",
				 ret);

		ret = rproc_boot(dip_dev->dip_hw.rproc_handle);
		if (ret)
			dev_err(&dip_dev->pdev->dev, "%s: FW load failed(rproc:%p):%d\n",
				__func__, dip_dev->dip_hw.rproc_handle,	ret);
		else
			dev_info(&dip_dev->pdev->dev, "%s: FW loaded(rproc:%p)\n",
				 __func__, dip_dev->dip_hw.rproc_handle);

		scp_ipi_register(dip_hw->scp_pdev, SCP_IPI_DIP,
				 dip_scp_handler, dip_dev);
		memset(&frameparam, 0, sizeof(frameparam));
		/* SCP only support 32bits address */
		frameparam.drv_data = (u64)dip_hw;
		frameparam.state = FRAME_STATE_INIT;
		ipi_param.usage = IMG_IPI_INIT;

		ret = clk_bulk_prepare_enable(MTK_DIP_CLK_NUM, dip_hw->clks);
		if (ret) {
			dev_err(&dip_dev->pdev->dev, "failed to enable Larb5 and clks\n");
			goto failed_hw_connect;
		}

		ret = scp_ipi_send(dip_dev->dip_hw.scp_pdev, SCP_IPI_DIP,
				   &ipi_param, sizeof(ipi_param), 200);
		if (ret)
			dev_err(&dip_dev->pdev->dev, "%s: send SCP_IPI_DIP_FRAME failed %d\n",
				__func__, ret);

		clk_bulk_disable_unprepare(MTK_DIP_CLK_NUM, dip_hw->clks);

		ret = mtk_dip_hw_res_init(dip_hw);
		if (ret)
			goto failed_hw_connect;

	} else {
		ret = 0;
	}
	usercount = atomic_inc_return(&dip_hw->dip_user_cnt);
	mutex_unlock(&dip_hw->hw_op_lock);

	dev_dbg(&dip_dev->pdev->dev, "%s: dip_hw connected, usercount(%d)\n",
		__func__, usercount);

	return ret;
failed_hw_connect:
	dev_dbg(&dip_dev->pdev->dev, "%s: dip_hw connect failed, usercount(%d)\n",
		__func__, usercount);
	mutex_unlock(&dip_hw->hw_op_lock);

	return  -EINVAL;
}

static void mtk_dip_hw_pm_clk_off_work(struct work_struct *work)
{
	struct mtk_dip_hw_pm_work *pm_work = container_of(to_delayed_work(work),
		struct mtk_dip_hw_pm_work, work);
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(pm_work->dip_hw);

	dev_dbg(&dip_dev->pdev->dev, "%s: try to disable clks", __func__);
	pm_runtime_put_autosuspend(&dip_dev->pdev->dev);

	kfree(work);
}

int mtk_dip_hw_disconnect(struct mtk_dip_hw *dip_hw)
{
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(dip_hw);
	s32 usercount;
	int ret;
	struct mtk_dip_hw_pm_work *pm_delay_work;

	dev_dbg(&dip_dev->pdev->dev,
		"%s: dip_hw disconnecting, usercount(%d)\n",
		__func__, atomic_read(&dip_hw->dip_user_cnt));

	mutex_lock(&dip_hw->hw_op_lock);
	usercount = atomic_read(&dip_hw->dip_user_cnt);
	if (usercount > 0 && atomic_dec_and_test(&dip_hw->dip_user_cnt)) {
		int delay_ms = 150;

		ret = mtk_dip_hw_res_release(dip_hw);
		if (ret)
			dev_err(&dip_dev->pdev->dev,
				"%s: Got some error(%d) when releasing hw resource\n",
				__func__, ret);

		pm_delay_work = kzalloc(sizeof(*pm_delay_work), GFP_KERNEL);
		if (!pm_delay_work) {
			pm_runtime_put_autosuspend(&dip_dev->pdev->dev);
		} else {
			pm_delay_work->dip_hw = dip_hw;
			INIT_DELAYED_WORK(&pm_delay_work->work,
					  mtk_dip_hw_pm_clk_off_work);

			if (dip_hw->abnormal_stop) {
				delay_ms = 1000 * 10;
				dip_hw->abnormal_stop = false;
				dev_err(&dip_dev->pdev->dev,
					"%s: hold power %dms for abonorml stopping HW\n",
					__func__, delay_ms);
			}

			schedule_delayed_work(&pm_delay_work->work,
					      delay_ms * 1000 / HZ);
			dev_dbg(&dip_dev->pdev->dev,
				"%s: delay %dms for power off\n",
				__func__, delay_ms);
		}
	}

	mutex_unlock(&dip_hw->hw_op_lock);

	dev_info(&dip_dev->pdev->dev,
		 "%s: dip_hw disconnected, usercount(%d)\n",
		__func__, atomic_read(&dip_hw->dip_user_cnt));

	return 0;
}

int mtk_dip_hw_streamon(struct mtk_dip_hw  *dip_hw, u16 id)
{
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(dip_hw);
	struct mtk_dip_hw_user_id *user_id;
	s32 count, len;

	if (atomic_read(&dip_hw->dip_state) == DIP_STATE_INIT) {
		dev_dbg(&dip_dev->pdev->dev,
			"%s id: %x failed due to incomplete open\n",
			__func__, id);
		return -EBUSY;
	}

	count = atomic_inc_return(&dip_hw->dip_stream_cnt);

	dev_dbg(&dip_dev->pdev->dev, "%s: id(0x%x)\n", __func__, id);

	user_id = kzalloc(sizeof(*user_id), GFP_KERNEL);
	if (!user_id)
		return -ENOMEM;

	user_id->id = id;
	user_id->state = DIP_STATE_STREAMON;

	mutex_lock(&dip_hw->dip_useridlist.queuelock);
	list_add_tail(&user_id->list_entry, &dip_hw->dip_useridlist.queue);
	dip_hw->dip_useridlist.queue_cnt++;
	len = dip_hw->dip_useridlist.queue_cnt;
	mutex_unlock(&dip_hw->dip_useridlist.queuelock);

	dev_dbg(&dip_dev->pdev->dev,
		"%s: stream count(%d),id(0x%x),len(%d)\n", __func__,
		count, id, len);

	return 0;
}

int mtk_dip_hw_streamoff(struct mtk_dip_hw  *dip_hw, u16 id)
{
	struct mtk_dip_hw_user_id *user_id;
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(dip_hw);
	s32 count = -1;
	bool found = false;
	int ret;

	dev_dbg(&dip_dev->pdev->dev, "%s: streamoff id(0x%x)\n",
		__func__, id);

	mutex_lock(&dip_hw->dip_useridlist.queuelock);
	list_for_each_entry(user_id,
			    &dip_hw->dip_useridlist.queue, list_entry) {
		if (user_id->id == id) {
			user_id->state = DIP_STATE_STREAMOFF;
			found = true;
			break;
		}
	}
	mutex_unlock(&dip_hw->dip_useridlist.queuelock);

	if (found) {
		ret = mtk_dip_hw_flush_by_id(dip_hw, id, user_id);
		if (ret != 0) {
			dev_err(&dip_dev->pdev->dev,
				"%s: stream id(0x%x), streamoff err(%d)\n",
				__func__, id, ret);
			WARN_ON(1);
		}

		mutex_lock(&dip_hw->dip_useridlist.queuelock);
		list_del(&user_id->list_entry);
		dip_hw->dip_useridlist.queue_cnt--;
		dev_dbg(&dip_dev->pdev->dev,
			"%s: stream id(%x), user_id cnt(%d)\n",
			__func__, id, dip_hw->dip_useridlist.queue_cnt);
		mutex_unlock(&dip_hw->dip_useridlist.queuelock);

		kfree(user_id);
		user_id = NULL;
		count = atomic_dec_return(&dip_hw->dip_stream_cnt);

		dev_dbg(&dip_dev->pdev->dev, "%s: stream id(%d),cnt(%d)\n",
			__func__, id, count);
	} else {
		dev_dbg(&dip_dev->pdev->dev,
			"%s: stream id(%x) not found\n",
			__func__, id);
	}

	if (count < 0)
		return -EINVAL;

	return 0;
}

int mtk_dip_hw_enqueue(struct mtk_dip_hw *dip_hw,
		       struct img_ipi_frameparam *frameparams)
{
	struct mtk_dip_hw_work *framework = NULL;
	struct mtk_dip_hw_user_id *user_id = NULL;
	struct mtk_dip_dev *dip_dev = mtk_dip_hw_to_dev(dip_hw);
	struct mtk_dip_hw_submit_work *submit_work;
	bool found = false;
	u32 tmpcount;
	int ret;

	dev_dbg(&dip_dev->pdev->dev, "%s: frame idx(0x%x)",
		__func__, frameparams->index);

	mutex_lock(&dip_hw->dip_useridlist.queuelock);
	list_for_each_entry(user_id, &dip_hw->dip_useridlist.queue,
			    list_entry) {
		if (mtk_dip_pipe_get_pipe_from_job_id(frameparams->index) ==
			user_id->id) {
			user_id->num++;
			dev_dbg(&dip_dev->pdev->dev,
				"%s: user_id(%x) found, current num(%d)\n",
				__func__, user_id->id, user_id->num);
			found = true;
			break;
		}
	}
	mutex_unlock(&dip_hw->dip_useridlist.queuelock);

	if (!found) {
		dev_err(&dip_dev->pdev->dev,
			"%s: user_id(0x%x) not found, idx(0x%x)\n",
			__func__,
			mtk_dip_pipe_get_pipe_from_job_id(frameparams->index),
			frameparams->index);
		return -EINVAL;
	}

	framework = kzalloc(sizeof(*framework), GFP_KERNEL);
	if (!framework)
		return -ENOMEM;

	memcpy(&framework->frameparams, frameparams, sizeof(*frameparams));
	framework->frameparams.state = FRAME_STATE_INIT;
	framework->frameparams.frame_no =
		atomic_inc_return(&dip_hw->dip_enque_cnt);
	framework->user_id = user_id;

	mutex_lock(&dip_hw->dip_worklist.queuelock);
	list_add_tail(&framework->list_entry, &dip_hw->dip_worklist.queue);
	dip_hw->dip_worklist.queue_cnt++;
	tmpcount = dip_hw->dip_worklist.queue_cnt;
	mutex_unlock(&dip_hw->dip_worklist.queuelock);
	dev_dbg(&dip_dev->pdev->dev,
		"%s: frame_no(%d) into worklist, cnt(%d)\n",
		__func__, framework->frameparams.frame_no, tmpcount);

	submit_work = kzalloc(sizeof(*submit_work), GFP_KERNEL);
	INIT_WORK(&submit_work->frame_work, dip_submit_worker);
	submit_work->dip_hw = dip_hw;
	ret = queue_work(dip_hw->composer_wq, &submit_work->frame_work);
	if (!ret) {
		dev_dbg(&dip_dev->pdev->dev,
			"frame_no(%d) queue_work failed, already on a queue\n",
			framework->frameparams.frame_no, ret);

		return -EINVAL;
	}

	return 0;
}

static int mtk_dip_probe(struct platform_device *pdev)
{
	struct mtk_dip_dev *dip_dev;
	struct mtk_dip_hw *dip_hw;
	struct device_node *node;
	struct platform_device *larb_pdev;
	phandle rproc_phandle;
	int ret;

	dip_dev = devm_kzalloc(&pdev->dev, sizeof(*dip_dev), GFP_KERNEL);
	if (!dip_dev)
		return -ENOMEM;

	dip_dev->pdev = pdev;
	dev_set_drvdata(&pdev->dev, dip_dev);
	dip_hw = &dip_dev->dip_hw;

	node = of_parse_phandle(pdev->dev.of_node, "mediatek,larb", 0);
	if (!node) {
		dev_err(&pdev->dev, "No mediatek,larb found");
		return -EINVAL;
	}

	larb_pdev = of_find_device_by_node(node);
	if (!larb_pdev) {
		dev_err(&pdev->dev, "No mediatek,larb device found");
		return -EINVAL;
	}

	dip_hw->larb_dev = &larb_pdev->dev;
	dip_hw->clks[0].id = "dip";
	dip_hw->clks[1].id = "larb5";

	ret = devm_clk_bulk_get(&pdev->dev, MTK_DIP_CLK_NUM,
				dip_hw->clks);
	if (ret) {
		dev_err(&pdev->dev, "Failed to get LARB5 and DIP clks:%d\n",
			ret);
		return ret;
	}

	dip_hw->scp_pdev = scp_get_pdev(dip_dev->pdev);
	if (!dip_hw->scp_pdev) {
		dev_err(&dip_dev->pdev->dev,
			"%s: failed to get scp device\n",
			__func__);
		return -EINVAL;
	}

	if (of_property_read_u32(dip_dev->pdev->dev.of_node,
				 "mediatek,scp",
				 &rproc_phandle)) {
		dev_err(&dip_dev->pdev->dev,
			"%s: could not get scp device\n",
			__func__);
		return -EINVAL;
	}

	dip_hw->rproc_handle = rproc_get_by_phandle(rproc_phandle);
	if (!dip_hw->rproc_handle) {
		dev_err(&dip_dev->pdev->dev,
			"%s: could not get DIP's rproc_handle\n",
			__func__);
		return -EINVAL;
	}

	atomic_set(&dip_hw->dip_user_cnt, 0);
	atomic_set(&dip_hw->dip_stream_cnt, 0);
	atomic_set(&dip_hw->dip_enque_cnt, 0);
	atomic_set(&dip_hw->dip_state, 0);
	atomic_set(&dip_hw->num_composing, 0);
	atomic_set(&dip_hw->num_running, 0);
	dip_hw->dip_worklist.queue_cnt = 0;
	mutex_init(&dip_hw->hw_op_lock);

	ret = mtk_dip_dev_v4l2_init(dip_dev);
	if (ret)
		dev_err(&pdev->dev, "v4l2 init failed(%d)\n", ret);

	pm_runtime_enable(&pdev->dev);

	dev_info(&pdev->dev, "DIP driver probe\n");

	return ret;
}

static int mtk_dip_remove(struct platform_device *pdev)
{
	struct mtk_dip_dev *dip_dev = dev_get_drvdata(&pdev->dev);

	mtk_dip_dev_v4l2_release(dip_dev);
	pm_runtime_disable(&pdev->dev);
	mutex_destroy(&dip_dev->dip_hw.hw_op_lock);

	return 0;
}

static int __maybe_unused mtk_dip_pm_suspend(struct device *dev)
{
	return 0;
}

static int __maybe_unused mtk_dip_pm_resume(struct device *dev)
{
	return 0;
}

static int __maybe_unused mtk_dip_suspend(struct device *dev)
{
	if (pm_runtime_suspended(dev)) {
		dev_dbg(dev, "%s: pm_runtime_suspended is true, no action\n",
			__func__);
		return 0;
	}

	return mtk_dip_pm_suspend(dev);
}

static int __maybe_unused mtk_dip_resume(struct device *dev)
{
	if (pm_runtime_suspended(dev)) {
		dev_dbg(dev, "%s: pm_runtime_suspended is true, no action\n",
			__func__);
		return 0;
	}

	return mtk_dip_pm_resume(dev);
}

static const struct dev_pm_ops mtk_dip_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(mtk_dip_suspend, mtk_dip_resume)
	SET_RUNTIME_PM_OPS(mtk_dip_suspend, mtk_dip_resume, NULL)
};

static const struct of_device_id mtk_dip_of_match[] = {
	{ .compatible = "mediatek,mt8183-dip", },
	{}
};
MODULE_DEVICE_TABLE(of, mtk_dip_of_match);

static struct platform_driver mtk_dip_driver = {
	.probe   = mtk_dip_probe,
	.remove  = mtk_dip_remove,
	.driver  = {
		.name  = DIP_DEV_NAME,
		.pm     = &mtk_dip_pm_ops,
		.of_match_table = mtk_dip_of_match,
	}
};

module_platform_driver(mtk_dip_driver);

MODULE_DESCRIPTION("Mediatek Camera DIP V4L2 driver");
MODULE_LICENSE("GPL v2");
