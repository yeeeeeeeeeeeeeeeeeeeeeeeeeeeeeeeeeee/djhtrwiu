/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (c) 2021-2022, The Linux Foundation. All rights reserved.
 * Copyright (c) 2021-2022, MM Solutions EAD. All rights reserved.
 *	Author: Atanas Filipov <afilipov@mm-sol.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef CAM_JENC_V4L2_H_
#define CAM_JENC_V4L2_H_

#include <media/v4l2-device.h>

#include "cam_hw.h"
#include "cam_hw_intf.h"
#include "cam_context.h"
#include "jpeg_enc_dev.h"

struct jpeg_encoder {
	u32		   hw_type;
	u32		   hw_idx;
	struct cam_hw_ops  hw_ops;
	void		  *hw_priv;
	struct device *dev;
	struct v4l2_device v4l2_dev;
	struct video_device vfd;
#ifdef CONFIG_MEDIA_CONTROLLER
	struct media_device mdev;
#endif
	struct mutex dev_mutex;
	struct v4l2_m2m_dev *m2m_dev;
	atomic_t ref_count;
	struct device *smmu;
	s32 iommu_hdl;
};

int jenc_v4l2_device_create(struct jpeg_encoder *jenc);

void jenc_v4l2_device_destroy(struct jpeg_encoder *jenc);

#endif /* CAM_JENC_V4L2_H_ */
