/* SPDX-License-Identifier: GPL-2.0 */
//
// Copyright (c) 2018 MediaTek Inc.

#ifndef _MTK_FD_SMEM_H_
#define _MTK_FD_SMEM_H_

#include <linux/device.h>
#include <linux/dma-mapping.h>

#include "mtk_fd-dev.h"

phys_addr_t mtk_fd_smem_iova_to_phys(struct device *dev, dma_addr_t iova);
int mtk_fd_reserved_memory_init(struct mtk_fd_dev *fd_dev);

#endif /*_MTK_FD_SMEM_H_*/

