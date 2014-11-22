/*
 * Copyright (C) 2014 Google, Inc.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/clk.h>
#include <linux/completion.h>
#include <linux/delay.h>
#include <linux/devfreq.h>
#include <linux/io.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/pm_opp.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/suspend.h>

#define RK3288_DMC_NUM_CH	2
#define DMC_UPTHRESHOLD		15
#define DMC_DOWNDIFFERENTIAL	10
#define DDR_PCTL_TOGCNT1U	0x00c0
#define GRF_SOC_CON4		0x0254
#define GRF_SOC_STATUS11	0x02ac
#define GRF_SOC_STATUS12	0x02b0
#define GRF_SOC_STATUS13	0x02b4
#define GRF_SOC_STATUS14	0x02b8
#define PMU_SYS_REG2		0x009c
#define NOC_DDRCONF		0x0008
#define NOC_DDRTIMING		0x000c

struct dmc_usage {
	u32 write;
	u32 read;
	u32 active;
	u32 time;
};

struct rk3288_dmcfreq {
	struct devfreq *devfreq;
	struct devfreq_simple_ondemand_data ondemand_data;
	struct clk *dmc_clk;
	struct regulator *vdd_logic;
	struct dmc_usage ch_usage[RK3288_DMC_NUM_CH];

	struct regmap *grf;
	struct regmap *pmu;
	struct regmap *noc;
	struct regmap *dmc;

	unsigned long rate;
	bool enabled;
};

static int rk3288_dmcfreq_target(struct device *dev, unsigned long *freq,
				 u32 flags)
{
	struct rk3288_dmcfreq *dmc = dev_get_drvdata(dev);
	struct dev_pm_opp *opp;
	unsigned long rate, old_rate;
	unsigned long volt, old_volt;
	int err = 0;

	rcu_read_lock();
	opp = devfreq_recommended_opp(dev, freq, flags);
	if (IS_ERR(opp)) {
		rcu_read_unlock();
		return PTR_ERR(opp);
	}
	rate = dev_pm_opp_get_freq(opp);
	volt = dev_pm_opp_get_voltage(opp);
	old_rate = dmc->rate;
	opp = devfreq_recommended_opp(dev, &old_rate, flags);
	if (IS_ERR(opp)) {
		rcu_read_unlock();
		return PTR_ERR(opp);
	}
	old_volt = dev_pm_opp_get_voltage(opp);
	rcu_read_unlock();

	*freq = old_rate;

	if (old_rate == rate)
		return 0;

	if (old_rate < rate)
		err = regulator_set_voltage(dmc->vdd_logic, volt, volt);
	if (err) {
		dev_err(dev, "Unable to set voltage %lu\n", volt);
		return err;
	}

	err = clk_set_rate(dmc->dmc_clk, rate);
	if (err) {
		dev_err(dev, "Unable to set freq %lu\n", rate);
		goto rate;
	}

	if (old_rate > rate)
		err = regulator_set_voltage(dmc->vdd_logic, volt, volt);
	if (err) {
		dev_err(dev, "Unable to set voltage %lu\n", volt);
		goto volt;
	}

	dmc->rate = rate;
	*freq = rate;
	return 0;

volt:
	clk_set_rate(dmc->dmc_clk, old_rate);
rate:
	regulator_set_voltage(dmc->vdd_logic, old_volt, old_volt);
	return err;
}

static void rk3288_dmc_start_hardware_counter(struct rk3288_dmcfreq *dmc)
{
	int i;

	for (i = 1; i < 4; i++) {
		regmap_write(dmc->noc, 0x400*i+NOC_DDRCONF, 0x08);
		regmap_write(dmc->noc, 0x400*i+NOC_DDRTIMING, 0x01);
		/* TODO: What are these registers? */
		regmap_write(dmc->noc, 0x400*i+0x138, 0x06);
		regmap_write(dmc->noc, 0x400*i+0x14c, 0x10);
		regmap_write(dmc->noc, 0x400*i+0x160, 0x08);
		regmap_write(dmc->noc, 0x400*i+0x174, 0x10);
	}

	/* Enables hardware usage counters */
	regmap_write(dmc->grf, GRF_SOC_CON4, 0xc000c000);
	/* TODO: What is this register? */
	for (i = 1; i < 4; i++)
		regmap_write(dmc->noc, 0x400*i+0x28, 0x1);
}

