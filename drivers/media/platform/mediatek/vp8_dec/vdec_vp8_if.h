/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: Jungchang Tsao <jungchang.tsao@mediatek.com>
 *	   PC Chen <pc.chen@mediatek.com>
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

#ifndef _VDEC_VP8_IF_H_
#define _VDEC_VP8_IF_H_

#include "vdec_drv_base.h"

#define VP8_MAX_FRM_BUFF_NUM				5
#define VP8_SEG_ID_ADDR_SZ				272

struct vdec_vp8_dec_info {
	uint64_t vp_wrapper_dma;
	uint64_t prev_y_va;
	uint64_t cur_fb_va;
	uint64_t cur_fb_dma;
	uint64_t bs_dma;
	uint32_t bs_sz;
	uint32_t resolution_changed;
	uint32_t show_frame;
	uint32_t reserved;
};

/*
 * struct vdec_vp8_vsi - shared buffer between host and VPU driver
 */
struct vdec_vp8_vsi {
	struct vdec_vp8_dec_info dec;
	struct vdec_pic_info pic;
};

struct vdec_vp8_vpu_inst {
	wait_queue_head_t wq_hd;
	int signaled;
	int failure;
	unsigned int h_drv;
};

/* VP8 VDEC instance
 * decode frame buffer are initialized to 0 and populated into dec_fb_list
 * fb is set after decode and is moved to dec_use_list.
 * frame not needed for reference is moved from dec_use_list to dec_free_list
 * once user remove fb from dec_free_list it is circulated back to dec_fb_list
 * display frame buffer are initialized to 0 and populated into disp_fb_list
 * fb is set after decode and is moved to disp_rdy_list.
 * once user remove fb from disp_rdy_list it is circulated back to disp_fb_list
 */
struct vdec_vp8_inst {
	struct vdec_fb *cur_fb;
	struct vdec_fb_node dec_fb[VP8_MAX_FRM_BUFF_NUM];
	struct vdec_fb_node disp_fb[VP8_MAX_FRM_BUFF_NUM];
	struct list_head dec_fb_list;
	struct list_head dec_use_list;
	struct list_head dec_free_list;
	struct list_head disp_fb_list;
	struct list_head disp_rdy_list;
	struct mtk_vcodec_mem vp_wrapper_buf;
	unsigned int frm_cnt;
	void *ctx;
	struct platform_device *dev;
	struct vdec_vp8_vsi *vsi;
	struct vdec_vp8_vpu_inst vpu;
};

struct vdec_common_if *get_vp8_dec_comm_if(void);

#endif
