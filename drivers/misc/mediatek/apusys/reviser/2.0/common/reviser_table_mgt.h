/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */


#ifndef __APUSYS_REVISER_MEM_MGT_H__
#define __APUSYS_REVISER_MEM_MGT_H__
#include <linux/types.h>
#include <linux/bitmap.h>

/* contex id */
void reviser_table_print_ctx(void *drvinfo, void *s_file);

/* tcm */
void reviser_table_print_tcm(void *drvinfo, void *s_file);

/* vlm */
void reviser_table_print_vlm(void *drvinfo, uint32_t ctx, void *s_file);

#endif
