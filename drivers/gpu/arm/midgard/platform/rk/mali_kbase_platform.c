/*
 * Rockchip SoC Mali-T764 platform-dependent codes
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software FoundatIon.
 */


#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/fb.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/kernel.h>
#include <linux/list.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/pci.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/poll.h>
#include <linux/semaphore.h>
#include <linux/suspend.h>
#include <linux/uaccess.h>

#include <mali_kbase.h>
#include <mali_kbase_config.h>
#include <mali_kbase_defs.h>
#include <mali_kbase_gator.h>
#include <mali_kbase_mem.h>
#include <mali_kbase_mem_linux.h>
#include <mali_kbase_pm.h>
#include <mali_kbase_uku.h>
#include <mali_midg_regmap.h>

#include <platform/rk/mali_kbase_platform.h>

#define MALI_T7XX_DEFAULT_CLOCK 100000000

static int kbase_rk_pm_callback_power_on(struct kbase_device *kbdev)
{
	int ret;
	struct rk_mali_context *platform = kbdev->platform_context;

	if (platform->mali_power_status)
		return 0;

	ret = kbase_rk_platform_clk_enable(kbdev);
	if (ret)
		return ret;

	KBASE_TIMELINE_GPU_POWER(kbdev, 1);
	platform->mali_power_status = true;

	return 0;
}

static void kbase_rk_pm_callback_power_off(struct kbase_device *kbdev)
{
	struct rk_mali_context *platform = kbdev->platform_context;

	if (!platform->mali_power_status)
		return;

	kbase_rk_platform_clk_disable(kbdev);
	KBASE_TIMELINE_GPU_POWER(kbdev, 0);
	platform->mali_power_status = false;
}

static kbase_pm_callback_conf kbase_rk_pm_callbacks = {
	.power_on_callback = kbase_rk_pm_callback_power_on,
	.power_off_callback = kbase_rk_pm_callback_power_off,
};

static kbase_attribute kbase_rk_config_attributes[] = {
	{
	 KBASE_CONFIG_ATTR_POWER_MANAGEMENT_CALLBACKS,
	 (uintptr_t)&kbase_rk_pm_callbacks
	 }, {
	 KBASE_CONFIG_ATTR_PLATFORM_FUNCS,
	 (uintptr_t) &kbase_rk_platform_funcs
	 }, {
	 KBASE_CONFIG_ATTR_GPU_FREQ_KHZ_MAX,
	 KBASE_RK_GPU_FREQ_KHZ_MAX
	 }, {
	 KBASE_CONFIG_ATTR_GPU_FREQ_KHZ_MIN,
	 KBASE_RK_GPU_FREQ_KHZ_MIN
	 },
#ifdef CONFIG_MALI_DEBUG
/* Use more aggressive scheduling timeouts in
 * debug builds for testing purposes
 */
	{
	 KBASE_CONFIG_ATTR_JS_SCHEDULING_TICK_NS,
	 KBASE_RK_JS_SCHEDULING_TICK_NS_DEBUG
	 }, {
	 KBASE_CONFIG_ATTR_JS_SOFT_STOP_TICKS,
	 KBASE_RK_JS_SOFT_STOP_TICKS_DEBUG
	 }, {
	 KBASE_CONFIG_ATTR_JS_HARD_STOP_TICKS_SS,
	 KBASE_RK_JS_HARD_STOP_TICKS_SS_DEBUG
	 }, {
	 KBASE_CONFIG_ATTR_JS_HARD_STOP_TICKS_NSS,
	 KBASE_RK_JS_HARD_STOP_TICKS_NSS_DEBUG
	 }, {
	 KBASE_CONFIG_ATTR_JS_RESET_TICKS_SS,
	 KBASE_RK_JS_RESET_TICKS_SS_DEBUG
	 }, {
	 KBASE_CONFIG_ATTR_JS_RESET_TICKS_NSS,
	 KBASE_RK_JS_RESET_TICKS_NSS_DEBUG
	 },
#endif				/* CONFIG_MALI_DEBUG */
	{
	 KBASE_CONFIG_ATTR_JS_RESET_TIMEOUT_MS,
	 KBASE_RK_JS_RESET_TIMEOUT_MS
	 }, {
	 KBASE_CONFIG_ATTR_END,
	 0}
};

static kbase_platform_config kbase_rk_platform_config = {
	.attributes = kbase_rk_config_attributes,
};

