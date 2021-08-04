// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/delay.h>
#include <linux/kthread.h>
#include <linux/slab.h>
#include <linux/types.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/spinlock.h>
#include <linux/nvmem-consumer.h>

#include "apusys_log.h"
#include "apusys_power.h"
#include "apusys_power_api.h"
#include "apusys_power_reg.h"
#include "apusys_power_driver.h"
#include "apusys_dvfs_table.h"
#include "apusys_power_table.h"
#include "apusys_power_debug.h"
#include "apusys_power_remote_ex.h"

static uint8_t apu_power_status[APUSYS_DVFS_USER_NUM];
static uint8_t apu_power_status_prev[APUSYS_DVFS_USER_NUM];
spinlock_t pwr_info_lock;  /* MT8192 TODO, not global? */

void *g_APU_ACC_BASE;
void *g_APU_PLL_BASE;

static int apusys_chip_data_init(struct device *dev)
{
	/* mt8195 chip data is fetched in uP.*/
	apusys_opps.opps = dvfs_table_0;
	return 0;
}

static void apusys_power_register_init(struct platform_device *pdev)
{
	struct apusys_power_device *apusys_power = platform_get_drvdata(pdev);
	void *swap_base_addr = apusys_power->power_base.swap_base_addr;

	writel(0xffffffff, swap_base_addr + APU_FIXED_OPP);
	writel(0xffffffff, swap_base_addr + APU_CURR_OPP);
	writel(0xffffffff, swap_base_addr + APU_THERMAL_OPP);
}

bool _check_power_status(enum DVFS_USER user)
{
	bool ret;

	if (user < 0 || user >= APUSYS_DVFS_USER_NUM) {
		LOG_ERR("%s illegal user : %d\n", __func__, user);
		return false;
	}

	spin_lock(&pwr_info_lock);
	ret = (bool)apu_power_status[user];
	spin_unlock(&pwr_info_lock);

	return ret;
}

void _trigger_apusys_power_task(struct task_struct *power_task_handle)
{
	wake_up_process(power_task_handle);
}

static int apusys_power_task(void *arg)
{
	struct apusys_power_device *apusys_power = (struct apusys_power_device *)arg;
	void __iomem *rpc_base_addr = apusys_power->power_base.rpc_base_addr;
	struct apu_power_info info;
	enum DVFS_USER usr;
	uint8_t top_status = 0x0;
	uint32_t rpc_status_prev = 0x0;
	uint32_t curr_rpc_status = 0x0;

	set_current_state(TASK_INTERRUPTIBLE);

	LOG_INF("%s first time wakeup and enter sleep now\n", __func__);
	schedule();

	for (;;) {
		if (kthread_should_stop())
			break;

		memset(&info, 0, sizeof(struct apu_power_info));
		apusys_power_reg_dump(apusys_power, &info);
		info.rpc_intf_rdy = readl(rpc_base_addr + APU_RPC_INTF_PWR_RDY);
		curr_rpc_status = info.rpc_intf_rdy;
		top_status = (curr_rpc_status >> 0) & 0x1; // top

		if (top_status == 0x1) {

			if (curr_rpc_status == rpc_status_prev)
				continue;

			spin_lock(&apusys_power->pwr_info_lock);
			apu_power_status[VPU0] = (curr_rpc_status >> 2) & 0x1;
			apu_power_status[VPU1] = (curr_rpc_status >> 3) & 0x1;
			apu_power_status[MDLA0] = (curr_rpc_status >> 6) & 0x1;
			spin_unlock(&apusys_power->pwr_info_lock);

			LOG_DBG("%s 0x%x\n", __func__, curr_rpc_status);

			for (usr = VPU0 ; usr < APUSYS_DVFS_USER_NUM ; usr++) {
				if (apu_power_status[usr] == 0x1
				&& apu_power_status_prev[usr] == 0x0) {
					// status from OFF to ON
					start_monitor_devfreq_cooling(usr);

				} else if (apu_power_status[usr] == 0x0
				&& apu_power_status_prev[usr] == 0x1) {
					// status from ON to OFF
					stop_monitor_devfreq_cooling(usr);

				} else {
					// status no change
					continue;
				}

				apu_power_status_prev[usr] =
						apu_power_status[usr];
			}

			rpc_status_prev = curr_rpc_status;

			// debounce time
			msleep_interruptible(20);

		} else {
			LOG_DBG("%s enter sleep since TOP off\n", __func__);
			set_current_state(TASK_INTERRUPTIBLE);
			schedule();
		}
	}

	LOG_WRN("%s task stop\n", __func__);
	return 0;
}

