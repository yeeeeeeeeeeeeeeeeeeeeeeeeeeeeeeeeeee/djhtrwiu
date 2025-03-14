// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2025 MediaTek Inc.
 * Author: Echo.Zhang <echo.zhang@mediatek.com>
 */
#ifndef __MMQOS_MTK_C__
#define __MMQOS_MTK_C__

#include <dt-bindings/interconnect/mtk,mmqos.h>
#include <dt-bindings/memory/mtk-memory-port.h>
#include <linux/debugfs.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/interconnect.h>
#include <linux/kthread.h>
#include <linux/module.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_opp.h>
#include <linux/proc_fs.h>
#include <linux/regulator/consumer.h>
#include <linux/sched/clock.h>
#if IS_ENABLED(CONFIG_MTK_EMI)
#include <soc/mediatek/emi.h>
#endif
#if IS_ENABLED(CONFIG_MTK_MMDVFS)
#include <linux/soc/mediatek/mtk_mmdvfs.h>
#endif
#if IS_ENABLED(CONFIG_MTK_MMDVFS)
#include <soc/mediatek/mmdvfs_v3.h>
#endif
#include <soc/mediatek/smi.h>
#include <soc/mediatek/dramc.h>

#include "mmqos-global.h"
#include "mmqos-mtk.h"

#if IS_ENABLED(CONFIG_MTK_MMQOS_VCP)
#include "mmqos-vcp.h"
#include "mmqos-vcp-memory.h"
#endif

#define CREATE_TRACE_POINTS
#include "mmqos_events.h"

#define SHIFT_ROUND(a, b)                          ((((a) - 1) >> (b)) + 1)
#define icc_to_MBps(x)                             ((x) / 1000)
#define MASK_4(a)                                  ((a) & 0xf)
#define MASK_8(a)                                  ((a) & 0xff)
#define MASK_16(a)                                 ((a) & 0xffff)
#define COMM_PORT_COMM_ID(a)                       (((a) >> 8) & 0xff)
#define MULTIPLY_RATIO(value)                      ((value) * 1000)
#define RSH_16(a)                                  ((a) >> 16)
#define NODE_TYPE(a)                               RSH_16(a)
#define LARB_ID(a)                                 (MASK_8(a))
#define RATIO_BW(a)                                ((a) * 10 / 7)

#define VIRT_COMM_PORT_ID                          (8)
#define MAX_BW_UNIT                                (1023)

/* channel bw unit is 16MB/s */
#define CHNN_BW_UNIT_SHIFT                         (4)
/* dram bw unit is 64MB/s */
#define DRAM_BW_UNIT_SHIFT                         (6)

#define APMCU_BW_OFFSET(i)                         (4 * (i))

#define MMINFRA_DUMMY                              (0x400)
#define IS_ON_TABLE                                (true)
#define MAX_SUBSYS_NUM                             (6)

#define SUBSYS_HW_BW(sid)                          (0x20 * (sid))
#define SUBSYS_HW_BW_OFFSET(sid, i)                (SUBSYS_HW_BW(sid) + 0x4 * (i))
#define SUBSYS_HW_BW_HRT(sid)                      (0x8 * (sid))
#define SUBSYS_HW_BW_SRT(sid)                      (SUBSYS_HW_BW_HRT(sid) + 0x4)

#define TOTAL_BW(i)                                (4 * (i))
#define TOTAL_SRT_BW                               (4)

#define QOS_BOUND_BW_FREE                          0x1
#define MAX_COMM_BW                                (0xfff)
#define MIN_COMM_BW                                (0x200)
#define MIX_BW_SHIFT                               (8)
#define DEFAULT_COMM_BW                            (0x1200)
#define PEAK_BW_LOW                                (0x1000)
#define PEAK_BW_HIGH                               (0x3000)
#define HARD_LIMIT_BIT                             (13)
#define CLK_MHZ                                    (1000000)

enum mmqos_rw_type {
	path_no_type = 0,
	path_write,
	path_read,
};

static u32 ftrace_ena;

struct larb_port_node {
	struct mmqos_base_node *base;
	u32 old_avg_bw;
	u32 old_peak_bw;
	u16 bw_ratio;
	u8 channel;
	bool is_max_ostd;
	bool is_write;
};

u32 freq_mode = BY_REGULATOR;
u32 log_level;
u32 mmqos_state;

enum hrt_ostdl_policy {
	HRT_OSTDL_1_5 = 0,
	HRT_OSTDL_1,
	HRT_OSTDL_2,
};

static void mmqos_update_comm_bw(struct device *dev, u32 comm_port, u32 freq,
				 u64 mix_bw, u64 bw_peak, bool qos_bound, bool max_bwl)
{
	u32 comm_bw = 0;
	bool hard_limit;
	u32 value;

	if (!freq || !dev)
		return;

	if (mix_bw)
		comm_bw = (mix_bw << MIX_BW_SHIFT) / freq;

	if (max_bwl)
		comm_bw = MAX_COMM_BW;

	if (comm_bw)
		value = ((comm_bw > MAX_COMM_BW) ? MAX_COMM_BW :
			 ((comm_bw < MIN_COMM_BW) ? MIN_COMM_BW : comm_bw)) |
			 ((bw_peak > 0 || !qos_bound) ? PEAK_BW_LOW : PEAK_BW_HIGH);
	else
		value = DEFAULT_COMM_BW;

	hard_limit = !!(value & BIT(HARD_LIMIT_BIT));
	mtk_smi_common_bw_set(dev, comm_port, hard_limit, value);

	mmqos_dbg(dev, log_bw, "comm port=%d bw=%d freq=%d qos_bound=%d value=%#x",
		  comm_port, comm_bw, freq, qos_bound, value);
}

static void mmqos_update_comm_ostdl(struct device *dev, u32 comm_port,
				    u16 max_ratio, struct icc_node *larb)
{
	struct larb_node *larb_node = (struct larb_node *)larb->data;
	u16 bw_ratio;
	u32 value;

	bw_ratio = larb_node->bw_ratio;
	if (larb->avg_bw) {
		value = SHIFT_ROUND(icc_to_MBps(larb->avg_bw), bw_ratio);
		if (value > max_ratio)
			value = max_ratio;
	} else {
		value = 0;
	}

	mtk_smi_common_ostdl_set(dev, comm_port, larb_node->is_write, value);

	mmqos_dbg(dev, log_bw,
		  "%s larb_id=%d comm port=%d is_write=%d bw_ratio=%d avg_bw=%d ostdl=%d",
		  __func__, LARB_ID(larb->id), comm_port, larb_node->is_write,
		  bw_ratio, larb->avg_bw, value);
}

static void mmqos_update_setting(struct mtk_mmqos *mmqos)
{
	struct common_port_node *comm_port;
	struct common_node *comm_node;
	u32 mmqos_state = mmqos->mmqos_state;

	list_for_each_entry(comm_node, &mmqos->comm_list, list) {
		comm_node->freq = clk_get_rate(comm_node->clk) / CLK_MHZ;
		if (mmqos_state & BWL_ENABLE) {
			list_for_each_entry(comm_port,
					    &comm_node->comm_port_list, list) {
				mutex_lock(&comm_port->bw_lock);
				if (comm_port->latest_mix_bw ||
				    comm_port->latest_peak_bw) {
					mmqos_update_comm_bw(comm_port->larb_dev,
							     MASK_8(comm_port->base->icc_node->id),
							     comm_port->common->freq,
							     icc_to_MBps(comm_port->latest_mix_bw),
							     icc_to_MBps(comm_port->latest_peak_bw),
							     mmqos->qos_bound,
							     comm_port->hrt_type == HRT_MAX_BWL);
				}
				mutex_unlock(&comm_port->bw_lock);
			}
		}
	}
}

static int update_mm_clk(struct notifier_block *nb, unsigned long value, void *v)
{
	struct mtk_mmqos *mmqos =
		container_of(nb, struct mtk_mmqos, nb);

	mmqos_update_setting(mmqos);

	return 0;
}

void mtk_mmqos_is_dualpipe_enable(bool is_enable)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();

	mmqos->dual_pipe_enable = is_enable;

	mmqos_dbg(mmqos->dev, log_bw, "pipe_enable:%d", mmqos->dual_pipe_enable);
}
EXPORT_SYMBOL_GPL(mtk_mmqos_is_dualpipe_enable);

s32 mtk_mmqos_system_qos_update(unsigned short qos_status)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();

	if (IS_ERR_OR_NULL(mmqos)) {
		mmqos_dbg(mmqos->dev, log_bw, "not ready");
		return 0;
	}

	mmqos->qos_bound = (qos_status > QOS_BOUND_BW_FREE);
	mmqos_update_setting(mmqos);

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_mmqos_system_qos_update);

static unsigned long get_volt_by_freq(struct device *dev, unsigned long freq)
{
	struct dev_pm_opp *opp;
	unsigned long ret;

	opp = dev_pm_opp_find_freq_ceil(dev, &freq);

	/* It means freq is over the highest available frequency */
	if (opp == ERR_PTR(-ERANGE))
		opp = dev_pm_opp_find_freq_floor(dev, &freq);

	if (IS_ERR(opp)) {
		mmqos_dbg(dev, log_bw, "failed(%ld) freq=%lu", PTR_ERR(opp), freq);
		return 0;
	}

	ret = dev_pm_opp_get_voltage(opp);
	dev_pm_opp_put(opp);

	return ret;
}

static bool is_disp_comm_port(u8 hrt_type)
{
	if (hrt_type == HRT_MAX_BWL)
		return true;

	if (hrt_type == HRT_DISP)
		return true;

	if (hrt_type == HRT_DISP_BY_LARB)
		return true;

	return false;
}

static bool is_srt_comm_port(u8 hrt_type)
{
	if (hrt_type == SRT_VENC)
		return true;

	return false;
}

static void set_total_bw_to_emi(struct common_node *comm_node)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 avg_bw = 0, peak_bw = 0, total_bw_to_vcp = 0;
	struct common_port_node *comm_port_node;
	u32 mmqos_state = mmqos->mmqos_state;
	u64 normalize_peak_bw;
	u32 comm_id, t_ratio;

	list_for_each_entry(comm_port_node, &comm_node->comm_port_list, list) {
		mutex_lock(&comm_port_node->bw_lock);
		total_bw_to_vcp += comm_port_node->latest_avg_bw + comm_port_node->latest_peak_bw;

		if (mmqos_state & DPC_ENABLE && is_disp_comm_port(comm_port_node->hrt_type)) {
			mmqos_dbg(mmqos->dev, log_debug, "ignore disp comm port bw");
		} else if (mmqos_state & MMPC_ENABLE) {
			if (is_srt_comm_port(comm_port_node->hrt_type))
				avg_bw += comm_port_node->latest_avg_bw;
		} else {
			if (mmqos_state & VCODEC_BW_BYPASS &&
			    comm_port_node->hrt_type == SRT_VDEC) {
				mmqos_dbg(mmqos->dev, log_debug, "ignore SRT_VDEC comm port bw");
			} else if (mmqos_state & VCODEC_BW_BYPASS &&
				   comm_port_node->hrt_type == SRT_VENC) {
				mmqos_dbg(mmqos->dev, log_debug, "ignore SRT_VENC comm port bw");
			} else {
				avg_bw += comm_port_node->latest_avg_bw;
			}

			if (comm_port_node->hrt_type < HRT_TYPE_NUM) {
				t_ratio = mtk_mmqos_get_hrt_ratio(comm_port_node->hrt_type);
				normalize_peak_bw =
					MULTIPLY_RATIO(comm_port_node->latest_peak_bw) / t_ratio;
				peak_bw += normalize_peak_bw;
			}
		}
		mutex_unlock(&comm_port_node->bw_lock);
	}

	comm_id = MASK_8(comm_node->base->icc_node->id);

	mmqos_dbg(mmqos->dev, log_bw, "comm%d avg %d peak %d",
		  comm_id, icc_to_MBps(avg_bw), icc_to_MBps(peak_bw));

#if IS_ENABLED(CONFIG_MTK_MMQOS_VCP)
	if (MEM_BASE) {
		writel(total_bw_to_vcp, MEM_APMCU_TOTAL_BW);
		mmqos_dbg(mmqos->dev, log_bw, "total_bw_to_vcp:%d", total_bw_to_vcp);
	}
#endif

	MMQOS_SYSTRACE_BEGIN("to EMI avg %d peak %d\n", icc_to_MBps(avg_bw), icc_to_MBps(peak_bw));

	icc_set_bw(comm_node->icc_path, avg_bw, 0);
	icc_set_bw(comm_node->icc_hrt_path, peak_bw, 0);

	MMQOS_SYSTRACE_END();
}

static u32 get_max_channel_bw_in_common(u32 comm_id)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 max_bw = 0, i;

	for (i = 0; i < MMQOS_COMM_CHANNEL_NUM; i++) {
		max_bw = max_t(u32, max_bw, RATIO_BW(mmqos->chn_bw->chn_hrt_r_bw[comm_id][i]));
		max_bw = max_t(u32, max_bw, mmqos->chn_bw->chn_srt_r_bw[comm_id][i]);
		max_bw = max_t(u32, max_bw, RATIO_BW(mmqos->chn_bw->chn_hrt_w_bw[comm_id][i]));
		max_bw = max_t(u32, max_bw, mmqos->chn_bw->chn_srt_w_bw[comm_id][i]);
	}

	return max_bw;
}

static u32 get_max_channel_bw(u32 comm_id, u32 freq_mode)
{
	u32 max_bw = 0, comm_bw, i;

	if (freq_mode == BY_REGULATOR)
		return get_max_channel_bw_in_common(comm_id);

	for (i = 0; i < MMQOS_MAX_COMM_NUM; i++) {
		comm_bw = get_max_channel_bw_in_common(i);
		max_bw = max_t(u32, max_bw, comm_bw);
	}

	return max_bw;
}

