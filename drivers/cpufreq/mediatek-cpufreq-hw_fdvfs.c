// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2023 MediaTek Inc.
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of_address.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/cpufreq.h>
#include <linux/topology.h>
#include "mediatek-cpufreq-hw_fdvfs.h"

static int fdvfs_support = UNSUPPORTED;
static void __iomem *fdvfs_base, *fdvfs_reg, *fdvfs_cci_reg;

static unsigned int ioremap_fdvfs_reg(struct platform_device *pdev)
{
	fdvfs_reg = devm_platform_ioremap_resource_byname(pdev, "fdvfs-reg");
	if (!fdvfs_reg) {
		pr_info("%s failed to map resource %d\n", __func__, FDVFS_REG);
		goto no_res;
	}

	fdvfs_cci_reg = devm_platform_ioremap_resource_byname(pdev, "fdvfs-cci-reg");
	if (!fdvfs_cci_reg) {
		pr_info("%s failed to map resource %d\n", __func__, FDVFS_CCI_REG);
		goto no_res;
	}

	pr_info("%s: fdvfs reg mapping success.\n", __func__);
	return 1;

no_res:
	return 0;
}

int check_fdvfs_support(void)
{
	struct device_node *np;
	struct platform_device *pdev;
	int ret = 0;

	if (fdvfs_support != UNSUPPORTED)
		return fdvfs_support == SUPPORTED ? SUPPORTED : UNKNOWN;

	np = of_find_compatible_node(NULL, NULL, "mediatek,fdvfs");
	if (!np) {
		pr_info("failed to find node @ %s\n", __func__);
		ret = -EINVAL;
		goto fdvfs_disable;
	}

	pdev = of_find_device_by_node(np);
	if (!pdev) {
		pr_info("failed to find pdev @ %s\n", __func__);
		ret = -EINVAL;
		goto fdvfs_disable;
	}

	fdvfs_base = devm_platform_ioremap_resource_byname(pdev, "fdvfs-support");
	if (!fdvfs_base) {
		ret = -ENOMEM;
		goto no_res;
	}

	if (readl_relaxed(fdvfs_base) == FDVFS_MAGICNUM && ioremap_fdvfs_reg(pdev)) {
		fdvfs_support = SUPPORTED;
		pr_info("%s: fdvfs supports\n", __func__);
	} else {
		fdvfs_support = UNKNOWN;
		pr_info("%s: fdvfs not supports\n", __func__);
	}

	of_node_put(np);
	return fdvfs_support;

no_res:
	pr_info("%s can't get mem resource %d\n", __func__, FDVFS_SUPPORT);
fdvfs_disable:
	pr_info("%s fdvfs is disabled: %d\n", __func__, ret);
	fdvfs_support = UNKNOWN;
	of_node_put(np);

	return ret;
}

int cpufreq_fdvfs_switch(unsigned int target_f, struct cpufreq_policy *policy)
{
	unsigned int cpu;

	target_f = DIV_ROUND_UP(target_f, FDVFS_FREQU);
	for_each_cpu(cpu, policy->real_cpus) {
		writel_relaxed(target_f, fdvfs_reg + cpu*CPU_OFS);
	}

	return 0;
}

int cpufreq_fdvfs_cci_switch(unsigned int target_f)
{

	if (fdvfs_support != SUPPORTED || fdvfs_cci_reg == NULL)
		return 0;

	target_f = DIV_ROUND_UP(target_f, FDVFS_FREQU);
	writel_relaxed(target_f, fdvfs_cci_reg);

	return 1;
}
EXPORT_SYMBOL_GPL(cpufreq_fdvfs_cci_switch);

MODULE_AUTHOR("Haohao Yang <Haohao.yang@mediatek.com>");
MODULE_DESCRIPTION("fdvfs apis");
MODULE_LICENSE("GPL");