int _init_platform_resource(struct platform_device *pdev)
{
	struct apusys_power_device *apusys_power= platform_get_drvdata(pdev);
	struct device *dev = &pdev->dev;
	struct device_node *apupwr_np = dev->of_node;
	struct device_node *np;
	struct resource *res;
	struct power_base_data *power_base = &apusys_power->power_base;

	LOG_INF("%s pdev id = %d name = %s, name = %s\n", __func__,
			pdev->id, pdev->name,
			pdev->dev.of_node->name);

	power_base->dev = dev;

	// apu pseudo reg to swap info.
	res = platform_get_resource_byname(pdev,
					IORESOURCE_MEM, "apu_swap");
	power_base->swap_base_addr = devm_ioremap_resource(dev, res);
	if (IS_ERR(power_base->swap_base_addr)) {
		LOG_ERR("Unable to ioremap swap_base_addr\n");
		goto err_exit;
	}
	LOG_INF("%s swap_base_addr = 0x%px, size = %d\n", __func__,
				power_base->swap_base_addr,
				(unsigned int)resource_size(res));

	// spm
	np = of_parse_phandle(apupwr_np, "mediatek,scpsys", 0);
	if (np) {
		power_base->spm_base_addr = of_iomap(np, 0);
		if (!power_base->spm_base_addr) {
			LOG_ERR("Unable to iomap spm_base_addr\n");
			of_node_put(np);
			goto err_exit;
		}
		of_node_put(np);
	}
	LOG_INF("%s np=0x%px, spm_base_addr = 0x%px\n", __func__, np,
				apusys_power->power_base.spm_base_addr);

	// apusys rpc
	res = platform_get_resource_byname(pdev,
					IORESOURCE_MEM, "apusys_rpc");
	power_base->rpc_base_addr = devm_ioremap_resource(dev, res);
	if (IS_ERR(power_base->rpc_base_addr)) {
		LOG_ERR("Unable to ioremap apusys_rpc\n");
		goto err_exit;
	}
	LOG_INF("%s apusys_rpc = 0x%px, size = %d\n", __func__,
				power_base->rpc_base_addr,
				(unsigned int)resource_size(res));

	// apusys pcu
	res = platform_get_resource_byname(pdev,
					IORESOURCE_MEM, "apusys_pcu");
	power_base->pcu_base_addr = devm_ioremap_resource(dev, res);
	if (IS_ERR(power_base->pcu_base_addr)) {
		LOG_ERR("Unable to ioremap apusys_pcu\n");
		goto err_exit;
	}
	LOG_INF("%s pcu_base_addr = 0x%px, size = %d\n", __func__,
				power_base->pcu_base_addr,
				(unsigned int)resource_size(res));

	// apusys vcore
	np = of_parse_phandle(apupwr_np, "mediatek,apu-vcore", 0);
	if (np) {
		power_base->vcore_base_addr = of_iomap(np, 0);
		if (!power_base->vcore_base_addr) {
			LOG_ERR("Unable to iomap apu-vcore\n");
			of_node_put(np);
			goto err_exit;
		}
		of_node_put(np);
	}
	LOG_INF("%s np=0x%px, vcore_base_addr = 0x%px\n", __func__, np,
				power_base->vcore_base_addr);

	// apusys conn
	np = of_parse_phandle(apupwr_np, "mediatek,apu-conn", 0);
	if (np) {
		power_base->conn_base_addr = of_iomap(np, 0);
		if (!power_base->conn_base_addr) {
			LOG_ERR("Unable to iomap apu-conn\n");
			of_node_put(np);
			goto err_exit;
		}
		of_node_put(np);
	}
	LOG_INF("%s np=0x%px, conn_base_addr = 0x%px\n", __func__, np,
				power_base->conn_base_addr);

	// apusys conn1
	np = of_parse_phandle(apupwr_np, "mediatek,apu-conn1", 0);
	if (np) {
		power_base->conn1_base_addr = of_iomap(np, 0);
		if (!power_base->conn1_base_addr) {
			LOG_ERR("Unable to iomap apu-conn1\n");
			of_node_put(np);
			goto err_exit;
		}
		of_node_put(np);
	}
	LOG_INF("%s np=0x%px, conn1_base_addr = 0x%px\n", __func__, np,
				power_base->conn1_base_addr);

	// apusys acc
	np = of_parse_phandle(apupwr_np, "mediatek,apu-acc", 0);
	if (np) {
		power_base->acc_base_addr = of_iomap(np, 0);
		if (!power_base->acc_base_addr) {
			LOG_ERR("Unable to iomap apu-acc\n");
			of_node_put(np);
			goto err_exit;
		}
		of_node_put(np);
	}
	g_APU_ACC_BASE = power_base->acc_base_addr;
	LOG_INF("%s np=0x%px, acc_base_addr = 0x%px\n", __func__, np,
				power_base->acc_base_addr);

	// apusys pll
	np = of_parse_phandle(apupwr_np, "mediatek,apu-pll", 0);
	if (np) {
		power_base->pll_base_addr = of_iomap(np, 0);
		if (!power_base->pll_base_addr) {
			LOG_ERR("Unable to iomap apu-pll\n");
			of_node_put(np);
			goto err_exit;
		}
		of_node_put(np);
	}
	g_APU_PLL_BASE = power_base->pll_base_addr;
	LOG_INF("%s np=0x%px, acc_base_addr = 0x%px\n", __func__, np,
				power_base->pll_base_addr);		

	// apusys vpu0
	np = of_find_compatible_node(NULL, NULL,
			"mediatek,mt8195-apu0");
	if (np) {
		power_base->vpu0_base_addr = of_iomap(np, 0);
		if (!power_base->vpu0_base_addr) {
			LOG_ERR("Unable to iomap vpu0_base_addr\n");
			of_node_put(np);
			goto err_exit;
		}
		of_node_put(np);
	}
	LOG_INF("%s vpu0_base_addr = 0x%px\n", __func__,
				power_base->vpu0_base_addr);

	// apusys vpu1
	np = of_find_compatible_node(NULL, NULL,
			"mediatek,mt8195-apu1");
	if (np) {
		power_base->vpu1_base_addr = of_iomap(np, 0);
		if (!power_base->vpu1_base_addr) {
			LOG_ERR("Unable to iomap vpu1_base_addr\n");
			of_node_put(np);
			goto err_exit;
		}
		of_node_put(np);
	}
	LOG_INF("%s vpu1_base_addr = 0x%px\n", __func__,
				power_base->vpu1_base_addr);

	// apusys mdla0
	np = of_find_compatible_node(NULL, NULL,
			"mediatek,mt8195-apu_mdla0");
	if (np) {
		power_base->mdla0_base_addr = of_iomap(np, 0);
		if (!power_base->mdla0_base_addr) {
			of_node_put(np);
			LOG_ERR("Unable to iomap mdla0_base_addr\n");
			goto err_exit;
		}
		of_node_put(np);
	}
	LOG_INF("%s mdla0_base_addr = 0x%px\n", __func__,
				power_base->mdla0_base_addr);

	// apusys mdla1
	np = of_find_compatible_node(NULL, NULL,
			"mediatek,mt8195-apu_mdla1");
	if (np) {
		power_base->mdla1_base_addr = of_iomap(np, 0);
		if (!power_base->mdla1_base_addr) {
			of_node_put(np);
			LOG_ERR("Unable to iomap mdla1_base_addr\n");
			goto err_exit;
		}
		of_node_put(np);
	}
	LOG_INF("%s mdla1_base_addr = 0x%px\n", __func__,
				power_base->mdla1_base_addr);	

	spin_lock_init(&apusys_power->pwr_info_lock);
	pwr_info_lock = apusys_power->pwr_info_lock;

	apusys_power_register_init(pdev);
	apusys_chip_data_init(dev);

	prepare_regulator(SRAM_BUCK, dev);
	prepare_regulator(VPU_BUCK, dev);
	prepare_regulator(MDLA_BUCK, dev);
	prepare_apu_clock(dev);

	enable_regulator(VPU_BUCK, dev);
	enable_regulator(MDLA_BUCK, dev);

	apusys_power->power_task_handle = kthread_create(apusys_power_task,
				(void *)apusys_power, "apu_pwr_task");

	if (IS_ERR_OR_NULL(apusys_power->power_task_handle)) {
		LOG_ERR("%s create power task fail\n", __func__);
		goto err_exit;
	}
	wake_up_process(apusys_power->power_task_handle);

	LOG_INF("%s success\n", __func__);
	return 0;

err_exit:
	apusys_power->power_base.spm_base_addr = NULL;
	apusys_power->power_base.rpc_base_addr = NULL;
	apusys_power->power_base.pcu_base_addr = NULL;
	apusys_power->power_base.vcore_base_addr = NULL;
	apusys_power->power_base.conn_base_addr = NULL;
	apusys_power->power_base.vpu0_base_addr = NULL;
	apusys_power->power_base.vpu1_base_addr = NULL;
	apusys_power->power_base.mdla0_base_addr = NULL;

	LOG_ERR("%s failed\n", __func__);
	return -ENODEV;
}

