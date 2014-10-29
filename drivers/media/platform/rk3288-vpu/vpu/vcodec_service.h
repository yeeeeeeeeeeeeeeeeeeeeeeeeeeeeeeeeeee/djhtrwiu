
/* driver/media/platform/rk3288-vpu/vpu/common/vcodec_service.h
 *
 * Copyright (C) 2010 ROCKCHIP, Inc.
 * author: chenhengming chm@rock-chips.com
 *         Alpha Lin alpha.lin@rock-chips.com
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */

#ifndef __ARCH_ARM_MACH_RK29_VCODEC_SERVICE_H
#define __ARCH_ARM_MACH_RK29_VCODEC_SERVICE_H

#include <linux/ioctl.h>	/* needed for the _IOW etc stuff used later */

//#include "include/vpu.h"
#include "include/vpu_type.h"

/*
 * Ioctl definitions
 */
#define VPU_IOC_MAGIC                       'l'

#define VPU_IOC_SET_CLIENT_TYPE		_IOW(VPU_IOC_MAGIC, 1, unsigned long)
#define VPU_IOC_GET_HW_FUSE_STATUS	_IOW(VPU_IOC_MAGIC, 2, unsigned long)

#define VPU_IOC_SET_REG			_IOW(VPU_IOC_MAGIC, 3, unsigned long)
#define VPU_IOC_GET_REG			_IOW(VPU_IOC_MAGIC, 4, unsigned long)

#define VPU_IOC_PROBE_IOMMU_STATUS	_IOR(VPU_IOC_MAGIC, 5, unsigned long)

/* interface for kernel */
int vcodec_create_session(void);
int vcodec_reclaim_session(int work_session);
void vcodec_set_client_type(int type, int work_session);
int vcodec_set_reg(struct vpu_req *req, int work_session);
int vcodec_get_reg(struct vpu_req *req, int work_session);
int vcodec_get_hwcfg(struct vpu_req *req, int work_session);
int vcodec_hw_probe(struct platform_device *pdev);
void vcodec_hw_remove(struct platform_device *pdev);

#endif
