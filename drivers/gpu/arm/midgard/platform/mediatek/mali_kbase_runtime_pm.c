/*
 * Copyright (C) 2018 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See http://www.gnu.org/licenses/gpl-2.0.html for more details.
 */


#include <linux/of_address.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>
#include <mali_kbase.h>
#include "mali_kbase_config_platform.h"
#include <mali_kbase_defs.h>

static struct platform_device *Probe_GPU_core1_dev;
static struct platform_device *Probe_GPU_core2_dev;

static int mtk_gpu_core1_probe(struct platform_device *pdev)
{
	if (!pdev->dev.pm_domain)
		return -EPROBE_DEFER;

	Probe_GPU_core1_dev = pdev;

	pm_runtime_enable(&pdev->dev);

	return 0;
}

static int mtk_gpu_core1_remove(struct platform_device *pdev)
{
	pm_runtime_disable(&pdev->dev);
	return 0;
}

static const struct of_device_id mtk_gpu_core1_of_ids[] = {
	{ .compatible = "mediatek,gpu_core1",},
	{}
};

static struct platform_driver mtk_gpu_core1_driver = {
	.probe  = mtk_gpu_core1_probe,
	.remove = mtk_gpu_core1_remove,
	.driver = {
		.name = "gpu_core1",
		.of_match_table = mtk_gpu_core1_of_ids,
	}
};

static int mtk_gpu_core2_probe(struct platform_device *pdev)
{
	if (!pdev->dev.pm_domain)
		return -EPROBE_DEFER;

	Probe_GPU_core2_dev = pdev;

	pm_runtime_enable(&pdev->dev);

	return 0;
}

static int mtk_gpu_core2_remove(struct platform_device *pdev)
{
	pm_runtime_disable(&pdev->dev);
	return 0;
}

static const struct of_device_id mtk_gpu_core2_of_ids[] = {
	{ .compatible = "mediatek,gpu_core2",},
	{}
};

static struct platform_driver mtk_gpu_core2_driver = {
	.probe  = mtk_gpu_core2_probe,
	.remove = mtk_gpu_core2_remove,
	.driver = {
		.name = "gpu_core2",
		.of_match_table = mtk_gpu_core2_of_ids,
	}
};

static int pm_callback_power_on(struct kbase_device *kbdev)
{
	int ret = 1; /* Assume GPU has been powered off */
	int error;
	struct mfg_base *mfg = (struct mfg_base *)kbdev->platform_context;

	dev_dbg(kbdev->dev, "%s %p\n", __func__,
			(void *)kbdev->dev->pm_domain);

	if (regulator_is_enabled(mfg->vsram_gpu_regulator) == 0) {
		error = regulator_enable(mfg->vsram_gpu_regulator);
		if (error) {
			dev_dbg(kbdev->dev,
				"Power on Vsram_gpu failed error = %d\n",
				error);
			return 0;
		}
	}

	if (regulator_is_enabled(mfg->vgpu_regulator) == 0) {
		error = regulator_enable(mfg->vgpu_regulator);
		if (error) {
			dev_dbg(kbdev->dev,
				"Power on Vgpu failed error = %d\n", error);
			return 0;
		}
	}

	error = pm_runtime_get_sync(kbdev->dev);
	if (error != 0) {
		ret = 0;
		dev_dbg(kbdev->dev,
			"Power on core 0 failed (err: %d)\n", error);
	}

	error = pm_runtime_get_sync(&mfg->gpu_core1_dev->dev);
	if (error != 0) {
		ret = 0;
		dev_dbg(kbdev->dev,
			"Power on core 1 failed (err: %d)\n", error);
	}

	error = pm_runtime_get_sync(&mfg->gpu_core2_dev->dev);
	if (error != 0) {
		ret = 0;
		dev_dbg(kbdev->dev,
			"Power on core 2 failed (err: %d)\n", error);
	}

	dev_dbg(kbdev->dev, "pm_runtime_get_sync returned %d\n", error);

	error = clk_prepare_enable(mfg->clk_main_parent);
	if (error != 0) {
		dev_dbg(kbdev->dev,
			"clk_main_parent clock enable failed (err: %d)\n",
			error);
		ret = 0;
	}

	error = clk_prepare_enable(mfg->clk_mux);
	if (error != 0) {
		dev_dbg(kbdev->dev,
			"clk_mux clock enable failed (err: %d)\n", error);
		ret = 0;
	}

	error = clk_prepare_enable(mfg->subsys_mfg_cg);
	if (error != 0) {
		dev_dbg(kbdev->dev,
			"subsys_mfg_cg clock enable failed (err: %d)\n", error);
		ret = 0;
	}

	return ret;
}