static void set_freq_by_regulator(struct common_node *comm_node,
				  unsigned long smi_clk)
{
	u32 volt;

	volt = get_volt_by_freq(comm_node->comm_dev, smi_clk);
	if (volt > 0 && volt != comm_node->volt) {
		if (IS_ERR_OR_NULL(comm_node->comm_reg)) {
			dev_notice(comm_node->comm_dev, "comm_reg not existed\n");
		} else if (regulator_set_voltage(comm_node->comm_reg, volt, INT_MAX)) {
			dev_notice(comm_node->comm_dev,
				   "regulator_set_voltage failed volt=%u\n", volt);
		}

		comm_node->volt = volt;
	}
}

static u32 change_to_unit(u32 bw, struct mtk_mmqos *mmqos)
{
	/* bw unit is 16MB/s */
	u32 bw_unit;

	bw_unit = (icc_to_MBps(bw)) >> CHNN_BW_UNIT_SHIFT;
	if (bw_unit >= MAX_BW_UNIT) {
		mmqos_err(mmqos->dev, "bw is over %d*16MB/s", MAX_BW_UNIT);
		bw_unit = MAX_BW_UNIT;
	}

	if (bw > 0)
		mmqos_dbg(mmqos->dev, log_comm_freq, "bw:%d, bw_unit:%d", bw, bw_unit);

	return bw_unit;
}

static void store_bw_value(const u32 comm_id, const u32 chnn_id, bool is_srt, bool is_write,
			   bool is_on, u32 bw, struct mtk_mmqos *mmqos)
{
	u32 mmqos_state = mmqos->mmqos_state;
	int bw_value_idx;

	if (mmqos_state & VMMRC_ENABLE) {
		bw_value_idx = (comm_id << 2) + (chnn_id << 1) + (is_srt ? 0 : 12)
			+ (is_write ? 1 : 0);
	} else if (mmqos_state & MMPC_ENABLE) {
		bw_value_idx = (comm_id << 3) + (chnn_id << 2) + (is_srt ? 0 : 2)
			+ (is_write ? 1 : 0);
	} else {
		mmqos_err(mmqos->dev, "mmqos_state:%#x, ignore store bw", mmqos_state);
		return;
	}

	if (!is_srt)
		bw = RATIO_BW(bw);

	bw = change_to_unit(bw, mmqos);

	if (is_on)
		mmqos->on_bw_value[bw_value_idx] = bw;
	else
		mmqos->off_bw_value[bw_value_idx] = bw;

	if (bw != 0)
		mmqos_dbg(mmqos->dev, log_comm_freq, "bw_value_idx:%d, bw:%d", bw_value_idx, bw);
}

bool is_bw_value_changed(bool is_on, struct mtk_mmqos *mmqos)
{
	u32 *bw_value;
	u32 *old_bw;
	int i = 0;

	if (is_on) {
		old_bw = mmqos->old_on_bw_value;
		bw_value = mmqos->on_bw_value;
	} else {
		old_bw = mmqos->old_off_bw_value;
		bw_value = mmqos->off_bw_value;
	}

	for (i = 0 ; i < MAX_BW_VALUE_NUM ; i++) {
		if (bw_value[i] != old_bw[i])
			return true;
	}

	return false;
}

void write_register(u32 offset, u32 value)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 mmqos_state = mmqos->mmqos_state;

	if (value != 0)
		mmqos_dbg(mmqos->dev, log_bw, "offset:0x%x, value:0x%x", offset, value);

	if (!(mmqos_state & VMMRC_ENABLE) && !(mmqos_state & MMPC_ENABLE))
		return;

	if (!mmqos->vmmrc_base)
		mmqos_err(mmqos->dev, "write vmmrc fail, vmmrc_base is NULL");
	else
		writel_relaxed(value, mmqos->vmmrc_base + offset);
}

u32 read_register(u32 offset)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 mmqos_state = mmqos->mmqos_state;

	if (!(mmqos_state & VMMRC_ENABLE) && !(mmqos_state & MMPC_ENABLE))
		return 0;

	if (!mmqos->vmmrc_base)
		mmqos_err(mmqos->dev, "read vmmrc fail, vmmrc_base is NULL");
	else
		return readl_relaxed(mmqos->vmmrc_base + offset);

	return 0;
}

static void start_write_bw(void)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 apmcu_mask_offset = mmqos->apmcu_mask_offset;
	u32 mmqos_state = mmqos->mmqos_state;
	u32 orig = 0;

	/* for hfrp timeout debug */
	readl_relaxed(mmqos->mminfra_base + MMINFRA_DUMMY);
	/* enable vcp */
#if IS_ENABLED(CONFIG_MTK_MMDVFS)
	if (mmqos_state & VMMRC_VCP_ENABLE)
		mtk_mmdvfs_enable_vcp(true, VCP_PWR_USR_MMQOS);
#endif

	if (mmqos_state & MMPC_ENABLE) {
		write_register(apmcu_mask_offset, 0);
	} else {
		orig = read_register(apmcu_mask_offset);
		write_register(apmcu_mask_offset, orig | BIT(mmqos->apmcu_mask_bit));
	}
}

static void stop_write_bw(void)
{
	u32 orig = 0;
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 apmcu_mask_offset = mmqos->apmcu_mask_offset;
	u32 mmqos_state = mmqos->mmqos_state;

	if (mmqos_state & MMPC_ENABLE) {
		write_register(apmcu_mask_offset, mmqos->mmpc_sw_en_all_on);
	} else {
		orig = read_register(apmcu_mask_offset);
		write_register(apmcu_mask_offset, orig & ~BIT(mmqos->apmcu_mask_bit));
	}

	/* disable vcp */
#if IS_ENABLED(CONFIG_MTK_MMDVFS)
	if (mmqos_state & VMMRC_VCP_ENABLE)
		mtk_mmdvfs_enable_vcp(false, VCP_PWR_USR_MMQOS);
#endif
}

void clear_reg_value(bool is_on, struct mtk_mmqos *mmqos)
{
	int i;

	for (i = 0; i < MAX_REG_VALUE_NUM; i++) {
		if (is_on)
			mmqos->on_reg_value[i] = 0;
		else
			mmqos->off_reg_value[i] = 0;
	}
}

void set_channel_bw_reg_value(bool is_on, struct mtk_mmqos *mmqos)
{
	int i, reg_value_idx;
	u32 *old_bw_value;
	u32 *reg_value;
	u32 *bw_value;

	clear_reg_value(is_on, mmqos);

	if (is_on) {
		reg_value = mmqos->on_reg_value;
		bw_value = mmqos->on_bw_value;
		old_bw_value = mmqos->old_on_bw_value;
	} else {
		reg_value = mmqos->off_reg_value;
		bw_value = mmqos->off_bw_value;
		old_bw_value = mmqos->old_off_bw_value;
	}

	for (i = 0 ; i < MAX_BW_VALUE_NUM ; i++) {
		if (bw_value[i] != 0)
			mmqos_dbg(mmqos->dev, log_debug, "is_on:%d, i:%d, bw_value:%d",
				  is_on, i, bw_value[i]);

		reg_value_idx = i / 3;
		reg_value[reg_value_idx] += (bw_value[i] & 0x3FF) << ((i % 3) * 10);

		if (reg_value[reg_value_idx] != 0)
			mmqos_dbg(mmqos->dev, log_debug, "is_on:%d, idx:%d, reg_value:%#x",
				  is_on, reg_value_idx, reg_value[reg_value_idx]);

		old_bw_value[i] = bw_value[i];
	}
}

static void set_channel_bw_to_hw(struct mtk_mmqos *mmqos)
{
	u32 apmcu_off_bw_offset = mmqos->apmcu_off_bw_offset;
	u32 apmcu_on_bw_offset = mmqos->apmcu_on_bw_offset;
	u32 mmqos_state = mmqos->mmqos_state;
	int i;

	start_write_bw();

	for (i = 0 ; i < MAX_REG_VALUE_NUM; i++)
		write_register((apmcu_on_bw_offset + APMCU_BW_OFFSET(i)),  mmqos->on_reg_value[i]);

	if (mmqos_state & VMMRC_ENABLE) {
		for (i = 0 ; i < MAX_REG_VALUE_NUM; i++)
			write_register(apmcu_off_bw_offset + APMCU_BW_OFFSET(i),
				       mmqos->off_reg_value[i]);
	}

	stop_write_bw();
}

static void set_freq_by_vmmrc(const u32 comm_id, struct mtk_mmqos *mmqos)
{
	struct disp_bw *disp_bw = mmqos->disp_bw;
	struct chn_bw *chn_bw = mmqos->chn_bw;
	u32 mmqos_state = mmqos->mmqos_state;
	bool is_reg_value_changed = false;
	u32 off_s_r_bw;
	u32 off_s_w_bw;
	u32 off_h_r_bw;
	u32 off_h_w_bw;
	int i, j;

	for (i = 0; i < MMQOS_MAX_COMM_NUM; i++) {
		for (j = 0; j < MMQOS_COMM_CHANNEL_NUM; j++) {
			mmqos_dbg(mmqos->dev, log_comm_freq,
				  "comm(%d) chn=%d disp s_r=%u h_r=%u s_w=%u h_w=%u",
				  i, j, disp_bw->disp_srt_r_bw[i][j], disp_bw->disp_hrt_r_bw[i][j],
				  disp_bw->disp_srt_w_bw[i][j], disp_bw->disp_hrt_w_bw[i][j]);
		}
	}

	for (i = 0; i < MMQOS_COMM_CHANNEL_NUM; i++) {
		bool is_srt = true;
		bool is_write = true;

		store_bw_value(comm_id, i, is_srt, !is_write, IS_ON_TABLE,
			       chn_bw->chn_srt_r_bw[comm_id][i], mmqos);

		store_bw_value(comm_id, i, is_srt, is_write, IS_ON_TABLE,
			       chn_bw->chn_srt_w_bw[comm_id][i], mmqos);

		store_bw_value(comm_id, i, !is_srt, !is_write, IS_ON_TABLE,
			       chn_bw->chn_hrt_r_bw[comm_id][i], mmqos);

		store_bw_value(comm_id, i, !is_srt, is_write, IS_ON_TABLE,
			       chn_bw->chn_hrt_w_bw[comm_id][i], mmqos);

		if (mmqos_state & VMMRC_ENABLE) {
			off_s_r_bw =
				chn_bw->chn_srt_r_bw[comm_id][i] -
					disp_bw->disp_srt_r_bw[comm_id][i];
			off_s_w_bw =
				chn_bw->chn_srt_w_bw[comm_id][i] -
					disp_bw->disp_srt_w_bw[comm_id][i];
			off_h_r_bw =
				chn_bw->chn_hrt_r_bw[comm_id][i] -
					disp_bw->disp_hrt_r_bw[comm_id][i];
			off_h_w_bw =
				chn_bw->chn_hrt_w_bw[comm_id][i] -
					disp_bw->disp_hrt_w_bw[comm_id][i];

			store_bw_value(comm_id, i, is_srt, !is_write, !IS_ON_TABLE,
				       change_to_unit(off_s_r_bw, mmqos), mmqos);

			store_bw_value(comm_id, i, is_srt, is_write, !IS_ON_TABLE,
				       change_to_unit(off_s_w_bw, mmqos), mmqos);

			store_bw_value(comm_id, i, !is_srt, !is_write, !IS_ON_TABLE,
				       change_to_unit(off_h_r_bw, mmqos), mmqos);

			store_bw_value(comm_id, i, !is_srt, is_write, !IS_ON_TABLE,
				       change_to_unit(off_h_w_bw, mmqos), mmqos);

		}
	}

	if (is_bw_value_changed(IS_ON_TABLE, mmqos), mmqos) {
		set_channel_bw_reg_value(IS_ON_TABLE, mmqos);
		is_reg_value_changed = true;
	}

	if (mmqos_state & VMMRC_ENABLE) {
		if (is_bw_value_changed(!IS_ON_TABLE, mmqos), mmqos) {
			set_channel_bw_reg_value(!IS_ON_TABLE, mmqos);
			is_reg_value_changed = true;
		}
	}

	if (is_reg_value_changed)
		set_channel_bw_to_hw(mmqos);
}

static void set_comm_icc_bw(struct common_node *comm_node)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	unsigned long smi_clk = 0;
	u32 comm_id, i, j;
	u32 max_bw = 0;

	MMQOS_SYSTRACE_BEGIN("%s %s\n", __func__, comm_node->base->icc_node->name);

	set_total_bw_to_emi(comm_node);

	comm_id = MASK_8(comm_node->base->icc_node->id);

		for (i = 0; i < MMQOS_MAX_COMM_NUM; i++) {
			for (j = 0; j < MMQOS_COMM_CHANNEL_NUM; j++) {
				mmqos_dbg(mmqos->dev, log_comm_freq,
					  "comm(%d) chn=%d s_r=%u h_r=%u s_w=%u h_w=%u",
					  i, j, mmqos->chn_bw->chn_srt_r_bw[i][j],
					  mmqos->chn_bw->chn_hrt_r_bw[i][j],
					  mmqos->chn_bw->chn_srt_w_bw[i][j],
					  mmqos->chn_bw->chn_hrt_w_bw[i][j]);
			}
		}

	if (freq_mode == BY_REGULATOR || freq_mode == BY_MMDVFS) {
		max_bw = get_max_channel_bw(comm_id, freq_mode);
		if (max_bw)
			smi_clk = SHIFT_ROUND(max_bw, 4) * 1000;
		else
			smi_clk = 0;

		mmqos_dbg(comm_node->comm_dev, log_comm_freq,
			  "comm(%d) max_bw=%u smi_clk=%lu freq_mode=%d",
			  comm_id, max_bw, smi_clk, freq_mode);

		if (comm_node->comm_dev && smi_clk != comm_node->smi_clk) {
			if (freq_mode == BY_REGULATOR)
				set_freq_by_regulator(comm_node, smi_clk);
			else
				mmqos_err(mmqos->dev, "freq_mode:%d is wrong", freq_mode);

			comm_node->smi_clk = smi_clk;
		}
	} else if (freq_mode == BY_VMMRC) {
		set_freq_by_vmmrc(comm_id, mmqos);
	}

	MMQOS_SYSTRACE_END();
}

