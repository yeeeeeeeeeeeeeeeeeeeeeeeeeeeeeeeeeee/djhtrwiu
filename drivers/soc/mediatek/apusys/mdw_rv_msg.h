/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#ifndef __MTK_APU_MDW_RV_MSG__
#define __MTK_APU_MDW_RV_MSG__

/* mdw queue cmd type */
enum {
	MDW_IPI_NONE,
	MDW_IPI_APU_CMD,
	MDW_IPI_HANDSHAKE,
	MDW_IPI_PARAM,
	MDW_IPI_USER,
	MDW_IPI_MAX = 0x20,
};

enum {
	MDW_IPI_HANDSHAKE_BASIC_INFO,
	MDW_IPI_HANDSHAKE_DEV_NUM,
	MDW_IPI_HANDSHAKE_TASK_NUM,
};

enum {
	MDW_IPI_MSG_STATUS_OK,
	MDW_IPI_MSG_STATUS_BUSY,
	MDW_IPI_MSG_STATUS_ERR,
	MDW_IPI_MSG_STATUS_TIMEOUT,
};

struct mdw_ipi_ucmd {
	u32 dev_type;
	u32 dev_idx;
	u64 iova;
	u32 size;
};

struct mdw_ipi_apu_cmd {
	u64 start_ts_ns; // cmd time
	u64 iova;
	u32 size;
};

struct mdw_ipi_handshake {
	u32 h_id;
	union {
		struct {
			u64 magic;
			u32 version;
			u64 dev_bmp;
		} basic;
		struct {
			u32 type;
			u32 num;
			u8 meta[MDW_DEV_META_SIZE];
		} dev;
		struct {
			u32 type;
			u32 norm_task_num;
			u32 deadline_task_num;
		} task;
	};
};

struct mdw_ipi_param {
	u32 uplog;
	u32 preempt_policy;
	u32 sched_policy;
};

struct mdw_ipi_msg {
	u64 sync_id;
	u32 id; //ipi id
	s32 ret;
	union {
		struct mdw_ipi_apu_cmd c;
		struct mdw_ipi_handshake h;
		struct mdw_ipi_param p;
		struct mdw_ipi_ucmd u;
	};
} __attribute__((__packed__));

struct mdw_ipi_msg_sync {
	struct mdw_ipi_msg msg;
	struct list_head ud_item;
	struct completion cmplt;
	void (*complete)(struct mdw_ipi_msg_sync *s_msg);
};

#endif
