/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __MTK_APU_IOCTL_H__
#define __MTK_APU_IOCTL_H__

#include <linux/ioctl.h>
#include <linux/types.h>

#define APUSYS_MAGICNO 'A'

enum mdw_hs_ioctl_op {
	MDW_HS_IOCTL_OP_BASIC,
	MDW_HS_IOCTL_OP_DEV,
};

struct mdw_hs_in {
	enum mdw_hs_ioctl_op op;
	u64 flags;
	union {
		struct {
			u32 type;
		} dev;
	};
};

#define MDW_DEV_META_SIZE (32)

struct mdw_hs_out {
	union {
		struct {
			u64 version;
			u64 dev_bitmask;
			u64 flags;
			u32 meta_size;
			u64 vlm_start;
			u32 vlm_size;
		} basic;

		struct {
			u32 type;
			u32 num;
			char meta[MDW_DEV_META_SIZE];
		} dev;
	};
};

union mdw_hs_args {
	struct mdw_hs_in in;
	struct mdw_hs_out out;
};

#define APU_MDW_IOCTL_HANDSHAKE \
	_IOWR(APUSYS_MAGICNO, 32, union mdw_hs_args)

enum mdw_mem_ioctl_op {
	MDW_MEM_IOCTL_ALLOC,
	MDW_MEM_IOCTL_FREE,
	MDW_MEM_IOCTL_MAP,
	MDW_MEM_IOCTL_UNMAP,
	MDW_MEM_IOCTL_FLUSH,
	MDW_MEM_IOCTL_INVALIDATE,
};

enum MDW_MEM_IOCTL_ALLOC_BITMASK {
	MDW_MEM_IOCTL_ALLOC_CACHEABLE,
	MDW_MEM_IOCTL_ALLOC_32BIT,
	MDW_MEM_IOCTL_ALLOC_HIGHADDR,
};

struct mdw_mem_in {
	enum mdw_mem_ioctl_op op;
	u64 flags;
	union {
		/* alloc */
		struct {
			u32 size;
			u32 align;
			u64 flags; /* enum MDW_MEM_IOCTL_ALLOC_BITMASK */
		} alloc;
		struct {
			u64 handle;
		} free;

		/* map */
		struct {
			u64 handle;
			u32 size;
		} map;
		struct {
			u64 handle;
		} unmap;

		/* cache operation */
		struct {
			u64 handle;
		} flush;
		struct {
			u64 handle;
		} invalidate;
	};
};

struct mdw_mem_out {
	union {
		struct {
			u64 handle;
		} alloc;
		struct {
			u64 device_va;
		} map;
		struct {
			u64 device_va;
			u32 size;
		} import;
	};
};

union mdw_mem_args {
	struct mdw_mem_in in;
	struct mdw_mem_out out;
};

#define APU_MDW_IOCTL_MEM \
	_IOWR(APUSYS_MAGICNO, 33, union mdw_mem_args)

enum mdw_cmd_ioctl_op {
	MDW_CMD_IOCTL_RUN,
};

enum {
	/* cmdbuf copy in before execution and copy out after exection */
	MDW_CB_BIDIRECTIONAL,
	/* cmdbuf copy in before execution */
	MDW_CB_IN,
	/* cmdbuf copy out after execution */
	MDW_CB_OUT,
};

struct mdw_subcmd_exec_info {
	u32 driver_time;
	u32 ip_time;
	u32 ip_start_ts;
	u32 ip_end_ts;
	u32 bw;
	u32 boost;
	u32 tcm_usage;
	s32 ret;
};

struct mdw_cmd_exec_info {
	u64 sc_rets;
	s64 ret;
	u64 total_us;
	u64 reserved;
};

struct mdw_subcmd_cmdbuf {
	u64 handle;
	u32 size;
	u32 align;
	u32 direction;
};

struct mdw_subcmd_info {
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
	u32 pack_id;
	u32 driver_time;
	u32 ip_time;
	u32 bw;

	u32 num_cmdbufs;
	u64 cmdbufs;
};

struct mdw_cmd_in {
	enum mdw_cmd_ioctl_op op;
	union {
		struct {
			u64 usr_id;
			u64 uid;
			u32 priority;
			u32 hardlimit;
			u32 softlimit;
			u32 power_save;
			u32 power_plcy;
			u32 power_dtime;
			u32 app_type;
			u32 flags;
			u32 num_subcmds;
			u64 subcmd_infos;
			u64 adj_matrix;
			u64 fence;
			u64 exec_infos;
		} exec;
	};
};

struct mdw_cmd_out {
	union {
		struct {
			u64 id;
			u64 fence;
		} exec;
	};
};

union mdw_cmd_args {
	struct mdw_cmd_in in;
	struct mdw_cmd_out out;
};

#define APU_MDW_IOCTL_CMD \
	_IOWR(APUSYS_MAGICNO, 34, union mdw_cmd_args)

enum mdw_util_ioctl_op {
	MDW_UTIL_IOCTL_SETPOWER,
	MDW_UTIL_IOCTL_UCMD,
};

struct mdw_util_in {
	enum mdw_util_ioctl_op op;
	union {
		struct {
			u32 dev_type;
			u32 core_idx;
			u32 boost;
			u64 reserve;
		} power;
		struct {
			u32 dev_type;
			u32 size;
			u64 handle;
		} ucmd;
	};
};

union mdw_util_args {
	struct mdw_util_in in;
};

#define APU_MDW_IOCTL_UTIL \
	_IOWR(APUSYS_MAGICNO, 35, union mdw_util_args)

#endif
