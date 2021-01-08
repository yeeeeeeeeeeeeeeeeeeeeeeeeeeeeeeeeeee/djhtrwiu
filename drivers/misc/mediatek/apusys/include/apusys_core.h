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
int mem_alloc_init(struct apusys_core_info *info);
void mem_alloc_exit(void);
int reviser_remote_init(struct apusys_core_info *info);
void reviser_remote_exit(void);

/*
 * init function at other modulses
 * call init function in order at apusys.ko init stage
 */
static int (*apusys_post_init_func[])(struct apusys_core_info *) = {
	power_wrapper_init,
	mem_alloc_init,
	mdw_init,
	reviser_remote_init,
};

/*
 * exit function at other modulses
 * call exit function in order at apusys.ko exit stage
 */

static void (*apusys_post_exit_func[])(void) = {
	reviser_remote_exit,
	mdw_exit,
	mem_alloc_exit,
	power_wrapper_uninit,
};

#endif
