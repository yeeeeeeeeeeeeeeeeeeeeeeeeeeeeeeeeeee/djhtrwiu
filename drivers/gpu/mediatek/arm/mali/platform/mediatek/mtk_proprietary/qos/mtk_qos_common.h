/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#ifndef __MTK_QOS_COMMON_H__
#define __MTK_QOS_COMMON_H__

struct platform_device;

struct mtk_qos_soc {
	const struct qos_ipi_cmd *ipi_pin;
	const struct qos_sram_addr *sram_pin;
};

struct mtk_qos {
	struct device *dev;
	const struct mtk_qos_soc *soc;
};

int mtk_qos_probe(struct platform_device *pdev, const struct mtk_qos_soc *soc);
void qos_ipi_init(struct mtk_qos *qos);
struct device *qos_get_device(void);

#endif
