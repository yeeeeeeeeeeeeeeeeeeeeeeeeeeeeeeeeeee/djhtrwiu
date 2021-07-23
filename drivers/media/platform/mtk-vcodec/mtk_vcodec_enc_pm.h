/* SPDX-License-Identifier: GPL-2.0 */
/*
* Copyright (c) 2016 MediaTek Inc.
* Author: Tiffany Lin <tiffany.lin@mediatek.com>
*/

#ifndef _MTK_VCODEC_ENC_PM_H_
#define _MTK_VCODEC_ENC_PM_H_

#include "mtk_vcodec_drv.h"

int mtk_vcodec_init_enc_pm(struct platform_device *pdev,
			   struct mtk_vcodec_pm *pm);
void mtk_vcodec_release_enc_pm(struct mtk_vcodec_pm *pm);

void mtk_vcodec_enc_clock_on(struct mtk_vcodec_dev *dev, int core_id);
void mtk_vcodec_enc_clock_off(struct mtk_vcodec_dev *dev, int core_id);

int mtk_venc_enable_comp_hw(struct mtk_vcodec_dev *dev);
int mtk_venc_disable_comp_hw(struct mtk_vcodec_dev *dev);
int mtk_vcodec_enc_power_on(struct mtk_vcodec_ctx *ctx);
int mtk_vcodec_enc_power_off(struct mtk_vcodec_ctx *ctx);
#endif /* _MTK_VCODEC_ENC_PM_H_ */
