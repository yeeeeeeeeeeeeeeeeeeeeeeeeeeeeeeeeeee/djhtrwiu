/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */


#ifndef __APUSYS_REVISER_EXPORT_H__
#define __APUSYS_REVISER_EXPORT_H__
#include <linux/types.h>

extern struct reviser_dev_info *g_rdv;

int reviser_get_resource_vlm(uint32_t *addr, uint32_t *size);
#endif
