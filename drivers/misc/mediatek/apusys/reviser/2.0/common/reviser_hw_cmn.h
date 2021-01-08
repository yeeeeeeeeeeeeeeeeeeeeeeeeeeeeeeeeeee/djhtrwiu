/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */


#ifndef __APUSYS_REVISER_HW_CMN_H__
#define __APUSYS_REVISER_HW_CMN_H__
#include <linux/types.h>



struct reviser_hw_ops {

	void (*dmp_boundary)(void *drvinfo, void *s_file);
	void (*dmp_default)(void *drvinfo, void *s_file);
	void (*dmp_ctx)(void *drvinfo, void *s_file);
	void (*dmp_rmp)(void *drvinfo, void *s_file);
	void (*dmp_exception)(void *drvinfo, void *s_file);

};

#endif
