// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2025 MediaTek Inc.
 */

#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_domain.h>
#include "ghpm_wrapper.h"
#include "gpufreq_v2.h"

struct gpufreq_pd_data {
	struct generic_pm_domain genpd;
};

static int gpufreq_pd_power_on(struct generic_pm_domain *genpd)
{
	int ret;
	struct gpufreq_pd_data *pd =
		container_of(genpd, struct gpufreq_pd_data, genpd);

	ret = gpueb_ctrl(GHPM_ON, MFG1_OFF, SUSPEND_POWER_ON);
	if (ret) {
		dev_err(&pd->genpd.dev, "GPUEB-on fail (ret: %d)", ret);
		return ret;
	}

	if (gpufreq_power_control(GPU_PWR_ON) < 0) {
		dev_err(&pd->genpd.dev, "Power On Failed");
		return -EINVAL;
	}

	if (gpufreq_active_sleep_control(GPU_PWR_ON) < 0) {
		dev_err(&pd->genpd.dev, "Active failed (on)");
		return -EINVAL;
	}

	dev_info(&pd->genpd.dev, "Power on");
	return 0;
}

static int gpufreq_pd_power_off(struct generic_pm_domain *genpd)
{
	int ret;
	struct gpufreq_pd_data *pd =
		container_of(genpd, struct gpufreq_pd_data, genpd);

	if (gpufreq_active_sleep_control(GPU_PWR_OFF) < 0) {
		dev_err(&pd->genpd.dev, "Sleep Failed (off)");
		return -EINVAL;
	}

	if (gpufreq_power_control(GPU_PWR_OFF) < 0) {
		dev_err(&pd->genpd.dev, "Power Off Failed");
		return -EINVAL;
	}

	ret = gpueb_ctrl(GHPM_OFF, MFG1_OFF, SUSPEND_POWER_OFF);
	if (ret) {
		dev_err(&pd->genpd.dev, "gpueb off fail, return value=%d", ret);
		return ret;
	}

	dev_info(&pd->genpd.dev, "Power Off");
	return 0;
}

static int gpufreq_pd_probe(struct platform_device *pdev)
{
	struct gpufreq_pd_data *pd;
	struct resource *res;

	pd = devm_kzalloc(&pdev->dev, sizeof(*pd), GFP_KERNEL);
	if (!pd)
		return -ENOMEM;

	pd->genpd.name = "gpufreq-pm-domain";
	pd->genpd.power_on = gpufreq_pd_power_on;
	pd->genpd.power_off = gpufreq_pd_power_off;

	pm_genpd_init(&pd->genpd, NULL, true);
	of_genpd_add_provider_simple(pdev->dev.of_node, &pd->genpd);
	platform_set_drvdata(pdev, pd);

	dev_info(&pdev->dev, "gpufreq-pm-domain registered");
	return 0;
}

static void gpufreq_pd_remove(struct platform_device *pdev)
{
	struct gpufreq_pd_data *pd = platform_get_drvdata(pdev);
	of_genpd_del_provider(pdev->dev.of_node);
	pm_genpd_remove(&pd->genpd);
}

static const struct of_device_id gpufreq_pd_of_match[] = {
	{
		.compatible = "mediatek,gpufreq-pm-domain",
	},
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, gpufreq_pd_of_match);

static struct platform_driver gpufreq_pd_driver = {
    .probe = gpufreq_pd_probe,
    .remove_new = gpufreq_pd_remove,
    .driver = {
        .name = "gpufreq-pm-domain",
        .of_match_table = gpufreq_pd_of_match,
    },
};
module_platform_driver(gpufreq_pd_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MTK GPUFREQ Power Domain Provider Driver");
