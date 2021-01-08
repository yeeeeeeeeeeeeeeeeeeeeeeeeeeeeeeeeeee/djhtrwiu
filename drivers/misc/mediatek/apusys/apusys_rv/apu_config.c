// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/of_device.h>
#include <linux/dma-mapping.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/io.h>
#include <linux/delay.h>
#include <linux/sched/clock.h>
#include <apu.h>

#include "apu_config.h"
#include "sw_logger.h"

int apu_config_setup(struct mtk_apu *apu)
{
	int ret;

	apu->conf_buf = dma_alloc_coherent(apu->dev, CONFIG_SIZE,
					&apu->conf_da, GFP_KERNEL);

	if (apu->conf_buf == NULL || apu->conf_da == 0) {
		pr_err("%s: dma_alloc_coherent fail\n", __func__);
		return -ENOMEM;
	}

	memset(apu->conf_buf, 0, CONFIG_SIZE);

	/* Set config addr in mbox */
	iowrite32((u32)apu->conf_da, apu->apu_mbox + 0x48);

	apu->conf_buf->time_offset = sched_clock();

	ret = apu_ipi_config_init(apu);
	if (ret) {
		dev_err(apu->dev, "apu ipi config init failed\n");
		goto out;
	}


	ret = reviser_set_init_info(apu);
	if (ret) {
		dev_err(apu->dev, "apu reviser config init failed\n");
		goto out;
	}

//@@@
//@@@	ret = vpu_set_init_info(apu);
//@@@	if (ret) {
//@@@		dev_err(apu->dev, "apu vpu config init failed\n");
//@@@		goto out;
//@@@	}
//@@@
	ret = power_set_chip_info(apu);
	if (ret) {
		dev_err(apu->dev, "set chip info fail ret:%d\n", ret);
		goto out;
	}

	ret = sw_logger_config_init(apu);
	if (ret) {
		dev_err(apu->dev, "sw logger config init failed\n");
		goto out;
	}

	pr_info("%s: apu->conf_buf = 0x%llx, apu->conf_da = 0x%llx\n",
		__func__, apu->conf_buf, apu->conf_da);

	return 0;

out:
	return ret;
}

void apu_config_remove(struct mtk_apu *apu)
{
	apu_ipi_config_remove(apu);

	dma_free_coherent(apu->dev, CONFIG_SIZE,
		apu->conf_buf, apu->conf_da);
}
