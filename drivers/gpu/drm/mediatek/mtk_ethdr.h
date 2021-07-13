/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __MTK_DISP_ETHDR_H__
#define __MTK_DISP_ETHDR_H__

#include <linux/uaccess.h>
#include <drm/mediatek_drm.h>

void mtk_ethdr_layer_config(struct device *dev, unsigned int idx,
			    struct mtk_plane_state *state,
			    struct cmdq_pkt *cmdq_pkt);
void mtk_ethdr_layer_on(struct device *dev, unsigned int idx,
			struct cmdq_pkt *cmdq_pkt);
void mtk_ethdr_layer_off(struct device *dev, unsigned int idx,
			 struct cmdq_pkt *cmdq_pkt);
#endif

