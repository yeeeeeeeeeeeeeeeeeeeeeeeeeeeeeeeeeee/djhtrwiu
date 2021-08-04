// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/err.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/platform_device.h>
#include <linux/mutex.h>
#include <linux/init.h>
#include <linux/workqueue.h>
#include <linux/pm_runtime.h>
#include <linux/of.h>
#include <linux/of_platform.h>

#include "apusys_log.h"
#include "apusys_power.h"
#include "apusys_power_user.h"
#include "apusys_power_debug.h"
#include "apusys_power_driver.h"
#include "apusys_dvfs_table.h"
#include "apusys_power_table.h"
#include "apusys_platform_driver.h"
#include "apusys_power_remote_ex.h"
#include "apusys_core.h"

#define MAX(a, b)       ((a) > (b) ? (a) : (b))
#define MIN(a, b)       ((a) < (b) ? (a) : (b))

#if APUSYS_ENABLE_POWER_LOG
int g_pwr_log_level = APUSYS_PWR_LOG_INFO; /*kernel log level */
int g_pwr_ulog_level = APUSYS_PWR_LOG_INFO; /*uP log level */
#else
int g_pwr_log_level = APUSYS_PWR_LOG_ERR;
int g_pwr_ulog_level = APUSYS_PWR_LOG_ERR;
#endif

struct apusys_dvfs_opps apusys_opps;
struct workqueue_struct *apusys_power_wq; /* MT8192 TODO, not global? */
struct apusys_power_device *g_apu_pwr_dev; /* MT8192 TODO, not global? */
static int apusys_power_init_done;
static DEFINE_MUTEX(power_ctl_mtx);

/* MT8192 TODO: expect top power is ready*/
static int check_aputop_init_done(void)
{
	return true;
}

int32_t apusys_thermal_en_throttle_cb(enum DVFS_USER user,
		enum APU_OPP_INDEX opp)
{
	if (!check_aputop_init_done() || !apusys_power_init_done) {
		LOG_ERR("%s power is not ready to work!\n", __func__);
		return -ENODEV;
	}

	return _apusys_thermal_en_throttle(user, opp);
}
EXPORT_SYMBOL(apusys_thermal_en_throttle_cb);

int32_t apusys_thermal_dis_throttle_cb(enum DVFS_USER user)
{
	if (!check_aputop_init_done() || !apusys_power_init_done) {
		LOG_ERR("%s power is not ready to work!\n", __func__);
		return -ENODEV;
	}

	return _apusys_thermal_dis_throttle(user);
}
EXPORT_SYMBOL(apusys_thermal_dis_throttle_cb);

bool apu_get_power_on_status(enum DVFS_USER user)
{
	if (!check_aputop_init_done() || !apusys_power_init_done) {
		LOG_ERR("%s power is not ready to work!\n", __func__);
		return false;
	}

	return _check_power_status(user);
}
EXPORT_SYMBOL(apu_get_power_on_status);

uint8_t apusys_freq_to_opp(enum DVFS_VOLTAGE_DOMAIN buck_domain, uint32_t freq)
{
	uint8_t opp = 0;
	uint32_t next_freq = 0;

	if (!check_aputop_init_done() || !apusys_power_init_done) {
		LOG_ERR("%s power is not ready to work!\n", __func__);
		return 0;
	}

	for (opp = 0 ; opp < APUSYS_MAX_NUM_OPPS - 1 ; opp++) {
		next_freq = apusys_opps.opps[opp+1][buck_domain].freq + 1;
		if (freq >= next_freq &&
			freq <= (apusys_opps.opps[opp][buck_domain].freq + 1))
			break;
	}

	return opp;
}

// dedicated to register as a cooling device
int apu_power_device_register(enum DVFS_USER user, struct platform_device *pdev)
{
	mutex_lock(&power_ctl_mtx);

#if APUSYS_DEVFREQ_COOLING
	register_devfreq_cooling(pdev, user);
#endif
	mutex_unlock(&power_ctl_mtx);

	LOG_INF("%s add dvfs user %d success\n", __func__, user);
	return 0;
}

// dedicated to unregister from a cooling device
void apu_power_device_unregister(enum DVFS_USER user)
{
	mutex_lock(&power_ctl_mtx);

#if APUSYS_DEVFREQ_COOLING
	unregister_devfreq_cooling(user);
#endif
	mutex_unlock(&power_ctl_mtx);

	LOG_INF("%s remove dvfs user %d success\n", __func__, user);
}

int apu_power_callback_device_register(enum POWER_CALLBACK_USER user,
		void (*power_on_callback)(void *para),
		void (*power_off_callback)(void *para))
{
	/* MT8192 not rquired ?? */
	LOG_DBG("%s callback user:%d ok\n", __func__, user);
	return 0;
}

void apu_power_callback_device_unregister(enum POWER_CALLBACK_USER user)
{
	/* MT8192 not rquired ?? */
	LOG_DBG("%s callback user:%d ok\n", __func__, user);
}

