/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Frederic Chen <frederic.chen@mediatek.com>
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

#ifndef _MTK_DIP_DEV_H_
#define _MTK_DIP_DEV_H_

#include <linux/types.h>
#include <linux/platform_device.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-subdev.h>
#include <media/v4l2-device.h>
#include <linux/videodev2.h>
#include <media/videobuf2-core.h>
#include <media/videobuf2-v4l2.h>

#include "mtk_dip-hw.h"
#include "mtk_dip-smem.h"

#define MTK_DIP_PIPE_ID_PREVIEW				0
#define MTK_DIP_PIPE_ID_CAPTURE				1
#define MTK_DIP_PIPE_ID_REPROCESS			2
#define MTK_DIP_PIPE_ID_TOTAL_NUM			3

#define MTK_DIP_VIDEO_NODE_ID_RAW_OUT			0
#define MTK_DIP_VIDEO_NODE_ID_TUNING_OUT		1
#define MTK_DIP_VIDEO_NODE_ID_VIPI_OUT			2
#define MTK_DIP_VIDEO_NODE_ID_LCEI_OUT			3
#define MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM		4

#define MTK_DIP_VIDEO_NODE_ID_MDP0_CAPTURE		4
#define MTK_DIP_VIDEO_NODE_ID_MDP1_CAPTURE		5
#define MTK_DIP_VIDEO_NODE_ID_IMG2_CAPTURE		6
#define MTK_DIP_VIDEO_NODE_ID_IMG3_CAPTURE		7
#define MTK_DIP_VIDEO_NODE_ID_CAPTURE_TOTAL_NUM		4
#define MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM \
	(MTK_DIP_VIDEO_NODE_ID_OUT_TOTAL_NUM + \
	MTK_DIP_VIDEO_NODE_ID_CAPTURE_TOTAL_NUM)

#define MTK_DIP_VIDEO_NODE_ID_NO_MASTER			-1

#define MTK_DIP_OUTPUT_MIN_WIDTH		2U
#define MTK_DIP_OUTPUT_MIN_HEIGHT		2U
#define MTK_DIP_OUTPUT_MAX_WIDTH		5376U
#define MTK_DIP_OUTPUT_MAX_HEIGHT		4032U
#define MTK_DIP_CAPTURE_MIN_WIDTH		2U
#define MTK_DIP_CAPTURE_MIN_HEIGHT		2U
#define MTK_DIP_CAPTURE_MAX_WIDTH		5376U
#define MTK_DIP_CAPTURE_MAX_HEIGHT		4032U

#define MTK_DIP_DEV_DIP_MEDIA_MODEL_NAME	"MTK-ISP-DIP-V4L2"
#define MTK_DIP_DEV_DIP_PREVIEW_NAME \
	MTK_DIP_DEV_DIP_MEDIA_MODEL_NAME
#define MTK_DIP_DEV_DIP_CAPTURE_NAME		"MTK-ISP-DIP-CAP-V4L2"
#define MTK_DIP_DEV_DIP_REPROCESS_NAME		"MTK-ISP-DIP-REP-V4L2"

#define MTK_DIP_DEV_META_BUF_DEFAULT_SIZE (1110 * 1024)

#define V4L2_CID_PRIVATE_UT_NUM			(V4L2_CID_USER_BASE | 0x1001)
#define V4L2_CID_PRIVATE_SET_BUFFER_USAGE	(V4L2_CID_PRIVATE_UT_NUM + 2)
#define V4L2_CID_MTK_DIP_MAX			100

enum mtk_dip_v4l2_buffer_usage {
	MTK_DIP_V4l2_BUF_USAGE_DEFAULT = 0,
	MTK_DIP_V4l2_BUF_USAGE_FD,
	MTK_DIP_V4l2_BUF_USAGE_POSTPROC,
	MTK_DIP_V4l2_BUF_USAGE_NONE,
};

/*
 * Supported format and the information used for
 * size calculation
 */
struct mtk_dip_dev_meta_format {
	u32 dataformat;
	u32 max_buffer_size;
	u8 flags;
};

/* MDP part private format definitation */
struct mtk_dip_dev_mdp_format {
	u32 pixelformat;
	u32 mdp_color;
	u32 colorspace;
	u8 depth[VIDEO_MAX_PLANES];
	u8 row_depth[VIDEO_MAX_PLANES];
	u8 num_planes;
	u8 walign;
	u8 halign;
	u8 salign;
	u32 flags;
};

