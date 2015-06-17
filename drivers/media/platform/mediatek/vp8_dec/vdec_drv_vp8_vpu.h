/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: Jungchang Tsao <jungchang.tsao@mediatek.com>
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

#ifndef VDEC_DRV_VP8_VPU_H_
#define VDEC_DRV_VP8_VPU_H_

#include <linux/wait.h>

int vp8_dec_vpu_init(void *handle, unsigned int data);
int vp8_dec_vpu_start(void *handle);
int vp8_dec_vpu_end(void *handle);
int vp8_dec_vpu_deinit(void *handle);

#endif /* #ifndef VDEC_DRV_VP8_VPU_H_ */
