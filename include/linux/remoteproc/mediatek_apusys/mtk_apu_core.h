/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */
#ifndef __APUSYS_CORE_H__
#define __APUSYS_CORE_H__
struct apusys_core_info {
	struct dentry *dbg_root;
};
/* declare init/exit func at other module */
int apu_power_drv_init(struct apusys_core_info *info);
void apu_power_drv_exit(void);
int hw_logger_init(struct apusys_core_info *info);
void hw_logger_exit(void);
int apu_rproc_init(struct apusys_core_info *info);
void apu_rproc_exit(void);
int apu_power_top_on(void);
void apu_power_top_off(void);

/*
 * init function at other modulses
 * call init function in order at apusys.ko init stage
 */
static int (*apusys_init_func[])(struct apusys_core_info *) = {
	hw_logger_init,
	apu_power_drv_init,
	apu_rproc_init,
};

/*
 * exit function at other modulses
 * call exit function in order at apusys.ko exit stage
 */
static void (*apusys_exit_func[])(void) = {
	apu_rproc_exit,
	apu_power_drv_exit,
	hw_logger_exit,
};
#endif