struct mtk_dip_dev_format {
	union {
		struct mtk_dip_dev_meta_format meta;
		struct mtk_dip_dev_mdp_format img;
	} fmt;
};

struct mtk_dip_pipe_job_info {
	struct media_request *req;
	int id;
	struct mtk_dip_dev_buffer*
		buf_map[MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM];
	int num_img_capture_bufs;
	int num_img_output_bufs;
	int num_meta_capture_bufs;
	int num_meta_output_bufs;
	struct list_head list;
};

struct mtk_dip_crop {
	struct v4l2_rect	c;
	struct v4l2_fract	left_subpix;
	struct v4l2_fract	top_subpix;
	struct v4l2_fract	width_subpix;
	struct v4l2_fract	height_subpix;
};

struct mtk_dip_dev_buffer {
	struct vb2_v4l2_buffer vbb;
	struct v4l2_format fmt;
	struct mtk_dip_dev_format *dev_fmt;
	int pipe_job_id;
	void *vaddr;
	dma_addr_t isp_daddr;
	dma_addr_t scp_daddr;
	unsigned int buffer_usage;
	struct mtk_dip_crop crop;
	struct v4l2_rect compose;
	int rotation;
	bool hflip;
	bool vflip;
	struct list_head list;
};

struct mtk_dip_pipe_desc {
	char *name;
	int master;
	int id;
	struct mtk_dip_video_device_desc *output_queue_descs;
	int total_output_queues;
	struct mtk_dip_video_device_desc *capture_queue_descs;
	int total_capture_queues;
};

struct mtk_dip_video_device_desc {
	int id;
	char *name;
	u32 buf_type;
	u32 cap;
	int smem_alloc;
	int dynamic;
	int default_enable;
	struct mtk_dip_dev_format *fmts;
	int num_fmts;
	char *description;
	int default_width;
	int default_height;
	const struct v4l2_ioctl_ops *ops;
	int default_fmt_idx;
	int dma_port;
};

struct mtk_dip_dev_queue {
	struct vb2_queue vbq;
	/* Serializes vb2 queue and video device operations */
	struct mutex lock;
	struct mtk_dip_dev_format *dev_fmt;
};

struct mtk_dip_video_device {
	struct video_device vdev;
	struct mtk_dip_dev_queue dev_q;
	struct v4l2_format vdev_fmt;
	struct media_pad vdev_pad;
	struct v4l2_mbus_framefmt pad_fmt;
	struct v4l2_ctrl_handler ctrl_handler;
	int immutable;
	int enabled;
	struct mtk_dip_video_device_desc *desc;
	atomic_t sequence;
	struct v4l2_rect crop;
	struct v4l2_rect compose;
	int rotation;
};

struct mtk_dip_pipe {
	struct mtk_dip_dev *dip_dev;
	struct mtk_dip_video_device nodes[MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM];
	int num_nodes;
	int streaming;
	struct media_pad *subdev_pads;
	struct media_pipeline pipeline;
	struct v4l2_subdev subdev;
	struct v4l2_subdev_fh *fh;
	struct v4l2_ctrl_handler ctrl_handler;
	struct mtk_dip_smem_dev *smem_alloc_dev;
	atomic_t pipe_job_sequence;
	struct mtk_dip_pipe_job_info pipe_job_infos[VB2_MAX_FRAME];
	int num_pipe_job_infos;
	struct list_head pipe_job_running_list;
	struct list_head pipe_job_free_list;
	/* Serializes pipe's stream on/off and buffers enqueue operations */
	struct mutex lock;
	spinlock_t job_lock; /* protect the pipe job list */
	struct mtk_dip_pipe_desc *desc;
};

struct mtk_dip_dev {
	struct platform_device *pdev;
	struct media_device mdev;
	struct v4l2_device v4l2_dev;
	struct mtk_dip_pipe dip_pipe[MTK_DIP_PIPE_ID_TOTAL_NUM];
	struct mtk_dip_smem_dev smem_alloc_dev;
	struct mtk_dip_hw dip_hw;
};

int mtk_dip_dev_media_register(struct device *dev,
			       struct media_device *media_dev,
			       const char *model);

int mtk_dip_dev_v4l2_init(struct mtk_dip_dev *dip_dev);

