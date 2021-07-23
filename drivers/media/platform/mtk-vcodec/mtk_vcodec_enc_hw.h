/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef _MTK_VCODEC_ENC_HW_H_
#define _MTK_VCODEC_ENC_HW_H_

#include <linux/platform_device.h>
#include "mtk_vcodec_drv.h"

/*
 * struct mtk_venc_comp_dev - driver data
 * @plat_dev: platform_device
 * @master_dev: master device
 * @pm: power management data
 * @curr_ctx: the context that is waiting for venc hardware
 * @reg_base: mapped address of venc registers
 * @irq_status: venc hw irq status
 * @enc_irq: venc device irq
 * @core id: for venc core id: core#0, core#1...
 * @enc_timeout_worker: venc timeout worker
 */
struct mtk_venc_comp_dev {
	struct platform_device *plat_dev;
	struct mtk_vcodec_dev *master_dev;

	struct mtk_vcodec_pm pm;
	struct mtk_vcodec_ctx *curr_ctx;

	void __iomem *reg_base;
	unsigned int irq_status;
	int enc_irq;
	int core_id;
	struct delayed_work enc_timeout_worker;
};

#endif /* _MTK_VCODEC_ENC_HW_H_ */
