/* drivers/gpu/t6xx/kbase/src/platform/rk/mali_kbase_platform.c
 *
 * Rockchip SoC Mali-T764 platform-dependent codes
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software FoundatIon.
 */

/**
 * @file mali_kbase_platform.c
 * Platform-dependent init.
 */
#include <mali_kbase.h>
#include <mali_kbase_pm.h>
#include <mali_kbase_uku.h>
#include <mali_kbase_mem.h>
#include <mali_midg_regmap.h>
#include <mali_kbase_mem_linux.h>

#include <linux/module.h>
#include <linux/init.h>
#include <linux/poll.h>
#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/platform_device.h>
#include <linux/pci.h>
#include <linux/miscdevice.h>
#include <linux/list.h>
#include <linux/semaphore.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/interrupt.h>
#include <linux/io.h>

#include <linux/fb.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <platform/rk/mali_kbase_platform.h>

#include <mali_kbase_gator.h>

/*
**#include <linux/rockchip/dvfs.h>
*/

#define MALI_T7XX_DEFAULT_CLOCK 100000
#define MALI_KHZ 1000

static int mali_clk_status;
static int mali_pd_status;

int mali_dvfs_clk_set(struct clk *node, unsigned long rate)
{
	int ret = 0;

	if (!node) {
		pr_info("clk_get_dvfs_node error\r\n");
		ret = -1;
	}
	ret = clk_set_rate(node, rate * MALI_KHZ);
	if (ret)
		pr_info("dvfs_clk_set_rate error\r\n");

	return ret;
}
static int kbase_platform_power_clock_init(kbase_device *kbdev)
{
	struct device *dev = kbdev->dev;
	struct rk_context *platform;

	platform = (struct rk_context *)kbdev->platform_context;
	if (NULL == platform)
		panic("oops");
#if 0
	/* enable mali t760 powerdomain*/
	platform->mali_pd = clk_get(NULL, "pd_gpu");
	if (IS_ERR_OR_NULL(platform->mali_pd)) {
		platform->mali_pd = NULL;
		dev_info(dev, "%s, %s(): failed to get [platform->mali_pd]\n",
			__FILE__, __func__);
		goto out;
	} else {
		clk_prepare_enable(platform->mali_pd);
		dev_info(dev, "mali pd enabled\n");
	}
#endif
	mali_pd_status = 1;

	/* enable mali t760 clock */
	platform->mali_sclk = devm_clk_get(dev, "sclk_gpu");
	if (IS_ERR_OR_NULL(platform->mali_sclk)) {
		platform->mali_sclk = NULL;
		dev_info(dev, "%s, %s(): failed to get [platform->mali_sclk]\n",
			__FILE__, __func__);
		goto out;
	} else {
		clk_prepare_enable(platform->mali_sclk);
		dev_info(dev, "mali sclk enabled\n");
	}
	platform->mali_aclk = devm_clk_get(dev, "aclk_gpu");
	if (IS_ERR_OR_NULL(platform->mali_aclk)) {
		platform->mali_aclk = NULL;
		dev_info(dev, "%s, %s(): failed to get [platform->mali_aclk]\n",
			__FILE__, __func__);
		goto out;
	} else {
		clk_prepare_enable(platform->mali_aclk);
		dev_info(dev, "mali aclk enabled\n");
	}
	mali_dvfs_clk_set(platform->mali_sclk, MALI_T7XX_DEFAULT_CLOCK);
	mali_clk_status = 1;

	return 0;

out:
	return -EPERM;

}
int kbase_platform_clock_off(struct kbase_device *kbdev)
{
	struct rk_context *platform;

	if (!kbdev)
		return -ENODEV;

	platform = (struct rk_context *)kbdev->platform_context;
	if (!platform)
		return -ENODEV;

	if (mali_clk_status == 0)
		return 0;

	if ((platform->mali_sclk))
		clk_disable_unprepare(platform->mali_sclk);
	if ((platform->mali_aclk))
		clk_disable_unprepare(platform->mali_aclk);
	mali_clk_status = 0;

	return 0;
}

