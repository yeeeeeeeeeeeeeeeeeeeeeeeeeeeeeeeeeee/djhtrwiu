// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/err.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/mutex.h>
#include <linux/workqueue.h>
#include <linux/io.h>

#include "apusys_log.h"
#include "apusys_power.h"
#include "apusys_power_driver.h"
#include "apusys_power_debug.h"
#include "apusys_power_remote_ex.h"
#include "apusys_power_internal.h"
#include "apusys_power_api.h"
#include "apusys_power.h"
#include "apusys_power_user.h"
#include "apusys_power_reg.h"
#include "apusys_dvfs_table.h"
#include "apusys_core.h"

#include <apu_ctrl_rpmsg.h>

#define LOCAL_DEBUG		(1)
#define WAIT_REMOTE_TIMEOUT	(200 * 1000) // 200 ms
#define RETRY_TIMES     (10)

static void d_work_power_res_ctl_func(struct work_struct *work);
static DECLARE_WORK(d_work_power_res_ctl, d_work_power_res_ctl_func);
static struct mutex power_ipi_mtx;
static struct power_ipi_cmd_uP ipi_cmd_recv; // receive remote cmd
static struct power_ipi_cmd_reply ipi_cmd_compl_reply; // remote reply msg
static int wrapper_initialized;

static void d_work_power_res_ctl_func(struct work_struct *work)
{
	int ret = 0;
	struct power_ipi_cmd_reply reply_data;
	struct power_ipi_cmd_uP *received_data = NULL;
	static uint32_t prev_cmd_sn = 0x0;
	uint32_t cmd_sn;
	struct power_cmd_uP pwr_cmd;
	uint32_t data0;
	uint32_t data1;

	struct apu_power_info power_info = {0};

	received_data = &ipi_cmd_recv;
	cmd_sn = received_data->cmd_sn;
	pwr_cmd = received_data->pwr_cmd;
	data0 = received_data->data0;
	data1 = received_data->data1;

	LOG_DBG("%s sn:0x%08x, prev_sn:0x%08x\n",
			__func__, cmd_sn, prev_cmd_sn);

	if (cmd_sn != prev_cmd_sn) {
		LOG_INF(
		"%s begin sn:0x%08x, cmd:0x%08x, d0:0x%08x, d1:0x%08x\n",
				__func__, cmd_sn, pwr_cmd, data0, data1);
		prev_cmd_sn = cmd_sn;

	} else {
		LOG_ERR(
		"%s bypass the same sn:0x%08x, cmd:0x%08x, d0:0x%08x, d1:0x%08x\n",
				__func__, cmd_sn, pwr_cmd, data0, data1);
		return;
	}

	switch (pwr_cmd.req_id) {
	case CHANGE_DEV_CLKSRC:
		/*
		 * received_data.data0 : user
		 * received_data.data1 : on
		 */
		if (data1 == 1)
			ret = enable_apu_device_clksrc(data0);
		else
			disable_apu_device_clksrc(data0);
		LOG_DBG(
		"%s op CHANGE_DEV_CLKSRC user:%d, on:%d (cmd_sn:0x%08x)\n",
							__func__,
							data0,
							data1,
							cmd_sn);
		break;
	case CHANGE_DEV_CLOCK:	
		/*
		 * received_data.data0 : target_freq
		 * received_data.data1 : volt_domain
		 */
		ret = set_apu_clock_freq(data0, data1);
		LOG_DBG(
		"%s op CHANGE_DEV_CLOCK target_freq:%d, v_domain:%d (cmd_sn:0x%08x)\n",
							__func__,
							data0,
							data1,
							cmd_sn);
		break;
	case CHANGE_SYS_VCORE:
	/* mt8195 does not use it. */
	#if 0
		/*
		 * received_data.data0 : user
		 * received_data.data1 : vcore_opp
		 */
		ret = config_buck_volt(g_apu_pwr_dev, VCORE_BUCK, data1);
		LOG_DBG("%s op CHANGE_SYS_VCORE opp:%d (cmd_sn:0x%08x)\n",
				__func__, data1, cmd_sn);
	#endif
		break;

	case SYNC_STAT_UP_POWER:
		LOG_WRN("%s do not use this deprecated cmd anymore !\n",
								__func__);
		break;
	case SYNC_STAT_DEV_POWER:
// using power task to polling rpc status instead of sync up by IPI.
#if 0
		/*
		 * received_data.data0 : user
		 * received_data.data1 : on
		 */
		apusys_opps.is_power_on[data0] = data1;
#if APUSYS_DEVFREQ_COOLING
		if (data1)
			start_monitor_devfreq_cooling(data0);
		else
			stop_monitor_devfreq_cooling(data0);
#endif
		LOG_DBG("%s op SYNC_STAT_DEV_POWER user:%d, on:%d\n",
							__func__,
							data0,
							data1);
#endif
		break;
	case DUMP_POWER_INFO:
		/*
		 * received_data.data0 : sync_id
		 */
		power_info.id = data0;
		power_info.force_print = 1;
		power_info.type = 1;
		get_current_power_info(g_apu_pwr_dev, &power_info);
		LOG_DBG("%s op DUMP_POWER_INFO sync_id:%d (cmd_sn:0x%08x)\n",
				__func__, data0, cmd_sn);
		break;
	default:
		LOG_ERR("%s op invalid request id:%d (cmd_sn:0x%08x)\n",
				pwr_cmd.req_id,
				cmd_sn);
	}

	// prepare reply data to remote
	memset(&reply_data, 0, sizeof(struct power_ipi_cmd_reply));
	reply_data.cmd_sn = cmd_sn;
	// FIXME: send ret variable to remote for result feedback
	reply_data.data0 = 0xaabb;
	reply_data.data1 = 0xccdd;

	LOG_INF("%s end sn:0x%08x d0:0x%08x d1:0x%08x, size:%d\n", __func__,
			reply_data.cmd_sn, reply_data.data0, reply_data.data1,
			sizeof(reply_data));

	// send reply data to remote (no blocking)
	ret |= apu_ctrl_send_msg(PWR_RECV_CMD_COMPL_ID, &reply_data,
				 sizeof(reply_data), 0);

}

