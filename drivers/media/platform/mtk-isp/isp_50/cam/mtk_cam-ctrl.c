// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2018 MediaTek Inc.

#include <linux/device.h>
#include <linux/platform_device.h>

#include "mtk_cam-ctrl.h"
#include "mtk_cam.h"

static int handle_ctrl_get_bin_info(struct v4l2_ctrl *ctrl, int is_width)
{
	struct mtk_cam_dev *cam_dev = ctrl->priv;
	struct v4l2_format *fmt;

	fmt = &cam_dev->vdev_nodes[MTK_CAM_P1_MAIN_STREAM_OUT].vdev_fmt;

	dev_dbg(cam_dev->dev, "Get bin info w*h:%d*%d is_width:%d",
		fmt->fmt.pix_mp.width, fmt->fmt.pix_mp.height, is_width);

	if (is_width)
		ctrl->val = fmt->fmt.pix_mp.width;
	else
		ctrl->val = fmt->fmt.pix_mp.height;

	return 0;
}

static int handle_ctrl_get_process_raw(struct v4l2_ctrl *ctrl)
{
	struct mtk_cam_dev *cam_dev = ctrl->priv;
	struct isp_p1_device *p1_dev = get_p1_device(cam_dev->dev);

	ctrl->val = (p1_dev->isp_ctx.isp_raw_path == ISP_PROCESS_RAW_PATH);

	dev_dbg(cam_dev->dev, "Get process raw:%d", ctrl->val);

	return 0;
}

static int handle_ctrl_set_process_raw(struct v4l2_ctrl *ctrl)
{
	struct mtk_cam_dev *cam_dev = ctrl->priv;
	struct isp_p1_device *p1_dev = get_p1_device(cam_dev->dev);

	p1_dev->isp_ctx.isp_raw_path = (ctrl->val) ?
		ISP_PROCESS_RAW_PATH : ISP_PURE_RAW_PATH;
	dev_dbg(cam_dev->dev, "Set process raw:%d", ctrl->val);
	return 0;
}

static int mtk_cam_dev_g_ctrl(struct v4l2_ctrl *ctrl)
{
	switch (ctrl->id) {
	case V4L2_CID_MTK_PROCESSING_RAW:
		handle_ctrl_get_process_raw(ctrl);
		break;
	case V4L2_CID_MTK_GET_BIN_WIDTH:
		handle_ctrl_get_bin_info(ctrl, 1);
		break;
	case V4L2_CID_MTK_GET_BIN_HEIGTH:
		handle_ctrl_get_bin_info(ctrl, 0);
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
	.id = V4L2_CID_MTK_PROCESSING_RAW,
	.name = "MTK CAM PROCESSING RAW",
	.type = V4L2_CTRL_TYPE_BOOLEAN,
	.min = 0,
	.max = 1,
	.step = 1,
	.def = 1,
	},
	{
	.ops = &mtk_cam_dev_ctrl_ops,
	.id = V4L2_CID_MTK_GET_BIN_WIDTH,
	.name = "MTK CAM GET BIN WIDTH",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = IMG_MIN_WIDTH,
	.max = IMG_MAX_WIDTH,
	.step = 1,
	.def = IMG_MAX_WIDTH,
	.flags = V4L2_CTRL_FLAG_READ_ONLY | V4L2_CTRL_FLAG_VOLATILE,
	},
	{
	.ops = &mtk_cam_dev_ctrl_ops,
	.id = V4L2_CID_MTK_GET_BIN_HEIGTH,
	.name = "MTK CAM GET BIN HEIGHT",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = IMG_MIN_HEIGHT,
	.max = IMG_MAX_HEIGHT,
	.step = 1,
	.def = IMG_MAX_HEIGHT,
	.flags = V4L2_CTRL_FLAG_READ_ONLY | V4L2_CTRL_FLAG_VOLATILE,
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

	dev_dbg(cam_dev->dev, "%s done", __func__);

	return 0;
}