static void pm_callback_power_off(struct kbase_device *kbdev)
{
	struct mfg_base *mfg = (struct mfg_base *)kbdev->platform_context;
	int error;

	dev_dbg(kbdev->dev, "%s\n", __func__);

	clk_disable_unprepare(mfg->subsys_mfg_cg);

	clk_disable_unprepare(mfg->clk_mux);

	clk_disable_unprepare(mfg->clk_main_parent);

	error = pm_runtime_put_sync(&mfg->gpu_core2_dev->dev);
	if (error != 0)
		dev_dbg(kbdev->dev,
		"Power off core 2 failed (err: %d)\n", error);

	error = pm_runtime_put_sync(&mfg->gpu_core1_dev->dev);
	if (error != 0)
		dev_dbg(kbdev->dev,
		"Power off core 1 failed (err: %d)\n", error);

	error = pm_runtime_put_sync(kbdev->dev);
	if (error != 0)
		dev_dbg(kbdev->dev,
		"Power off core 0 failed (err: %d)\n", error);

	if (regulator_is_enabled(mfg->vgpu_regulator) > 0) {
		error = regulator_disable(mfg->vgpu_regulator);
		if (error)
			dev_dbg(kbdev->dev,
			"Power off Vgpu failed error = %d\n", error);
	}

	if (regulator_is_enabled(mfg->vsram_gpu_regulator) > 0) {
		error = regulator_disable(mfg->vsram_gpu_regulator);
		if (error)
			dev_dbg(kbdev->dev,
			"Power off Vsram_gpu failed error = %d\n", error);
	}
}

int kbase_device_runtime_init(struct kbase_device *kbdev)
{
	dev_dbg(kbdev->dev, "%s\n", __func__);

	return 0;
}

void kbase_device_runtime_disable(struct kbase_device *kbdev)
{
	dev_dbg(kbdev->dev, "%s\n", __func__);
}

static int pm_callback_runtime_on(struct kbase_device *kbdev)
{
	dev_dbg(kbdev->dev, "%s\n", __func__);

	return 0;
}

static void pm_callback_runtime_off(struct kbase_device *kbdev)
{
	dev_dbg(kbdev->dev, "%s\n", __func__);
}

static void pm_callback_resume(struct kbase_device *kbdev)
{
	int ret = pm_callback_runtime_on(kbdev);

	WARN_ON(ret);
}

static void pm_callback_suspend(struct kbase_device *kbdev)
{
	pm_callback_runtime_off(kbdev);
}

struct kbase_pm_callback_conf pm_callbacks = {
	.power_on_callback = pm_callback_power_on,
	.power_off_callback = pm_callback_power_off,
	.power_suspend_callback = pm_callback_suspend,
	.power_resume_callback = pm_callback_resume,
#ifdef KBASE_PM_RUNTIME
	.power_runtime_init_callback = kbase_device_runtime_init,
	.power_runtime_term_callback = kbase_device_runtime_disable,
	.power_runtime_on_callback = pm_callback_runtime_on,
	.power_runtime_off_callback = pm_callback_runtime_off,
#else				/* KBASE_PM_RUNTIME */
	.power_runtime_init_callback = NULL,
	.power_runtime_term_callback = NULL,
	.power_runtime_on_callback = NULL,
	.power_runtime_off_callback = NULL,
#endif				/* KBASE_PM_RUNTIME */
};


