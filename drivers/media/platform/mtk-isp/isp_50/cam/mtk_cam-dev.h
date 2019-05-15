/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 */

#ifndef __MTK_CAM_DEV_H__
#define __MTK_CAM_DEV_H__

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

#define MTK_CAM_DEV_P1_NAME		"MTK-ISP-P1-V4L2"

#define MTK_CAM_DEV_NODES		11

#define MTK_CAM_P1_META_IN_0		0
#define MTK_CAM_P1_TOTAL_OUTPUT		1

#define MTK_CAM_P1_MAIN_STREAM_OUT	1
#define MTK_CAM_P1_PACKED_BIN_OUT	2
#define MTK_CAM_P1_META_OUT_0		3
#define MTK_CAM_P1_META_OUT_1		4
#define MTK_CAM_P1_META_OUT_2		5
#define MTK_CAM_P1_META_OUT_3		6
#define MTK_CAM_P1_TOTAL_CAPTURE	6

struct mtk_cam_dev_buffer {
	struct vb2_v4l2_buffer	vbb;
	struct list_head	list;
	/* Intenal part */
	dma_addr_t		daddr;
	dma_addr_t		scp_addr;
};

/* Attributes setup by device owner */
struct mtk_cam_dev_queues_setting {
	const struct mtk_cam_dev_node_desc *output_node_descs;
	unsigned int total_output_nodes;
	const struct mtk_cam_dev_node_desc *capture_node_descs;
	unsigned int total_capture_nodes;
};

struct mtk_cam_dev_start_param {
	int request_fd;
	struct mtk_cam_dev_buffer *buffers[MTK_CAM_DEV_NODES];
};

struct mtk_cam_dev_finish_param {
	int request_fd;
	unsigned int frame_seq_no;
	unsigned int state;
	struct list_head *list_buf;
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
 * @id:		Id for mtk_cam_dev_node_desc or mem2mem2_nodes array
 * @enabled:	Indicate the device is enabled or not
 * @vdev_fmt:	The V4L2 format of video device
 * @vdev_apd:	The media pad graph object of video device
 * @vbq:	A videobuf queue of video device
 * @desc:	The node attributes of video device
 * @ctrl_handler:	The control handler of video device
 * @pending_list:	List for pending buffers before enqueuing into driver
 * @lock:	Serializes vb2 queue and video device operations.
 * @slock:	Protect for pending_list.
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
 * @pdev:	Pointer to platform device
 * @smem_pdev:	Pointer to shared memory platform device
 * @pipeline:	Media pipeline information
 * @media_dev:	Media device
 * @subdev:	The V4L2 sub-device
 * @v4l2_dev:	The V4L2 device driver
 * @notifier:	The v4l2_device notifier data
 * @subdev_pads: Pointer to the number of media pads of this sub-device
 * @ctrl_handler: The control handler
 * @mem2mem2_nodes: The array list of mtk_cam_video_device
 * @seninf:	Pointer to the seninf sub-device
 * @sensor:	Pointer to the active sensor V4L2 sub-device when streaming on
 * @streaming:	Indicate the overall streaming status is on or off
 * @dev_node_num: The number of supported V4L2 video device nodes
 * @request_fd:	The file descriptor of request API
 * @request_count: The buffer count of request API
 *
 * Below is the graph topology for Camera IO connection.
 * sensor 1 (main) --> sensor IF --> P1 sub-device
 * sensor 2 (sub)  -->
 *
 */
struct mtk_cam_dev {
	struct platform_device *pdev;
	struct device *smem_dev;
	struct media_pipeline pipeline;
	struct media_device media_dev;
	struct v4l2_subdev subdev;
	struct v4l2_device v4l2_dev;
	struct v4l2_async_notifier notifier;
	struct media_pad *subdev_pads;
	struct v4l2_ctrl_handler ctrl_handler;
	struct mtk_cam_video_device mem2mem2_nodes[MTK_CAM_DEV_NODES];
	struct v4l2_subdev *seninf;
	struct v4l2_subdev *sensor;
	unsigned int streaming;
	unsigned int dev_node_num;
	int request_fd;
	unsigned int request_count;
};

int mtk_cam_dev_init(struct platform_device *pdev,
		     struct mtk_cam_dev *cam_dev);
int mtk_cam_v4l2_register(struct device *dev,
			  struct media_device *media_dev,
			  struct v4l2_device *v4l2_dev,
			  struct v4l2_ctrl_handler *ctrl_handler);
int mtk_cam_v4l2_unregister(struct mtk_cam_dev *cam_dev);
int mtk_cam_mem2mem2_v4l2_register(struct mtk_cam_dev *cam_dev);
int mtk_cam_v4l2_async_register(struct mtk_cam_dev *cam_dev);
void mtk_cam_v4l2_async_unregister(struct mtk_cam_dev *cam_dev);
int mtk_cam_dev_queue_req_buffers(struct mtk_cam_dev *cam_dev);
int mtk_cam_dev_release(struct platform_device *pdev,
			struct mtk_cam_dev *cam_dev);
void mtk_cam_dev_queue_setup(struct mtk_cam_dev *cam_dev,
			     const struct mtk_cam_dev_queues_setting *setting);
int mtk_cam_dev_job_finish(struct mtk_cam_dev *cam_dev,
			   struct mtk_cam_dev_finish_param *param);
int mtk_cam_dev_event_frame_sync(struct mtk_cam_dev *cam_dev,
				 __u32 frame_seq_no);
void mtk_cam_dev_fmt_set_img(struct device *dev,
			     struct v4l2_pix_format_mplane *dest_fmt,
			     const struct v4l2_pix_format_mplane *src_fmt,
			     unsigned int node_id);
const struct v4l2_format *
mtk_cam_dev_find_fmt(struct mtk_cam_dev_node_desc *queue_desc, u32 format);
void mtk_cam_dev_load_default_fmt(struct device *dev,
				  struct mtk_cam_dev_node_desc *queue,
				  struct v4l2_format *dest_fmt);
void mtk_cam_dev_cal_mplane_pix_fmt(struct device *dev,
				    struct v4l2_pix_format_mplane *dest_fmt,
				    unsigned int node_id);

static inline struct mtk_cam_video_device *
file_to_mtk_cam_node(struct file *__file)
{
	return container_of(video_devdata(__file),
		struct mtk_cam_video_device, vdev);
}

static inline struct mtk_cam_dev *
mtk_cam_subdev_to_dev(struct v4l2_subdev *__sd)
{
	return container_of(__sd,
		struct mtk_cam_dev, subdev);
}

static inline struct mtk_cam_video_device *
mtk_cam_vbq_to_vdev(struct vb2_queue *__vq)
{
	return container_of(__vq,
		struct mtk_cam_video_device, vbq);
}

static inline struct mtk_cam_dev_buffer *
mtk_cam_vb2_buf_to_dev_buf(struct vb2_buffer *__vb)
{
	return container_of(__vb,
		struct mtk_cam_dev_buffer, vbb.vb2_buf);
}

#endif /* __MTK_CAM_DEV_H__ */
