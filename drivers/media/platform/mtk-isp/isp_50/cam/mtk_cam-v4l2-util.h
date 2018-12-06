/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 */

#ifndef __MTK_CAM_DEV_V4L2_H__
#define __MTK_CAM_DEV_V4L2_H__

#include <linux/device.h>
#include <linux/types.h>
#include <linux/platform_device.h>
#include <linux/spinlock.h>
#include <linux/videodev2.h>
#include <media/v4l2-device.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-subdev.h>
#include <media/videobuf2-core.h>
#include <media/videobuf2-v4l2.h>

#define MTK_CAM_DEV_P1_NAME			"MTK-ISP-P1-V4L2"

#define MTK_CAM_P1_META_IN_0			0
#define MTK_CAM_P1_TOTAL_OUTPUT			1

#define MTK_CAM_P1_MAIN_STREAM_OUT		1
#define MTK_CAM_P1_PACKED_BIN_OUT		2
#define MTK_CAM_P1_META_OUT_0			3
#define MTK_CAM_P1_META_OUT_1			4
#define MTK_CAM_P1_META_OUT_2			5
#define MTK_CAM_P1_META_OUT_3			6
#define MTK_CAM_P1_TOTAL_CAPTURE		6

#define MTK_CAM_P1_TOTAL_NODES			7

struct mtk_cam_dev_request {
	struct media_request	req;
	struct list_head	list;
};

struct mtk_cam_dev_buffer {
	struct vb2_v4l2_buffer	vbb;
	struct list_head	list;
	/* Intenal part */
	dma_addr_t		daddr;
	dma_addr_t		scp_addr;
	unsigned int		node_id;
};

/*
 * struct mtk_cam_dev_node_desc - node attributes
 *
 * @id:		 id of the context queue
 * @name:	 media entity name
 * @description: descritpion of node
 * @cap:	 mapped to V4L2 capabilities
 * @buf_type:	 mapped to V4L2 buffer type
 * @dma_port:	 the dma port associated to the buffer
 * @link_flags:	 default media link flags
 * @requires_requests: requires the Request API or not
 * @smem_alloc:	 using the cam_smem_drv as alloc ctx or not
 * @capture:	 true for capture queue (device to user)
 *		 false for output queue (from user to device)
 * @image:	 true for image node, false for meta node
 * @num_fmts:	 the number of supported formats
 * @default_fmt_idx: default format of this node
 * @max_buf_count: maximum V4L2 buffer count
 * @ioctl_ops:  mapped to v4l2_ioctl_ops
 * @fmts:	supported format
 * @frmsizes:	supported frame size number
 *
 */
struct mtk_cam_dev_node_desc {
	u8 id;
	char *name;
	char *description;
	u32 cap;
	u32 buf_type;
	u32 dma_port;
	u32 link_flags;
	u8 smem_alloc:1;
	u8 requires_requests:1;
	u8 capture:1;
	u8 image:1;
	u8 num_fmts;
	u8 default_fmt_idx;
	u8 max_buf_count;
	const struct v4l2_ioctl_ops *ioctl_ops;
	const struct v4l2_format *fmts;
	const struct v4l2_frmsizeenum *frmsizes;
};

/*
 * struct mtk_cam_video_device - Mediatek video device structure.
 *
 * @id:		Id for index of mtk_cam_dev_node_desc:vdev_nodes array
 * @enabled:	Indicate the device is enabled or not
 * @vdev_fmt:	The V4L2 format of video device
 * @vdev_apd:	The media pad graph object of video device
 * @vbq:	A videobuf queue of video device
 * @desc:	The node attributes of video device
 * @ctrl_handler:	The control handler of video device
 * @pending_list:	List for pending buffers before enqueuing into driver
 * @lock:	Serializes vb2 queue and video device operations
 * @slock:	Protect for pending_list
 *
 */
struct mtk_cam_video_device {
	unsigned int id;
	unsigned int enabled;
	struct v4l2_format vdev_fmt;
	struct mtk_cam_dev_node_desc desc;
	struct video_device vdev;
	struct media_pad vdev_pad;
	struct vb2_queue vbq;
	struct v4l2_ctrl_handler ctrl_handler;
	struct list_head pending_list;
	/* Used for vbq & vdev */
	struct mutex lock;
	/* protect for pending_list */
	spinlock_t slock;
};

/*
 * struct mtk_cam_dev - Mediatek camera device structure.
 *
 * @dev:	Pointer to device
 * @smem_pdev:	Pointer to shared memory device
 * @pipeline:	Media pipeline information
 * @media_dev:	Media device
 * @subdev:	The V4L2 sub-device
 * @v4l2_dev:	The V4L2 device driver
 * @notifier:	The v4l2_device notifier data
 * @subdev_pads: Pointer to the number of media pads of this sub-device
 * @ctrl_handler: The control handler
 * @vdev_nodes: The array list of mtk_cam_video_device nodes
 * @seninf:	Pointer to the seninf sub-device
 * @sensor:	Pointer to the active sensor V4L2 sub-device when streaming on
 * @lock:       The mutex protecting video device open/release operations
 * @streaming:	Indicate the overall streaming status is on or off
 * @streamed_node_count: The number of V4L2 video device nodes are streaming on
 * @req_list:	Lins to keep media requests before streaming on
 * @req_lock:	Protect the req_list data
 *
 * Below is the graph topology for Camera IO connection.
 * sensor 1 (main) --> sensor IF --> P1 sub-device
 * sensor 2 (sub)  -->
 *
 */
struct mtk_cam_dev {
	struct device *dev;
	struct device *smem_dev;
	struct media_pipeline pipeline;
	struct media_device media_dev;
	struct v4l2_subdev subdev;
	struct v4l2_device v4l2_dev;
	struct v4l2_async_notifier notifier;
	struct media_pad *subdev_pads;
	struct v4l2_ctrl_handler ctrl_handler;
	struct mtk_cam_video_device vdev_nodes[MTK_CAM_P1_TOTAL_NODES];
	struct v4l2_subdev *seninf;
	struct v4l2_subdev *sensor;
	/* protect video device open/release operations */
	struct mutex lock;
	unsigned int streaming:1;
	atomic_t streamed_node_count;
	struct list_head req_list;
	/* protect for req_list */
	spinlock_t req_lock;
};

int mtk_cam_dev_init(struct platform_device *pdev,
		     struct mtk_cam_dev *cam_dev);
int mtk_cam_dev_release(struct platform_device *pdev,
			struct mtk_cam_dev *cam_dev);
#endif /* __MTK_CAM_DEV_V4L2_H__ */
