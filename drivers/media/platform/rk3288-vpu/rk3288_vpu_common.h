/*
 * Rockchip RK3288 VPU codec driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Alpha Lin <Alpha.Lin@rock-chips.com>
 *
 * Copyright (C) 2014 Google, Inc.
 * 	Tomasz Figa <tfiga@chromium.org>
 *
 * Based on s5p-mfc driver by Samsung Electronics Co., Ltd.
 *
 * Copyright (C) 2011 Samsung Electronics Co., Ltd.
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

#ifndef rk3288_VPU_COMMON_H_
#define rk3288_VPU_COMMON_H_

#include <linux/platform_device.h>
#include <linux/videodev2.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-ioctl.h>
#include <media/videobuf2-core.h>
#include "rk3288_vpu_hw.h"

/* Offset base used to differentiate between CAPTURE and OUTPUT
*  while mmaping */
#define DST_QUEUE_OFF_BASE      (TASK_SIZE / 2)

#include <media/videobuf2-dma-contig.h>

#define VPU_MAX_EXTRA_DPB       5
#define VPU_MAX_BUFFERS		32
#define VPU_MAX_CTRLS		70
#define VPU_MAX_PLANES		3

/**
 * enum rk3288_mfc_queue_state - The state of buffer queue.
 */
enum rk3288_vpu_queue_state {
	QUEUE_FREE,
	QUEUE_BUFS_REQUESTED,
	QUEUE_BUFS_QUERIED,
	QUEUE_BUFS_MMAPED,
};

#define VPU_BUF_FLAG_USED	(1 << 0)
#define VPU_BUF_FLAG_EOS	(1 << 1)

struct rk3288_vpu_buf {
	struct list_head list;
	struct vb2_buffer *b;

	int flags;
};

struct rk3288_vpu_dev {
	struct v4l2_device v4l2_dev;
	struct video_device *vfd_dec;
	struct video_device *vfd_enc;
	struct platform_device *plat_dev;
	struct v4l2_ctrl_handler dec_ctrl_handler;
	struct v4l2_ctrl_handler enc_ctrl_handler;
	struct mutex vpu_mutex;	/* video_device lock */
	void *alloc_ctx;
	struct vpu_ops *vpu_ops_impl;
	void *srv_priv;
	spinlock_t irqlock;
};

#define PLANE_LUMA			0
#define PLANE_CHROMA			1
#define PLANE_CB			1
#define PLANE_CR			2

struct rk3288_vpu_ctx {
	struct rk3288_vpu_dev *dev;
	struct v4l2_fh fh;

	struct rk3288_vpu_fmt *vpu_src_fmt;
	struct rk3288_vpu_fmt *vpu_dst_fmt;

	struct v4l2_pix_format_mplane src_fmt;
	struct v4l2_pix_format_mplane dst_fmt;

	struct vb2_queue vq_src;
	struct vb2_queue vq_dst;

	struct list_head src_queue;
	struct list_head dst_queue;

	unsigned int src_queue_cnt;
	unsigned int dst_queue_cnt;

	enum rk3288_vpu_queue_state capture_state;
	enum rk3288_vpu_queue_state output_state;

	struct rk3288_vpu_buf src_bufs[VPU_MAX_BUFFERS];
	int src_bufs_cnt;
	struct rk3288_vpu_buf dst_bufs[VPU_MAX_BUFFERS];
	int dst_bufs_cnt;

	/* Control values */
	int slice_interface;
	int loop_filter_mpeg4;
	int display_delay;
	int display_delay_enable;
	int after_packed_pb;
	int sei_fp_parse;

	int pb_count;
	int total_dpb_count;

	struct v4l2_ctrl *ctrls[VPU_MAX_CTRLS];
	struct v4l2_ctrl_handler ctrl_handler;
	struct v4l2_ctrl_handler h264_ctrl_handler;
	struct v4l2_ctrl_handler vp8e_ctrl_handler;
};

/**
 * enum vpu_fmt_type - type of the pixelformat
 */
enum vpu_fmt_type {
       VPU_FMT_DEC,
       VPU_FMT_ENC,
       VPU_FMT_RAW,
};

/*
 * struct rk3288_vpu_fmt - structure used to store information about
 * pixelformats used by the VPU
 */
struct rk3288_vpu_fmt {
	char *name;
	u32 fourcc;
	u32 codec_mode;
	enum vpu_fmt_type type;
	u32 num_planes;
	u8 depth[VPU_MAX_PLANES];
};

/**
 * struct mfc_control -	structure used to store information about MFC controls
 *			it is used to initialize the control framework.
 */
struct rk3288_vpu_control {
	__u32 id;
	enum v4l2_ctrl_type type;
	__u8 name[32];		/* Whatever */
	__s32 minimum;		/* Note signedness */
	__s32 maximum;
	__s32 step;
	__u32 menu_skip_mask;
	__s32 default_value;
	__u32 flags;
	__u32 reserved[2];
	__u8 is_volatile;
};

#define fh_to_ctx(__fh) container_of(__fh, struct rk3288_vpu_ctx, fh)
#define ctrl_to_ctx(__ctrl) \
	container_of((__ctrl)->handler, struct rk3288_vpu_ctx, ctrl_handler)

#endif				/* rk3288_VPU_COMMON_H_ */
