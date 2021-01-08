// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/types.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include "reviser_cmn.h"
#include "reviser_hw_cmn.h"
#include "reviser_hw_mgt.h"

struct reviser_hw_mgr {

	struct reviser_hw_ops hops;
};

static struct reviser_hw_mgr g_rvr_hw_mgr;

void *reviser_mgt_get_cb(void)
{
	return (void *) &g_rvr_hw_mgr.hops;
}

void reviser_mgt_dmp_boundary(void *drvinfo, void *s_file)
{
	g_rvr_hw_mgr.hops.dmp_boundary(drvinfo, s_file);
}
void reviser_mgt_dmp_ctx(void *drvinfo, void *s_file)
{
	g_rvr_hw_mgr.hops.dmp_ctx(drvinfo, s_file);
}
void reviser_mgt_dmp_rmp(void *drvinfo, void *s_file)
{
	g_rvr_hw_mgr.hops.dmp_rmp(drvinfo, s_file);
}
void reviser_mgt_dmp_default(void *drvinfo, void *s_file)
{
	g_rvr_hw_mgr.hops.dmp_default(drvinfo, s_file);
}
void reviser_mgt_dmp_exception(void *drvinfo, void *s_file)
{
	g_rvr_hw_mgr.hops.dmp_exception(drvinfo, s_file);
}