static void update_hrt_bw(struct mtk_mmqos *mmqos)
{
	struct common_port_node *comm_port;
	u32 hrt_bw[HRT_TYPE_NUM] = {0};
	struct common_node *comm_node;
	u32 i;

	list_for_each_entry(comm_node, &mmqos->comm_list, list) {
		list_for_each_entry(comm_port,
				    &comm_node->comm_port_list, list) {
			if (comm_port->hrt_type < HRT_TYPE_NUM) {
				mutex_lock(&comm_port->bw_lock);
				hrt_bw[comm_port->hrt_type] +=
					icc_to_MBps(comm_port->latest_peak_bw);
				mutex_unlock(&comm_port->bw_lock);
			}
		}
	}

	for (i = 0; i < HRT_TYPE_NUM; i++)
		if (i != HRT_MD)
			mtk_mmqos_set_hrt_bw(i, hrt_bw[i]);
}

static void record_last_larb(u32 node_id, u32 avg_bw, u32 peak_bw)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();

	mmqos->last_rec->larb_update_time = sched_clock();
	mmqos->last_rec->larb_node_id = node_id;
	mmqos->last_rec->larb_avg_bw = avg_bw;
	mmqos->last_rec->larb_peak_bw = peak_bw;
}

static void record_last_larb_port(u32 node_id, u32 avg_bw, u32 peak_bw)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();

	mmqos->last_rec->larb_port_update_time = sched_clock();
	mmqos->last_rec->larb_port_node_id = node_id;
	mmqos->last_rec->larb_port_avg_bw = avg_bw;
	mmqos->last_rec->larb_port_peak_bw = peak_bw;
}

static void record_comm_port_bw(u32 comm_id, u32 port_id, u32 larb_id,
				u32 avg_bw, u32 peak_bw,
				u32 l_avg, u32 l_peak)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 idx;

	mmqos_dbg(mmqos->dev, log_bw, "comm%d port%d larb%d %d %d %d %d",
		  comm_id, port_id, larb_id,
		  icc_to_MBps(avg_bw), icc_to_MBps(peak_bw),
		  icc_to_MBps(l_avg), icc_to_MBps(l_peak));

	idx = mmqos->comm_port_bw_rec->idx[comm_id][port_id];
	mmqos->comm_port_bw_rec->time[comm_id][port_id][idx] = sched_clock();
	mmqos->comm_port_bw_rec->larb_id[comm_id][port_id][idx] = larb_id;
	mmqos->comm_port_bw_rec->avg_bw[comm_id][port_id][idx] = avg_bw;
	mmqos->comm_port_bw_rec->peak_bw[comm_id][port_id][idx] = peak_bw;
	mmqos->comm_port_bw_rec->l_avg_bw[comm_id][port_id][idx] = l_avg;
	mmqos->comm_port_bw_rec->l_peak_bw[comm_id][port_id][idx] = l_peak;
	mmqos->comm_port_bw_rec->idx[comm_id][port_id] = (idx + 1) % RECORD_NUM;
}

static void record_chn_bw(u32 comm_id, u32 chnn_id, u32 srt_r,
			  u32 srt_w, u32 hrt_r, u32 hrt_w)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 idx;

	idx = mmqos->chn_bw_rec->idx[comm_id][chnn_id];
	mmqos->chn_bw_rec->time[comm_id][chnn_id][idx] = sched_clock();
	mmqos->chn_bw_rec->srt_r_bw[comm_id][chnn_id][idx] = srt_r;
	mmqos->chn_bw_rec->srt_w_bw[comm_id][chnn_id][idx] = srt_w;
	mmqos->chn_bw_rec->hrt_r_bw[comm_id][chnn_id][idx] = hrt_r;
	mmqos->chn_bw_rec->hrt_w_bw[comm_id][chnn_id][idx] = hrt_w;
	mmqos->chn_bw_rec->idx[comm_id][chnn_id] = (idx + 1) % RECORD_NUM;
}

static void record_larb_port_bw_ostdl(u32 larb_id, u32 port_id,
				      u32 avg_bw, u32 peak_bw,
				      u32 mix_bw, u8 ostdl)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 idx;

	idx = mmqos->larb_port_bw_rec->idx[larb_id];
	mmqos->larb_port_bw_rec->time[larb_id][idx] = sched_clock();
	mmqos->larb_port_bw_rec->port_id[larb_id][idx] = port_id;
	mmqos->larb_port_bw_rec->avg_bw[larb_id][idx] = avg_bw;
	mmqos->larb_port_bw_rec->peak_bw[larb_id][idx] = peak_bw;
	mmqos->larb_port_bw_rec->mix_bw[larb_id][idx] = mix_bw;
	mmqos->larb_port_bw_rec->ostdl[larb_id][idx] = ostdl;
	mmqos->larb_port_bw_rec->idx[larb_id] = (idx + 1) % RECORD_NUM;
}

void update_channel_bw(const u32 comm_id, const u32 chnn_id,
		       struct icc_node *src)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	struct common_port_node *comm_port_node;
	u32 mmqos_state = mmqos->mmqos_state;
	u32 half_hrt_r = 0;

	comm_port_node = (struct common_port_node *)src->data;
	if (!comm_port_node) {
		mmqos_err(mmqos->dev, "fail, comm_port_node is NULL");
		return;
	}

	if (mmqos_state & DISP_BY_LARB_ENABLE &&
	    comm_port_node->hrt_type == HRT_DISP) {
		mmqos_dbg(mmqos->dev, log_bw, "ignore HRT_DISP comm port:%#x", src->id);
		return;
	} else if (!(mmqos_state & DISP_BY_LARB_ENABLE) &&
		   comm_port_node->hrt_type == HRT_DISP_BY_LARB) {
		mmqos_dbg(mmqos->dev, log_bw, "ignore HRT_DISP_BY_LARB comm port:%#x", src->id);
		return;
	}

	if ((mmqos_state & MMPC_ENABLE) &&
	    !is_srt_comm_port(comm_port_node->hrt_type)) {
		mmqos_dbg(mmqos->dev, log_bw, "ignore not SW mode comm port:%#x", src->id);
		return;
	}

	if ((mmqos_state & DPC_ENABLE) &&
	    is_disp_comm_port(comm_port_node->hrt_type)) {
		/* display bw should be only write on the on table
		 * other mm users need to write on & off table.
		 * so we need to record display chnn bw
		 */
		mmqos->disp_bw->disp_srt_r_bw[comm_id][chnn_id] -= comm_port_node->old_avg_r_bw;
		mmqos->disp_bw->disp_srt_w_bw[comm_id][chnn_id] -= comm_port_node->old_avg_w_bw;
		mmqos->disp_bw->disp_hrt_r_bw[comm_id][chnn_id] -= comm_port_node->old_peak_r_bw;
		mmqos->disp_bw->disp_hrt_w_bw[comm_id][chnn_id] -= comm_port_node->old_peak_w_bw;
		mmqos->disp_bw->disp_srt_r_bw[comm_id][chnn_id] += src->v2_avg_r_bw;
		mmqos->disp_bw->disp_srt_w_bw[comm_id][chnn_id] += src->v2_avg_w_bw;
		mmqos->disp_bw->disp_hrt_r_bw[comm_id][chnn_id] += src->v2_peak_r_bw;
		mmqos->disp_bw->disp_hrt_w_bw[comm_id][chnn_id] += src->v2_peak_w_bw;
	}

	mmqos->chn_bw->v2_chn_hrt_w_bw[comm_id][chnn_id] -= comm_port_node->old_peak_w_bw;
	mmqos->chn_bw->v2_chn_hrt_r_bw[comm_id][chnn_id] -= comm_port_node->old_peak_r_bw;
	mmqos->chn_bw->v2_chn_srt_w_bw[comm_id][chnn_id] -= comm_port_node->old_avg_w_bw;
	mmqos->chn_bw->v2_chn_srt_r_bw[comm_id][chnn_id] -= comm_port_node->old_avg_r_bw;
	mmqos->chn_bw->v2_chn_hrt_w_bw[comm_id][chnn_id] += src->v2_peak_w_bw;
	mmqos->chn_bw->v2_chn_hrt_r_bw[comm_id][chnn_id] += src->v2_peak_r_bw;
	mmqos->chn_bw->v2_chn_srt_w_bw[comm_id][chnn_id] += src->v2_avg_w_bw;
	mmqos->chn_bw->v2_chn_srt_r_bw[comm_id][chnn_id] += src->v2_avg_r_bw;

	if (comm_port_node->hrt_type == HRT_DISP &&
	    mmqos->dual_pipe_enable) {
		half_hrt_r = (src->v2_peak_r_bw / 2);
		mmqos->chn_bw->v2_chn_hrt_r_bw[comm_id][chnn_id] -= half_hrt_r;
		if (mmqos_state & DPC_ENABLE)
			mmqos->disp_bw->disp_hrt_r_bw[comm_id][chnn_id] -= half_hrt_r;
	} else {
		half_hrt_r = (src->v2_peak_r_bw);
	}

	comm_port_node->old_peak_w_bw = src->v2_peak_w_bw;
	comm_port_node->old_peak_r_bw = half_hrt_r;
	comm_port_node->old_avg_w_bw = src->v2_avg_w_bw;
	comm_port_node->old_avg_r_bw = src->v2_avg_r_bw;

#ifdef ENABLE_INTERCONNECT_V1
	if (mmqos->chn_bw->chn_hrt_w_bw[comm_id][chnn_id] !=
	    mmqos->chn_bw->v2_chn_hrt_w_bw[comm_id][chnn_id] ||
	    mmqos->chn_bw->chn_hrt_r_bw[comm_id][chnn_id] !=
	    mmqos->chn_bw->v2_chn_hrt_r_bw[comm_id][chnn_id] ||
	    mmqos->chn_bw->chn_srt_w_bw[comm_id][chnn_id] !=
	    mmqos->v2_chn_srt_w_bw[comm_id][chnn_id] ||
	    mmqos->chn_bw->chn_srt_r_bw[comm_id][chnn_id] !=
	    mmqos->chn_bw->v2_chn_srt_r_bw[comm_id][chnn_id]) {
		mmqos_dbg(mmqos->dev, log_bw,
			  "[new]v1_hrt_w_bw:%d  v1_hrt_r_bw:%d v1_srt_w_bw:%d v1_srt_r_bw:%d",
			  mmqos->chn_bw->chn_hrt_w_bw[comm_id][chnn_id],
			  mmqos->chn_bw->chn_hrt_r_bw[comm_id][chnn_id],
			  mmqos->chn_bw->chn_srt_w_bw[comm_id][chnn_id],
			  mmqos->chn_bw->chn_srt_r_bw[comm_id][chnn_id]);

		mmqos_dbg(mmqos->dev, log_bw,
			  "[new]v2_hrt_w_bw:%d  v2_hrt_r_bw:%d v2_srt_w_bw:%d v2_srt_r_bw:%d",
			  mmqos->chn_bw->v2_chn_hrt_w_bw[comm_id][chnn_id],
			  mmqos->chn_bw->v2_chn_hrt_r_bw[comm_id][chnn_id],
			  mmqos->chn_bw->v2_chn_srt_w_bw[comm_id][chnn_id],
			  mmqos->chn_bw->v2_chn_srt_r_bw[comm_id][chnn_id]);
	}
#endif

	mmqos->chn_bw->chn_hrt_w_bw[comm_id][chnn_id] =
		mmqos->chn_bw->v2_chn_hrt_w_bw[comm_id][chnn_id];
	mmqos->chn_bw->chn_srt_w_bw[comm_id][chnn_id] =
		mmqos->chn_bw->v2_chn_srt_w_bw[comm_id][chnn_id];
	mmqos->chn_bw->chn_hrt_r_bw[comm_id][chnn_id] =
		mmqos->chn_bw->v2_chn_hrt_r_bw[comm_id][chnn_id];
	mmqos->chn_bw->chn_srt_r_bw[comm_id][chnn_id] =
		mmqos->chn_bw->v2_chn_srt_r_bw[comm_id][chnn_id];

	mmqos_dbg(mmqos->dev, log_v2_dbg,
		  "[new] hrt_w_bw:%d  hrt_r_bw:%d srt_w_bw:%d srt_r_bw:%d",
		  mmqos->chn_bw->chn_hrt_w_bw[comm_id][chnn_id],
		  mmqos->chn_bw->chn_hrt_r_bw[comm_id][chnn_id],
		  mmqos->chn_bw->chn_srt_w_bw[comm_id][chnn_id],
		  mmqos->chn_bw->chn_srt_r_bw[comm_id][chnn_id]);
}
EXPORT_SYMBOL_GPL(update_channel_bw);

static inline bool is_max_bw_to_max_ostdl_policy(struct icc_node *src)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 mmqos_state = mmqos->mmqos_state;

	if (mmqos_state & FORCE_BW_TO_OSTDL) {
		mmqos_err(mmqos->dev, "larb=%d port=%d use MTK_MAX_MMQOS_BW",
			  MTK_M4U_TO_LARB(src->id), MTK_M4U_TO_PORT(src->id));

		return false;
	} else {
		return (!(mmqos_state & DPC_ENABLE) && !(mmqos_state & CAM_NO_MAX_OSTDL));
	}
}