static void rk3288_dmc_stop_hardware_counter(struct rk3288_dmcfreq *dmc)
{
	/* Disables hardware usage counters */
	regmap_write(dmc->grf, GRF_SOC_CON4, 0xc0000000);
}

static int rk3288_dmc_get_busier_ch(struct rk3288_dmcfreq *dmc)
{
	u64 tmp, max = 0;
	int i, busier_ch;

	rk3288_dmc_stop_hardware_counter(dmc);
	/* Find out which channel is busier */
	for (i = 0; i < RK3288_DMC_NUM_CH; i++) {
		regmap_read(dmc->grf, GRF_SOC_STATUS11+i*16,
			    &dmc->ch_usage[i].write);
		regmap_read(dmc->grf, GRF_SOC_STATUS12+i*16,
			    &dmc->ch_usage[i].read);
		regmap_read(dmc->grf, GRF_SOC_STATUS13+i*16,
			    &dmc->ch_usage[i].active);
		regmap_read(dmc->grf, GRF_SOC_STATUS14+i*16,
			    &dmc->ch_usage[i].time);
		tmp = (u64)dmc->ch_usage[i].write + dmc->ch_usage[i].read;
		if (tmp > max) {
			busier_ch = i;
			max = tmp;
		}
	}
	rk3288_dmc_start_hardware_counter(dmc);

	return busier_ch;
}

static int rk3288_dmcfreq_get_dev_status(struct device *dev,
					 struct devfreq_dev_status *stat)
{
	struct rk3288_dmcfreq *dmc = dev_get_drvdata(dev);
	int busier_ch;

	busier_ch = rk3288_dmc_get_busier_ch(dmc);
	stat->current_frequency = dmc->rate;
	stat->busy_time = (dmc->ch_usage[busier_ch].write +
		dmc->ch_usage[busier_ch].read) * 4;
	stat->total_time = dmc->ch_usage[busier_ch].time;

	return 0;
}

static void rk3288_dmcfreq_exit(struct device *dev)
{
	struct rk3288_dmcfreq *data = dev_get_drvdata(dev);

	devfreq_unregister_opp_notifier(dev, data->devfreq);
}

static unsigned int rk3288_dmc_rates[] = {
	200000000,
	266000000,
	333000000,
	400000000,
	533000000,
	666000000,
};

static struct devfreq_dev_profile rk3288_devfreq_dmc_profile = {
	.polling_ms	= 200,
	.target		= rk3288_dmcfreq_target,
	.get_dev_status	= rk3288_dmcfreq_get_dev_status,
	.exit		= rk3288_dmcfreq_exit,
	.freq_table	= rk3288_dmc_rates,
	.max_state	= ARRAY_SIZE(rk3288_dmc_rates),
};

static int rk3288_dmcfreq_resume(struct device *dev)
{
	struct rk3288_dmcfreq *dmc = dev_get_drvdata(dev);

	rk3288_dmc_stop_hardware_counter(dmc);
	rk3288_dmc_start_hardware_counter(dmc);
	return devfreq_resume_device(dmc->devfreq);
}

static int rk3288_dmcfreq_suspend(struct device *dev)
{
	struct rk3288_dmcfreq *dmc = dev_get_drvdata(dev);

	return devfreq_suspend_device(dmc->devfreq);
}

static SIMPLE_DEV_PM_OPS(rk3288_dmcfreq_pm, rk3288_dmcfreq_suspend,
			 rk3288_dmcfreq_resume);

