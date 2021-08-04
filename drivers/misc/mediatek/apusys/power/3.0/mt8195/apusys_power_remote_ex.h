/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef _APUSYS_POWER_WRAPPER_H_
#define _APUSYS_POWER_WRAPPER_H_

#include "apusys_power_user.h"
#include "apusys_power_driver.h"

#define RECV_BUFFER_MAX_SIZE    (256) // bytes

// request send from AP to uP
enum request_id_AP {
	DVFS_STAT_UPDATE = 0,
	OPP_LIMIT_THERM,
	OPP_LIMIT_FIX_OPP,
	OPP_LIMIT_DVFS_DEBUG,
	CHANGE_LOG_LEVEL,
	STRESS_TEST,
};

enum request_level {
	LV_HIGH = 0,
	LV_MID,
	LV_LOW,
};

// request send from uP to AP
enum request_id_uP {
	CHANGE_DEV_CLKSRC = 0,
	CHANGE_DEV_CLOCK,
	CHANGE_SYS_VCORE,
	SYNC_STAT_UP_POWER,
	SYNC_STAT_DEV_POWER,
	DUMP_POWER_INFO,
};

/*
 * #########################################################
 * Power IPI Transaction Rule :
 * 1. cmd receiver should follow sender's cmd format.
 * 2. receiver reply to sender by power_ipi_cmd_reply.
 * 3. IPI cmd size can not larger than 256 bytes.
 * #########################################################
 */
// power cmd format (from AP to uP)
struct power_cmd_AP {
	uint32_t req_id:4,
		 reserved0:4,
		 reserved1:4,
		 reserved2:4,
		 reserved3:4,
		 reserved4:4,
		 reserved5:4,
		 need_handle_ack:4;
};

// ipi cmd format (from AP to uP)
struct power_ipi_cmd_AP {
	uint32_t cmd_sn;
	struct power_cmd_AP pwr_cmd;
	uint32_t data0;
	uint32_t data1;
};

// power cmd format (from uP to AP)
struct power_cmd_uP {
	uint32_t req_id:4,
		 dev_id:4,
		 target_opp:4,
		 reserved0:4,
		 reserved1:4,
		 reserved2:4,
		 reserved3:4,
		 need_handle_ack:4;
};

// ipi cmd format (from uP to AP)
struct power_ipi_cmd_uP {
	uint32_t cmd_sn;
	struct power_cmd_uP pwr_cmd;
	uint32_t data0;
	uint32_t data1;
};

// reply to remote that we are completed
struct power_ipi_cmd_reply {
	uint32_t cmd_sn;
	uint32_t data0;
	uint32_t data1;
	struct apusys_dvfs_opps opp_tbl;
};

int power_wrapper_init(struct apusys_core_info *info);
void power_wrapper_uninit(void);
int power_wrapper_send(struct power_cmd_AP *pcmd,
			uint32_t *data0, uint32_t *data1);
void debug_power_wrapper(uint8_t start);
void sync_stat_from_uP(void);
void change_log_level_remote(int level);

void update_fixed_opp_by_reg(struct apusys_power_device *apusys_power,
			uint32_t opp_limit_stat);
void check_curr_opp_by_reg(struct apusys_power_device *apusys_power,
			enum DVFS_USER specify_usr);
void update_thermal_opp_by_reg(enum DVFS_USER user, int therm_opp);
void power_notify_uP_opp_limit(enum request_id_AP req);
#endif // _APUSYS_POWER_WRAPPER_H_
