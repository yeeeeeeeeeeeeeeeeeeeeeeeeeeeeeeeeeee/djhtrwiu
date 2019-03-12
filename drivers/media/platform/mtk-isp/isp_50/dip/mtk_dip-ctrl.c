// SPDX-License-Identifier: GPL-2.0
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

#include <linux/platform_device.h>
#include "mtk_dip-dev.h"

static void handle_buf_usage_config(struct v4l2_ctrl *ctrl)
{
	struct mtk_dip_video_device *node =
		container_of(ctrl->handler,
			     struct mtk_dip_video_device, ctrl_handler);

	if (ctrl->val < MTK_DIP_V4l2_BUF_USAGE_DEFAULT ||
	    ctrl->val >= MTK_DIP_V4l2_BUF_USAGE_NONE) {
		pr_err("Invalid buffer usage id %d", ctrl->val);
		return;
	}
	node->dev_q.buffer_usage = ctrl->val;
}

static int handle_buf_rotate_config(struct v4l2_ctrl *ctrl)
{
	struct mtk_dip_video_device *node =
		container_of(ctrl->handler,
			     struct mtk_dip_video_device, ctrl_handler);

	if (node->desc->id != MTK_DIP_VIDEO_NODE_ID_MDP0_CAPTURE) {
		pr_debug("[%s] doesn't support rotation\n",
			 node->desc->name);
	}

	if (ctrl->val != 0 && ctrl->val != 90 &&
	    ctrl->val != 180 && ctrl->val != 270) {
		pr_err("Invalid buffer rotation %d", ctrl->val);
		return -EINVAL;
	}
	node->rotation = ctrl->val;
	return 0;
}

static int mtk_dip_video_device_s_ctrl(struct v4l2_ctrl *ctrl)
{
	int ret = 0;

	switch (ctrl->id) {
	case V4L2_CID_PRIVATE_SET_BUFFER_USAGE:
		handle_buf_usage_config(ctrl);
		break;
	case V4L2_CID_ROTATE:
		ret = handle_buf_rotate_config(ctrl);
		break;
	default:
			break;
	}
	return ret;
}

static const struct v4l2_ctrl_ops mtk_dip_video_device_ctrl_ops = {
	.s_ctrl = mtk_dip_video_device_s_ctrl,
};

static const struct v4l2_ctrl_config mtk_dip_buf_usage_config = {
	.ops	= &mtk_dip_video_device_ctrl_ops,
	.id	= V4L2_CID_PRIVATE_SET_BUFFER_USAGE,
	.name	= "MTK ISP SET BUFFER USAGE",
	.type	= V4L2_CTRL_TYPE_INTEGER,
	.min	= MTK_DIP_V4l2_BUF_USAGE_DEFAULT,
	.max	= MTK_DIP_V4l2_BUF_USAGE_POSTPROC,
	.step	= 1,
	.def	= MTK_DIP_V4l2_BUF_USAGE_DEFAULT,
	.flags	= V4L2_CTRL_FLAG_SLIDER | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	};

int mtk_dip_ctrl_init(struct mtk_dip_pipe *dip_pipe)
{
	struct v4l2_ctrl_handler *hdl = &dip_pipe->ctrl_handler;
	struct mtk_dip_video_device *node;
	int i;
	int img_nodes_to_be_init[3] = {
		MTK_DIP_VIDEO_NODE_ID_RAW_OUT,
		MTK_DIP_VIDEO_NODE_ID_MDP0_CAPTURE,
		MTK_DIP_VIDEO_NODE_ID_MDP1_CAPTURE
	};

	v4l2_ctrl_handler_init(hdl, V4L2_CID_MTK_DIP_MAX);

	pr_debug("%s init ctrl: %p\n", __func__, hdl);

	if (hdl->error) {
		pr_err("Failed in v4l2_ctrl_handler_init\n");
		return hdl->error;
	}

	for (i = 0; i < MTK_DIP_VIDEO_NODE_ID_TOTAL_NUM; i++)
		v4l2_ctrl_handler_init(&dip_pipe->nodes[i].ctrl_handler,
				       V4L2_CID_MTK_DIP_MAX);

	for (i = 0; i < ARRAY_SIZE(img_nodes_to_be_init); i++) {
		node = &dip_pipe->nodes[img_nodes_to_be_init[i]];

		if (v4l2_ctrl_new_custom(&node->ctrl_handler,
					 &mtk_dip_buf_usage_config,
					 NULL) == NULL)
			dev_err(&dip_pipe->dip_dev->pdev->dev,
				"Node(%s) create buf_usage_config ctrl failed:(%d)",
				node->desc->name,
				node->ctrl_handler.error);

		if (v4l2_ctrl_new_std(&dip_pipe->ctrl_handler,
				      &mtk_dip_video_device_ctrl_ops,
			V4L2_CID_ROTATE, 0, 270, 90, 0)	== NULL)
			dev_err(&dip_pipe->dip_dev->pdev->dev,
				"Node(%s) create rotate ctrl failed:(%d)",
				node->desc->name, node->ctrl_handler.error);
	}

return 0;
}
EXPORT_SYMBOL_GPL(mtk_dip_ctrl_init);
