/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */


#ifndef __APUSYS_REVISER_REMOTE_CMD_H__
#define __APUSYS_REVISER_REMOTE_CMD_H__

int reviser_remote_print_hw_boundary(void *drvinfo);
int reviser_remote_print_hw_ctx(void *drvinfo);
int reviser_remote_print_hw_rmp_table(void *drvinfo);
int reviser_remote_print_hw_default_iova(void *drvinfo);
int reviser_remote_print_hw_exception(void *drvinfo);

int reviser_remote_print_table_tcm(void *drvinfo);
int reviser_remote_print_table_ctx(void *drvinfo);
int reviser_remote_print_table_vlm(void *drvinfo, uint32_t ctx);

int reviser_remote_set_dbg_loglevel(void *drvinfo, uint32_t level);
int reviser_remote_get_dbg_loglevel(void *drvinfo, uint32_t *level);



#endif
