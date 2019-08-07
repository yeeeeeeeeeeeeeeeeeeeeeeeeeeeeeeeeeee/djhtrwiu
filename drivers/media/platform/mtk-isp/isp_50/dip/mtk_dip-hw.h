/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 *
 * Author: Frederic Chen <frederic.chen@mediatek.com>
 *         Holmes Chiou <holmes.chiou@mediatek.com>
 *
 */

#ifndef _MTK_DIP_HW_H_
#define _MTK_DIP_HW_H_

#include <linux/clk.h>
#include "mtk-img-ipi.h"

#define DIP_COMPOSER_THREAD_TIMEOUT	16U
#define DIP_COMPOSING_MAX_NUM		3
#define DIP_MAX_ERR_COUNT		188U
#define DIP_FLUSHING_WQ_TIMEOUT		(16U * DIP_MAX_ERR_COUNT)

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
#define DIP_V4l2_META_BUF_OFFSET	(DIP_SCP_WORKINGBUF_OFFSET + \
					 DIP_SUB_FRM_DATA_NUM * DIP_FRM_SZ)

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

struct mtk_dip_hw_working_buf {
	dma_addr_t scp_daddr;
	void *vaddr;
	dma_addr_t isp_daddr;
};

struct mtk_dip_hw_subframe {
	struct mtk_dip_hw_working_buf buffer;
	int size;
	struct mtk_dip_hw_working_buf config_data;
	struct mtk_dip_hw_working_buf tuning_buf;
	struct mtk_dip_hw_working_buf frameparam;
	struct list_head list_entry;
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

struct mtk_dip_hw_working_buf_list {
	struct list_head list;
	u32 cnt;
	spinlock_t lock; /* protect the list and cnt */

};

struct mtk_dip_hw {
	struct clk_bulk_data clks[MTK_DIP_CLK_NUM];
	struct workqueue_struct *composer_wq;
	struct workqueue_struct *mdp_wq;
	wait_queue_head_t working_buf_wq;
	wait_queue_head_t flushing_wq;
	wait_queue_head_t flushing_hw_wq;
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
	struct mtk_dip_hw_working_buf_list dip_freebufferlist;
	struct mtk_dip_hw_working_buf_list dip_usedbufferlist;
	dma_addr_t working_buf_mem_scp_daddr;
	void *working_buf_mem_vaddr;
	dma_addr_t working_buf_mem_isp_daddr;
	int working_buf_mem_size;
	struct mtk_dip_hw_subframe working_buf[DIP_SUB_FRM_DATA_NUM];
	/* increase after enqueue */
	atomic_t dip_enque_cnt;
	/* increase after stream on, decrease when stream off */
	atomic_t dip_stream_cnt;
	/* To serialize request opertion to DIP co-procrosser and hadrware */
	struct mutex hw_op_lock;
	/* To restrict the max number of request be send to SCP */
	struct semaphore sem;
};

static inline void
mtk_dip_wbuf_to_ipi_img_sw_addr(struct img_sw_addr *ipi_addr,
				struct mtk_dip_hw_working_buf *wbuf)
{
	ipi_addr->va = (u64)wbuf->vaddr;
	ipi_addr->pa = (u32)wbuf->scp_daddr;
}

static inline void
mtk_dip_wbuf_to_ipi_img_addr(struct img_addr *ipi_addr,
			     struct mtk_dip_hw_working_buf *wbuf)
{
	ipi_addr->va = (u64)wbuf->vaddr;
	ipi_addr->pa = (u32)wbuf->scp_daddr;
	ipi_addr->iova = (u32)wbuf->isp_daddr;
}

static inline void
mtk_dip_wbuf_to_ipi_tuning_addr(struct tuning_addr *ipi_addr,
				struct mtk_dip_hw_working_buf *wbuf)
{
	ipi_addr->pa = (u32)wbuf->scp_daddr;
	ipi_addr->iova = (u32)wbuf->isp_daddr;
}

int mtk_dip_hw_working_buf_pool_init(struct mtk_dip_hw *dip_hw);
void mtk_dip_hw_working_buf_pool_release(struct mtk_dip_hw *dip_hw);

#endif /* _MTK_DIP_HW_H_ */