int aputop_power_on(struct apusys_power_device *apusys_power)
{
	struct task_struct *power_task_handle = apusys_power->power_task_handle;

	if (!check_aputop_init_done() || !apusys_power_init_done) {
		LOG_ERR("%s power is not ready to work!\n", __func__);
		return -ENODEV;
	}

	mutex_lock(&power_ctl_mtx);

	pm_runtime_get_sync(apusys_power->dev);

	// wakeup power task to monitor rpc status
	_trigger_apusys_power_task(power_task_handle);

	mutex_unlock(&power_ctl_mtx);

	return 0;
}

int aputop_power_off(struct apusys_power_device *apusys_power)
{
	if (!check_aputop_init_done() || !apusys_power_init_done) {
		LOG_ERR("%s power is not ready to work!\n", __func__);
		return -ENODEV;
	}

	mutex_lock(&power_ctl_mtx);
	pm_runtime_put(apusys_power->dev);
	mutex_unlock(&power_ctl_mtx);

	return 0;
}

void apu_device_set_opp(struct apusys_power_device *apusys_power,
		enum DVFS_USER user, uint8_t opp)
{
	_apu_device_set_opp(apusys_power, user, opp);
}

int apu_device_power_off(struct apusys_power_device *apusys_power,
		enum DVFS_USER user)
{
	return _apu_device_power_off(apusys_power, user);
}

int apu_device_power_on(struct apusys_power_device *apusys_power,
		enum DVFS_USER user)
{
	return _apu_device_power_on(apusys_power, user);
}

static int apu_runtime_suspend(struct device *dev)
{
	struct apusys_power_device *apusys_power = dev_get_drvdata(dev);

	/* TODO */
	dev_info(apusys_power->dev, "%s\n", __func__);
	return 0;
}

static int apu_runtime_resume(struct device *dev)
{
	struct apusys_power_device *apusys_power = dev_get_drvdata(dev);

	/* TODO */
	dev_info(apusys_power->dev, "%s\n", __func__);
	return 0;
}

static const struct dev_pm_ops apu_power_pm_ops = {
	SET_RUNTIME_PM_OPS(apu_runtime_suspend, apu_runtime_resume, NULL)
};

static int apu_power_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct apusys_power_device *apusys_power;
	int ret = 0;

	apusys_power = devm_kzalloc(dev, sizeof(struct apusys_power_device), GFP_KERNEL);
	if (!apusys_power)
		return -ENOMEM;

	apusys_power->apusys_power_wq = create_workqueue("apusys_power_wq");
	if (IS_ERR(apusys_power->apusys_power_wq)) {
		LOG_ERR("%s create apusys power driver wq fail\n", __func__);
		goto err_exit;
	}
	apusys_power_wq = apusys_power->apusys_power_wq;

	platform_set_drvdata(pdev, apusys_power);

	apusys_power->dev = &pdev->dev;
	g_apu_pwr_dev = apusys_power;

	ret = _init_platform_resource(pdev);
	if (ret)
		goto err_exit;
	apusys_power_debugfs_init(apusys_power);

	ret = devm_of_platform_populate(&pdev->dev);
	if (ret  < 0)
		dev_err(&pdev->dev, "Fail to populate child nodes: %d\n", ret);

	LOG_INF("%s pm_runtime_enable \n", __func__);
	pm_runtime_enable(dev);

	apusys_power_init_done = 1;
	pr_info("%s success\n", __func__);
	return 0;

err_exit:
	if (apusys_power->apusys_power_wq != NULL) {
		flush_workqueue(apusys_power->apusys_power_wq);
		destroy_workqueue(apusys_power->apusys_power_wq);
		kfree(apusys_power->apusys_power_wq);
		apusys_power->apusys_power_wq = NULL;
	}
	pr_err("%s failed\n", __func__);
	return -1;

}

static int apu_power_remove(struct platform_device *pdev)
{
	struct apusys_power_device *apusys_power = platform_get_drvdata(pdev);

	if (!apusys_power)
		return -ENODEV;

	apusys_power_init_done = 0;

	if (apusys_power->apusys_power_wq != NULL) {
		flush_workqueue(apusys_power->apusys_power_wq);
		destroy_workqueue(apusys_power->apusys_power_wq);
		kfree(apusys_power->apusys_power_wq);
		apusys_power->apusys_power_wq = NULL;
	}

	pm_runtime_disable(apusys_power->dev);
	_uninit_platform_resource(pdev);

	return 0;
}

static const struct of_device_id apu_power_of_match[] = {
	{ .compatible = "mediatek,apusys_power" },
	{ /* end of list */},
};
MODULE_DEVICE_TABLE(of, apu_power_of_match);

static struct platform_driver apu_power_driver = {
	.probe	= apu_power_probe,
	.remove	= apu_power_remove,
	.driver = {
		.name = "apusys_power",
		.of_match_table = of_match_ptr(apu_power_of_match),
		.pm = &apu_power_pm_ops,

	},
};

static int __init apu_power_drv_init(void)
{
	return platform_driver_register(&apu_power_driver);
}
module_init(apu_power_drv_init)

static void __exit apu_power_drv_exit(void)
{
	platform_driver_unregister(&apu_power_driver);
}
module_exit(apu_power_drv_exit)

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("apu power driver");
