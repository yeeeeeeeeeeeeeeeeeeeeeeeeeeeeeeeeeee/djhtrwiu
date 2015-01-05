/*
 * Rockchip RK3288 VPU codec driver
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

#ifndef _RK3288_VPU_HW_
#define _RK3288_VPU_HW_

struct rk3288_vpu_dev;
struct rk3288_vpu_ctx;
struct rk3288_vpu_buf;

int rk3288_vpu_hw_probe(struct rk3288_vpu_dev *vpu);
void rk3288_vpu_hw_remove(struct rk3288_vpu_dev *vpu);

int rk3288_vpu_init(struct rk3288_vpu_ctx *ctx);
void rk3288_vpu_deinit(struct rk3288_vpu_ctx *ctx);

void rk3288_vpu_run(struct rk3288_vpu_ctx *ctx);

/* Run ops for H264 decoder */
int rk3288_vpu_h264d_init(struct rk3288_vpu_ctx *ctx);
void rk3288_vpu_h264d_exit(struct rk3288_vpu_ctx *ctx);
void rk3288_vpu_h264d_run(struct rk3288_vpu_ctx *ctx);
void rk3288_vpu_power_on(struct rk3288_vpu_dev *vpu);

/* Run ops for VP8 decoder */
int rk3288_vpu_vp8d_init(struct rk3288_vpu_ctx *ctx);
void rk3288_vpu_vp8d_exit(struct rk3288_vpu_ctx *ctx);
void rk3288_vpu_vp8d_run(struct rk3288_vpu_ctx *ctx);

/* Run ops for VP8 encoder */
int rk3288_vpu_vp8e_init(struct rk3288_vpu_ctx *ctx);
void rk3288_vpu_vp8e_exit(struct rk3288_vpu_ctx *ctx);
void rk3288_vpu_vp8e_run(struct rk3288_vpu_ctx *ctx);
void rk3288_vpu_vp8e_done(struct rk3288_vpu_ctx *ctx, int result);

void rk3288_vpu_vp8e_assemble_bitstream(struct rk3288_vpu_ctx *ctx,
					struct rk3288_vpu_buf *dst_buf);

#endif /*_RK3288_VPU_HW_*/