static int power_ipi_recv_handler(unsigned int id, void *prdata, void *data,
		unsigned int len)
{
	if (data == NULL) {
		LOG_ERR("%s get null data\n", __func__);
		return -1;
	}

	if (len != sizeof(struct power_ipi_cmd_uP)) {
		LOG_ERR("%s get incorrect data length: %d\n", __func__, len);
		return -1;
	}

	// power ctl func may sleep so we have to call it in user context
	queue_work(apusys_power_wq, &d_work_power_res_ctl);

	return 0;
}

#if LOCAL_DEBUG
static void dump_apusys_dvfs_opps_st_size(void)
{
	struct apusys_dvfs_opps opp_st;

	LOG_INF("%s sizeof(opp_st.opps) = %u\n",
			__func__, sizeof(opp_st.opps));
	LOG_INF("%s sizeof(opp_st.user_path_volt) = %u\n",
			__func__, sizeof(opp_st.user_path_volt));
	LOG_INF("%s sizeof(opp_st.next_buck_volt) = %u\n",
			__func__, sizeof(opp_st.next_buck_volt));
	LOG_INF("%s sizeof(opp_st.cur_buck_volt) = %u\n",
			__func__, sizeof(opp_st.cur_buck_volt));
	LOG_INF("%s sizeof(opp_st.next_opp_index) = %u\n",
			__func__, sizeof(opp_st.next_opp_index));
	LOG_INF("%s sizeof(opp_st.cur_opp_index) = %u\n",
			__func__, sizeof(opp_st.cur_opp_index));
	LOG_INF("%s sizeof(opp_st.power_lock_max_opp) = %u\n",
			__func__, sizeof(opp_st.power_lock_max_opp));
	LOG_INF("%s sizeof(opp_st.power_lock_min_opp) = %u\n",
			__func__, sizeof(opp_st.power_lock_min_opp));
	LOG_INF("%s sizeof(opp_st.thermal_opp) = %u\n",
			__func__, sizeof(opp_st.thermal_opp));
	LOG_INF("%s sizeof(opp_st.user_opp_index) = %u\n",
			__func__, sizeof(opp_st.user_opp_index));
	LOG_INF("%s sizeof(opp_st.driver_opp_index) = %u\n",
			__func__, sizeof(opp_st.driver_opp_index));
	LOG_INF("%s sizeof(opp_st.is_power_on) = %u\n",
			__func__, sizeof(opp_st.is_power_on));
	LOG_INF("%s sizeof(opp_st.power_bit_mask) = %u\n",
			__func__, sizeof(opp_st.power_bit_mask));
	LOG_INF("%s sizeof(opp_st.id) = %u\n",
			__func__, sizeof(opp_st.id));
	LOG_INF("%s sizeof(opp_st.vsram_volatge) = %u\n",
			__func__, sizeof(opp_st.vsram_volatge));
	LOG_INF("%s sizeof(opp_st.qos_apu_vcore) = %u\n",
			__func__, sizeof(opp_st.qos_apu_vcore));
	LOG_INF("%s sizeof(opp_st.driver_apu_vcore) = %u\n",
			__func__, sizeof(opp_st.driver_apu_vcore));
	LOG_INF("%s sizeof(opp_st) = %u\n", __func__, sizeof(opp_st));
}
#endif