static int mtk_mmqos_set(struct icc_node *src, struct icc_node *dst)
{
	u32 comm_id, chnn_id, port_id;
	struct mtk_mmqos *mmqos = container_of(dst->provider,
					       struct mtk_mmqos, prov);
	struct common_port_node *comm_port_node;
	struct larb_port_node *larb_port_node;
	u32 mmqos_state = mmqos->mmqos_state;
	u32 r_hrt_ostdl = mmqos->r_hrt_ostdl;
	u32 w_hrt_ostdl = mmqos->w_hrt_ostdl;
	struct common_node *comm_node;
	struct larb_node *larb_node;
	u32 value = 1, t_bw, t_bw1;
#ifdef ENABLE_INTERCONNECT_V1
	u32 chn_srt_r_bw, chn_hrt_r_bw, old_avg_bw, old_peak_bw;
#endif
	MMQOS_SYSTRACE_BEGIN("%s %s->%s\n", __func__, src->name, dst->name);
	switch (NODE_TYPE(dst->id)) {
	case MTK_MMQOS_NODE_COMMON:
		comm_node = (struct common_node *)dst->data;
#ifdef ENABLE_INTERCONNECT_V2
		comm_port_node = (struct common_port_node *)src->data;
		comm_id = MASK_4(comm_port_node->channel_v2 >> CHNN_BW_UNIT_SHIFT);
		chnn_id = MASK_4(comm_port_node->channel_v2);
		if (chnn_id) {
			chnn_id -= 1;
			update_channel_bw(comm_id, chnn_id, src);

			record_chn_bw(comm_id, chnn_id,
				      mmqos->chn_bw->chn_srt_r_bw[comm_id][chnn_id],
				      mmqos->chn_bw->chn_srt_w_bw[comm_id][chnn_id],
				      mmqos->chn_bw->chn_hrt_r_bw[comm_id][chnn_id],
				      mmqos->chn_bw->chn_hrt_w_bw[comm_id][chnn_id]);

		}
#endif
		if (!comm_node)
			break;

		if (mmqos_state & DVFSRC_ENABLE) {
			set_comm_icc_bw(comm_node);
			update_hrt_bw(mmqos);
		}
		break;
	case MTK_MMQOS_NODE_COMMON_PORT:
		comm_port_node = (struct common_port_node *)dst->data;
		larb_node = (struct larb_node *)src->data;

		if (!comm_port_node || !larb_node)
			break;

		comm_id = MASK_4(larb_node->channel >> CHNN_BW_UNIT_SHIFT);
		chnn_id = MASK_4(larb_node->channel_v2);

		if ((mmqos_state & DISP_BY_LARB_ENABLE) == 0 &&
		    (src->id == mmqos->disp_virt_larbs[1] ||
		     src->id == mmqos->disp_virt_larbs[2])) {
			mmqos_dbg(mmqos->dev, log_bw, "ignore larb%d", src->id);
			break;
		}

		record_last_larb(src->id, src->avg_bw, src->peak_bw);

		if (chnn_id) {
#ifdef ENABLE_INTERCONNECT_V1
			chnn_id -= 1;
			if (mmqos_state & DISP_BY_LARB_ENABLE &&
			    src->id == mmqos->disp_virt_larbs[0])
				mmqos_dbg(mmqos->dev, log_bw, "ignore larb%d", src->id);
			else if (larb_node->is_write) {
				mmqos->chn_bw->chn_hrt_w_bw[comm_id][chnn_id] -=
					larb_node->old_peak_bw;
				mmqos->chn_bw->chn_srt_w_bw[comm_id][chnn_id] -=
					larb_node->old_avg_bw;
				mmqos->chn_bw->chn_hrt_w_bw[comm_id][chnn_id] +=
					src->peak_bw;
				mmqos->chn_bw->chn_srt_w_bw[comm_id][chnn_id] +=
					src->avg_bw;
				larb_node->old_peak_bw = src->peak_bw;
				larb_node->old_avg_bw = src->avg_bw;
			} else {
				if (comm_port_node->hrt_type == HRT_DISP &&
				    mmqos->dual_pipe_enable) {
					mmqos->chn_hrt_r_bw[comm_id][chnn_id] -=
						larb_node->old_peak_bw;
					mmqos->chn_hrt_r_bw[comm_id][chnn_id] += (src->peak_bw / 2);
					larb_node->old_peak_bw = (src->peak_bw / 2);
				} else {
					mmqos->chn_hrt_r_bw[comm_id][chnn_id] -=
						larb_node->old_peak_bw;
					mmqos->chn_hrt_r_bw[comm_id][chnn_id] += src->peak_bw;
					larb_node->old_peak_bw = src->peak_bw;
				}

				mmqos->chn_bw->chn_srt_r_bw[comm_id][chnn_id] -=
					larb_node->old_avg_bw;
				mmqos->chn_bw->chn_srt_r_bw[comm_id][chnn_id] += src->avg_bw;
				larb_node->old_avg_bw = src->avg_bw;

				chn_srt_r_bw = mmqos->chn_bw->chn_srt_r_bw[comm_id][chnn_id];
				chn_hrt_r_bw = mmqos->chn_bw->chn_hrt_r_bw[comm_id][chnn_id]
				mmqos_dbg(mmqos->dev, log_bw,
					  "comm=%d chnn=%d larb=%d avg:%d peak:%d s_r:%d h_r:%d",
					  comm_id, chnn_id, LARB_ID(src->id),
					  icc_to_MBps(src->avg_bw), icc_to_MBps(src->peak_bw),
					  icc_to_MBps(chn_srt_r_bw), icc_to_MBps(chn_hrt_r_bw);
			}
#endif
		}

		mutex_lock(&comm_port_node->bw_lock);
#ifdef ENABLE_INTERCONNECT_V1
		mmqos_dbg(mmqos->dev, log_v2_dbg,
			  "[mmqos][MTK_MMQOS_NODE_COMMON_PORT] v1_mix:%d v2_mix:%d node_name:%s",
			  comm_port_node->base->mix_bw, dst->v2_mix_bw, dst->name);

		if (comm_port_node->latest_mix_bw == comm_port_node->base->mix_bw &&
		    comm_port_node->latest_peak_bw == dst->peak_bw &&
		    comm_port_node->latest_avg_bw == dst->avg_bw) {
			mutex_unlock(&comm_port_node->bw_lock);
			break;
		}

		comm_port_node->latest_mix_bw = comm_port_node->base->mix_bw;
#endif
#ifdef ENABLE_INTERCONNECT_V2
		mmqos_dbg(mmqos->dev, log_v2_dbg,
			  "mix,peak,avg:%u,%llu,%u->dst:%u,%u,%u node_name:%s",
			  comm_port_node->latest_mix_bw, comm_port_node->latest_peak_bw,
			  comm_port_node->latest_avg_bw, dst->v2_mix_bw, dst->peak_bw,
			  dst->avg_bw, dst->name);

		if (comm_port_node->latest_mix_bw == dst->v2_mix_bw &&
		    comm_port_node->latest_peak_bw == dst->peak_bw &&
		    comm_port_node->latest_avg_bw == dst->avg_bw) {
			mutex_unlock(&comm_port_node->bw_lock);
			break;
		}

		comm_port_node->latest_mix_bw = dst->v2_mix_bw;
#endif
		comm_port_node->latest_peak_bw = dst->peak_bw;
		comm_port_node->latest_avg_bw = dst->avg_bw;
		port_id = MASK_8(dst->id);

		if (mmqos_state & BWL_ENABLE)
			mmqos_update_comm_bw(comm_port_node->larb_dev,
					     port_id, comm_port_node->common->freq,
					     icc_to_MBps(comm_port_node->latest_mix_bw),
					     icc_to_MBps(comm_port_node->latest_peak_bw),
					     mmqos->qos_bound,
					     comm_port_node->hrt_type == HRT_MAX_BWL);

		mmqos_dbg(mmqos->dev, log_bw, "enable comm ostdl:%d, report_bw_larbs:%d",
			  mmqos_state & COMM_OSTDL_ENABLE, larb_node->is_report_bw_larbs);

		if ((mmqos_state & COMM_OSTDL_ENABLE) &&
		    larb_node->is_report_bw_larbs) {
			if (mmqos_state & VCODEC_BW_BYPASS &&
			    comm_port_node->hrt_type == SRT_VDEC) {
				mmqos_dbg(mmqos->dev, log_bw,
					  "ignore SRT_VDEC comm port:%#x OSTDL", dst->id);
			} else if (mmqos_state & VCODEC_BW_BYPASS &&
				 comm_port_node->hrt_type == SRT_VENC) {
				mmqos_dbg(mmqos->dev, log_bw,
					  "ignore SRT_VENC comm port:%#x OSTDL", dst->id);
			} else {
				mmqos_dbg(mmqos->dev, log_bw,
					  "comm=%d port=%d larb=%d avg_bw:%d peak_bw:%d",
					  comm_id, MASK_8(dst->id), LARB_ID(src->id),
					  icc_to_MBps(src->avg_bw),
					  icc_to_MBps(src->peak_bw));

				mmqos_update_comm_ostdl(comm_port_node->larb_dev,
							port_id, mmqos->max_ratio, src);
			}
		}

		comm_id = COMM_PORT_COMM_ID(dst->id);

		if (port_id != VIRT_COMM_PORT_ID)
			chnn_id = comm_port_node->channel - 1;

#ifdef ENABLE_INTERCONNECT_V1
		mmqos_dbg(mmqos->dev, log_bw,
			  "comm %d port %d chnn %d larb %d %d %d latest %d %llu chn %d %d %d %d",
			  comm_id, port_id, chnn_id, LARB_ID(src->id),
			  icc_to_MBps(src->avg_bw),
			  icc_to_MBps(src->peak_bw),
			  icc_to_MBps(comm_port_node->latest_avg_bw),
			  icc_to_MBps(comm_port_node->latest_peak_bw),
			  icc_to_MBps(mmqos->chn_bw->chn_srt_r_bw[comm_id][chnn_id]),
			  icc_to_MBps(mmqos->chn_bw->chn_srt_w_bw[comm_id][chnn_id]),
			  icc_to_MBps(mmqos->chn_bw->chn_hrt_r_bw[comm_id][chnn_id]),
			  icc_to_MBps(mmqos->chn_bw->chn_hrt_w_bw[comm_id][chnn_id]));
#endif
		record_comm_port_bw(comm_id, port_id, LARB_ID(src->id),
				    src->avg_bw, src->peak_bw,
				    comm_port_node->latest_avg_bw,
				    comm_port_node->latest_peak_bw);

#ifdef ENABLE_INTERCONNECT_V1
		record_chn_bw(comm_id, chnn_id,
			      mmqos->chn_bw->chn_srt_r_bw[comm_id][chnn_id],
			      mmqos->chn_bw->chn_srt_w_bw[comm_id][chnn_id],
			      mmqos->chn_bw->chn_hrt_r_bw[comm_id][chnn_id],
			      mmqos->chn_bw->chn_hrt_w_bw[comm_id][chnn_id]);
#endif
		mutex_unlock(&comm_port_node->bw_lock);

		break;
	case MTK_MMQOS_NODE_LARB:
		larb_port_node = (struct larb_port_node *)src->data;
		larb_node = (struct larb_node *)dst->data;

		if (!larb_port_node || !larb_node || !larb_node->larb_dev)
			break;

		/* update channel BW */
		comm_id = MASK_4(larb_port_node->channel >> CHNN_BW_UNIT_SHIFT);
		chnn_id = MASK_4(larb_port_node->channel);

#ifdef ENABLE_INTERCONNECT_V1
		if (chnn_id) {
			chnn_id -= 1;
			old_peak_bw = larb_port_node->old_peak_bw;
			old_avg_bw = larb_port_node->old_avg_bw;
			if (larb_port_node->is_write) {
				mmqos->chn_bw->chn_hrt_w_bw[comm_id][chnn_id] -= old_peak_bw;
				mmqos->chn_bw->chn_srt_w_bw[comm_id][chnn_id] -= old_avg_bw;
				mmqos->chn_bw->chn_hrt_w_bw[comm_id][chnn_id] += src->peak_bw;
				mmqos->chn_bw->chn_srt_w_bw[comm_id][chnn_id] += src->avg_bw;
				larb_port_node->old_peak_bw = src->peak_bw;
				larb_port_node->old_avg_bw = src->avg_bw;
			} else {
				mmqos->chn_bw->chn_hrt_r_bw[comm_id][chnn_id] -= old_peak_bw;
				mmqos->chn_bw->chn_srt_r_bw[comm_id][chnn_id] -= old_avg_bw;
				mmqos->chn_bw->chn_hrt_r_bw[comm_id][chnn_id] += src->peak_bw;
				mmqos->chn_bw->chn_srt_r_bw[comm_id][chnn_id] += src->avg_bw;
				larb_port_node->old_peak_bw = src->peak_bw;
				larb_port_node->old_avg_bw = src->avg_bw;
			}
		}

		mmqos_dbg(mmqos->dev, log_v2_dbg,
			  "[MTK_MMQOS_NODE_LARB] v1_mix:%d v2_mix:%d node_name:%s",
			  larb_port_node->base->mix_bw, src->v2_mix_bw, src->name);

		if (larb_port_node->base->mix_bw) {
			value = SHIFT_ROUND(icc_to_MBps(larb_port_node->base->mix_bw),
					    larb_port_node->bw_ratio);

			if (src->peak_bw)
				value = SHIFT_ROUND(value * 3, 1);
		} else {
			larb_port_node->is_max_ostd = false;
		}

		if (value > mmqos->max_ratio || larb_port_node->is_max_ostd)
			value = mmqos->max_ratio;
#endif

#ifdef ENABLE_INTERCONNECT_V2
		if (icc_to_MBps(src->v2_mix_bw)) {
			value = SHIFT_ROUND(icc_to_MBps(src->v2_mix_bw), larb_port_node->bw_ratio);

			if (src->peak_bw) {
				if ((larb_port_node->is_write && w_hrt_ostdl == HRT_OSTDL_1_5) ||
				    (!larb_port_node->is_write && r_hrt_ostdl == HRT_OSTDL_1_5))
					value = SHIFT_ROUND(value * 3, 1);

				if ((larb_port_node->is_write && w_hrt_ostdl == HRT_OSTDL_2) ||
				    (!larb_port_node->is_write && r_hrt_ostdl == HRT_OSTDL_2))
					value = value * 2;
			}
		} else {
			src->v2_max_ostd = false;
		}

		if (value > mmqos->max_ratio) {
			if (value > mmqos->max_ratio)
				mmqos_dbg(larb_node->larb_dev, log_bw,
					  "larb=%d port=%d avg_bw:%d peak_bw:%d mix_bw:%d ostd=%#x",
					  MTK_M4U_TO_LARB(src->id), MTK_M4U_TO_PORT(src->id),
					  icc_to_MBps(larb_port_node->base->icc_node->avg_bw),
					  icc_to_MBps(larb_port_node->base->icc_node->peak_bw),
					  icc_to_MBps(src->v2_mix_bw), value);

			value = mmqos->max_ratio;
		}

		if (src->v2_max_ostd && is_max_bw_to_max_ostdl_policy(src)) {
			mmqos_dbg(mmqos->dev, log_bw, "larb=%d port=%d use max_disp_ostdl=%#x",
				  MTK_M4U_TO_LARB(src->id), MTK_M4U_TO_PORT(src->id),
				  mmqos->max_disp_ostdl);

			value = mmqos->max_disp_ostdl;
		}
#endif
		if (mmqos_state & OSTD_ENABLE) {
			t_bw = icc_to_MBps(larb_port_node->base->icc_node->avg_bw);
			t_bw1 = icc_to_MBps(larb_port_node->base->icc_node->peak_bw);
			record_larb_port_bw_ostdl(MTK_M4U_TO_LARB(src->id),
						  MTK_M4U_TO_PORT(src->id),
						  t_bw, t_bw1, icc_to_MBps(src->v2_mix_bw), value);

			if (mmqos_state & REAL_TIME_PERM_ENABLE) {
				if (larb_port_node->base->icc_node->peak_bw)
					mtk_smi_set_hrt_perm(larb_node->larb_dev,
							     MTK_M4U_TO_PORT(src->id), true);
				else
					mtk_smi_set_hrt_perm(larb_node->larb_dev,
							     MTK_M4U_TO_PORT(src->id), false);
			}

			mtk_smi_larb_bw_set(larb_node->larb_dev, MTK_M4U_TO_PORT(src->id), value);
		}

		mmqos_dbg(larb_node->larb_dev, log_bw,
			  "larb=%d port=%d avg_bw:%d peak_bw:%d mix_bw:%d ostd=%#x",
			  MTK_M4U_TO_LARB(src->id), MTK_M4U_TO_PORT(src->id),
			  icc_to_MBps(larb_port_node->base->icc_node->avg_bw),
			  icc_to_MBps(larb_port_node->base->icc_node->peak_bw),
			  icc_to_MBps(src->v2_mix_bw), value);

		record_last_larb_port(src->id, larb_port_node->base->icc_node->avg_bw,
				      larb_port_node->base->icc_node->peak_bw);
		break;
	default:
		break;
	}

	MMQOS_SYSTRACE_END();

	return 0;
}

static int mtk_mmqos_aggregate(struct icc_node *node, u32 tag, u32 avg_bw, u32 peak_bw,
			       u32 *agg_avg, u32 *agg_peak)
{
	struct mmqos_base_node *base_node = NULL;
	struct larb_port_node *larb_port_node;
	u32 mix_bw = peak_bw;

	if (!node || !node->data)
		return 0;

	MMQOS_SYSTRACE_BEGIN("%s %s\n", __func__, node->name);

	switch (NODE_TYPE(node->id)) {
	case MTK_MMQOS_NODE_LARB_PORT:
		larb_port_node = (struct larb_port_node *)node->data;
		base_node = larb_port_node->base;

		if (peak_bw) {
			if (peak_bw == MTK_MMQOS_MAX_BW) {
				larb_port_node->is_max_ostd = true;
				mix_bw = max_t(u32, avg_bw, 1000);
			} else {
				mix_bw = peak_bw;
			}
		}
		break;
	case MTK_MMQOS_NODE_COMMON_PORT:
		base_node = ((struct common_port_node *)node->data)->base;
		break;
	default:
		return 0;
	}

	if (base_node) {
		if (*agg_avg == 0 && *agg_peak == 0)
			base_node->mix_bw = 0;

		base_node->mix_bw += peak_bw ? mix_bw : avg_bw;
	}

	*agg_avg += avg_bw;

	if (peak_bw == MTK_MMQOS_MAX_BW)
		*agg_peak += 1000; /* for BWL soft mode */
	else
		*agg_peak += peak_bw;

	MMQOS_SYSTRACE_END();

	return 0;
}

static bool mtk_mmqos_path_is_write(struct icc_node *node)
{
	struct larb_port_node *larb_port_node = NULL;
	struct larb_node *larb_node = NULL;

	switch (NODE_TYPE(node->id)) {
	case MTK_MMQOS_NODE_LARB_PORT:
		larb_port_node = (struct larb_port_node *)node->data;

		if (larb_port_node->is_write) {
			mmqos_dbg(larb_node->larb_dev, log_v2_dbg,
				  "[port] node_id:0x%x is_write:%d",
				  node->id, larb_port_node->is_write);
			return true;
		}

		mmqos_dbg(larb_node->larb_dev, log_v2_dbg, "[port] node_id:0x%x is_write:%d",
			  node->id, larb_port_node->is_write);
		break;
	case MTK_MMQOS_NODE_LARB:
		larb_node = (struct larb_node *)node->data;

		if (larb_node->is_write) {
			mmqos_dbg(larb_node->larb_dev, log_v2_dbg,
				  "[larb] node_id:0x%x is_write:%d",
				  node->id, larb_node->is_write);
			return true;
		}

		mmqos_dbg(larb_node->larb_dev, log_v2_dbg, "[larb] node_id:0x%x is_write:%d",
			  node->id, larb_node->is_write);
		break;
	default:
		break;
	}

	return false;
}

static struct icc_node *mtk_mmqos_xlate(struct of_phandle_args *spec, void *data)
{
	struct icc_onecell_data *icc_data;
	s32 i;

	if (!spec || !data)
		return ERR_PTR(-EPROBE_DEFER);

	icc_data = (struct icc_onecell_data *)data;

	for (i = 0; i < icc_data->num_nodes; i++)
		if (icc_data->nodes[i]->id == spec->args[0])
			return icc_data->nodes[i];

	pr_notice("%s: invalid index %u\n", __func__, spec->args[0]);

	return ERR_PTR(-EINVAL);
}

static void larb_port_ostdl_dump(struct seq_file *file, u32 larb_id, u32 i, struct mtk_mmqos *mmqos)
{
	u64 rem_nsec;
	u64 ts;

	ts = mmqos->larb_port_bw_rec->time[larb_id][i];
	rem_nsec = do_div(ts, 1000000000);

	if (ts == 0 && mmqos->larb_port_bw_rec->port_id[larb_id][i] == 0 &&
	    mmqos->larb_port_bw_rec->avg_bw[larb_id][i] == 0 &&
	    mmqos->larb_port_bw_rec->peak_bw[larb_id][i] == 0 &&
	    mmqos->larb_port_bw_rec->ostdl[larb_id][i] == 0)
		return;

	seq_printf(file, "[%5llu.%06llu] larb%2d port%2d %8d %8d %8d %8d\n",
		   (u64)ts, rem_nsec / 1000, larb_id,
		   mmqos->larb_port_bw_rec->port_id[larb_id][i],
		   mmqos->larb_port_bw_rec->avg_bw[larb_id][i],
		   mmqos->larb_port_bw_rec->peak_bw[larb_id][i],
		   mmqos->larb_port_bw_rec->mix_bw[larb_id][i],
		   mmqos->larb_port_bw_rec->ostdl[larb_id][i]);
}

static void comm_port_bw_dump(struct seq_file *file, u32 comm_id,
			      u32 port_id, u32 i, struct mtk_mmqos *mmqos)
{
	u64 rem_nsec;
	u64 ts;

	ts = mmqos->comm_port_bw_rec->time[comm_id][port_id][i];
	rem_nsec = do_div(ts, 1000000000);

	if (ts == 0 &&
	    mmqos->comm_port_bw_rec->avg_bw[comm_id][port_id][i] == 0 &&
	    mmqos->comm_port_bw_rec->peak_bw[comm_id][port_id][i] == 0 &&
	    mmqos->comm_port_bw_rec->l_avg_bw[comm_id][port_id][i] == 0 &&
	    mmqos->comm_port_bw_rec->l_peak_bw[comm_id][port_id][i] == 0)
		return;

	seq_printf(file, "[%5llu.%06llu] comm%d port%d larb%2d %8d %8d %8d %8d\n",
		   (u64)ts, rem_nsec / 1000, comm_id, port_id,
		   mmqos->comm_port_bw_rec->larb_id[comm_id][port_id][i],
		   icc_to_MBps(mmqos->comm_port_bw_rec->avg_bw[comm_id][port_id][i]),
		   icc_to_MBps(mmqos->comm_port_bw_rec->peak_bw[comm_id][port_id][i]),
		   icc_to_MBps(mmqos->comm_port_bw_rec->l_avg_bw[comm_id][port_id][i]),
		   icc_to_MBps(mmqos->comm_port_bw_rec->l_peak_bw[comm_id][port_id][i]));
}

static void chn_bw_dump(struct seq_file *file, u32 comm_id, u32 chnn_id,
			u32 i, struct mtk_mmqos *mmqos)
{
	u64 rem_nsec;
	u64 ts;

	ts = mmqos->chn_bw_rec->time[comm_id][chnn_id][i];
	rem_nsec = do_div(ts, 1000000000);

	seq_printf(file, "[%5llu.%06llu] comm%d_%d %8d %8d %8d %8d\n",
		   (u64)ts, rem_nsec / 1000, comm_id, chnn_id,
		   icc_to_MBps(mmqos->chn_bw_rec->srt_r_bw[comm_id][chnn_id][i]),
		   icc_to_MBps(mmqos->chn_bw_rec->srt_w_bw[comm_id][chnn_id][i]),
		   icc_to_MBps(mmqos->chn_bw_rec->hrt_r_bw[comm_id][chnn_id][i]),
		   icc_to_MBps(mmqos->chn_bw_rec->hrt_w_bw[comm_id][chnn_id][i]));
}

static void hrt_bw_dump(struct seq_file *file, u32 i, struct mtk_mmqos *mmqos)
{
	u64 rem_nsec;
	u64 ts;

	ts = mmqos->hrt->hrt_rec.time[i];
	rem_nsec = do_div(ts, 1000000000);

	seq_printf(file, "[%5llu.%06llu]     %8d\n", (u64)ts, rem_nsec / 1000,
		   mmqos->hrt->hrt_rec.avail_hrt[i]);
}

static void larb_port_ostdl_full_dump(struct seq_file *file,
				      u32 larb_id, struct mtk_mmqos *mmqos)
{
	u32 i, start;

	start = mmqos->larb_port_bw_rec->idx[larb_id];

	for (i = start; i < RECORD_NUM; i++)
		larb_port_ostdl_dump(file, larb_id, i, mmqos);

	for (i = 0; i < start; i++)
		larb_port_ostdl_dump(file, larb_id, i, mmqos);
}

static void comm_port_bw_full_dump(struct seq_file *file,
				   u32 comm_id, u32 port_id, struct mtk_mmqos *mmqos)
{
	u32 i, start;

	start = mmqos->comm_port_bw_rec->idx[comm_id][port_id];

	for (i = start; i < RECORD_NUM; i++)
		comm_port_bw_dump(file, comm_id, port_id, i, mmqos);

	for (i = 0; i < start; i++)
		comm_port_bw_dump(file, comm_id, port_id, i, mmqos);
}

static void chn_bw_full_dump(struct seq_file *file, u32 comm_id,
			     u32 chnn_id, struct mtk_mmqos *mmqos)
{
	u32 i, start;

	start = mmqos->chn_bw_rec->idx[comm_id][chnn_id];

	for (i = start; i < RECORD_NUM; i++)
		chn_bw_dump(file, comm_id, chnn_id, i, mmqos);

	for (i = 0; i < start; i++)
		chn_bw_dump(file, comm_id, chnn_id, i, mmqos);
}

static void hrt_bw_full_dump(struct seq_file *file, struct mtk_mmqos *mmqos)
{
	struct hrt_record *rec = &mmqos->hrt->hrt_rec;
	u32 i, start;

	start = rec->idx;

	for (i = start; i < RECORD_NUM; i++)
		hrt_bw_dump(file, i, mmqos);

	for (i = 0; i < start; i++)
		hrt_bw_dump(file, i, mmqos);
}

static int mmqos_last_dump(struct seq_file *file, void *data)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u64 ts, ns;

	seq_puts(file, "last larb port:\n");

	ts = mmqos->last_rec->larb_port_update_time;
	ns = do_div(ts, 1000000000);

	seq_printf(file, "[%5llu.%06llu] %#x %u %u\n", (u64)ts, ns / 1000,
		   mmqos->last_rec->larb_port_node_id, mmqos->last_rec->larb_port_avg_bw,
		   mmqos->last_rec->larb_port_peak_bw);

	seq_puts(file, "last larb:\n");

	ts = mmqos->last_rec->larb_update_time;
	ns = do_div(ts, 1000000000);

	seq_printf(file, "[%5llu.%06llu] %#x %u %u", (u64)ts, ns / 1000,
		   mmqos->last_rec->larb_node_id, mmqos->last_rec->larb_avg_bw,
		   mmqos->last_rec->larb_peak_bw);

	return 0;
}

