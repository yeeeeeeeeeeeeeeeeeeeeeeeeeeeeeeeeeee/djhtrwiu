/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (C) 2018 MediaTek Inc.
 * Author: Holmes Chiou <holmes.chiou@mediatek.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

#ifndef _MTK_DIP_HW_H_
#define _MTK_DIP_HW_H_

#include <linux/clk.h>
#include "mtk-img-ipi.h"

#define MTK_DIP_CLK_NUM 2

enum STREAM_TYPE_ENUM {
	STREAM_UNKNOWN,
	STREAM_BITBLT,
	STREAM_GPU_BITBLT,
	STREAM_DUAL_BITBLT,
	STREAM_2ND_BITBLT,
	STREAM_ISP_IC,
	STREAM_ISP_VR,
	STREAM_ISP_ZSD,
	STREAM_ISP_IP,
	STREAM_ISP_VSS,
	STREAM_ISP_ZSD_SLOW,
	STREAM_WPE,
	STREAM_WPE2,
};

enum mtk_dip_hw_user_state {
	DIP_STATE_INIT	= 0,
	DIP_STATE_OPENED,
	DIP_STATE_STREAMON,
	DIP_STATE_STREAMOFF
};

struct mtk_dip_hw_frame_job {
	struct img_frameparam fparam;
	int sequence;
};

struct mtk_dip_hw_user_id {
	struct list_head list_entry;
	u16 id;
	u32 num;
	u16 state;
};

struct mtk_dip_hw_subframe {
	struct img_addr buffer;
	struct sg_table table;
	struct img_sw_addr config_data;
	struct img_addr tuning_buf;
	struct img_sw_addr frameparam;
	struct list_head list_entry;
};

struct mtk_dip_hw_queue {
	struct list_head queue;
	struct mutex queuelock; /* protect queue and queue_cnt */
	u32 queue_cnt;
};

struct mtk_dip_hw_joblist {
	struct list_head queue;
	spinlock_t queuelock; /* protect job list */
	u32 queue_cnt;
};

struct mtk_dip_hw_thread {
	struct task_struct *thread;
	wait_queue_head_t wq;
};

struct mtk_dip_hw_work {
	struct list_head list_entry;
	struct img_ipi_frameparam frameparams;
	struct mtk_dip_hw_user_id *user_id;
};

struct mtk_dip_hw_submit_work {
	struct work_struct frame_work;
	struct mtk_dip_hw *dip_hw;
};

struct mtk_dip_hw_mdpcb_work {
	struct work_struct frame_work;
	struct img_ipi_frameparam *frameparams;
};

struct mtk_dip_hw_pm_work {
	struct delayed_work work;
	struct mtk_dip_hw *dip_hw;
};

struct mtk_dip_hw_clk {
	struct clk *img_larb5;
	struct clk *img_dip;
};

enum frame_state {
	FRAME_STATE_INIT = 0,
	FRAME_STATE_COMPOSING,
	FRAME_STATE_RUNNING,
	FRAME_STATE_DONE,
	FRAME_STATE_STREAMOFF,
	FRAME_STATE_ERROR,
	FRAME_STATE_HW_TIMEOUT
};

struct mtk_dip_hw {
	struct clk_bulk_data clks[MTK_DIP_CLK_NUM];
	struct device *larb_dev;
	struct mtk_dip_hw_joblist dip_gcejoblist;
	struct mtk_dip_hw_queue dip_freebufferlist;
	struct mtk_dip_hw_queue dip_usedbufferlist;
	struct mtk_dip_hw_thread dip_runner_thread;
	struct mtk_dip_hw_queue dip_useridlist;
	struct mtk_dip_hw_queue dip_worklist;
	struct workqueue_struct *composer_wq;
	wait_queue_head_t composing_wq;
	wait_queue_head_t flushing_wq;
	atomic_t num_composing;	/* increase after ipi */
	/* increase after calling MDP driver */
	atomic_t num_running;
	/*MDP/GCE callback workqueue */
	struct workqueue_struct *mdpcb_workqueue;
	/* for MDP driver  */
	struct platform_device *mdp_pdev;
	/* for SCP driver  */
	struct platform_device *scp_pdev;
	struct rproc *rproc_handle;
	dma_addr_t scp_workingbuf_addr;
	/* increase after enqueue */
	atomic_t dip_enque_cnt;
	/* increase after stream on, decrease when stream off */
	atomic_t dip_stream_cnt;
	/* increase after open, decrease when close */
	atomic_t dip_user_cnt;
	/* driver internal state */
	atomic_t dip_state;
	int abnormal_stop;
	/* To serialize request opertion to DIP co-procrosser and hadrware */
	struct mutex hw_op_lock;
};

int mtk_dip_hw_enqueue(struct mtk_dip_hw *dip_hw,
		       struct img_ipi_frameparam *frameparams);
int mtk_dip_hw_connect(struct mtk_dip_hw *dip_hw);
int mtk_dip_hw_disconnect(struct mtk_dip_hw *dip_hw);
int mtk_dip_hw_streamon(struct mtk_dip_hw *dip_hw, u16 id);
int mtk_dip_hw_streamoff(struct mtk_dip_hw *dip_hw, u16 id);

static inline struct mtk_dip_hw_frame_job
*mtk_dip_fparam_to_job(struct img_frameparam *fparam)
{
	return container_of(fparam, struct mtk_dip_hw_frame_job, fparam);
}

static inline struct mtk_dip_hw_frame_job *
mtk_dip_ipi_fparam_to_job(struct img_ipi_frameparam *ipi_fparam)
{
	return container_of(ipi_fparam,
			    struct mtk_dip_hw_frame_job,
			    fparam.frameparam);
}

#endif /* _MTK_DIP_HW_H_ */

