/*
 * Rockchip RK3288 VPU codec service driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Alpha Lin <Alpha.Lin@rock-chips.com>
 *	Herman Chen <herman.chen@rock-chips.com>
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef ROCKCHIP_VCODEC_SERVICE_H_
#define ROCKCHIP_VCODEC_SERVICE_H_

enum VPU_CLIENT_TYPE {
	VPU_ENC = 0x0,
	VPU_DEC = 0x1,
	VPU_PP = 0x2,
	VPU_DEC_PP = 0x3,
	VPU_TYPE_BUTT,
};

struct memory_area {
	void *data;
	size_t size;
};

/* interface for kernel */
int vcodec_create_session(void);
int vcodec_reclaim_session(int work_session);
void vcodec_set_client_type(int type, int work_session);
int vcodec_set_reg(struct memory_area *regs, int work_session);
int vcodec_get_reg(struct memory_area *regs, int work_session);

/* interface for hardware register and unregister */
int vcodec_hw_probe(struct platform_device *pdev);
void vcodec_hw_remove(struct platform_device *pdev);

#endif
