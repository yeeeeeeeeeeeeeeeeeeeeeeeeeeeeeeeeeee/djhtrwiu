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
int apusys_post_init(void);
void apusys_post_exit(void);
int power_wrapper_init(struct apusys_core_info *apu_core_info);
void power_wrapper_uninit(void);
int mdw_init(struct apusys_core_info *info);
void mdw_exit(void);
int dma_buf_init(struct apusys_core_info *info);
void dma_buf_exit(void);
int reviser_remote_init(struct apusys_core_info *info);
void reviser_remote_exit(void);
int mdla_init(struct apusys_core_info *info);
void mdla_exit(void);

/*
 * init function at other modulses
 * call init function in order at apusys.ko init stage
 */
static int (*apusys_post_init_func[])(struct apusys_core_info *) = {
	power_wrapper_init,
	dma_buf_init,
	mdw_init,
	reviser_remote_init,
	mdla_init,
};

/*
 * exit function at other modulses
 * call exit function in order at apusys.ko exit stage
 */
static void (*apusys_post_exit_func[])(void) = {
	mdla_exit,
	reviser_remote_exit,
	mdw_exit,
	dma_buf_exit,
	power_wrapper_uninit,
};

#endif