void _uninit_platform_resource(struct platform_device *pdev)
{
	struct apusys_power_device *apusys_power = platform_get_drvdata(pdev);
	struct device *dev = &pdev->dev;

	if (apusys_power->power_task_handle != NULL) {
		kthread_stop(apusys_power->power_task_handle);
		kfree(apusys_power->power_task_handle);
		apusys_power->power_task_handle = NULL;
	}

	unprepare_regulator(SRAM_BUCK, dev);
	unprepare_regulator(VPU_BUCK, dev);
	unprepare_regulator(MDLA_BUCK, dev);
	unprepare_apu_clock();
}

int32_t _apusys_thermal_en_throttle(enum DVFS_USER user, enum APU_OPP_INDEX opp)
{
	update_thermal_opp_by_reg(user, (int)opp);
	power_notify_uP_opp_limit(OPP_LIMIT_THERM);

	return 0;
}

int32_t _apusys_thermal_dis_throttle(enum DVFS_USER user)
{
	update_thermal_opp_by_reg(user, (int)0);
	power_notify_uP_opp_limit(OPP_LIMIT_THERM);

	return 0;
}

void _apu_device_set_opp(struct apusys_power_device *apusys_power,
		enum DVFS_USER user, uint8_t opp)
{
	/* ?? */
}

int _apu_device_power_off(struct apusys_power_device *apusys_power,
		enum DVFS_USER user)
{
	/*
	 * !! CAUTION !!
	 * this API for power off engine device before, but we handle engine
	 * power ctl at uP in this project. so we can just power off aputop here
	 */
	aputop_power_off(apusys_power);
	return 0;
}

int _apu_device_power_on(struct apusys_power_device *apusys_power,
		enum DVFS_USER user)
{
	/*
	 * !! CAUTION !!
	 * this API for power on engine device before, but we handle engine
	 * power ctl at uP in this project. so we can just power on aputop here
	 */
	aputop_power_on(apusys_power);
	return 0;
}

