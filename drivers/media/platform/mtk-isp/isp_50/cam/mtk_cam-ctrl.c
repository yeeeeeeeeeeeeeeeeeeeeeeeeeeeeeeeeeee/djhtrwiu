// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2018 MediaTek Inc.

#include <linux/device.h>
#include <linux/platform_device.h>
#include "mtk_cam-dev.h"
#include "mtk_cam-ctrl.h"
#include "mtk_cam.h"

static int handle_ctrl_get_bin_info(struct v4l2_ctrl *ctrl)
{
	struct mtk_cam_dev *cam_dev = ctrl->priv;
	const unsigned int idx = MTK_CAM_P1_MAIN_STREAM_OUT;
	struct v4l2_format *imgo_fmt = &cam_dev->mem2mem2_nodes[idx].vdev_fmt;
	unsigned int width, height;

	width = imgo_fmt->fmt.pix_mp.width;
	height = imgo_fmt->fmt.pix_mp.height;

	dev_dbg(&cam_dev->pdev->dev, "Get bin info w*h:%d*%d",
		width, height);

	ctrl->val = (width << 16) | height;

	return 0;
}

static int handle_ctrl_get_process_raw(struct v4l2_ctrl *ctrl)
{
	struct mtk_cam_dev *cam_dev = ctrl->priv;
	struct isp_p1_device *p1_dev = get_p1_device(&cam_dev->pdev->dev);

	ctrl->val = (p1_dev->isp_ctx.isp_raw_path) ?
		ISP_PROCESS_RAW_PATH : ISP_PURE_RAW_PATH;

	dev_dbg(&cam_dev->pdev->dev, "Get process raw:%d", ctrl->val);

	return 0;
}

static int handle_ctrl_set_process_raw(struct v4l2_ctrl *ctrl)
{
	struct mtk_cam_dev *cam_dev = ctrl->priv;
	struct isp_p1_device *p1_dev = get_p1_device(&cam_dev->pdev->dev);

	p1_dev->isp_ctx.isp_raw_path = (ctrl->val) ?
		ISP_PROCESS_RAW_PATH : ISP_PURE_RAW_PATH;
	dev_dbg(&cam_dev->pdev->dev, "Set process raw:%d", ctrl->val);
	return 0;
}

static int mtk_cam_dev_g_ctrl(struct v4l2_ctrl *ctrl)
{
	switch (ctrl->id) {
	case V4L2_CID_MTK_GET_BIN_INFO:
		handle_ctrl_get_bin_info(ctrl);
		break;
	case V4L2_CID_MTK_PROCESSING_RAW:
		handle_ctrl_get_process_raw(ctrl);
		break;
	default:
		return -EINVAL;
	}
	return 0;
}

static int mtk_cam_dev_s_ctrl(struct v4l2_ctrl *ctrl)
{
	switch (ctrl->id) {
	case V4L2_CID_MTK_PROCESSING_RAW:
		return handle_ctrl_set_process_raw(ctrl);
	default:
		return -EINVAL;
	}
}

static const struct v4l2_ctrl_ops mtk_cam_dev_ctrl_ops = {
	.g_volatile_ctrl = mtk_cam_dev_g_ctrl,
	.s_ctrl = mtk_cam_dev_s_ctrl,
};

struct v4l2_ctrl_config mtk_cam_controls[] = {
	{
	.ops = &mtk_cam_dev_ctrl_ops,
	.id = V4L2_CID_MTK_GET_BIN_INFO,
	.name = "MTK CAM GET BIN INFO",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = (IMG_MIN_WIDTH << 16) | IMG_MIN_HEIGHT,
	.max = (IMG_MAX_WIDTH << 16) | IMG_MAX_HEIGHT,
	.step = 1,
	.def = (IMG_MAX_WIDTH << 16) | IMG_MAX_HEIGHT,
	.flags = V4L2_CTRL_FLAG_READ_ONLY | V4L2_CTRL_FLAG_VOLATILE,
	},
	{
	.ops = &mtk_cam_dev_ctrl_ops,
	.id = V4L2_CID_MTK_PROCESSING_RAW,
	.name = "MTK CAM PROCESSING RAW",
	.type = V4L2_CTRL_TYPE_BOOLEAN,
	.min = 0,
	.max = 1,
	.step = 1,
	.def = 1,
	},
};

int mtk_cam_ctrl_init(struct mtk_cam_dev *cam_dev,
		      struct v4l2_ctrl_handler *hdl)
{
	unsigned int i;

	/* Initialized HW controls, allow V4L2_CID_MTK_CAM_MAX ctrls */
	v4l2_ctrl_handler_init(hdl, V4L2_CID_MTK_CAM_MAX);
	if (hdl->error) {
		v4l2_ctrl_handler_free(hdl);
		return hdl->error;
	}

	for (i = 0; i < ARRAY_SIZE(mtk_cam_controls); i++)
		v4l2_ctrl_new_custom(hdl, &mtk_cam_controls[i], cam_dev);

	dev_dbg(&cam_dev->pdev->dev, "%s done", __func__);
	return 0;
}