static int rk3288_dmcfreq_probe(struct platform_device *pdev)
{
	struct rk3288_dmcfreq *dmc;
	struct device *dev = &pdev->dev;
	u32 tmp;

	dmc = devm_kzalloc(&pdev->dev, sizeof(*dmc), GFP_KERNEL);
	if (!dmc) {
		dev_err(dev, "Cannot allocate memory.\n");
		return -ENOMEM;
	}

	dmc->dmc = syscon_regmap_lookup_by_phandle(dev->of_node,
						   "rockchip,dmc");
	if (IS_ERR(dmc->dmc))
		return PTR_ERR(dmc->dmc);
	dmc->grf = syscon_regmap_lookup_by_phandle(dev->of_node,
						   "rockchip,grf");
	if (IS_ERR(dmc->grf))
		return PTR_ERR(dmc->grf);
	dmc->pmu = syscon_regmap_lookup_by_phandle(dev->of_node,
						   "rockchip,pmu");
	if (IS_ERR(dmc->pmu))
		return PTR_ERR(dmc->pmu);
	dmc->noc = syscon_regmap_lookup_by_phandle(dev->of_node,
						   "rockchip,noc");
	if (IS_ERR(dmc->noc))
		return PTR_ERR(dmc->noc);

	dmc->vdd_logic = devm_regulator_get(dev, "dmc");
	if (IS_ERR(dmc->vdd_logic)) {
		dev_err(dev, "Cannot get the regulator \"vdd_logic\"\n");
		return PTR_ERR(dmc->vdd_logic);
	}

	dmc->dmc_clk = devm_clk_get(dev, "dmc_clk");
	if (IS_ERR(dmc->dmc_clk)) {
		dev_err(dev, "Cannot get the clk dmc_clk\n");
		return PTR_ERR(dmc->dmc_clk);
	};

	if (of_init_opp_table(dev)) {
		dev_err(dev, "Invalid operating-points in device tree.\n");
		return -EINVAL;
	}

	/* Check if we are using LPDDR */
	regmap_read(dmc->pmu, PMU_SYS_REG2, &tmp);
	tmp = (tmp >> 13) & 7;
	regmap_write(dmc->grf, GRF_SOC_CON4,
		     (tmp == 3) ? 0x20000000 : 0x20002000);
	rk3288_dmc_start_hardware_counter(dmc);

	regmap_read(dmc->dmc, DDR_PCTL_TOGCNT1U, &tmp);
	dmc->rate = tmp * 1000000;
	rk3288_devfreq_dmc_profile.initial_freq = dmc->rate;

	dmc->ondemand_data.upthreshold = DMC_UPTHRESHOLD;
	dmc->ondemand_data.downdifferential = DMC_DOWNDIFFERENTIAL;
	dmc->devfreq = devfreq_add_device(dev, &rk3288_devfreq_dmc_profile,
					  "simple_ondemand",
					  &dmc->ondemand_data);
	if (IS_ERR(dmc->devfreq))
		return PTR_ERR(dmc->devfreq);

	platform_set_drvdata(pdev, dmc);
	return 0;
}

static int rk3288_dmcfreq_remove(struct platform_device *pdev)
{
	struct rk3288_dmcfreq *dmc = platform_get_drvdata(pdev);

	/* The rest of resources are managed ones and will be freed
	 * automatically. */
	devfreq_remove_device(dmc->devfreq);

	return 0;
}

static struct of_device_id rk3288_dmcfreq_of_match[] = {
	{ .compatible = "rockchip,rk3288-dmc-freq", },
	{ },
};

static struct platform_driver rk3288_dmcfreq_driver = {
	.probe	= rk3288_dmcfreq_probe,
	.remove	= rk3288_dmcfreq_remove,
	.driver = {
		.name	= "rk3288-dmc-freq",
		.owner	= THIS_MODULE,
		.pm	= &rk3288_dmcfreq_pm,
		.of_match_table = rk3288_dmcfreq_of_match,
	},
};

module_platform_driver(rk3288_dmcfreq_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Rockchip dmcfreq driver with devfreq framework");
MODULE_AUTHOR("Derek Basehore <dbasehore@chromium.org>");