int mali_mfgsys_init(struct kbase_device *kbdev, struct mfg_base *mfg)
{
	int err = 0;
	unsigned int volt;

	if (!Probe_GPU_core1_dev || !Probe_GPU_core2_dev) {
		dev_dbg(kbdev->dev,
		"Wait for other power domain ret: %d\n", -EPROBE_DEFER);
		return -EPROBE_DEFER;
	}

	mfg->gpu_core1_dev = Probe_GPU_core1_dev;
	mfg->gpu_core2_dev = Probe_GPU_core2_dev;

	mfg->clk_main_parent = devm_clk_get(kbdev->dev, "clk_main_parent");
	if (IS_ERR(mfg->clk_main_parent)) {
		err = PTR_ERR(mfg->clk_main_parent);
		dev_dbg(kbdev->dev, "devm_clk_get clk_main_parent failed\n");
		return err;
	}

	mfg->clk_mux = devm_clk_get(kbdev->dev, "clk_mux");
	if (IS_ERR(mfg->clk_mux)) {
		err = PTR_ERR(mfg->clk_mux);
		dev_dbg(kbdev->dev, "devm_clk_get clk_mux failed\n");
		return err;
	}

	mfg->subsys_mfg_cg = devm_clk_get(kbdev->dev, "subsys_mfg_cg");
	if (IS_ERR(mfg->subsys_mfg_cg)) {
		err = PTR_ERR(mfg->subsys_mfg_cg);
		dev_dbg(kbdev->dev, "devm_clk_get subsys_mfg_cg failed\n");
		return err;
	}

	mfg->vsram_gpu_regulator = devm_regulator_get(kbdev->dev, "Vsram_gpu");
	if (IS_ERR(mfg->vsram_gpu_regulator)) {
		err = PTR_ERR(mfg->vsram_gpu_regulator);
		dev_dbg(kbdev->dev, "devm_regulator_get Vsram_gpu failed\n");
		return err;

	} else {
		err = regulator_set_voltage(mfg->vsram_gpu_regulator,
			VSRAM_GPU_MAX_VOLT, VSRAM_GPU_MAX_VOLT+125);
		if (err < 0)
			dev_dbg(kbdev->dev,
			"Vsram_gpu regulator set voltage failed: %d\n",	err);
		else {
			dev_dbg(kbdev->dev,
				"Set Vsram_gpu regulator voltage: %d mV\n",
				VSRAM_GPU_MAX_VOLT/1000);
			mfg->current_status.vgpu_sram = VSRAM_GPU_MAX_VOLT;
		}

		err = regulator_enable(mfg->vsram_gpu_regulator);
		if (err < 0) {
			dev_dbg(kbdev->dev,
				"Vsram_gpu regulator_enable failed: %d\n", err);
			regulator_put(mfg->vsram_gpu_regulator);
		} else {
			dev_dbg(kbdev->dev, "Enable Vsram_gpu regulator\n");
		}

		volt = regulator_get_voltage(mfg->vsram_gpu_regulator);
		if (volt == VSRAM_GPU_MAX_VOLT)
			dev_dbg(kbdev->dev, "Vsram_gpu volt test passed\n");
	}

	mfg->vgpu_regulator = devm_regulator_get(kbdev->dev, "Vgpu");
	if (IS_ERR(mfg->vgpu_regulator)) {
		err = PTR_ERR(mfg->vgpu_regulator);
		dev_dbg(kbdev->dev, "devm_regulator_get Vgpu failed\n");
		return err;

	} else {
		err = regulator_set_voltage(mfg->vgpu_regulator,
			VGPU_MAX_VOLT, VGPU_MAX_VOLT+125);
		if (err < 0) {
			dev_dbg(kbdev->dev,
				"Vgpu regulator set voltage failed: %d\n", err);
		} else {
			dev_dbg(kbdev->dev,
				"Set Vgpu regulator voltage: %d mV\n",
				VGPU_MAX_VOLT/1000);
			mfg->current_status.vgpu = VGPU_MAX_VOLT;
		}

		err = regulator_enable(mfg->vgpu_regulator);
		if (err < 0) {
			dev_dbg(kbdev->dev,
				"Vgpu regulator_enable failed: %d\n", err);
			regulator_put(mfg->vgpu_regulator);
		} else {
			dev_dbg(kbdev->dev, "Enable Vgpu regulator\n");
		}

		volt = regulator_get_voltage(mfg->vgpu_regulator);
		if (volt == VGPU_MAX_VOLT)
			dev_dbg(kbdev->dev, "Vgpu volt test passed\n");
	}

	return 0;
}