#if LOCAL_DEBUG
static void dump_apusys_dvfs_opps_st(void)
{
	LOG_INF("%s apusys_opps.user_path_volt = %u\n",
			__func__, apusys_opps.user_path_volt[0][0]);
	LOG_INF("%s apusys_opps.next_buck_volt = %u\n",
			__func__, apusys_opps.next_buck_volt[0]);
	LOG_INF("%s apusys_opps.cur_buck_volt = %u\n",
			__func__, apusys_opps.cur_buck_volt[0]);
	LOG_INF("%s apusys_opps.next_opp_index = %u\n",
			__func__, apusys_opps.next_opp_index[0]);
	LOG_INF("%s apusys_opps.cur_opp_index = %u\n",
			__func__, apusys_opps.cur_opp_index[0]);
	LOG_INF("%s apusys_opps.power_lock_max_opp = %u\n",
			__func__, apusys_opps.power_lock_max_opp[0]);
	LOG_INF("%s apusys_opps.power_lock_min_opp = %u\n",
			__func__, apusys_opps.power_lock_min_opp[0]);
	LOG_INF("%s apusys_opps.thermal_opp = %u\n",
			__func__, apusys_opps.thermal_opp[0]);
	LOG_INF("%s apusys_opps.user_opp_index = %u\n",
			__func__, apusys_opps.user_opp_index[0]);
	LOG_INF("%s apusys_opps.driver_opp_index = %u\n",
			__func__, apusys_opps.driver_opp_index[0]);
	LOG_INF("%s apusys_opps.is_power_on = %u\n",
			__func__, apusys_opps.is_power_on[0]);
	LOG_INF("%s apusys_opps.power_bit_mask = %u\n",
			__func__, apusys_opps.power_bit_mask);
	LOG_INF("%s apusys_opps.id = %u\n",
			__func__, apusys_opps.id);
	LOG_INF("%s apusys_opps.vsram_volatge = %u\n",
			__func__, apusys_opps.vsram_volatge);
	LOG_INF("%s apusys_opps.qos_apu_vcore = %u\n",
			__func__, apusys_opps.qos_apu_vcore);
	LOG_INF("%s apusys_opps.driver_apu_vcore = %u\n",
			__func__, apusys_opps.driver_apu_vcore);
}
#endif

static void update_opp_table(struct apusys_dvfs_opps *opp_tbl_ptr)
{
	uint32_t table_size = sizeof(struct apusys_dvfs_opps);
	struct apusys_dvfs_steps (*opps_tbl_addr)[APUSYS_BUCK_DOMAIN_NUM] = 0x0;

	// backup address of opp table
	opps_tbl_addr = apusys_opps.opps;

	// TODO: may need to implement a global opp table lock to protect table
	// copy dvfs_opps from shmem (we want to update all data but opp table)
	memset(&apusys_opps, 0, table_size);
	memcpy(&apusys_opps, (struct apusys_dvfs_opps *)opp_tbl_ptr,
							table_size);

	// restore opp table
	apusys_opps.opps = opps_tbl_addr;

	LOG_DBG("%s sync apusys_opps with remote side, table size : %u\n",
							__func__, table_size);
}