static int mmqos_last_debug_open(struct inode *inode, struct file *file)
{
	return single_open(file, mmqos_last_dump, inode->i_private);
}

static const struct proc_ops mmqos_last_debug_fops = {
	.proc_open = mmqos_last_debug_open,
	.proc_read = seq_read,
	.proc_lseek = seq_lseek,
	.proc_release = single_release,
};

static void mmpc_subsys_hw_mode_full_dump(struct seq_file *file, int sid, struct mtk_mmqos *mmqos)
{
	u32 mmpc_hw_bw_hrt = mmqos->mmpc_hw_bw_hrt;
	u32 mmpc_hw_bw = mmqos->mmpc_hw_bw;

	seq_printf(file, "\nsid:%d, Total HRT: %u, SRT: %u\n",
		   sid, read_register(mmpc_hw_bw_hrt + SUBSYS_HW_BW_HRT(sid)),
		   read_register(mmpc_hw_bw_hrt + SUBSYS_HW_BW_SRT(sid)));

	for (int i = 0; i < MAX_REG_VALUE_NUM; i++) {
		seq_printf(file, "i:%d, offset:%#x, value:%#x\n",
			   i, mmpc_hw_bw + SUBSYS_HW_BW_OFFSET(sid, i),
			   read_register(mmpc_hw_bw + SUBSYS_HW_BW_OFFSET(sid, i)));
	}
}

