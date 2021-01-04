/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#ifndef __VPU_DUMP_H__
#define __VPU_DUMP_H__

#include "vpu_cfg.h"
#include "vpu_ioctl.h"
#include "vpu_algo.h"
#include "vpu_cmd.h"

#define vpu_cmd_lock_all
#define vpu_cmd_unlock_all

struct vpu_device;

struct vpu_dmp {
	// general info
	int read_cnt; // counter of AEE reads the dump from debugfs.
	struct vpu_request req;

	// registers
	uint32_t r_info[VPU_DMP_REG_CNT_INFO];
	uint32_t r_dbg[VPU_DMP_REG_CNT_DBG];
	uint32_t r_mbox[VPU_DMP_REG_CNT_MBOX];
	uint32_t r_CG_CON;
	uint32_t r_SW_RST;
	uint32_t r_DONE_ST;
	uint32_t r_CTRL;

	// command
	struct vpu_cmd_ctl c_ctl[VPU_MAX_PRIORITY];
	struct __vpu_algo c_alg[VPU_MAX_PRIORITY];

	// memory
	uint8_t m_reset[VPU_DMP_RESET_SZ];
	uint8_t m_main[VPU_DMP_MAIN_SZ];
	uint8_t m_kernel[VPU_DMP_KERNEL_SZ];
	uint8_t m_iram[VPU_DMP_IRAM_SZ];
	uint8_t m_work[VPU_DMP_WORK_SZ];
	uint8_t m_reg[VPU_DMP_REG_SZ];
	uint8_t m_imem[VPU_DMP_IMEM_SZ];
	uint8_t m_dmem[VPU_DMP_DMEM_SZ];
	uint8_t m_pl_algo[VPU_MAX_PRIORITY][VPU_DMP_PRELOAD_SZ];
	uint8_t m_pl_iram[VPU_MAX_PRIORITY][VPU_DMP_IRAM_SZ];
};
#endif