int power_wrapper_send(struct power_cmd_AP *pcmd,
				uint32_t *data0, uint32_t *data1)
{
	struct power_ipi_cmd_AP ipi_cmd_send;
	struct timespec64 ts64;
	int ret = 0;
	int retry = 0;

	if (!wrapper_initialized) {
		LOG_ERR("%s power_wrapper_init:%d\n",
				__func__, wrapper_initialized);
		return -1;
	}

	if (pcmd->need_handle_ack != 1)
		pcmd->need_handle_ack = 0;

	memset(&ipi_cmd_send, 0, sizeof(struct power_ipi_cmd_AP));
	ktime_get_real_ts64(&ts64);
	ipi_cmd_send.cmd_sn = ((ts64.tv_sec & 0xFFF) * 1000000 + (ts64.tv_nsec/NSEC_PER_USEC));
	ipi_cmd_send.cmd_sn &= 0xFFFFFFFF;
	ipi_cmd_send.pwr_cmd = *pcmd;
#if LOCAL_DEBUG
	LOG_DBG("%s ipi_cmd_send.cmd_sn = %u\n", __func__, ipi_cmd_send.cmd_sn);
#endif
	// transport normal raw data
	ipi_cmd_send.data0 = *data0;
	ipi_cmd_send.data1 = *data1;

	LOG_DBG("%s waiting mtx lock for cmd %d, size=%d...\n",
					__func__, pcmd->req_id, sizeof(ipi_cmd_send));
	mutex_lock(&power_ipi_mtx);

	do {
		// block waiting
		ret = apu_ctrl_send_msg(PWR_SEND_CMD_COMPL_ID, &ipi_cmd_send,
				sizeof(ipi_cmd_send), 1000);

		// received uP reply
		LOG_DBG(
		"%s receive uP reply ret:%d sn:%u retry:%d\n",
				__func__, ret,
				ipi_cmd_compl_reply.cmd_sn,
				retry);

		if (++retry >= RETRY_TIMES)
			break;

		if (ret || ipi_cmd_send.cmd_sn != ipi_cmd_compl_reply.cmd_sn)
			udelay(100);

	} while (ret || ipi_cmd_send.cmd_sn != ipi_cmd_compl_reply.cmd_sn);

	if (pcmd->req_id == DVFS_STAT_UPDATE && !ret)
		update_opp_table(&ipi_cmd_compl_reply.opp_tbl);

	mutex_unlock(&power_ipi_mtx);

	// call uninit in remove time
	// power_wrapper_uninit();
	return ret;
}

// workaround : call this func from middleware probe func
int power_wrapper_init(struct apusys_core_info *apu_core_info)
{
	LOG_DBG("%s +\n", __func__);

	mutex_init(&power_ipi_mtx);

	// register for receive remote reply for our compl send
	apu_ctrl_register_channel(PWR_SEND_CMD_COMPL_ID, NULL, NULL,
				  &ipi_cmd_compl_reply, RECV_BUFFER_MAX_SIZE);

	// register for receive data which send from remote
	apu_ctrl_register_channel(PWR_RECV_CMD_COMPL_ID,
				  (ctrl_msg_handler)power_ipi_recv_handler,
				  NULL, &ipi_cmd_recv, RECV_BUFFER_MAX_SIZE);

#if LOCAL_DEBUG
	dump_apusys_dvfs_opps_st_size();
#endif
	wrapper_initialized = 1;

	LOG_DBG("%s -\n", __func__);
	return 0;
}
EXPORT_SYMBOL(power_wrapper_init);

void power_wrapper_uninit(void)
{
	LOG_DBG("%s\n", __func__);
	apu_ctrl_unregister_channel(PWR_RECV_CMD_COMPL_ID);
	apu_ctrl_unregister_channel(PWR_SEND_CMD_COMPL_ID);
	mutex_destroy(&power_ipi_mtx);
}
EXPORT_SYMBOL(power_wrapper_uninit);

void change_log_level_remote(int level)
{
	struct power_cmd_AP pwr_cmd;
	uint32_t data0;
	uint32_t data1;

	memset(&pwr_cmd, 0, sizeof(struct power_cmd_AP));
	memset(&data0, 0, sizeof(uint32_t));
	memset(&data1, 0, sizeof(uint32_t));

	pwr_cmd.req_id = CHANGE_LOG_LEVEL;
	data0 = level;
	power_wrapper_send(&pwr_cmd, &data0, &data1);
}

void power_notify_uP_opp_limit(enum request_id_AP req)
{
	struct power_cmd_AP pwr_cmd;
	uint32_t data0;
	uint32_t data1;

#if LOCAL_DEBUG
	LOG_DBG("%s wrapper_initialized:%d, req:%d\n",
			__func__, wrapper_initialized, req);
#endif
	memset(&pwr_cmd, 0, sizeof(struct power_cmd_AP));
	memset(&data0, 0, sizeof(uint32_t));
	memset(&data1, 0, sizeof(uint32_t));

	pwr_cmd.req_id = req;

	// TODO: may need to implement request level
	switch (pwr_cmd.req_id) {
	case OPP_LIMIT_THERM:
		data0 = LV_HIGH;
		break;
	case OPP_LIMIT_FIX_OPP:
	case OPP_LIMIT_DVFS_DEBUG:
		data0 = LV_MID;
		break;
	default:
		LOG_ERR("%s invalid request id:%d\n",
				__func__, pwr_cmd.req_id);
		break;
	}

	power_wrapper_send(&pwr_cmd, &data0, &data1);

	LOG_WRN("%s request_id_AP:%d\n", __func__, req);
}

