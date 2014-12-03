/*
 * Rockchip RK3288 VPU codec vp8 decode driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Zhichao Yu <zhichao.yu@rock-chips.com>
 *
 * Copyright (C) 2014 Google, Inc.
 *	Tomasz Figa <tfiga@chromium.org>
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */
#ifndef _RK3288_VPU_VP8D_H_
#define _RK3288_VPU_VP8D_H_
#include "rk3288_vpu_common.h"

extern int rk3288_vpu_vp8d_init(struct rk3288_vpu_ctx *ctx);
extern void rk3288_vpu_vp8d_exit(struct rk3288_vpu_ctx *ctx);
extern void rk3288_vpu_vp8d_run(struct rk3288_vpu_ctx *ctx);

#endif