void mali_mfgsys_deinit(struct kbase_device *kbdev)
{
	int result;
	struct mfg_base *mfg = (struct mfg_base *)kbdev->platform_context;

	result = regulator_is_enabled(mfg->vgpu_regulator);
	if (result) {
		result = regulator_disable(mfg->vgpu_regulator);
		if (result < 0) {
			dev_dbg(kbdev->dev,
				"Vgpu regulator_disable failed: %d\n", result);
			regulator_put(mfg->vgpu_regulator);
		} else {
			dev_dbg(kbdev->dev, "Disable Vgpu regulator\n");
		}
	}

	result = regulator_is_enabled(mfg->vsram_gpu_regulator);
	if (result) {
		result = regulator_disable(mfg->vsram_gpu_regulator);
		if (result < 0) {
			dev_dbg(kbdev->dev,
				"Vsram_gpu regulator_disable failed: %d\n",
				result);
			regulator_put(mfg->vsram_gpu_regulator);
		} else {
			dev_dbg(kbdev->dev, "Disable Vsram_gpu regulator\n");
		}
	}
}


static int platform_init(struct kbase_device *kbdev)
{
	int err;
	struct mfg_base *mfg;

	if (!kbdev->dev->pm_domain)
		return -EPROBE_DEFER;

	mfg = devm_kzalloc(kbdev->dev, sizeof(*mfg), GFP_KERNEL);
	if (!mfg)
		return -ENOMEM;

	err = mali_mfgsys_init(kbdev, mfg);
	if (err)
		return err;

	kbdev->platform_context = mfg;
	pm_runtime_enable(kbdev->dev);

	err = clk_set_rate(mfg->clk_main_parent, GPU_FREQ_KHZ_MAX * 1000);
	mfg->current_status.gpu_freq_hz = GPU_FREQ_KHZ_MAX * 1000;
	if (err) {
		dev_dbg(kbdev->dev, "Failed to set clock %d kHz\n",
				GPU_FREQ_KHZ_MAX);
		return err;
	}

	err = clk_set_parent(mfg->clk_mux, mfg->clk_main_parent);
	if (err) {
		dev_dbg(kbdev->dev, "Failed to select main clock src\n");
		return err;
	}

	return 0;
}

static void platform_term_func(struct kbase_device *kbdev)
{
	mali_mfgsys_deinit(kbdev);
	pm_runtime_disable(kbdev->dev);
}

struct kbase_platform_funcs_conf platform_funcs = {
	.platform_init_func = platform_init,
	.platform_term_func = platform_term_func
};

#if defined(MODULE)
int mtk_mfg_core1(void)
#else
static int __init mtk_mfg_core1(void)
#endif
{
	int ret;

	ret = platform_driver_register(&mtk_gpu_core1_driver);
	if (ret != 0) {
		pr_debug("%s: Failed to GPU core 1 driver", __func__);
		return ret;
	}

	return ret;
}

#if defined(MODULE)
int mtk_mfg_core2(void)
#else
static int __init mtk_mfg_core2(void)
#endif
{
	int ret;

	ret = platform_driver_register(&mtk_gpu_core2_driver);
	if (ret != 0) {
		pr_debug("%s: Failed to GPU core 2 driver", __func__);
		return ret;
	}

	return ret;
}


#ifndef MODULE
subsys_initcall(mtk_mfg_core1);
subsys_initcall(mtk_mfg_core2);
#endif

