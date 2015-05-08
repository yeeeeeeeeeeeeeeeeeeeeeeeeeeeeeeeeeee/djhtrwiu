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

#ifndef _VDEC_H264_IF_H_
#define _VDEC_H264_IF_H_

#include "vdec_drv_base.h"

/**
 * struct vdec_h264 - video decoder h264 driver handle
 * @magic   : magic number to check the correctness of handle
 * @h_inst  : internal data structure handle, vdec_h264_inst
 * @ctx     : mtk v4l2 context
*/
struct vdec_h264 {
	int magic;
	unsigned long h_inst;
	void *ctx;
};

struct vdec_common_if *get_h264_dec_comm_if(void);

#endif
