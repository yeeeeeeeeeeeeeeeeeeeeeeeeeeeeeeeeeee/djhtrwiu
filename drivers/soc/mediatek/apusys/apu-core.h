/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */
#ifndef APU_CORE_H
#define APU_CORE_H

struct apusys_core_info {
	struct dentry *dbg_root;
};

int apu_power_drv_init(struct apusys_core_info *info);
void apu_power_drv_exit(void);
int mdw_init(struct apusys_core_info *info);
void mdw_exit(void);
int apu_rproc_init(struct apusys_core_info *info);
void apu_rproc_exit(void);

/*
 * init function at other modulses
 * call init function in order at apu.ko init stage
 */
static int (*apusys_init_func[])(struct apusys_core_info *) = {
	apu_power_drv_init,
	mdw_init,
	apu_rproc_init,
};

/*
 * exit function at other modulses
 * call exit function in order at apu.ko exit stage
 */
static void (*apusys_exit_func[])(void) = {
	apu_rproc_exit,
	mdw_exit,
	apu_power_drv_exit,
};
#endif
