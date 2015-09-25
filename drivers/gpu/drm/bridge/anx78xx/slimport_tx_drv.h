/*
 * Copyright(c) 2015, Analogix Semiconductor. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */

#ifndef __SLIMPORT_TX_DRV_H
#define __SLIMPORT_TX_DRV_H

#include <linux/hdmi.h>

#include "anx78xx.h"
#include "slimport_tx_reg.h"

#define FW_VERSION	0x23

enum sp_tx_power_block {
	SP_TX_PWR_REG = SP_REGISTER_PD,
	SP_TX_PWR_HDCP = SP_HDCP_PD,
	SP_TX_PWR_AUDIO = SP_AUDIO_PD,
	SP_TX_PWR_VIDEO = SP_VIDEO_PD,
	SP_TX_PWR_LINK = SP_LINK_PD,
	SP_TX_PWR_TOTAL = SP_TOTAL_PD,
	SP_TX_PWR_NUMS
};

enum hdcp_status {
	HDCP_CAPABLE_CHECK,
	HDCP_WAITING_VID_STB,
	HDCP_HW_ENABLE,
	HDCP_WAITING_FINISH,
	HDCP_FINISH,
	HDCP_FAILED,
	HDCP_NOT_SUPPORTED,
};

enum repeater_status {
	HDCP_DONE,
	HDCP_DOING,
	HDCP_ERROR,
};

enum sp_ssc_dep {
	SSC_DEP_DISABLE = 0x0,
	SSC_DEP_500PPM,
	SSC_DEP_1000PPM,
	SSC_DEP_1500PPM,
	SSC_DEP_2000PPM,
	SSC_DEP_2500PPM,
	SSC_DEP_3000PPM,
	SSC_DEP_3500PPM,
	SSC_DEP_4000PPM,
	SSC_DEP_4500PPM,
	SSC_DEP_5000PPM,
	SSC_DEP_5500PPM,
	SSC_DEP_6000PPM
};

void sp_main_process(struct anx78xx *anx78xx);
int sp_system_init(struct anx78xx *anx78xx);
void sp_variable_init(struct anx78xx *anx78xx);
u8 sp_get_link_bandwidth_from_edid(struct anx78xx *anx78xx);

#endif
