// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#include "linux/io.h"
#include "linux/module.h"
#include "linux/of_device.h"
#include "linux/platform_device.h"
#include "mtk_qos_common.h"
#include "mtk_qos_ipi.h"

static struct device *qos_device;

struct device *qos_get_device(void)
{
	return qos_device;
}

int mtk_qos_probe(struct platform_device *pdev, const struct mtk_qos_soc *soc)
{
	struct resource *res;
	struct mtk_qos *qos;
	struct device_node *node = pdev->dev.of_node;
	unsigned int qos_enable;
	int ret;

	qos_device = &pdev->dev;

	qos = devm_kzalloc(&pdev->dev, sizeof(*qos), GFP_KERNEL);
	if (!qos)
		return -ENOMEM;

	qos->soc = of_device_get_match_data(&pdev->dev);
	if (!qos->soc)
		return -EINVAL;

	ret = of_property_read_u32(node, "mediatek,enable", &qos_enable);
	if (!ret)
		dev_info(&pdev->dev, "mtkqos: dts enable = %d\n", qos_enable);
	else {
		ret = of_property_read_u32(node, "mediatek,qos_enable",
					   &qos_enable);
		if (!ret)
			dev_info(&pdev->dev, "mtkqos: dts qos enable = %d\n",
				 qos_enable);
		else {
			dev_info(&pdev->dev, "mtkqos: default enable\n");
			qos_enable = 1;
		}
	}

	qos->soc = soc;
	qos->dev = &pdev->dev;

	if (qos_enable)
		qos_ipi_init(qos);

	platform_set_drvdata(pdev, qos);
	dev_info(&pdev->dev, "mtkqos:%s done (qos_enable=%d)\n", __func__,
		 qos_enable);
	return 0;
}

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MediaTek QoS driver");