int kbase_platform_clock_on(struct kbase_device *kbdev)
{
	struct rk_context *platform;

	if (!kbdev)
		return -ENODEV;

	platform = (struct rk_context *)kbdev->platform_context;
	if (!platform)
		return -ENODEV;

	if (mali_clk_status == 1)
		return 0;

	if (platform->mali_sclk)
		clk_prepare_enable(platform->mali_sclk);
	if (platform->mali_aclk)
		clk_prepare_enable(platform->mali_aclk);
	mali_clk_status = 1;

	return 0;
}
int kbase_platform_is_power_on(void)
{
	return mali_pd_status;
}

int kbase_platform_power_on(struct kbase_device *kbdev)
{
	struct rk_context *platform;

	if (!kbdev)
		return -ENODEV;

	platform = (struct rk_context *)kbdev->platform_context;
	if (!platform)
		return -ENODEV;

	if (mali_pd_status == 1)
		return 0;
#if 0
	if (platform->mali_pd)
		clk_prepare_enable(platform->mali_pd);
#endif
	mali_pd_status = 1;
	KBASE_TIMELINE_GPU_POWER(kbdev, 1);

	return 0;
}

int kbase_platform_power_off(struct kbase_device *kbdev)
{
	struct rk_context *platform;

	if (!kbdev)
		return -ENODEV;

	platform = (struct rk_context *)kbdev->platform_context;
	if (!platform)
		return -ENODEV;

	if (mali_pd_status == 0)
		return 0;
#if 0
	if (platform->mali_pd)
		clk_disable_unprepare(platform->mali_pd);
#endif
	mali_pd_status = 0;
	KBASE_TIMELINE_GPU_POWER(kbdev, 0);

	return 0;
}

int kbase_platform_cmu_pmu_control(struct kbase_device *kbdev, int control)
{
	unsigned long flags;
	struct rk_context *platform;

	if (!kbdev)
		return -ENODEV;

	platform = (struct rk_context *)kbdev->platform_context;
	if (!platform)
		return -ENODEV;

	spin_lock_irqsave(&platform->cmu_pmu_lock, flags);

	/* off */
	if (control == 0) {
		if (platform->cmu_pmu_status == 0) {
			spin_unlock_irqrestore(&platform->cmu_pmu_lock, flags);
			return 0;
		}

		if (kbase_platform_power_off(kbdev))
			panic("failed to turn off mali power domain\n");
		if (kbase_platform_clock_off(kbdev))
			panic("failed to turn off mali clock\n");

		platform->cmu_pmu_status = 0;
		dev_info(kbdev->dev, "turn off mali power\n");
	} else {
		/* on */
		if (platform->cmu_pmu_status == 1) {
			spin_unlock_irqrestore(&platform->cmu_pmu_lock, flags);
			return 0;
		}

		if (kbase_platform_power_on(kbdev))
			panic("failed to turn on mali power domain\n");
		if (kbase_platform_clock_on(kbdev))
			panic("failed to turn on mali clock\n");

		platform->cmu_pmu_status = 1;
		dev_info(kbdev->dev, "turn on mali power\n");
	}

	spin_unlock_irqrestore(&platform->cmu_pmu_lock, flags);

	return 0;
}


mali_error kbase_platform_init(struct kbase_device *kbdev)
{
	struct rk_context *platform;

	platform = kmalloc(sizeof(struct rk_context), GFP_KERNEL);

	if (NULL == platform)
		return MALI_ERROR_OUT_OF_MEMORY;

	kbdev->platform_context = (void *)platform;

	platform->cmu_pmu_status = 0;

	spin_lock_init(&platform->cmu_pmu_lock);

	if (kbase_platform_power_clock_init(kbdev))
		goto clock_init_fail;

	/* Enable power */
	kbase_platform_cmu_pmu_control(kbdev, 1);

	return MALI_ERROR_NONE;

 clock_init_fail:
	kfree(platform);

	return MALI_ERROR_FUNCTION_FAILED;
}

void kbase_platform_term(kbase_device *kbdev)
{
	struct rk_context *platform;

	platform = (struct rk_context *)kbdev->platform_context;

	/* Disable power */
	kbase_platform_cmu_pmu_control(kbdev, 0);

	kfree(kbdev->platform_context);
	kbdev->platform_context = 0;
	return;
}
