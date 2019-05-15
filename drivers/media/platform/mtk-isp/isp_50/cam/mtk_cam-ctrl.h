/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 */

#ifndef __MTK_CAM_CTRL_H__
#define __MTK_CAM_CTRL_H__

#include <media/v4l2-ctrls.h>

#define V4L2_CID_MTK_CAM_BASE		V4L2_CID_USER_MTK_CAM_BASE
#define V4L2_CID_MTK_GET_BIN_INFO	(V4L2_CID_MTK_CAM_BASE + 1)
#define V4L2_CID_MTK_PROCESSING_RAW	(V4L2_CID_MTK_CAM_BASE + 2)

#define V4L2_CID_MTK_CAM_MAX		16

int mtk_cam_ctrl_init(struct mtk_cam_dev *cam_dev,
		      struct v4l2_ctrl_handler *hdl);

#endif /* __MTK_CAM_CTRL_H__ */
