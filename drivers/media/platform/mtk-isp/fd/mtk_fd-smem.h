/* SPDX-License-Identifier: GPL-2.0 */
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

#ifndef _MTK_FD_SMEM_H_
#define _MTK_FD_SMEM_H_

#include <linux/dma-mapping.h>
#include <linux/device.h>
#include "mtk_fd-dev.h"

phys_addr_t mtk_fd_smem_iova_to_phys(struct device *dev, dma_addr_t iova);
int mtk_fd_reserved_memory_init(struct mtk_fd_dev *fd_dev);
void mtk_fd_smem_alloc_dev_release(struct device *smem_dev);

#endif /*_MTK_FD_SMEM_H_*/

