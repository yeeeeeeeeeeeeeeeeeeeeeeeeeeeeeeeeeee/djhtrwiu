/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */


#ifndef __APUSYS_REVISER_HW_MGT_H__
#define __APUSYS_REVISER_HW_MGT_H__
#include <linux/types.h>

void *reviser_mgt_get_cb(void);

void reviser_mgt_dmp_boundary(void *drvinfo, void *s_file);
void reviser_mgt_dmp_ctx(void *drvinfo, void *s_file);
void reviser_mgt_dmp_rmp(void *drvinfo, void *s_file);
void reviser_mgt_dmp_default(void *drvinfo, void *s_file);
void reviser_mgt_dmp_exception(void *drvinfo, void *s_file);

#endif
