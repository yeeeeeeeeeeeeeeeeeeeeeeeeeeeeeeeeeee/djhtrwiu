/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2025 MediaTek Inc.
 */
#ifndef __MTK_APU_PWR_H__
#define __MTK_APU_PWR_H__

struct platform_device;

uint32_t mtk_apu_get_rpc_status(struct platform_device *pdev);
uint32_t mtk_apu_get_rpc_pwr_status(struct platform_device *pdev);

#endif
