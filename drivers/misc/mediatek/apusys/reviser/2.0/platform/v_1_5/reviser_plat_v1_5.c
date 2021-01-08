// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/platform_device.h>

#include "reviser_drv.h"
#include "reviser_cmn.h"
#include "reviser_plat.h"
#include "reviser_hw_v1_5.h"
#include "reviser_hw_mgt.h"
#include "reviser_hw_cmn.h"

int reviser_v1_5_init(struct platform_device *pdev)
{
	struct reviser_dev_info *rdv = platform_get_drvdata(pdev);
	struct reviser_hw_ops *cb;

	cb = (struct reviser_hw_ops *) reviser_mgt_get_cb();

	cb->dmp_boundary = reviser_print_boundary;
	cb->dmp_ctx = reviser_print_context_ID;
	cb->dmp_rmp = reviser_print_remap_table;
	cb->dmp_default = reviser_print_default_iova;
	cb->dmp_exception = reviser_print_exception;

	rdv->plat.hw_ver = 0x150;
	rdv->plat.sw_ver = 0x200;
	return 0;
}
int reviser_v1_5_uninit(struct platform_device *pdev)
{
	return 0;
}