void mtk_dip_dev_v4l2_release(struct mtk_dip_dev *dip_dev);

int mtk_dip_dev_v4l2_register(struct device *dev,
			      struct media_device *media_dev,
			      struct v4l2_device *v4l2_dev);

int mtk_dip_pipe_v4l2_register(struct mtk_dip_pipe *dip_pipe,
			       struct media_device *media_dev,
			       struct v4l2_device *v4l2_dev);

int mtk_dip_pipe_v4l2_unregister(struct mtk_dip_pipe *dip_pipe);

void mtk_dip_v4l2_buffer_done(struct vb2_buffer *vb,
			      enum vb2_buffer_state state);

int mtk_dip_pipe_queue_buffers(struct media_request *req, int initial);

int mtk_dip_pipe_init(struct mtk_dip_pipe *dip_pipe,
		      struct mtk_dip_dev *dip_dev,
		      struct mtk_dip_pipe_desc *setting,
		      struct media_device *media_dev,
		      struct v4l2_device *v4l2_dev,
		      struct mtk_dip_smem_dev *smem_alloc_dev);

int mtk_dip_pipe_release(struct mtk_dip_pipe *dip_pipe);

int mtk_dip_pipe_job_finish(struct mtk_dip_pipe *dip_pipe,
			    unsigned int pipe_job_info_id,
			    enum vb2_buffer_state state);

int mtk_dip_pipe_job_start(struct mtk_dip_pipe *dip_pipe,
			   struct mtk_dip_pipe_job_info *pipe_job_info);

int mtk_dip_pipe_init_job_infos(struct mtk_dip_pipe *dip_pipe);

struct mtk_dip_dev_format *
mtk_dip_pipe_find_fmt(struct mtk_dip_pipe *dip_pipe,
		      struct mtk_dip_video_device *node,
		      u32 format);

int mtk_dip_pipe_set_img_fmt(struct mtk_dip_pipe *dip_pipe,
			     struct mtk_dip_video_device *node,
			     struct v4l2_pix_format_mplane *user_fmt,
			     struct v4l2_pix_format_mplane *node_fmt);

int mtk_dip_pipe_set_meta_fmt(struct mtk_dip_pipe *dip_pipe,
			      struct mtk_dip_video_device *node,
			      struct v4l2_meta_format *user_fmt,
			      struct v4l2_meta_format *node_fmt);

void mtk_dip_pipe_load_default_fmt(struct mtk_dip_pipe *dip_pipe,
				   struct mtk_dip_video_device *node,
				   struct v4l2_format *fmt_to_fill);

int mtk_dip_pipe_streamon(struct mtk_dip_pipe *dip_pipe);

int mtk_dip_pipe_streamoff(struct mtk_dip_pipe *dip_pipe);

int mtk_dip_ctrl_init(struct mtk_dip_pipe *dip_pipe);

static inline struct mtk_dip_video_device *
mtk_dip_file_to_node(struct file *file)
{
	return container_of(video_devdata(file),
			    struct mtk_dip_video_device, vdev);
}

static inline struct mtk_dip_pipe *
mtk_dip_subdev_to_pipe(struct v4l2_subdev *sd)
{
	return container_of(sd, struct mtk_dip_pipe, subdev);
}

static inline struct mtk_dip_video_device *
mtk_dip_vbq_to_node(struct vb2_queue *vq)
{
	return container_of(vq, struct mtk_dip_video_device, dev_q.vbq);
}

static inline struct mtk_dip_dev_buffer *
mtk_dip_vb2_buf_to_dev_buf(struct vb2_buffer *vb)
{
	return container_of(vb, struct mtk_dip_dev_buffer, vbb.vb2_buf);
}

static inline struct mtk_dip_dev *mtk_dip_hw_to_dev(struct mtk_dip_hw *dip_hw)
{
	return container_of(dip_hw, struct mtk_dip_dev, dip_hw);
}

static inline int mtk_dip_buf_is_meta(u32 type)
{
	return type == V4L2_BUF_TYPE_META_CAPTURE ||
		type == V4L2_BUF_TYPE_META_OUTPUT;
}

static inline int mtk_dip_pipe_get_pipe_from_job_id(int pipe_job_id)
{
	return (pipe_job_id >> 16) & 0x0000FFFF;
}

#endif /* _MTK_DIP_DEV_H_ */
