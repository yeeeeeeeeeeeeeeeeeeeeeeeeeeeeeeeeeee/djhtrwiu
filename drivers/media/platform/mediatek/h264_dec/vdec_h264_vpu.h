/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: PC Chen <pc.chen@mediatek.com>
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

#ifndef _VDEC_H264_VPU_H_
#define _VDEC_H264_VPU_H_

#include "vdec_h264_ipi.h"

struct vdec_h264_vpu_inst {
	unsigned char *hdr_buf;
	unsigned int id;
	unsigned int signaled;
	int failure;
	unsigned int param[7];
	struct platform_device *dev;
	wait_queue_head_t wq;
};

int vdec_h264_vpu_init(void *vdec_inst, unsigned int bs_pa,
		       unsigned int bs_sz);
int vdec_h264_vpu_dec_start(void *vdec_inst, unsigned int bs_pa,
			    unsigned int bs_sz, unsigned long vdec_fb_addr,
			    unsigned int fb_pa, unsigned int nal_start,
			    unsigned int *res_chg);
int vdec_h264_vpu_dec_end(void *vdec_inst);
int vdec_h264_vpu_get_param(void *vdec_inst, unsigned int param_id,
			    void *out);
int vdec_h264_vpu_deinit(void *vdec_inst);

#endif
