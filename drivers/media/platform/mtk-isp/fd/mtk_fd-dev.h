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

#ifndef _MTK_FD_DEV_H_
#define _MTK_FD_DEV_H_

#include <linux/types.h>
#include <linux/platform_device.h>
#include <media/v4l2-device.h>
#include <media/videobuf2-v4l2.h>

#include "mtk_fd-hw.h"

#define MTK_FD_PIPE_ID_STREAM_0				0
#define MTK_FD_PIPE_ID_STREAM_1				1
#define MTK_FD_PIPE_ID_TOTAL_NUM			2

#define MTK_FD_VIDEO_NODE_ID_YUV_OUT			0
#define MTK_FD_VIDEO_NODE_ID_CONFIG_OUT			1
#define MTK_FD_VIDEO_NODE_ID_OUT_TOTAL_NUM		2
#define MTK_FD_VIDEO_NODE_ID_CAPTURE			2
#define MTK_FD_VIDEO_NODE_ID_CAPTURE_TOTAL_NUM		1
#define MTK_FD_VIDEO_NODE_ID_TOTAL_NUM \
	(MTK_FD_VIDEO_NODE_ID_OUT_TOTAL_NUM + \
	MTK_FD_VIDEO_NODE_ID_CAPTURE_TOTAL_NUM)

#define MTK_FD_VIDEO_NODE_ID_NO_MASTER			-1

#define MTK_FD_OUTPUT_MIN_WIDTH				2U
#define MTK_FD_OUTPUT_MIN_HEIGHT			2U
#define MTK_FD_OUTPUT_MAX_WIDTH				5376U
#define MTK_FD_OUTPUT_MAX_HEIGHT			4032U
#define MTK_FD_CAPTURE_MIN_WIDTH			2U
#define MTK_FD_CAPTURE_MIN_HEIGHT			2U
#define MTK_FD_CAPTURE_MAX_WIDTH			5376U
#define MTK_FD_CAPTURE_MAX_HEIGHT			4032U

#define MTK_FD_PIPE_MEDIA_MODEL_NAME	"MTK-FD-V4L2"
#define MTK_FD_PIPE_NAME_STREAM_0	MTK_FD_PIPE_MEDIA_MODEL_NAME
#define MTK_FD_PIPE_NAME_STREAM_1	"MTK-FD-V4L2-STREAM-1"

#define MTK_FD_DEV_META_BUF_DEFAULT_SIZE		(1110 * 1024)

/*
 * Supported format and the information used for
 * size calculation
 */
struct mtk_fd_dev_meta_format {
	u32 dataformat;
	u32 max_buffer_size;
	u8 flags;
};