static void mmpc_total_bw_full_dump(struct seq_file *file, struct mtk_mmqos *mmqos)
{
	u32 mmpc_total_mmqos_bw = mmqos->mmpc_total_mmqos_bw;
	u32 mmpc_total_pmqos_bw = mmqos->mmpc_total_pmqos_bw;

	seq_printf(file, "\nTotal HRT: %u, SRT: %u\n",
		   read_register(mmpc_total_pmqos_bw),
		   read_register(mmpc_total_pmqos_bw + TOTAL_SRT_BW));

	for (int i = 0; i < MAX_BW_VALUE_NUM; i++) {
		seq_printf(file, "i:%d, offset:%#x, value:%u\n",
			   i, mmpc_total_mmqos_bw + TOTAL_BW(i),
			   read_register(mmpc_total_mmqos_bw + TOTAL_BW(i)));
	}
}

static void mmpc_dvfsrc_full_dump(struct seq_file *file, struct mtk_mmqos *mmqos)
{
	for (int sid = 0; sid < MAX_SUBSYS_NUM; sid++)
		mmpc_subsys_hw_mode_full_dump(file, sid, mmqos);

	mmpc_total_bw_full_dump(file, mmqos);
}

static int mmqos_bw_dump(struct seq_file *file, void *data)
{
	u32 comm_id = 0, chnn_id = 0, port_id = 0, larb_id = 0;
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 mmqos_state = mmqos->mmqos_state;

	seq_printf(file, "MMQoS HRT BW Dump: %8s\n",
		   "avail");

	hrt_bw_full_dump(file, mmqos);

	seq_printf(file, "MMQoS Channel BW Dump: %8s %8s %8s %8s\n", "s_r", "s_w", "h_r", "h_w");

	for (comm_id = 0; comm_id < MAX_RECORD_COMM_NUM; comm_id++) {
		for (chnn_id = 0; chnn_id < MMQOS_COMM_CHANNEL_NUM; chnn_id++)
			chn_bw_full_dump(file, comm_id, chnn_id, mmqos);
	}

	seq_printf(file, "MMQoS Common Port BW Dump:        %8s %8s %8s %8s\n",
		   "avg", "peak", "l_avg", "l_peak");

	for (comm_id = 0; comm_id < MAX_RECORD_COMM_NUM; comm_id++) {
		for (port_id = 0; port_id < MAX_RECORD_PORT_NUM; port_id++)
			comm_port_bw_full_dump(file, comm_id, port_id, mmqos);
	}

	seq_printf(file, "MMQoS OSTDL Dump r:%2d w:%2d   %8s %8s %8s %8s\n",
		   mmqos->r_hrt_ostdl, mmqos->w_hrt_ostdl, "avg_bw", "peak_bw", "mix_bw", "ostdl");

	for (larb_id = 0; larb_id < MAX_RECORD_LARB_NUM; larb_id++)
		larb_port_ostdl_full_dump(file, larb_id, mmqos);

	if (mmqos_state & MMPC_ENABLE)
		mmpc_dvfsrc_full_dump(file, mmqos);

	return 0;
}

static int mmqos_debug_opp_open(struct inode *inode, struct file *file)
{
	return single_open(file, mmqos_bw_dump, inode->i_private);
}

static const struct proc_ops mmqos_debug_fops = {
	.proc_open = mmqos_debug_opp_open,
	.proc_read = seq_read,
	.proc_lseek = seq_lseek,
	.proc_release = single_release,
};

int mtk_mmqos_probe(struct platform_device *pdev)
{
	struct mtk_mmqos *mmqos;
	struct of_phandle_iterator it;
	struct icc_onecell_data *data;
	struct icc_node *node, *temp;
	struct mmqos_base_node *base_node;
	struct common_node *comm_node;
	struct common_port_node *comm_port_node;
	struct larb_node *larb_node;
	struct larb_port_node *larb_port_node;
	struct mtk_smi_larb_iommu *larb_imu[MTK_LARB_NR_MAX];
#if IS_ENABLED(CONFIG_MTK_DRAMC) && IS_ENABLED(CONFIG_MTK_EMI)
	int i, j, id, num_larbs = 0, ret, ddr_type, max_freq, chn_cnt;
#else
	int i, j, id, num_larbs = 0, ret;
#endif
	const struct mtk_mmqos_desc *mmqos_desc;
	const struct mtk_node_desc *node_desc;
	struct device *dev_root;
	struct device *larb_dev;
	struct device_node *np;
#if IS_ENABLED(CONFIG_MTK_DVFSRC)
	struct platform_device *comm_pdev, *larb_pdev;
#else
	struct platform_device *larb_pdev;
#endif
	struct proc_dir_entry *dir, *proc, *last_proc;
	int ai, aj;

	mmqos = devm_kzalloc(&pdev->dev, sizeof(*mmqos), GFP_KERNEL);
	if (!mmqos) {
		dev_err(&pdev->dev, "alloc mmqos(%lu) fail.\n", sizeof(*mmqos));
		return -ENOMEM;
	}

	mmqos->pdev = pdev;
	mmqos->dev = &pdev->dev;

	for (i = 0; i < MTK_LARB_NR_MAX; i++) {
		larb_imu[i] = devm_kzalloc(&pdev->dev, sizeof(struct mtk_smi_larb_iommu),
					   GFP_KERNEL);
		if (!larb_imu[i]) {
			mmqos_err(&pdev->dev, "alloc larb_imu[%d](%lu) fail.\n",
				  i, sizeof(struct mtk_smi_larb_iommu));
			ret = -ENOMEM;
			goto err;
		}
	}

	mmqos->last_rec = devm_kzalloc(&pdev->dev, sizeof(struct last_record), GFP_KERNEL);
	if (!mmqos->last_rec) {
		mmqos_err(&pdev->dev, "alloc last_rec(%lu) fail.\n", sizeof(struct last_record));
		ret = -ENOMEM;
		goto err;
	}

	mmqos->chn_bw_rec = devm_kzalloc(&pdev->dev, sizeof(struct chn_bw_record), GFP_KERNEL);
	if (!mmqos->chn_bw_rec) {
		mmqos_err(&pdev->dev, "alloc chn_bw_rec(%lu) fail.\n",
			  sizeof(struct chn_bw_record));
		ret = -ENOMEM;
		goto err;
	}

	mmqos->comm_port_bw_rec = devm_kzalloc(&pdev->dev, sizeof(struct comm_port_bw_record),
					       GFP_KERNEL);
	if (!mmqos->comm_port_bw_rec) {
		mmqos_err(&pdev->dev, "alloc comm_port_bw_record(%lu) fail.\n",
			  sizeof(struct comm_port_bw_record));
		ret = -ENOMEM;
		goto err;
	}

	mmqos->larb_port_bw_rec = devm_kzalloc(&pdev->dev, sizeof(struct larb_port_bw_record),
					       GFP_KERNEL);
	if (!mmqos->larb_port_bw_rec) {
		mmqos_err(&pdev->dev, "alloc larb_port_bw_record(%lu) fail.\n",
			  sizeof(struct larb_port_bw_record));
		ret = -ENOMEM;
		goto err;
	}

	mmqos->disp_bw = devm_kzalloc(&pdev->dev, sizeof(struct disp_bw), GFP_KERNEL);
	if (!mmqos->disp_bw) {
		mmqos_err(&pdev->dev, "alloc disp_bw(%lu) fail.\n", sizeof(struct disp_bw));
		ret = -ENOMEM;
		goto err;
	}

	mmqos->chn_bw = devm_kzalloc(&pdev->dev, sizeof(struct chn_bw), GFP_KERNEL);
	if (!mmqos->chn_bw) {
		mmqos_err(&pdev->dev, "alloc chn_bw(%lu) fail.\n", sizeof(struct chn_bw));
		ret = -ENOMEM;
		goto err;
	}

	of_for_each_phandle(&it, ret, pdev->dev.of_node, "mediatek,larbs-supply", NULL, 0) {
		np = of_node_get(it.node);
		if (!of_device_is_available(np))
			continue;

		larb_pdev = of_find_device_by_node(np);
		dev_root = bus_get_dev_root(pdev->dev.bus);
		if (!larb_pdev && dev_root) {
			larb_pdev = of_platform_device_create(np, NULL, dev_root);
			put_device(dev_root);
			if (!larb_pdev || !larb_pdev->dev.driver) {
				of_node_put(np);
				return -EPROBE_DEFER;
			}
		}

		if (of_property_read_u32(np, "mediatek,larb-id", &id))
			id = num_larbs;

		larb_imu[id]->dev = &larb_pdev->dev;
		num_larbs += 1;
	}

	INIT_LIST_HEAD(&mmqos->comm_list);
	INIT_LIST_HEAD(&mmqos->prov.nodes);
	mmqos->prov.set = mtk_mmqos_set;
	mmqos->prov.aggregate = mtk_mmqos_aggregate;
	mmqos->prov.path_is_write = mtk_mmqos_path_is_write;
	mmqos->prov.xlate = mtk_mmqos_xlate;
	mmqos->prov.dev = &pdev->dev;

	ret = mtk_icc_provider_add(&mmqos->prov);
	if (ret) {
		mmqos_err(&pdev->dev, "mtk_icc_provider_add failed:%d\n", ret);
		ret = -EINVAL;
		goto err;
	}

	mmqos_desc = (struct mtk_mmqos_desc *)of_device_get_match_data(&pdev->dev);
	if (!mmqos_desc) {
		ret = -EINVAL;
		goto err;
	}

	freq_mode = mmqos_desc->freq_mode ? mmqos_desc->freq_mode : freq_mode;
	mmqos_dbg(mmqos->dev, log_bw, "freq_mode:%d", freq_mode);

	data = devm_kzalloc(&pdev->dev, sizeof(*data) + mmqos_desc->num_nodes * sizeof(node),
			    GFP_KERNEL);
	if (!data) {
		mmqos_err(&pdev->dev, "alloc data(%lu) fail.\n",
			  sizeof(*data) + mmqos_desc->num_nodes * sizeof(node));
		ret = -ENOMEM;
		goto err;
	}

	for (i = 0; i < mmqos_desc->num_nodes; i++) {
		node_desc = &mmqos_desc->nodes[i];
		node = mtk_icc_node_create(node_desc->id);
		if (IS_ERR(node)) {
			mmqos_err(&pdev->dev, "mtk_icc_node_create failed\n");
			ret = PTR_ERR(node);
			goto err;
		}

		mtk_icc_node_add(node, &mmqos->prov);
		if (node_desc->link != MMQOS_NO_LINK) {
			ret = mtk_icc_link_create(node, node_desc->link);
			if (ret) {
				mmqos_err(&pdev->dev, "mtk_icc_link_create failed:%d\n", ret);
				goto err;
			}
		}

		node->name = node_desc->name;
		base_node = devm_kzalloc(&pdev->dev, sizeof(*base_node), GFP_KERNEL);
		if (!base_node) {
			ret = -ENOMEM;
			goto err;
		}

		base_node->icc_node = node;
		switch (NODE_TYPE(node->id)) {
		case MTK_MMQOS_NODE_COMMON:
			comm_node = devm_kzalloc(&pdev->dev, sizeof(*comm_node), GFP_KERNEL);
			if (!comm_node) {
				mmqos_err(&pdev->dev, "alloc comm_node(%lu) fail.\n",
					  sizeof(*comm_node));
				ret = -ENOMEM;
				goto err;
			}

			comm_node->clk = devm_clk_get(&pdev->dev,
						      mmqos_desc->comm_muxes[MASK_8(node->id)]);
			if (IS_ERR(comm_node->clk)) {
				mmqos_err(&pdev->dev, "get clk fail:%s\n",
					  mmqos_desc->comm_muxes[MASK_8(node->id)]);
				ret = -EINVAL;
				goto err;
			}

			comm_node->freq = clk_get_rate(comm_node->clk) / CLK_MHZ;
			INIT_LIST_HEAD(&comm_node->list);
			list_add_tail(&comm_node->list, &mmqos->comm_list);
			INIT_LIST_HEAD(&comm_node->comm_port_list);
#if IS_ENABLED(CONFIG_MTK_DVFSRC)
			comm_node->icc_path =
				of_icc_get(&pdev->dev,
					   mmqos_desc->comm_icc_path_names[MASK_8(node->id)]);
			if (IS_ERR_OR_NULL(comm_node->icc_path)) {
				mmqos_err(&pdev->dev, "get icc_path fail:%s\n",
					  mmqos_desc->comm_icc_path_names[MASK_8(node->id)]);
				ret = -EINVAL;
				goto err;
			}

			comm_node->icc_hrt_path =
				of_icc_get(&pdev->dev,
					   mmqos_desc->comm_icc_hrt_path_names[MASK_8(node->id)]);
			if (IS_ERR_OR_NULL(comm_node->icc_hrt_path)) {
				mmqos_err(&pdev->dev, "get icc_hrt_path fail:%s\n",
					  mmqos_desc->comm_icc_hrt_path_names[MASK_8(node->id)]);
				ret = -EINVAL;
				goto err;
			}

			np = of_parse_phandle(pdev->dev.of_node, "mediatek,commons-supply",
					      MASK_8(node->id));
			if (!of_device_is_available(np)) {
				mmqos_err(&pdev->dev, "get common(%d) dev fail\n",
					  MASK_8(node->id));
				break;
			}

			comm_pdev = of_find_device_by_node(np);
			if (comm_pdev)
				comm_node->comm_dev = &comm_pdev->dev;
			else
				mmqos_err(&pdev->dev, "comm(%d) pdev is null\n", MASK_8(node->id));

			comm_node->comm_reg =
				devm_regulator_get_optional(comm_node->comm_dev,
							    "mmdvfs-dvfsrc-vcore");
			if (freq_mode == BY_REGULATOR)
				if (IS_ERR_OR_NULL(comm_node->comm_reg))
					dev_notice(&pdev->dev, "get common(%d) reg fail\n",
						   MASK_8(node->id));

			dev_pm_opp_of_add_table(comm_node->comm_dev);
			comm_node->base = base_node;
			node->data = (void *)comm_node;
#endif
			break;
		case MTK_MMQOS_NODE_COMMON_PORT:
			comm_port_node = devm_kzalloc(&pdev->dev, sizeof(*comm_port_node),
						      GFP_KERNEL);
			if (!comm_port_node) {
				mmqos_err(&pdev->dev, "alloc comm_port_node(%lu) fail.\n",
					  sizeof(*comm_port_node));
				ret = -ENOMEM;
				goto err;
			}

			ai = MASK_8((node->id >> 8));
			aj = MASK_8(node->id);
			comm_port_node->channel = mmqos_desc->comm_port_channels[ai][aj];
			comm_port_node->channel_v2 = node_desc->channel;
			comm_port_node->hrt_type = mmqos_desc->comm_port_hrt_types[ai][aj];
			mutex_init(&comm_port_node->bw_lock);
			comm_port_node->common = node->links[0]->data;
			INIT_LIST_HEAD(&comm_port_node->list);
			list_add_tail(&comm_port_node->list,
				      &comm_port_node->common->comm_port_list);
			comm_port_node->base = base_node;
			node->data = (void *)comm_port_node;
			break;
		case MTK_MMQOS_NODE_LARB:
			larb_node = devm_kzalloc(&pdev->dev, sizeof(*larb_node), GFP_KERNEL);
			if (!larb_node) {
				mmqos_err(&pdev->dev, "alloc larb_node(%lu) fail.\n",
					  sizeof(*larb_node));
				ret = -ENOMEM;
				goto err;
			}

			comm_port_node = node->links[0]->data;
			larb_dev = larb_imu[node->id & (MTK_LARB_NR_MAX - 1)]->dev;
			if (larb_dev) {
				comm_port_node->larb_dev = larb_dev;
				larb_node->larb_dev = larb_dev;
			}

			larb_node->channel = node_desc->channel;
			larb_node->channel_v2 = comm_port_node->channel_v2;
			larb_node->is_write = node_desc->is_write;
			larb_node->bw_ratio = node_desc->bw_ratio;

			/* init disable dualpipe */
			mmqos->dual_pipe_enable = false;

			for (j = 0; j < MMQOS_MAX_REPORT_LARB_NUM; j++) {
				if (node->id == mmqos_desc->report_bw_larbs[j]) {
					larb_node->is_report_bw_larbs = true;
					id = mmqos_desc->report_bw_real_larbs[j];
					larb_dev = larb_imu[id & (MTK_LARB_NR_MAX - 1)]->dev;
					larb_node->larb_dev = larb_dev;
				}
			}

			larb_node->base = base_node;
			node->data = (void *)larb_node;
			break;
		case MTK_MMQOS_NODE_LARB_PORT:
			larb_port_node = devm_kzalloc(&pdev->dev, sizeof(*larb_port_node),
						      GFP_KERNEL);
			if (!larb_port_node) {
				mmqos_err(&pdev->dev, "alloc larb_port_node(%lu) fail.\n",
					  sizeof(*larb_port_node));
				ret = -ENOMEM;
				goto err;
			}

			larb_port_node->channel = node_desc->channel;
			larb_port_node->is_write = node_desc->is_write;
			larb_port_node->bw_ratio = node_desc->bw_ratio;
			larb_port_node->base = base_node;
			node->data = (void *)larb_port_node;
			break;
		default:
			mmqos_err(&pdev->dev, "invalid node id:%#x\n", node->id);
			ret = -EINVAL;
			goto err;
		}

		data->nodes[i] = node;
	}

	data->num_nodes = mmqos_desc->num_nodes;
	mmqos->prov.data = data;
	mmqos->max_ratio = mmqos_desc->max_ratio;

	if (mmqos_desc->max_disp_ostdl == 0)
		mmqos->max_disp_ostdl = mmqos_desc->max_ratio;
	else
		mmqos->max_disp_ostdl = mmqos_desc->max_disp_ostdl;

	of_property_read_u32(pdev->dev.of_node, "mmqos-state", &mmqos->mmqos_state);
	mmqos_dbg(mmqos->dev, log_bw, "probe state: %#x", mmqos->mmqos_state);

	of_property_read_u32(pdev->dev.of_node, "mmqos-log-level", &mmqos->log_level);
	log_level = mmqos->log_level;
	mmqos_dbg(mmqos->dev, log_bw, "log level: %#x", mmqos->log_level);

	mmqos->r_hrt_ostdl = HRT_OSTDL_1_5;
	mmqos->w_hrt_ostdl = HRT_OSTDL_1_5;
	of_property_read_u32(pdev->dev.of_node, "r-hrt-ostdl", &mmqos->r_hrt_ostdl);
	of_property_read_u32(pdev->dev.of_node, "w-hrt-ostdl", &mmqos->w_hrt_ostdl);

	mmqos_dbg(mmqos->dev, log_bw, "hrt ostdl policy, read:%d, write:%d",
		  mmqos->r_hrt_ostdl, mmqos->w_hrt_ostdl);

	for (i = 0 ; i < MMQOS_MAX_DISP_VIRT_LARB_NUM ; i++)
		mmqos->disp_virt_larbs[i] = mmqos_desc->disp_virt_larbs[i];

	mmqos->hrt = devm_kzalloc(&pdev->dev, sizeof(struct mmqos_hrt), GFP_KERNEL);
	if (!mmqos->hrt) {
		mmqos_err(&pdev->dev, "alloc mmqos_hrt(%lu) fail.\n", sizeof(struct mmqos_hrt));
		ret = -ENOMEM;
		goto err;
	}

#if IS_ENABLED(CONFIG_MTK_DRAMC) && IS_ENABLED(CONFIG_MTK_EMI)
	ddr_type = mtk_dramc_get_ddr_type();
	if (ddr_type == TYPE_LPDDR4 || ddr_type == TYPE_LPDDR4X || ddr_type == TYPE_LPDDR4P)
		memcpy(mmqos->hrt, &mmqos_desc->hrt_LPDDR4, sizeof(mmqos_desc->hrt_LPDDR4));
	else
		memcpy(mmqos->hrt, &mmqos_desc->hrt, sizeof(mmqos_desc->hrt));
	mmqos_dbg(mmqos->dev, log_bw, "dr type: %d", mtk_dramc_get_ddr_type());

	max_freq = mtk_dramc_get_steps_freq(0);
	chn_cnt = mtk_emicen_get_ch_cnt();
	if (max_freq > 0 && chn_cnt > 0)
		mmqos->hrt->hrt_total_bw = max_freq * chn_cnt * 2;
	else
		mmqos_err(mmqos->dev,
			  "dramc or emi not ready, cannot get max frequency or channel count");

	mmqos_dbg(mmqos->dev, log_bw, "max_freq:%d, channel count:%d", max_freq, chn_cnt);
#endif
	mmqos_dbg(mmqos->dev, log_bw, "hrt_total_bw: %d", mmqos->hrt->hrt_total_bw);

	mtk_mmqos_init_hrt(mmqos->hrt);
	mmqos->nb.notifier_call = update_mm_clk;

	platform_set_drvdata(pdev, mmqos);

	for (i = 0; i < MTK_LARB_NR_MAX; i++)
		if (larb_imu[i])
			devm_kfree(&pdev->dev, larb_imu[i]);

	mutex_init(&mmqos->bw_lock);

	/* create proc file */
	dir = proc_mkdir("mmqos", NULL);
	if (IS_ERR_OR_NULL(dir))
		mmqos_dbg(mmqos->dev, log_bw, "proc_mkdir failed:%ld", PTR_ERR(dir));

	proc = proc_create("mmqos_bw", 0444, dir, &mmqos_debug_fops);
	if (IS_ERR_OR_NULL(proc))
		mmqos_dbg(mmqos->dev, log_bw, "proc_create failed:%ld", PTR_ERR(proc));
	else
		mmqos->proc = proc;

	last_proc = proc_create("last_mmqos", 0444, dir, &mmqos_last_debug_fops);
	if (IS_ERR_OR_NULL(last_proc))
		mmqos_dbg(mmqos->dev, log_bw, "last proc_create failed:%ld", PTR_ERR(last_proc));
	else
		mmqos->last_proc = last_proc;

	mmqos_err(&pdev->dev, "mmqos probe done.\n");

	return 0;

err:
	mmqos_err(&pdev->dev, "mmqos probe fail:%d.\n", ret);
	list_for_each_entry_safe(node, temp, &mmqos->prov.nodes, node_list) {
		mtk_icc_node_del(node);
		mtk_icc_node_destroy(node->id);
	}

	for (i = 0; i < MTK_LARB_NR_MAX; i++)
		if (larb_imu[i])
			devm_kfree(&pdev->dev, larb_imu[i]);

	mtk_icc_provider_del(&mmqos->prov);

	if (mmqos->chn_bw)
		devm_kfree(&pdev->dev, mmqos->chn_bw);
	if (mmqos->disp_bw)
		devm_kfree(&pdev->dev, mmqos->disp_bw);
	if (mmqos->larb_port_bw_rec)
		devm_kfree(&pdev->dev, mmqos->larb_port_bw_rec);
	if (mmqos->comm_port_bw_rec)
		devm_kfree(&pdev->dev, mmqos->comm_port_bw_rec);
	if (mmqos->chn_bw_rec)
		devm_kfree(&pdev->dev, mmqos->chn_bw_rec);
	if (mmqos->last_rec)
		devm_kfree(&pdev->dev, mmqos->last_rec);
	if (mmqos)
		devm_kfree(&pdev->dev, mmqos);

	return ret;
}
EXPORT_SYMBOL_GPL(mtk_mmqos_probe);

