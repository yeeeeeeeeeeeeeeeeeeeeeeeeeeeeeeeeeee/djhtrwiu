/*
* Copyright (C) Fuzhou Rockchip Electronics Co.Ltd
* Author:
*      Chris Zhong <zyw@rock-chips.com>
*
* This program is free software; you can redistribute it and/or modify it
* under the terms of the GNU General Public License as published by the
* Free Software Foundation; either version 2 of the License, or (at your
* option) any later version.
*/

#include <drm/drmP.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_crtc_helper.h>
#include <drm/drm_dp_helper.h>
#include <drm/drm_edid.h>
#include <drm/drm_of.h>

#include <linux/component.h>
#include <linux/clk.h>
#include <linux/firmware.h>
#include <linux/mfd/syscon.h>
#include <linux/regmap.h>
#include <linux/reset.h>

#include <video/of_videomode.h>
#include <video/videomode.h>

#include "rockchip_drm_vop.h"
#include "cdn-dp-core.h"
#include "cdn-dp-reg.h"

static const struct of_device_id cdn_dp_dt_ids[] = {
	{.compatible = "rockchip,cdn-dp",},
	{}
};

MODULE_DEVICE_TABLE(of, cdn_dp_dt_ids);

static int cdn_dp_clk_enable(struct cdn_dp_device *dp)
{
	int ret = 0;
	int clk_rate = 100000000;

	ret = clk_prepare_enable(dp->pclk);
	if (ret < 0) {
		dev_err(dp->dev, "cannot enable dp pclk %d\n", ret);
		goto err_pclk;
	}

	ret = clk_prepare_enable(dp->core_clk);
	if (ret < 0) {
		dev_err(dp->dev, "cannot enable core_clk %d\n", ret);
		goto err_core_clk;
	}

	ret = clk_set_rate(dp->core_clk, clk_rate);
	if (ret < 0) {
		dev_err(dp->dev, "cannot set dp core clk to 200Mhz %d\n",
			ret);
		goto err_set_rate;
	}

	/* notice fw the clk freq value */
	writel(clk_rate / 1000000, dp->regs + SW_CLK_H);

	return 0;

err_set_rate:
	clk_disable_unprepare(dp->core_clk);
err_core_clk:
	clk_disable_unprepare(dp->pclk);
err_pclk:
	return ret;
}

static int cdn_dp_init(struct cdn_dp_device *dp)
{
	struct device *dev = dp->dev;
	struct device_node *np = dev->of_node;
	struct platform_device *pdev = to_platform_device(dev);
	struct resource *res;
	int ret;

	dp->grf = syscon_regmap_lookup_by_phandle(np, "rockchip,grf");
	if (IS_ERR(dp->grf)) {
		dev_err(dev, "cdn-dp needs rockchip,grf property\n");
		return PTR_ERR(dp->grf);
	}

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	dp->regs = devm_ioremap_resource(dev, res);
	if (IS_ERR(dp->regs)) {
		dev_err(dev, "ioremap reg failed\n");
		return PTR_ERR(dp->regs);
	}

	res = platform_get_resource(pdev, IORESOURCE_MEM, 1);
	dp->phy0_regs = devm_ioremap_resource(dev, res);
	if (IS_ERR(dp->phy0_regs)) {
		dev_err(dev, "ioremap phy0_regs failed\n");
		return PTR_ERR(dp->phy0_regs);
	}

	res = platform_get_resource(pdev, IORESOURCE_MEM, 2);
	dp->phy1_regs = devm_ioremap_resource(dev, res);
	if (IS_ERR(dp->phy1_regs)) {
		dev_err(dev, "ioremap phy1_regs failed\n");
		return PTR_ERR(dp->phy1_regs);
	}

	dp->core_clk = devm_clk_get(dev, "core_clk");
	if (IS_ERR(dp->core_clk)) {
		dev_err(dev, "cannot get core_clk_dp\n");
		return PTR_ERR(dp->core_clk);
	}

	dp->pclk = devm_clk_get(dev, "pclk");
	if (IS_ERR(dp->pclk)) {
		dev_err(dev, "cannot get pclk\n");
		return PTR_ERR(dp->pclk);
	}

	dp->reset0 = devm_reset_control_get(&pdev->dev, "phy0_reset");
        if (IS_ERR(dp->reset0)) {
                dev_err(&pdev->dev, "failed to get dp 0 reset\n");
                return PTR_ERR(dp->reset0);
        }

	dp->reset1 = devm_reset_control_get(&pdev->dev, "phy1_reset");
        if (IS_ERR(dp->reset1)) {
                dev_err(&pdev->dev, "failed to get dp 1 reset\n");
                return PTR_ERR(dp->reset1);
        }

	dp->tcphy_reset0 = devm_reset_control_get(&pdev->dev, "uphy0-tcphy");
        if (IS_ERR(dp->tcphy_reset0)) {
                dev_err(&pdev->dev, "failed to get tcphy_reset0 reset\n");
                return PTR_ERR(dp->tcphy_reset0);
        }

	dp->tcphy_reset1 = devm_reset_control_get(&pdev->dev, "uphy1-tcphy");
        if (IS_ERR(dp->tcphy_reset1)) {
                dev_err(&pdev->dev, "failed to get dp tcphy_reset1 reset\n");
                return PTR_ERR(dp->tcphy_reset1);
        }

	ret = cdn_dp_clk_enable(dp);
	if (ret < 0) {
		dev_err(dp->dev, "cannot enable dp clk %d\n", ret);
		return ret;
	}

//	tcphy_init_dp_only(dp,0, 4, 16);

	dev_set_name(dp->dev, "cdn-dp");

	return 0;
}