void sync_stat_from_uP(void)
{
	struct power_cmd_AP pwr_cmd;
	uint32_t data0;
	uint32_t data1;

	memset(&pwr_cmd, 0, sizeof(struct power_cmd_AP));
	memset(&data0, 0, sizeof(uint32_t));
	memset(&data1, 0, sizeof(uint32_t));

	pwr_cmd.req_id = DVFS_STAT_UPDATE;
	pwr_cmd.need_handle_ack = 1;

#if LOCAL_DEBUG
	LOG_DBG("%s before power_cmd:%u, data0: 0x%x, data1: 0x%x\n",
					__func__, pwr_cmd, data0, data1);
	dump_apusys_dvfs_opps_st();
#endif

	power_wrapper_send(&pwr_cmd, &data0, &data1);

#if LOCAL_DEBUG
	LOG_DBG("%s after power_cmd:%u, data0: 0x%x, data1: 0x%x\n",
					__func__, pwr_cmd, data0, data1);
	dump_apusys_dvfs_opps_st();
#endif
}

void debug_power_wrapper(uint8_t start)
{
	struct power_cmd_AP pwr_cmd;
	uint32_t data0;
	uint32_t data1;

	memset(&pwr_cmd, 0, sizeof(struct power_cmd_AP));
	memset(&data0, 0, sizeof(uint32_t));
	memset(&data1, 0, sizeof(uint32_t));

	pwr_cmd.req_id = STRESS_TEST;

	if (start)
		data0 = 0x1;
	else
		data0 = 0x0;

	power_wrapper_send(&pwr_cmd, &data0, &data1);
}
EXPORT_SYMBOL(debug_power_wrapper);

void update_fixed_opp_by_reg(struct apusys_power_device *apusys_power,
		uint32_t opp_limit_stat)
{
	void *swap_base_addr = apusys_power->power_base.swap_base_addr;
	int usr;
	uint8_t usr_opp_stat;

#if LOCAL_DEBUG
	LOG_DBG("%s opp_limit_stat:0x%08x\n", __func__, opp_limit_stat);
#endif
	for (usr = 0 ; usr < APUSYS_DVFS_USER_NUM ; usr++) {
		usr_opp_stat = (opp_limit_stat >> (4 * usr)) & 0xf;
		LOG_DBG("%s user:%d fixed opp:%d\n",
				__func__, usr, usr_opp_stat);
	}

	writel(opp_limit_stat, swap_base_addr + APU_FIXED_OPP);
}

void check_curr_opp_by_reg(struct apusys_power_device *apusys_power,
		enum DVFS_USER specify_usr)
{
	void *swap_base_addr =  apusys_power->power_base.swap_base_addr;
	enum DVFS_VOLTAGE_DOMAIN buck_domain;
	uint32_t opp_limit_stat;
	u32 usr_opp_stat;
	int usr;

	opp_limit_stat = readl(swap_base_addr + APU_CURR_OPP);

	if (specify_usr == APUSYS_DVFS_USER_NUM) {

		for (usr = 0 ; usr < APUSYS_DVFS_USER_NUM ; usr++) {
			usr_opp_stat = (opp_limit_stat >> (4 * usr)) & 0xf;
			buck_domain = apusys_user_to_buck_domain[usr];
			apusys_opps.cur_opp_index[buck_domain] = usr_opp_stat;

			LOG_DBG("%s user:%d curr opp:%d\n",
					__func__, usr, usr_opp_stat);
		}

	} else {
		usr_opp_stat = (opp_limit_stat >> (4 * specify_usr)) & 0xf;
		buck_domain = apusys_user_to_buck_domain[specify_usr];
		apusys_opps.cur_opp_index[buck_domain] = usr_opp_stat;

		LOG_DBG("%s user:%d curr opp:%d\n",
				__func__, specify_usr, usr_opp_stat);
	}
}

void update_thermal_opp_by_reg(enum DVFS_USER user, int therm_opp)
{
	u32 curr_therm_stat;
	void *swap_base_addr = g_apu_pwr_dev->power_base.swap_base_addr;

	curr_therm_stat = readl(swap_base_addr + APU_THERMAL_OPP);
	curr_therm_stat &= ~(0xf << user); // clean
	curr_therm_stat |= ((therm_opp & 0xf) << user); // update

	writel(curr_therm_stat, swap_base_addr + APU_THERMAL_OPP);
}