int mtk_mmqos_v2_probe(struct platform_device *pdev)
{
	u32 base_tmp, mminfra_base_tmp, range;
#if IS_ENABLED(CONFIG_MTK_MMQOS_VCP)
	struct task_struct *kthr_vcp;
#endif
	int ret, probe_ret;

	probe_ret = mtk_mmqos_probe(pdev);

	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 mmqos_state = mmqos->mmqos_state;

	ret = of_property_read_u32(pdev->dev.of_node, "vmmrc-base", &base_tmp);
	if (ret >= 0) {
		ret = of_property_read_u32(pdev->dev.of_node, "vmmrc-range", &range);
		if (ret < 0)
			range = 0x40000;

		mmqos->vmmrc_base = ioremap(base_tmp, range);
		of_property_read_u32(pdev->dev.of_node, "vmmrc-mask", &mmqos->apmcu_mask_offset);
		of_property_read_u32(pdev->dev.of_node, "vmmrc-on-table",
				     &mmqos->apmcu_on_bw_offset);

		if (mmqos_state & VMMRC_ENABLE) {
			of_property_read_u32(pdev->dev.of_node, "vmmrc-mask-bit",
					     &mmqos->apmcu_mask_bit);
			of_property_read_u32(pdev->dev.of_node, "vmmrc-off-table",
					     &mmqos->apmcu_off_bw_offset);
			of_property_read_u32(pdev->dev.of_node, "mminfra-base", &mminfra_base_tmp);

			mmqos->mminfra_base = ioremap(mminfra_base_tmp, 0x1000);
			mmqos_dbg(mmqos->dev, log_bw,
				  "vmmrc base=%#x, r=%#x, m=%#x, b=%#x, on=%#x, off=%#x, ifr=%#x",
				  base_tmp, range, mmqos->apmcu_mask_offset,  mmqos->apmcu_mask_bit,
				  mmqos->apmcu_on_bw_offset, mmqos->apmcu_off_bw_offset,
				  mminfra_base_tmp);

		} else if (mmqos_state & MMPC_ENABLE) {
			of_property_read_u32(pdev->dev.of_node, "mmpc-sw-en-all-on",
					     &mmqos->mmpc_sw_en_all_on);
			of_property_read_u32(pdev->dev.of_node, "mmpc-hw-bw",
					     &mmqos->mmpc_hw_bw);
			of_property_read_u32(pdev->dev.of_node, "mmpc-hw-bw-hrt",
					     &mmqos->mmpc_hw_bw_hrt);
			of_property_read_u32(pdev->dev.of_node, "mmpc-total-mmqos-bw",
					     &mmqos->mmpc_total_mmqos_bw);
			of_property_read_u32(pdev->dev.of_node, "mmpc-total-pmqos-bw",
					     &mmqos->mmpc_total_pmqos_bw);
			of_property_read_u32(pdev->dev.of_node, "vmmrc-level-hex",
					     &mmqos->vmmrc_level_hex);
			of_property_read_u32(pdev->dev.of_node, "mminfra-base",
					     &mminfra_base_tmp);
			mmqos->mminfra_base = ioremap(mminfra_base_tmp, 0x1000);

			mmqos_dbg(mmqos->dev, log_bw,
				  "vmmrc base=%#x, range=%#x, mask=%#x, en=%#x, tbl=%#x, ifr=%#x",
				  base_tmp, range, mmqos->apmcu_mask_offset,
				  mmqos->mmpc_sw_en_all_on,
				  mmqos->apmcu_on_bw_offset, mminfra_base_tmp);
			mmqos_dbg(mmqos->dev, log_bw,
				  "mmpc bw:%#x, hrt:%#x, mqosbw:%#x, pqosbw:%#x, level:%#x",
				  mmqos->mmpc_hw_bw, mmqos->mmpc_hw_bw_hrt,
				  mmqos->mmpc_total_mmqos_bw, mmqos->mmpc_total_pmqos_bw,
				  mmqos->vmmrc_level_hex);
		} else {
			mmqos_dbg(mmqos->dev, log_bw, "no VMMRC_ENABLE & MMPC_ENABLE");
		}
	} else {
		mmqos_dbg(mmqos->dev, log_bw, "no vmmrc related property");
		mmqos->vmmrc_base = NULL;
	}

#if IS_ENABLED(CONFIG_MTK_MMQOS_VCP)
	if (mmqos_state & VCP_ENABLE)
		kthr_vcp = kthread_run(mmqos_vcp_init_thread, pdev, "mmqos-vcp");
	else
		mmqos_err(mmqos->dev, "VCP not enable");
#endif

	return probe_ret;
}
EXPORT_SYMBOL_GPL(mtk_mmqos_v2_probe);