kbase_platform_config *kbase_get_platform_config(void)
{
	return &kbase_rk_platform_config;
}

int kbase_platform_early_init(void)
{
	/* Nothing needed at this stage */
	return 0;
}

static int kbase_rk_platform_clk_get(struct kbase_device *kbdev)
{
	struct rk_mali_context *platform = kbdev->platform_context;

	platform->sclk = devm_clk_get(kbdev->dev, "sclk_gpu");
	if (IS_ERR(platform->sclk)) {
		dev_err(kbdev->dev, "failed to get [platform->sclk], %ld\n",
			PTR_ERR(platform->sclk));
		return PTR_ERR(platform->sclk);
	}
	platform->aclk = devm_clk_get(kbdev->dev, "aclk_gpu");
	if (IS_ERR(platform->aclk)) {
		platform->sclk = NULL;
		dev_err(kbdev->dev, "failed to get [platform->aclk], %ld\n",
			PTR_ERR(platform->aclk));
		return PTR_ERR(platform->aclk);
	}

	return 0;
}

static int kbase_rk_platform_clk_prepare(struct kbase_device *kbdev)
{
	struct rk_mali_context *platform = kbdev->platform_context;
	int ret;
	ret = clk_prepare(platform->sclk);
	if (ret) {
		dev_err(kbdev->dev, "prepare sclk error\n");
		return ret;
	}
	ret = clk_prepare(platform->aclk);
	if (ret) {
		clk_unprepare(platform->sclk);
		dev_err(kbdev->dev, "prepare aclk error\n");
		return ret;
	}
	return 0;
}

static void kbase_rk_platform_clk_unprepare(struct kbase_device *kbdev)
{
	struct rk_mali_context *platform = kbdev->platform_context;
	clk_unprepare(platform->sclk);
	clk_unprepare(platform->aclk);
}

int kbase_rk_platform_clk_enable(struct kbase_device *kbdev)
{
	struct rk_mali_context *platform = kbdev->platform_context;
	int ret;

	ret = clk_enable(platform->sclk);
	if (ret) {
		dev_err(kbdev->dev, "enable sclk error\n");
		return ret;
	}
	ret = clk_enable(platform->aclk);
	if (ret) {
		clk_disable(platform->sclk);
		dev_err(kbdev->dev, "enable aclk error\n");
		return ret;
	}

	return 0;
}

void kbase_rk_platform_clk_disable(struct kbase_device *kbdev)
{
	struct rk_mali_context *platform = kbdev->platform_context;

	clk_disable(platform->aclk);
	clk_disable(platform->sclk);
}

static int kbase_rk_platform_power_clock_init(struct kbase_device *kbdev)
{
	struct rk_mali_context *platform = kbdev->platform_context;
	int ret;

	ret = kbase_rk_platform_clk_get(kbdev);
	if (ret)
		return ret;
	ret = kbase_rk_platform_clk_prepare(kbdev);
	if (ret)
		return ret;
	ret = clk_set_rate(platform->sclk, MALI_T7XX_DEFAULT_CLOCK);
	if (ret) {
		dev_err(kbdev->dev, "mali set clock rate error, %d\n",
			ret);
		kbase_rk_platform_clk_unprepare(kbdev);
		return ret;
	}
	return 0;
}

static void kbase_rk_platform_power_clock_term(struct kbase_device *kbdev)
{
	kbase_rk_platform_clk_unprepare(kbdev);
	kbdev->platform_context = NULL;
}

static mali_bool kbase_rk_platform_init(struct kbase_device *kbdev)
{
	struct rk_mali_context *platform;

	platform = devm_kzalloc(kbdev->dev, sizeof(*platform), GFP_KERNEL);

	if (NULL == platform)
		return MALI_FALSE;

	kbdev->platform_context = platform;

	if (kbase_rk_platform_power_clock_init(kbdev))
		goto platform_init_fail;

	return MALI_TRUE;

platform_init_fail:
	kbdev->platform_context = NULL;
	return MALI_FALSE;
}

static void kbase_rk_platform_term(struct kbase_device *kbdev)
{
	kbase_rk_platform_power_clock_term(kbdev);
}

kbase_platform_funcs_conf kbase_rk_platform_funcs = {
	.platform_init_func = kbase_rk_platform_init,
	.platform_term_func = kbase_rk_platform_term,
};
