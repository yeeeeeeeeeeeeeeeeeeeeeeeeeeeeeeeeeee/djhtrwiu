/*
 * Rockchip RK3288 VPU codec driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 * 	Alpha Lin <Alpha.Lin@rock-chips.com>
 *
 * Copyright (C) 2014 Google, Inc.
 * 	Tomasz Figa <tfiga@chromium.org>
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

#include <linux/types.h>
#include <linux/kernel.h>
#include "rk3288_vpu_common.h"
#include "vpu/vcodec_service.h"

#define DEBUG

#ifdef DEBUG
extern int debug;

#define vpu_debug(level, fmt, args...)				\
	do {							\
		if (debug >= level)				\
			pr_info("%s:%d: " fmt,	                \
				 __func__, __LINE__, ##args);	\
	} while (0)
#else
#define vpu_debug(level, fmt, args...)
#endif

#define vpu_debug_enter()   vpu_debug(0, "enter\n")

#define vpu_debug_enter_t(type)		\
			do { \
				if (type == \
				    V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) { \
					vpu_debug(0, "enter dst\n"); \
				} else { \
					vpu_debug(0, "enter src\n"); \
				} \
			} while (0)

#define vpu_debug_leave() vpu_debug(0, "leave\n")

#define vpu_err(fmt, args...)				\
		pr_err("%s:%d: " fmt, __func__, __LINE__, ##args)

enum vpu_codec_mode {
	RK_VPU_CODEC_NONE = -1,
	RK_VPU_CODEC_H264D,
	RK_VPU_CODEC_VP8D,
	RK_VPU_CODEC_H264E,
	RK_VPU_CODEC_VP8E
};

typedef struct memory_area rk3288_vpu_parameters;

/**
 * struct rk3288_vpu_run - Information about scheduled decoder/encoder run
 * for code programming the hardware.
 *
 * @priv_src_buf:	DMA address of buffer with private per-run
 *			information for the hardware
 * @priv_dst_buf:	DMA address of buffer with private per-run
 * 			information from the hardware
 * @src_buf:		DMA address of source data
 * @dst_buf:		DMA address of destination data
 * @src_size:		Size of source buffer
 * @dst_size:		Size of destination buffer
 * @cpu_parameters:	Parameters for hardware-part to program the registers
 */
struct rk3288_vpu_run_data {
	dma_addr_t priv_src_buf;
	dma_addr_t priv_dst_buf;

	dma_addr_t src_buf;
	dma_addr_t dst_buf; // header is being copied here before running

	size_t src_size;
	size_t dst_size;

	rk3288_vpu_parameters *cpu_parameters;
};

enum rk3288_dst_header_type {
	RK3288_KEYFRAME_HDR,
	RK3288_PFRAME_HDR,
};

struct v4l2_priv_ctrl_rk3288_dst_hdr {
	u32 type; // enum rk3288_dst_header_type
	union {
		struct rk3288_keyframe_hdr *keyfrm_hdr;
		struct rk3288_pframe_hdr *pframe_hdr;
		u8 data[255];
	};
};

#define CTRL_BUF_SIZE		1024

struct dma_addr {
	dma_addr_t dma_addr;
	void *vir_addr;
};

struct rk3288_vpu_hw_context {
	struct rk3288_vpu_dev *dev;

	/* maybe replace it with a gloable work_queue in rk3288_vpu_dev*/
	struct workqueue_struct *work_queue;

	enum vpu_codec_mode type;
	int session_id;

	size_t width;
	size_t height;

	size_t hdr_size;

	struct dma_addr ctrl_buf;
	struct dma_addr *ext_ctrl_bufs;
};

/* copy header to dst buf */
void rk3288_vpu_prepare_destination(struct rk3288_vpu_hw_context *ctx,
				    void *dst, size_t dst_size,
				    struct v4l2_priv_ctrl_rk3288_dst_hdr *header);

/* called when stream on? */
int rk3288_vpu_init(struct rk3288_vpu_dev *dev,
		    struct rk3288_vpu_hw_context *ctx,
		    enum vpu_codec_mode type,
		    size_t width, size_t height);

/* called when stream off? */
void rk3288_vpu_deinit(struct rk3288_vpu_hw_context *ctx);

void rk3288_vpu_run(struct rk3288_vpu_hw_context *ctx,
		    struct rk3288_vpu_run_data *data);

/**
 * struct rk3288_vpu_run - Private data for scheduled decoder/encoder run
 *
 * @data:	Low level data for code programming the hardware.
 * @src:	Source videobuf2 buffer.
 * @dst:	Destination videobuf2 buffer.
 */
struct rk3288_vpu_run {
	struct rk3288_vpu_run_data data;

	struct vb2_buffer *src;
	struct vb2_buffer *dst;
};

void rk3288_vpu_run_done(struct rk3288_vpu_hw_context *ctx,
			 struct rk3288_vpu_run_data *data, int result);

#endif /*_RK3288_VPU_HW_*/
