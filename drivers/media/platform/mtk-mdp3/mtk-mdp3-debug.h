/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Daoyuan Huang <daoyuan.huang@mediatek.com>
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

#ifndef __MTK_MDP3_DEBUG_H__
#define __MTK_MDP3_DEBUG_H__

#include <linux/soc/mediatek/mtk-cmdq.h>

struct mdp_func_struct {
	void (*mdp_dump_mmsys_config)(void);
	void (*mdp_dump_rsz)(const unsigned long base, const char *label);
	void (*mdp_dump_tdshp)(const unsigned long base, const char *label);
	uint32_t (*mdp_rdma_get_src_base_addr)(void);
	uint32_t (*mdp_wrot_get_reg_offset_dst_addr)(void);
	uint32_t (*mdp_wdma_get_reg_offset_dst_addr)(void);
};

struct mdp_debug_param {
	void (*user_cmdq_cb)(struct cmdq_cb_data data);
	void *user_cb_data;
	void (*mdp_cmdq_cb)(struct cmdq_cb_data data);
	void *mdp_cb_data;
};

void mdp_debug_init(struct platform_device *pDevice);
struct mdp_func_struct *mdp_get_func(void);
struct mdp_debug_param *mdp_get_debug_param(void);
const char *mdp_get_rsz_state(const uint32_t state);
void mdp_dump_rdma_common(const unsigned long base, const char *label);
void mdp_dump_rot_common(const unsigned long base, const char *label);
void mdp_dump_color_common(const unsigned long base, const char *label);
int32_t mdp_dump_info(uint64_t comp_flag, int log_level);


#endif  /* __MTK_MDP3_DEBUG_H__ */

