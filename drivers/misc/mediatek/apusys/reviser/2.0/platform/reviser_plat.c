// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/types.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include "reviser_cmn.h"
#include "reviser_plat.h"
#include "reviser_drv.h"


int reviser_plat_init(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct reviser_plat *rplat;
	struct reviser_dev_info *rdv = platform_get_drvdata(pdev);

	if (!rdv) {
		LOG_ERR("No reviser_dev_info!\n");
		return -EINVAL;
	}

	rplat = (struct reviser_plat *)of_device_get_match_data(dev);
	if (!rplat) {
		LOG_ERR("No reviser_plat!\n");
		return -EINVAL;
	}

	rdv->plat.bank_size = rplat->bank_size;
	rdv->plat.rmp_max = rplat->rmp_max;
	rdv->plat.ctx_max = rplat->ctx_max;
	rdv->plat.mdla_max = rplat->mdla_max;
	rdv->plat.vpu_max = rplat->vpu_max;
	rdv->plat.edma_max = rplat->edma_max;
	rdv->plat.up_max = rplat->up_max;

	return rplat->init(pdev);
}
int reviser_plat_uninit(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct reviser_plat *rplat;
	struct reviser_dev_info *rdv = platform_get_drvdata(pdev);

	if (!rdv) {
		LOG_ERR("No reviser_dev_info!\n");
		return -EINVAL;
	}

	rplat = (struct reviser_plat *)of_device_get_match_data(dev);
	if (!rplat) {
		LOG_ERR("No reviser_plat!\n");
		return -EINVAL;
	}

	return rplat->uninit(pdev);
}