/* MDP part private format definitation */
struct mtk_fd_dev_mdp_format {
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

struct mtk_fd_dev_format {
	union {
		struct mtk_fd_dev_meta_format meta;
		struct mtk_fd_dev_mdp_format img;
	} fmt;
};

struct mtk_fd_pipe_job_info {
	struct media_request *req;
	int id;
	struct mtk_fd_dev_buffer*
		buf_map[MTK_FD_VIDEO_NODE_ID_TOTAL_NUM];
	int num_img_capture_bufs;
	int num_img_output_bufs;
	int num_meta_capture_bufs;
	int num_meta_output_bufs;
	struct list_head list;
};

struct mtk_fd_dev_buffer {
	struct vb2_v4l2_buffer vbb;
	struct v4l2_format fmt;
	struct mtk_fd_dev_format *dev_fmt;
	int pipe_job_id;
	void *vaddr;
	dma_addr_t isp_daddr;
	dma_addr_t scp_daddr;
	unsigned int buffer_usage;
	int rotation;
	struct list_head list;
};

struct mtk_fd_pipe_desc {
	char *name;
	int master;
	int id;
	struct mtk_fd_video_device_desc *output_queue_descs;
	int total_output_queues;
	struct mtk_fd_video_device_desc *capture_queue_descs;
	int total_capture_queues;
};

struct mtk_fd_video_device_desc {
	int id;
	char *name;
	u32 buf_type;
	u32 cap;
	int smem_alloc;
	int dynamic;
	int default_enable;
	struct mtk_fd_dev_format *fmts;
	int num_fmts;
	char *description;
	int default_width;
	int default_height;
	const struct v4l2_ioctl_ops *ops;
	int default_fmt_idx;
};

struct mtk_fd_dev_queue {
	struct vb2_queue vbq;
	/* Serializes vb2 queue and video device operations */
	struct mutex lock;
	struct mtk_fd_dev_format *dev_fmt;
	/* Firmware uses buffer_usage to select suitable DMA ports */
	unsigned int buffer_usage;
	int rotation;
};

struct mtk_fd_video_device {
	struct video_device vdev;
	struct mtk_fd_dev_queue dev_q;
	struct v4l2_format vdev_fmt;
	struct media_pad vdev_pad;
	struct v4l2_mbus_framefmt pad_fmt;
	int immutable;
	int enabled;
	struct mtk_fd_video_device_desc *desc;
	atomic_t sequence;
};

struct mtk_fd_pipe {
	struct mtk_fd_dev *fd_dev;
	struct mtk_fd_video_device nodes[MTK_FD_VIDEO_NODE_ID_TOTAL_NUM];
	int num_nodes;
	int streaming;
	struct media_pad *subdev_pads;
	struct media_pipeline pipeline;
	struct v4l2_subdev subdev;
	struct v4l2_subdev_fh *fh;
	struct device *smem_alloc_dev;
	atomic_t pipe_job_sequence;
	struct mtk_fd_pipe_job_info pipe_job_infos[VB2_MAX_FRAME];
	int num_pipe_job_infos;
	struct list_head pipe_job_running_list;
	struct list_head pipe_job_free_list;
	/* Serializes pipe's stream on/off and buffers enqueue operations */
	struct mutex lock;
	spinlock_t job_lock; /* protect the pipe job list */
	struct mtk_fd_pipe_desc *desc;
};

struct mtk_fd_dev {
	struct platform_device *pdev;
	struct media_device mdev;
	struct v4l2_device v4l2_dev;
	struct mtk_fd_pipe fd_pipe[MTK_FD_PIPE_ID_TOTAL_NUM];
	struct device *smem_alloc_dev;
	struct mtk_fd_hw fd_hw;
};

int mtk_fd_dev_media_register(struct device *dev,
			      struct media_device *media_dev,
			      const char *model);

int mtk_fd_dev_v4l2_init(struct mtk_fd_dev *fd_dev);

void mtk_fd_dev_v4l2_release(struct mtk_fd_dev *fd_dev);

int mtk_fd_dev_v4l2_register(struct device *dev,
			     struct media_device *media_dev,
			     struct v4l2_device *v4l2_dev);

int mtk_fd_pipe_v4l2_register(struct mtk_fd_pipe *fd_pipe,
			      struct media_device *media_dev,
			      struct v4l2_device *v4l2_dev);

int mtk_fd_pipe_v4l2_unregister(struct mtk_fd_pipe *fd_pipe);

void mtk_fd_v4l2_buffer_done(struct vb2_buffer *vb,
			     enum vb2_buffer_state state);

int mtk_fd_pipe_queue_buffers(struct media_request *req, int initial);

int mtk_fd_pipe_init(struct mtk_fd_pipe *fd_pipe,
		     struct mtk_fd_dev *fd_dev,
		     struct mtk_fd_pipe_desc *setting,
		     struct media_device *media_dev,
		     struct v4l2_device *v4l2_dev,
		     struct device *smem_alloc_dev);

int mtk_fd_pipe_release(struct mtk_fd_pipe *fd_pipe);

int mtk_fd_pipe_job_finish(struct mtk_fd_pipe *fd_pipe,
			   unsigned int pipe_job_info_id,
			   enum vb2_buffer_state state);

int mtk_fd_pipe_job_start(struct mtk_fd_pipe *fd_pipe,
			  struct mtk_fd_pipe_job_info *pipe_job_info);

int mtk_fd_pipe_init_job_infos(struct mtk_fd_pipe *fd_pipe);

struct mtk_fd_dev_format *
mtk_fd_pipe_find_fmt(struct mtk_fd_pipe *fd_pipe,
		     struct mtk_fd_video_device *node,
		     u32 format);

int mtk_fd_pipe_set_img_fmt(struct mtk_fd_pipe *fd_pipe,
			    struct mtk_fd_video_device *node,
			    struct v4l2_pix_format_mplane *user_fmt,
			    struct v4l2_pix_format_mplane *node_fmt);

int mtk_fd_pipe_set_meta_fmt(struct mtk_fd_pipe *fd_pipe,
			     struct mtk_fd_video_device *node,
			     struct v4l2_meta_format *user_fmt,
			     struct v4l2_meta_format *node_fmt);

void mtk_fd_pipe_load_default_fmt(struct mtk_fd_pipe *fd_pipe,
				  struct mtk_fd_video_device *node,
				  struct v4l2_format *fmt_to_fill);

int mtk_fd_pipe_streamon(struct mtk_fd_pipe *fd_pipe);

int mtk_fd_pipe_streamoff(struct mtk_fd_pipe *fd_pipe);

static inline struct mtk_fd_video_device *
mtk_fd_file_to_node(struct file *file)
{
	return container_of(video_devdata(file),
			    struct mtk_fd_video_device, vdev);
}

static inline struct mtk_fd_pipe *
mtk_fd_subdev_to_pipe(struct v4l2_subdev *sd)
{
	return container_of(sd, struct mtk_fd_pipe, subdev);
}

static inline struct mtk_fd_video_device *
mtk_fd_vbq_to_node(struct vb2_queue *vq)
{
	return container_of(vq, struct mtk_fd_video_device, dev_q.vbq);
}

static inline struct mtk_fd_dev_buffer *
mtk_fd_vb2_buf_to_dev_buf(struct vb2_buffer *vb)
{
	return container_of(vb, struct mtk_fd_dev_buffer, vbb.vb2_buf);
}

static inline struct mtk_fd_dev *mtk_fd_hw_to_dev(struct mtk_fd_hw *fd_hw)
{
	return container_of(fd_hw, struct mtk_fd_dev, fd_hw);
}

static inline struct mtk_fd_hw *get_fd_hw_device(struct device *dev)
{
	struct mtk_fd_dev *drv_data =
		dev_get_drvdata(dev);
	if (drv_data)
		return &drv_data->fd_hw;
	else
		return NULL;
}

static inline int mtk_fd_buf_is_meta(u32 type)
{
	return type == V4L2_BUF_TYPE_META_CAPTURE ||
		type == V4L2_BUF_TYPE_META_OUTPUT;
}

static inline int mtk_fd_pipe_get_pipe_from_job_id(int pipe_job_id)
{
	return (pipe_job_id >> 16) & 0x0000FFFF;
}

static inline struct mtk_fd_pipe *
mtk_fd_dev_get_pipe(struct mtk_fd_dev *fd_dev, unsigned int pipe_id)
{
	if (pipe_id < 0 && pipe_id >= MTK_FD_PIPE_ID_TOTAL_NUM)
		return NULL;
	return &fd_dev->fd_pipe[pipe_id];
}

#endif /* _MTK_FD_DEV_H_ */
