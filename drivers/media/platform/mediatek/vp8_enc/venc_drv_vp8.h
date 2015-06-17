/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: Daniel Hsiao <daniel.hsiao@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or
 * modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef _VENC_DRV_VP8_H_
#define _VENC_DRV_VP8_H_

#include <linux/wait.h>

#include "venc_drv_base.h"

/**
 * vp8 encoder log macros
 * @h: vp8 encoder handle to access the context index for multiple instance log
 */
#define VP8_ENC_LOG_EN 1
#if VP8_ENC_LOG_EN
#define VP8_ENC_LOGE(h, fmt, ...)\
	pr_err("[%d][E] %s() "fmt,\
		((struct mtk_vcodec_ctx *)h->ctx)->idx,\
		__func__, ##__VA_ARGS__)
#define VP8_ENC_LOGI(h, fmt, ...)\
	pr_info("[%d][I] %s() "fmt,\
		((struct mtk_vcodec_ctx *)h->ctx)->idx,\
		__func__, ##__VA_ARGS__)
#define VP8_ENC_LOGD(h, fmt, ...)\
	pr_debug("[%d][D] %s() "fmt,\
		((struct mtk_vcodec_ctx *)h->ctx)->idx,\
		__func__, ##__VA_ARGS__)
#else
#define VP8_ENC_LOGE(h, fmt, ...)
#define VP8_ENC_LOGI(h, fmt, ...)
#define VP8_ENC_LOGD(h, fmt, ...)
#endif

/**
 * enum venc_vp8_vpu_work_buf - vp8 encoder buffer idex
 */
enum venc_vp8_vpu_work_buf {
	VENC_VP8_VPU_WORK_BUF_LUMA,
	VENC_VP8_VPU_WORK_BUF_LUMA2,
	VENC_VP8_VPU_WORK_BUF_LUMA3,
	VENC_VP8_VPU_WORK_BUF_CHROMA,
	VENC_VP8_VPU_WORK_BUF_CHROMA2,
	VENC_VP8_VPU_WORK_BUF_CHROMA3,
	VENC_VP8_VPU_WORK_BUF_MV_INFO,
	VENC_VP8_VPU_WORK_BUF_BS_HD,
	VENC_VP8_VPU_WORK_BUF_PROB_BUF,
	VENC_VP8_VPU_WORK_BUF_RC_INFO,
	VENC_VP8_VPU_WORK_BUF_RC_CODE,
	VENC_VP8_VPU_WORK_BUF_RC_CODE2,
	VENC_VP8_VPU_WORK_BUF_RC_CODE3,
	VENC_VP8_VPU_WORK_BUF_MAX,
};

/*
 * struct venc_vp8_vpu_config - Structure for vp8 encoder configuration
 * @yuv_fmt: input yuv format
 * @bitrate: target bitrate (in bps)
 * @pic_w: picture width
 * @pic_h: picture height
 * @buf_w: buffer width (with 16 alignment)
 * @buf_h: buffer height (with 16 alignment)
 * @intra_period: intra frame period
 * @framerate: frame rate
 * @ts_mode: temporal scalability mode (0: disable, 1: enable)
 *	     support three temporal layers - 0: 7.5fps 1: 7.5fps 2: 15fps.
 */
struct venc_vp8_vpu_config {
	unsigned int yuv_fmt;
	unsigned int bitrate;
	unsigned int pic_w;
	unsigned int pic_h;
	unsigned int buf_w;
	unsigned int buf_h;
	unsigned int intra_period;
	unsigned int framerate;
	unsigned int ts_mode;
};

/*
 * struct venc_vp8_vpu_buf -Structure for buffer information
 * @align: buffer alignment (in bytes)
 * @pa: physical address
 * @vpua: VPU side memory addr which is used by RC_CODE
 * @size: buffer size (in bytes)
 */
struct venc_vp8_vpu_buf {
	unsigned int align;
	unsigned int pa;
	unsigned int vpua;
	unsigned int size;
};

/*
 * struct venc_vp8_vpu_drv - Structure for VPU driver control and info share
 * @config: vp8 encoder configuration
 * @wb: working buffer information
 */
struct venc_vp8_vpu_drv {
	struct venc_vp8_vpu_config config;
	struct venc_vp8_vpu_buf wb[VENC_VP8_VPU_WORK_BUF_MAX];
};

/*
 * struct venc_vp8_vpu_drv - vp8 encoder VPU driver instance
 * @wq_hd: wait queue used for vpu cmd trigger then wait vpu interrupt done
 * @signaled: flag used for checking vpu interrupt done
 * @failure: flag to show vpu cmd succ or not
 * @drv_id: driver id returned by VPU side
 * @drv: driver structure allocated by VPU side for control and info share
 */
struct venc_vp8_vpu_inst {
	wait_queue_head_t wq_hd;
	int signaled;
	int failure;
	unsigned int drv_id;
	struct venc_vp8_vpu_drv *drv;
};

/*
 * struct venc_vp8_handle - vp8 encoder AP driver handle
 * @hw_base: vp8 encoder hardware register base
 * @work_buf: working buffer
 * @work_buf_alloc: working buffer allocated flag
 * @frm_cnt: encoded frame count, it's used for I-frame judgement and
 *	     reset when force intra cmd received.
 * @ts_mode: temporal scalability mode (0: disable, 1: enable)
 *	     support three temporal layers - 0: 7.5fps 1: 7.5fps 2: 15fps.
 * @vpu_inst: VPU instance to exchange information between AP and VPU
 * @ctx: context for v4l2 layer integration
 * @dev: device for v4l2 layer integration
 */
struct venc_vp8_handle {
	void __iomem *hw_base;
	struct mtk_vcodec_mem work_buf[VENC_VP8_VPU_WORK_BUF_MAX];
	unsigned int work_buf_alloc;
	unsigned int frm_cnt;
	unsigned int ts_mode;
	struct venc_vp8_vpu_inst vpu_inst;
	void *ctx;
	struct platform_device *dev;
};

int vp8_enc_alloc_work_buf(struct venc_vp8_handle *hndl);
int vp8_enc_free_work_buf(struct venc_vp8_handle *hndl);
int vp8_enc_encode_frame(struct venc_vp8_handle *hndl,
			 struct venc_frm_buf *frm_buf,
			 struct venc_bs_buf *bs_buf);

#endif
