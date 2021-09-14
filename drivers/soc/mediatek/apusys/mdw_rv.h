/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#ifndef __MTK_APU_MDW_RV_H__
#define __MTK_APU_MDW_RV_H__

#include "mdw.h"
#include "mdw_rv_msg.h"

struct mdw_rv_dev {
	struct rpmsg_device *rpdev;
	struct rpmsg_endpoint *ept;
	struct mdw_device *mdev;

	struct mdw_ipi_param param;

	struct list_head s_list; /* for sync msg */
	struct mutex msg_mtx;
	struct mutex mtx; /* protect send cmd */

	struct work_struct init_wk;

	/* rv information */
	u32 rv_version;
	unsigned long dev_mask[BITS_TO_LONGS(MDW_DEV_MAX)];
	u8 dev_num[MDW_DEV_MAX];
	u8 meta_data[MDW_DEV_MAX][MDW_DEV_META_SIZE];
};

struct mdw_rv_cmd {
	struct mdw_cmd *c;
	struct mdw_mem *cb;
	struct list_head u_item; /* to usr list */
	struct mdw_ipi_msg_sync s_msg; /* for ipi */
	u64 start_ts_ns; /* create time at ap */
};

struct mdw_rv_msg_cmd {
	/* ids */
	u64 session_id;
	u64 cmd_id;
	/* exec infos */
	u64 exec_infos;
	u32 exec_size;
	/* params */
	u32 priority;
	u32 hardlimit;
	u32 softlimit;
	u32 power_save;
	u32 power_plcy;
	u32 power_dtime;
	u32 app_type;
	u32 num_subcmds;
	u32 subcmds_offset;
	u32 num_cmdbufs;
	u32 cmdbuf_infos_offset;
	u32 adj_matrix_offset;
} __attribute__((__packed__));

struct mdw_rv_msg_sc {
	/* params */
	u32 type;
	u32 suggest_time;
	u32 vlm_usage;
	u32 vlm_ctx_id;
	u32 vlm_force;
	u32 boost;
	u32 turbo_boost;
	u32 min_boost;
	u32 max_boost;
	u32 hse_en;
	u32 driver_time;
	u32 ip_time;
	u32 bw;
	u32 pack_id;
	/* cmdbufs info */
	u32 cmdbuf_start_idx;
	u32 num_cmdbufs;
} __attribute__((__packed__));

struct mdw_rv_msg_cb {
	u64 device_va;
	u32 size;
} __attribute__((__packed__));

int mdw_rv_dev_init(struct mdw_device *mdev);
void mdw_rv_dev_deinit(struct mdw_device *mdev);
int mdw_rv_dev_run_cmd(struct mdw_fpriv *mpriv, struct mdw_cmd *c);
int mdw_rv_dev_set_param(struct mdw_rv_dev *mrdev, u32 idx, u32 val);
u32 mdw_rv_dev_get_param(struct mdw_rv_dev *mrdev, u32 idx);

struct mdw_rv_cmd *mdw_rv_cmd_create(struct mdw_fpriv *mpriv,
				     struct mdw_cmd *c);
int mdw_rv_cmd_delete(struct mdw_rv_cmd *rc);
void mdw_rv_cmd_done(struct mdw_rv_cmd *rc, int ret);

#endif