static ssize_t afe_show(struct device *kdev, struct device_attribute *attr, char *buf)
{
	ssize_t count;

	count = snprintf(buf, PAGE_SIZE, "port_id, lanes, rate, swing, preEmphasis, ssc, training_type\n"
	"port id: 0 or 1\n"
	"lanes: 1, 2 or 4\n"
	"rate: RGB is 16, HRB is 27; HBR2 is 54 \n"
	"swing: 0, 1, 2 or 3\n"
	"preEmphasis: 0, 1, 2 or 3\n"
	"ssc: disable: 0; enable: 1\n"
	"training_type: PRBS7: 0; PLTPAT: 1; PCTPAT: 2; COMP: 3; D10.2: 6; HBR2CPAT: 8\n"
	"for example:\n"
	"echo \"0,4,54,0,0,0,0\" > afe_test\n"
	"0 port, 4 lanes, HBR2, swing = 0, preEmphasis = 0, disable ssc, PRBS7 training type\n"
	);

	return count;
}

static ssize_t afe_store(struct device *kdev,
			 struct device_attribute *attr,
			 const char *buf, size_t count)
{
	struct platform_device *pdev = container_of(kdev, struct platform_device, dev);
	struct cdn_dp_device *dp = platform_get_drvdata(pdev);
	int ret, port, lanes, rate;
	int swing, preEmphasis, ssc, training_type;
	char *token, *sptr;
	struct cdn_dp_afe afe_dev;
	char mem[50];

	strcpy(mem, buf);
	//	return -EFAULT;
	sptr = mem;

	token = strsep(&sptr, ",");
	ret = kstrtou32(token, 0, &port);
	if (ret)
		return ret;

	token = strsep(&sptr, ",");
	ret = kstrtou32(token, 0, &lanes);
	if (ret)
		return ret;
	
	token = strsep(&sptr, ",");
	ret = kstrtou32(token, 0, &rate);
	if (ret)
		return ret;

	token = strsep(&sptr, ",");
	ret = kstrtou32(token, 0, &swing);
	if (ret)
		return ret;

	token = strsep(&sptr, ",");
	ret = kstrtou32(token, 0, &preEmphasis);
	if (ret)
		return ret;

	token = strsep(&sptr, ",");
	ret = kstrtou32(token, 0, &ssc);
	if (ret)
		return ret;

	token = strsep(&sptr, ",");
	ret = kstrtou32(token, 0, &training_type);
	if (ret)
		return ret;

	printk("port = %d, lanes = %d, rate = %d, swing = %d, preEmphasis =%d, ssc = %d, training_type = %d\n",
		port, lanes, rate, swing, preEmphasis, ssc, training_type);

	afe_dev.port = port;
	afe_dev.lanes = lanes;
	afe_dev.rate = rate;
	afe_dev.swing = swing;
	afe_dev.preEmphasis = preEmphasis;
	afe_dev.ssc = ssc;
	afe_dev.training_type = training_type;

	afe_test(dp, &afe_dev);

	return count;
}

static DEVICE_ATTR(afe_test,  S_IRUGO | S_IWUSR, afe_show, afe_store);

static int cdn_dp_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct cdn_dp_device *dp;
	int ret;

	dp = devm_kzalloc(dev, sizeof(*dp), GFP_KERNEL);
	if (!dp)
		return -ENOMEM;
	dp->dev = dev;

	platform_set_drvdata(pdev, dp);

	ret = sysfs_create_file(&pdev->dev.kobj, &dev_attr_afe_test.attr);

	ret = cdn_dp_init(dp);
	if (ret < 0)
		return ret;

	return 0;
}

static struct platform_driver cdn_dp_driver = {
	.probe = cdn_dp_probe,
	.driver = {
		   .name = "cdn-dp",
		   .owner = THIS_MODULE,
		   .of_match_table = of_match_ptr(cdn_dp_dt_ids),
	},
};

module_platform_driver(cdn_dp_driver);

MODULE_AUTHOR("Chris Zhong <zyw@rock-chips.com>");
MODULE_DESCRIPTION("Cadence DP Driver");
MODULE_LICENSE("GPL v2");