int mtk_mmqos_remove(struct platform_device *pdev)
{
	struct mtk_mmqos *mmqos = platform_get_drvdata(pdev);
	struct icc_node *node, *temp;

	list_for_each_entry_safe(node, temp, &mmqos->prov.nodes, node_list) {
		mtk_icc_node_del(node);
		mtk_icc_node_destroy(node->id);
	}

	mtk_icc_provider_del(&mmqos->prov);

	if (mmqos->chn_bw)
		devm_kfree(mmqos->dev, mmqos->chn_bw);
	if (mmqos->disp_bw)
		devm_kfree(mmqos->dev, mmqos->disp_bw);
	if (mmqos->larb_port_bw_rec)
		devm_kfree(mmqos->dev, mmqos->larb_port_bw_rec);
	if (mmqos->comm_port_bw_rec)
		devm_kfree(mmqos->dev, mmqos->comm_port_bw_rec);
	if (mmqos->chn_bw_rec)
		devm_kfree(mmqos->dev, mmqos->chn_bw_rec);
	if (mmqos->last_rec)
		devm_kfree(mmqos->dev, mmqos->last_rec);
	if (mmqos)
		devm_kfree(mmqos->dev, mmqos);

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_mmqos_remove);

bool mmqos_systrace_enabled(void)
{
	return ftrace_ena & (1 << MMQOS_PROFILE_SYSTRACE);
}

noinline int tracing_mark_write(char *fmt, ...)
{
#if IS_ENABLED(CONFIG_MTK_FTRACER)
	char buf[MMQOS_TRACE_MSG_LEN];
	va_list args;
	int len;

	va_start(args, fmt);
	len = vsnprintf(buf, sizeof(buf), fmt, args);
	va_end(args);

	if (len >= MMQOS_TRACE_MSG_LEN) {
		pr_notice("%s trace size %u exceed limit\n", __func__, len);
		return -EINVAL;
	}
#endif

	return 0;
}

#if IS_ENABLED(CONFIG_MTK_MMQOS_VCP)
static char *get_subsys_name(int sid)
{
	switch (sid) {
	case 3:
		return "DISP";
	case 4:
		return "VENC";
	case 5:
		return "VDEC";
	default:
		return "???";
	}
}

static u32 get_bw_from_reg(u32 reg_value, int bw_idx)
{
	u32 shift = bw_idx * 10;
	u32 mask = (1 << 10) - 1;

	return ((reg_value >> shift) & mask) << CHNN_BW_UNIT_SHIFT;
}

static void mmpc_ftrace_dump(struct mtk_mmqos *mmqos)
{
	u32 mmpc_total_mmqos_bw = mmqos->mmpc_total_mmqos_bw;
	u32 mmpc_total_pmqos_bw = mmqos->mmpc_total_pmqos_bw;
	u32 mmpc_hw_bw_hrt = mmqos->mmpc_hw_bw_hrt;
	u32 mmpc_hw_bw = mmqos->mmpc_hw_bw;
	u32 reg_value, bw0, bw1, bw2;
	char *subsys_name;
	u32 reg_total_srt;

	for (int sid = 0; sid < MAX_SUBSYS_NUM; sid++) {
		subsys_name = get_subsys_name(sid);

		for (int i = 0; i < MAX_REG_VALUE_NUM; i++) {
			reg_value = read_register(mmpc_hw_bw + SUBSYS_HW_BW_OFFSET(sid, i));
			if (reg_value != 0) {
				bw0 = get_bw_from_reg(reg_value, 0);
				bw1 = get_bw_from_reg(reg_value, 1);
				bw2 = get_bw_from_reg(reg_value, 2);
				trace_mmqos__mmpc_subsys_chnn_bw(subsys_name, i, bw0, bw1, bw2);
			}
		}

		bw0 = read_register(mmpc_hw_bw_hrt + SUBSYS_HW_BW_HRT(sid));
		bw1 = read_register(mmpc_hw_bw_hrt + SUBSYS_HW_BW_SRT(sid));
		if (bw0 == 0 && bw1 == 0)
			continue;

		trace_mmqos__mmpc_subsys_dram_bw(subsys_name, bw0 << DRAM_BW_UNIT_SHIFT,
						 bw1 << DRAM_BW_UNIT_SHIFT);
	}

	for (int i = 0; i < MAX_BW_VALUE_NUM; i++) {
		bw0 = read_register(mmpc_total_mmqos_bw + TOTAL_BW(i));
		if (bw0 == 0)
			continue;

		trace_mmqos__mmpc_total_chnn_bw(i, bw0 << CHNN_BW_UNIT_SHIFT);
	}

	reg_total_srt = mmpc_total_pmqos_bw + TOTAL_SRT_BW;
	trace_mmqos__mmpc_total_dram_bw(read_register(mmpc_total_pmqos_bw) << DRAM_BW_UNIT_SHIFT,
					read_register(reg_total_srt) << DRAM_BW_UNIT_SHIFT);
}
#endif

static int mmqos_dbg_ftrace_thread(void *data)
{
#if IS_ENABLED(CONFIG_MTK_MMQOS_VCP)
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 mmqos_state = mmqos->mmqos_state;
	int retry = 0;

	while (!mmqos_is_init_done()) {
		mmqos_dbg(mmqos->dev, log_bw, "start");

		if (++retry > 20) {
			mmqos_dbg(mmqos->dev, log_bw, "mmqos vcp init not ready");
			return 0;
		}

		ssleep(2);
	}

	while (!kthread_should_stop()) {
		trace_mmqos__bw_to_emi(TYPE_IS_VCP, readl(MEM_VCP_TOTAL_BW), 0);

		trace_mmqos__chn_bw(0, 0, RSH_16(readl(MEM_SMI_COMM0_CHN0_BW)),
				    MASK_16(readl(MEM_SMI_COMM0_CHN0_BW)), 0, 0, TYPE_IS_VCP);

		trace_mmqos__chn_bw(0, 1, RSH_16(readl(MEM_SMI_COMM0_CHN1_BW)),
				    MASK_16(readl(MEM_SMI_COMM0_CHN1_BW)), 0, 0, TYPE_IS_VCP);

		trace_mmqos__chn_bw(1, 0, RSH_16(readl(MEM_SMI_COMM1_CHN0_BW)),
				    MASK_16(readl(MEM_SMI_COMM1_CHN0_BW)), 0, 0, TYPE_IS_VCP);

		trace_mmqos__chn_bw(1, 1, RSH_16(readl(MEM_SMI_COMM1_CHN1_BW)),
				    MASK_16(readl(MEM_SMI_COMM1_CHN1_BW)), 0, 0, TYPE_IS_VCP);

		trace_mmqos__larb_avg_bw("r", "vdec",
					 RSH_16(readl(MEM_SMI_VDEC_COMM0_CHN0_BW)), 0, 0);

		trace_mmqos__larb_avg_bw("w", "vdec",
					 MASK_16(readl(MEM_SMI_VDEC_COMM0_CHN0_BW)), 0, 0);

		trace_mmqos__larb_avg_bw("r", "vdec",
					 RSH_16(readl(MEM_SMI_VDEC_COMM0_CHN1_BW)), 0, 1);

		trace_mmqos__larb_avg_bw("w", "vdec",
					 MASK_16(readl(MEM_SMI_VDEC_COMM0_CHN1_BW)), 0, 1);

		trace_mmqos__larb_avg_bw("r", "vdec",
					 RSH_16(readl(MEM_SMI_VDEC_COMM1_CHN0_BW)), 1, 0);

		trace_mmqos__larb_avg_bw("w", "vdec",
					 MASK_16(readl(MEM_SMI_VDEC_COMM1_CHN0_BW)), 1, 0);

		trace_mmqos__larb_avg_bw("r", "vdec",
					 RSH_16(readl(MEM_SMI_VDEC_COMM1_CHN1_BW)), 1, 1);

		trace_mmqos__larb_avg_bw("w", "vdec",
					 MASK_16(readl(MEM_SMI_VDEC_COMM1_CHN1_BW)), 1, 1);

		trace_mmqos__larb_avg_bw("r", "venc",
					 RSH_16(readl(MEM_SMI_VENC_COMM0_CHN0_BW)), 0, 0);

		trace_mmqos__larb_avg_bw("w", "venc",
					 MASK_16(readl(MEM_SMI_VENC_COMM0_CHN0_BW)),
					 0, 0);

		trace_mmqos__larb_avg_bw("r", "venc",
					 RSH_16(readl(MEM_SMI_VENC_COMM0_CHN1_BW)), 0, 1);

		trace_mmqos__larb_avg_bw("w", "venc",
					 MASK_16(readl(MEM_SMI_VENC_COMM0_CHN1_BW)), 0, 1);

		trace_mmqos__larb_avg_bw("r", "venc",
					 RSH_16(readl(MEM_SMI_VENC_COMM1_CHN0_BW)), 1, 0);

		trace_mmqos__larb_avg_bw("w", "venc",
					 MASK_16(readl(MEM_SMI_VENC_COMM1_CHN0_BW)), 1, 0);

		trace_mmqos__larb_avg_bw("r", "venc",
					 RSH_16(readl(MEM_SMI_VENC_COMM1_CHN1_BW)), 1, 1);

		trace_mmqos__larb_avg_bw("w", "venc",
					 MASK_16(readl(MEM_SMI_VENC_COMM1_CHN1_BW)), 1, 1);

		if (mmqos_state & MMPC_ENABLE)
			mmpc_ftrace_dump(mmqos);

		msleep(20);
	}
#endif

	return 0;
}

static int mmqos_debug_set_ftrace(const char *val, const struct kernel_param *kp)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 mmqos_state = mmqos->mmqos_state;
	static struct task_struct *kthr;
	u32 ena = 0;
	int ret;

	if (!mmqos) {
		ftrace_ena = false;
		return 0;
	}

	mutex_lock(&mmqos->bw_lock);
	ret = kstrtou32(val, 0, &ena);

	ftrace_ena = ena;
	if (mmqos_state & VCP_ENABLE) {
		if (ena) {
			kthr = kthread_run(mmqos_dbg_ftrace_thread, NULL, "mmqos-dbg-ftrace");
		} else {
			mmqos_dbg(mmqos->dev, log_bw, "disable");
			if (kthr) {
				ret = kthread_stop(kthr);
				kthr = NULL;
				if (!ret)
					mmqos_err(mmqos->dev, "stop kthread mmqos-dbg-ftrace");
			}
		}
	}
	mutex_unlock(&mmqos->bw_lock);

	return 0;
}

module_param(log_level, uint, 0644);
MODULE_PARM_DESC(log_level, "mmqos log level");

void set_mmqos_state(const u32 new_state)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();

	mmqos->mmqos_state = new_state;
}
EXPORT_SYMBOL_GPL(set_mmqos_state);

int get_mmqos_state(void)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();

	return mmqos->mmqos_state;
}
EXPORT_SYMBOL_GPL(get_mmqos_state);

static int mmqos_set_state(const char *val, const struct kernel_param *kp)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 mmqos_state = mmqos->mmqos_state;
	u32 state = 0;
	int ret;

	ret = kstrtou32(val, 0, &state);
	if (ret) {
		mmqos_err(mmqos->dev, "failed:%d state:%#x", ret, state);
		return ret;
	}

	mmqos_dbg(mmqos->dev, log_bw, "sync mmqos_state: %d -> %d", mmqos_state, state);
	mmqos->mmqos_state = state;

#if IS_ENABLED(CONFIG_MTK_MMQOS_VCP)
	if (mmqos->mmqos_state & VCP_ENABLE) {
		mtk_mmqos_enable_vcp(true);
		ret = mmqos_vcp_ipi_send(FUNC_SYNC_STATE, mmqos->mmqos_state, NULL);
		mtk_mmqos_enable_vcp(false);
	}
#endif

	return ret;
}

static const struct kernel_param_ops mmqos_state_ops = {
	.set = mmqos_set_state,
	.get = param_get_uint,
};
module_param_cb(mmqos_state, &mmqos_state_ops, &mmqos_state, 0644);
MODULE_PARM_DESC(mmqos_state, "mmqos_state");

module_param(freq_mode, uint, 0644);
MODULE_PARM_DESC(freq_mode, "mminfra change frequency mode");

u32 larb_port_ostdl;

struct device *get_larb_dev(int larb_id)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	struct icc_onecell_data *icc_data;
	struct larb_node *larb_node;
	struct icc_node *node;
	int i;

	if (larb_id < 0)
		return NULL;

	icc_data = (struct icc_onecell_data *)mmqos->prov.data;

	for (i = 0; i < icc_data->num_nodes; i++)
		if (icc_data->nodes[i]->id == SLAVE_LARB(larb_id)) {
			node = icc_data->nodes[i];
			larb_node = (struct larb_node *)node->data;
			mmqos_dbg(mmqos->dev, log_bw, "found larb id:%d", larb_id);
			return larb_node->larb_dev;
		}

	mmqos_dbg(mmqos->dev, log_bw, "cannot find larb id:%d", larb_id);

	return NULL;
}

int mmqos_set_larb_port_ostdl(const char *val, const struct kernel_param *kp)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	int larb_id, port_id, ostdl;
	struct device *larb_dev;
	int result;

	result = sscanf(val, "%d %d %d", &larb_id, &port_id, &ostdl);
	if (ostdl <= 0) {
		mmqos_err(mmqos->dev, "ostdl should not <= 0");
		return -EINVAL;
	}

	mmqos_dbg(mmqos->dev, log_bw, "larb:%d port:%d ostdl:%d", larb_id, port_id, ostdl);

	larb_dev = get_larb_dev(larb_id);
	if (!larb_dev) {
		mmqos_err(mmqos->dev, "wrong larb_id");
		return -EINVAL;
	}

	mtk_smi_larb_bw_set(larb_dev, port_id, ostdl);

	return 0;
}

static const struct kernel_param_ops larb_port_ostdl_ops = {
	.set = mmqos_set_larb_port_ostdl,
	.get = param_get_uint,
};
module_param_cb(larb_port_ostdl, &larb_port_ostdl_ops, &larb_port_ostdl, 0644);
MODULE_PARM_DESC(larb_port_ostdl, "force set ostdl to larb port");

static const struct kernel_param_ops mmqos_debug_set_ftrace_ops = {
	.set = mmqos_debug_set_ftrace,
	.get = param_get_uint,
};
module_param_cb(ftrace_ena, &mmqos_debug_set_ftrace_ops, &ftrace_ena, 0644);
MODULE_PARM_DESC(ftrace_ena, "mmqos ftrace log");

MODULE_LICENSE("GPL");
#endif /* MMQOS_MTK_C */
