/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 */

#ifndef __MTK_CAM_CTRL_H__
#define __MTK_CAM_CTRL_H__

#include <media/v4l2-ctrls.h>

#include "mtk_cam-v4l2-util.h"

/* The base for the MTK Camera ISP P1 driver controls.
 * We reserve 16 controls for this driver.
 */
#define V4L2_CID_MTK_CAM_BASE			V4L2_CID_USER_MTK_CAM_BASE

/* Control MTK ISP P1 main stream to process raw image data or not.
 * The default value is 0 which outputs the pure raw bayer data from sensor,
 * without image processing in ISP HW.
 */
#define V4L2_CID_MTK_PROCESSING_RAW		(V4L2_CID_MTK_CAM_BASE + 1)

/* MTK ISP P1 HW supports frontal binning function.
 * If this function is enabled, the 3A algo. may get the new image resolution
 * which is binned by ISP P1. If this function is disabled or no supported,
 * the image resolution will be equal to configured image format.
 * For this control, it is read only.
 */
#define V4L2_CID_MTK_GET_BIN_WIDTH		(V4L2_CID_MTK_CAM_BASE + 2)
#define V4L2_CID_MTK_GET_BIN_HEIGTH		(V4L2_CID_MTK_CAM_BASE + 3)

#define V4L2_CID_MTK_CAM_MAX			16

int mtk_cam_ctrl_init(struct mtk_cam_dev *cam_dev,
		      struct v4l2_ctrl_handler *hdl);

#endif /* __MTK_CAM_CTRL_H__ */
