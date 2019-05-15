/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 */

#ifndef __MTK_CAM_ISP_SMEM_H
#define __MTK_CAM_ISP_SMEM_H

#include <linux/dma-mapping.h>

#include "mtk_cam.h"

int mtk_cam_reserved_memory_init(struct isp_p1_device *p1_dev);
dma_addr_t mtk_cam_smem_iova_to_scp_addr(struct device *smem_dev,
					 dma_addr_t iova);

#endif

