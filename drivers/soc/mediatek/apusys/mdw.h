/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __MTK_APU_MDW_H__
#define __MTK_APU_MDW_H__

#include <linux/miscdevice.h>
#include <linux/iopoll.h>
#include <linux/irqreturn.h>
#include <linux/dma-fence.h>
#include <linux/of_device.h>
#include <linux/dma-direction.h>
#include <linux/scatterlist.h>
#include <linux/hashtable.h>
#include <linux/types.h>
#include <linux/slab.h>
#include <linux/dma-fence.h>

#include "apu-core.h"
#include "apu-device.h"
#include "mdw_ioctl.h"

#define MDW_NAME "apusys"
#define MDW_DEV_MAX (APUSYS_DEVICE_MAX)
#define MDW_SUBCMD_MAX (63)
#define MDW_PRIORITY_MAX (32)
#define MDW_BOOST_MAX (100)
#define MDW_DEFAULT_ALIGN (16)
#define MDW_UAPI_VERSION (2)

#define MDW_ALIGN(x, align) (((x) + (align) - 1) & (~((align) - 1)))

enum mdw_info_type {
	MDW_INFO_KLOG,
	MDW_INFO_ULOG,
	MDW_INFO_PREEMPT_POLICY,
	MDW_INFO_SCHED_POLICY,

	MDW_INFO_NORMAL_TASK_DLA,
	MDW_INFO_NORMAL_TASK_DSP,
	MDW_INFO_NORMAL_TASK_DMA,

	MDW_INFO_MAX,
};

struct mdw_fpriv;
struct mdw_device;

enum mdw_mem_type {
	MDW_MEM_TYPE_NONE,
	MDW_MEM_TYPE_INTERNAL,
	MDW_MEM_TYPE_ALLOC,
	MDW_MEM_TYPE_IMPORT,
};

struct mdw_mem {
	/* in */
	unsigned int size;
	unsigned int align;
	u64 flags;
	struct mdw_fpriv *mpriv;
	bool need_handle;

	/* out */
	int handle;
	void *vaddr;
	u64 device_va;
	u32 dva_size;
	void *priv;

	/* control */
	enum mdw_mem_type type;
	struct list_head u_item;
	struct list_head m_item;
	struct kref map_ref;
	void (*release)(struct mdw_mem *m);
};

struct mdw_dinfo {
	u32 type;
	u32 num;
	u8 meta[MDW_DEV_META_SIZE];
};

struct mdw_device {
	struct rpmsg_device *rpdev;
	struct device *dev;
	struct miscdevice misc_dev;
	struct device *dma_dev;

	bool inited;
	atomic_t sw_inited;

	u64 vlm_start;
	u32 vlm_size;

	u32 uapi_ver;

	unsigned long dev_mask[BITS_TO_LONGS(MDW_DEV_MAX)];
	struct mdw_dinfo *dinfos[MDW_DEV_MAX];

	const struct mdw_dev_func *dev_funcs;
	void *dev_specific;
};

struct mdw_fpriv {
	struct mdw_device *mdev;

	struct list_head mems;
	struct list_head cmds;
	struct mutex mtx; /* protect mems */

	/* ref count for cmd/mem */
	struct kref ref;
	void (*get)(struct mdw_fpriv *mpriv);
	void (*put)(struct mdw_fpriv *mpriv);
};

struct mdw_exec_info {
	struct mdw_cmd_exec_info c;
	struct mdw_subcmd_exec_info sc;
};

struct mdw_subcmd_kinfo {
	struct mdw_subcmd_info *info; /* c->subcmds */
	struct mdw_subcmd_cmdbuf *cmdbufs; /* from usr */
	struct mdw_mem **ori_cbs; /* pointer to original cmdbuf */
	struct mdw_subcmd_exec_info *sc_einfo;
	u64 *kvaddrs; /* pointer to duplicated buf */
	u64 *daddrs; /* pointer to duplicated buf */
	void *priv; /* mdw_ap_sc */
};

struct mdw_fence {
	struct dma_fence base_fence;
	struct mdw_device *mdev;
	spinlock_t lock; /* used by dma_fence_init */
};

struct mdw_cmd {
	pid_t pid;
	pid_t tgid;
	u64 kid;
	u64 uid;
	u64 usr_id;
	u32 priority;
	u32 hardlimit;
	u32 softlimit;
	u32 power_save;
	u32 power_plcy;
	u32 power_dtime;
	u32 app_type;
	u32 num_subcmds;
	struct mdw_subcmd_info *subcmds; /* from usr */
	struct mdw_subcmd_kinfo *ksubcmds;
	u32 num_cmdbufs;
	u32 size_cmdbufs;
	struct mdw_mem *cmdbufs;
	struct mdw_mem *exec_infos;
	struct mdw_exec_info *einfos;
	u8 *adj_matrix;

	struct list_head u_item;

	struct timespec64 start_ts;
	struct timespec64 end_ts;

	struct mdw_fpriv *mpriv;
	int (*complete)(struct mdw_cmd *c, int ret);

	struct mdw_fence *fence;
	struct work_struct t_wk;
	struct dma_fence *wait_fence;
};

struct mdw_dev_func {
	int (*late_init)(struct mdw_device *mdev);
	void (*late_deinit)(struct mdw_device *mdev);
	int (*sw_init)(struct mdw_device *mdev);
	void (*sw_deinit)(struct mdw_device *mdev);

	int (*run_cmd)(struct mdw_fpriv *mpriv, struct mdw_cmd *c);
	int (*set_power)(struct mdw_device *mdev, u32 type, u32 idx, u32 boost);
	int (*ucmd)(struct mdw_device *mdev, u32 type, void *vaddr, u32 size);
	int (*set_param)(struct mdw_device *mdev, enum mdw_info_type type,
			 u32 val);
	u32 (*get_info)(struct mdw_device *mdev, enum mdw_info_type type);
};

void mdw_rv_set_func(struct mdw_device *mdev);

long mdw_ioctl(struct file *filep, unsigned int cmd, unsigned long arg);
int mdw_mem_ioctl(struct mdw_fpriv *mpriv, void *data);
int mdw_cmd_ioctl(struct mdw_fpriv *mpriv, void *data);

void mdw_mem_mpriv_release(struct mdw_fpriv *mpriv);

struct mdw_mem *mdw_mem_get(int handle);
struct mdw_mem *mdw_mem_alloc(struct mdw_fpriv *mpriv, u32 size, u32 align,
			      u64 flags, enum mdw_mem_type type);
int mdw_mem_map(struct mdw_mem *m);
int mdw_mem_unmap(struct mdw_mem *m);
int mdw_mem_flush(struct mdw_mem *m);
int mdw_mem_invalidate(struct mdw_mem *m);

#ifdef CONFIG_DEBUG_FS
int mdw_sysfs_init(struct mdw_device *mdev);
void mdw_sysfs_deinit(struct mdw_device *mdev);
#endif

int mdw_dev_init(struct mdw_device *mdev);
void mdw_dev_deinit(struct mdw_device *mdev);

#endif
