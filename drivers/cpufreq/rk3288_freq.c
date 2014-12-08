/*
 * Copyright (c) 2014, Fuzhou Rockchip Electronics Co., Ltd
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 */

#define pr_fmt(fmt)	KBUILD_MODNAME ": " fmt

#include <linux/clk.h>
#include <linux/cpu.h>
#include <linux/cpu_cooling.h>
#include <linux/cpufreq.h>
#include <linux/cpumask.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/pm_opp.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>
#include <linux/thermal.h>

#include "../../arch/arm/mach-rockchip/efuse.h"

#define GRF_PVTM_CON0	0x0368
#define PVTM_CORE_ENABLE	(BIT(1) | BIT(0))
#define PVTM_CORE_DISABLE	~(BIT(1) | BIT(0))
#define PVTM_CORE_MASK		(BIT(1) | BIT(0))

#define GRF_PVTM_CON1	0x036c
#define GRF_PVTM_CON2	0x0370

#define GRF_PVTM_STATUS0	0x0374
#define	PVTM_CORE_FREQ_DONE	BIT(1)
#define PVTM_GPU_FREQ_DONE	BIT(0)

#define GRF_PVTM_STATUS1	0x0378
#define GRF_PVTM_STATUS2	0x037c

#define SAMPLE_TIME_US		1000

#define TRANING_KHZ		(216*1000) /* 216MHz */
#define CORE_VDD_STEP		25000
#define CORE_MIN_MV		750000
#define CORE_MAX_MV		1400000
#define CORE_VDD_MARGIN		25000

#define DEBUG_GET_PVTM		1
struct cpufreq_pvtm_table {
	unsigned int	frequency; /* KHz */
	unsigned int	pvtm_value;
};

struct pvtm_traning_table {
	unsigned long	voltage; /* uv */
	unsigned long	voltage_margin;
	unsigned int	pvtm_value;
	unsigned long	frequency;
};

static unsigned int transition_latency;
static unsigned int voltage_tolerance; /* in percentage */

static struct device *cpu_dev;
static struct clk *cpu_clk;
static struct regulator *cpu_reg;
static struct cpufreq_frequency_table *freq_table;
static struct thermal_cooling_device *cdev;
static struct regmap *grf;
static struct pvtm_traning_table *traing_table;
static unsigned int pvtm_table_count;

static struct cpufreq_pvtm_table core_pvtm_table_v0[] = {
	{.frequency = 1608000,  .pvtm_value = 21282},
	{.frequency = 1416000,  .pvtm_value = 18076},
	{.frequency = 1200000,  .pvtm_value = 15532},
	{.frequency = 1008000,  .pvtm_value = 12906},
	{.frequency = 816000,  .pvtm_value = 11026},
	{.frequency = 600000,  .pvtm_value = 8345},
	{.frequency = 408000,  .pvtm_value = 6518},
	{.frequency = 216000,  .pvtm_value = 4006},
	{.frequency = CPUFREQ_TABLE_END, .pvtm_value = 1},
};

static struct cpufreq_pvtm_table core_pvtm_table_v1[] = {
	{.frequency = 1800000,  .pvtm_value = 26278},
	{.frequency = 1608000,  .pvtm_value = 24061},
	{.frequency = 1416000,  .pvtm_value = 20081},
	{.frequency = 1200000,  .pvtm_value = 16886},
	{.frequency = 1008000,  .pvtm_value = 14741},
	{.frequency = 816000,  .pvtm_value = 12560},
	{.frequency = 600000,  .pvtm_value = 9192},
	{.frequency = 408000,  .pvtm_value = 7200},
	{.frequency = 216000,  .pvtm_value = 4710},
	{.frequency = CPUFREQ_TABLE_END, .pvtm_value = 1},
};

static struct cpufreq_pvtm_table core_pvtm_table_v2[] = {
	{.frequency = 1800000,  .pvtm_value = 26556},
	{.frequency = 1608000,  .pvtm_value = 23549},
	{.frequency = 1416000,  .pvtm_value = 20403},
	{.frequency = 1200000,  .pvtm_value = 16954},
	{.frequency = 1008000,  .pvtm_value = 14370},
	{.frequency = 816000,  .pvtm_value = 11620},
	{.frequency = 600000,  .pvtm_value = 9786},
	{.frequency = 408000,  .pvtm_value = 7049},
	{.frequency = 216000,  .pvtm_value = 5329},
	{.frequency = CPUFREQ_TABLE_END, .pvtm_value = 1},
};

static struct cpufreq_pvtm_table *core_pvtm_table[] = {
	core_pvtm_table_v0,
	core_pvtm_table_v1,
	core_pvtm_table_v2,
};

static int cpu0_set_target(struct cpufreq_policy *policy, unsigned int index)
{
	struct dev_pm_opp *opp;
	unsigned long volt = 0, volt_old = 0, tol = 0;
	unsigned int old_freq, new_freq;
	long freq_Hz, freq_exact;
	int ret;
	int count;

	freq_Hz = clk_round_rate(cpu_clk, freq_table[index].frequency * 1000);
	if (freq_Hz <= 0)
		freq_Hz = freq_table[index].frequency * 1000;

	freq_exact = freq_Hz;
	new_freq = freq_Hz / 1000;
	old_freq = clk_get_rate(cpu_clk) / 1000;

	if (!IS_ERR(cpu_reg)) {
		rcu_read_lock();
		opp = dev_pm_opp_find_freq_ceil(cpu_dev, &freq_Hz);
		if (IS_ERR(opp)) {
			rcu_read_unlock();
			pr_err("failed to find OPP for %ld\n", freq_Hz);
			return PTR_ERR(opp);
		}
		volt = dev_pm_opp_get_voltage(opp);
		rcu_read_unlock();

		#ifndef DEBUG_GET_PVTM
		count = pvtm_table_count - 1;
		while (count >= 0) {
			if (freq_Hz <= traing_table[count].frequency * 1000) {
				volt = traing_table[count].voltage +
					traing_table[count].voltage_margin;
				break;
			}
			count--;
		}
		#endif

		tol = volt * voltage_tolerance / 100;
		volt_old = regulator_get_voltage(cpu_reg);
	}

	pr_debug("%u MHz, %ld mV --> %u MHz, %ld mV\n",
		 old_freq / 1000, volt_old ? volt_old / 1000 : -1,
		 new_freq / 1000, volt ? volt / 1000 : -1);

	/* scaling up?  scale voltage before frequency */
	if (!IS_ERR(cpu_reg) && new_freq > old_freq) {
		ret = regulator_set_voltage_tol(cpu_reg, volt, tol);
		if (ret) {
			pr_err("failed to scale voltage up: %d\n", ret);
			return ret;
		}
	}

	ret = clk_set_rate(cpu_clk, freq_exact);
	if (ret) {
		pr_err("failed to set clock rate: %d\n", ret);
		if (!IS_ERR(cpu_reg))
			regulator_set_voltage_tol(cpu_reg, volt_old, tol);
		return ret;
	}

	/* scaling down?  scale voltage after frequency */
	if (!IS_ERR(cpu_reg) && new_freq < old_freq) {
		ret = regulator_set_voltage_tol(cpu_reg, volt, tol);
		if (ret) {
			pr_err("failed to scale voltage down: %d\n", ret);
			clk_set_rate(cpu_clk, old_freq * 1000);
		}
	}
	return ret;
}

static int rk3288_cpufreq_init(struct cpufreq_policy *policy)
{
	policy->clk = cpu_clk;
	return cpufreq_generic_init(policy, freq_table, transition_latency);
}

static struct cpufreq_driver cpu0_cpufreq_driver = {
	.flags = CPUFREQ_STICKY | CPUFREQ_NEED_INITIAL_FREQ_CHECK,
	.verify = cpufreq_generic_frequency_table_verify,
	.target_index = cpu0_set_target,
	.get = cpufreq_generic_get,
	.init = rk3288_cpufreq_init,
	.exit = cpufreq_generic_exit,
	.name = "rk3288_cpu0",
	.attr = cpufreq_generic_attr,
};

static int get_pvtm_value(int *value)
{
	int val, ret, cnt = 0;

	/* set core pvtm sampletime 1ms
	 * since pvtm source 24M,so
	 * cnt = sampletime(us) *24
	 */
	val = SAMPLE_TIME_US * 24;
	ret = regmap_write(grf, GRF_PVTM_CON1, val);
	if (ret < 0)
		dev_err(cpu_dev, "couldn't update GRF_PVTM_CON1\n");

	val = PVTM_CORE_ENABLE | (PVTM_CORE_MASK << 16);
	ret = regmap_write(grf, GRF_PVTM_CON0, val);
	if (ret < 0)
		dev_err(cpu_dev, "couldn't update GRF_PVTM_CON0\n");

	/* wait for setting sample time */
	usleep_range(SAMPLE_TIME_US, SAMPLE_TIME_US);

	/* check core_freq_done bit*/
	ret = regmap_read(grf, GRF_PVTM_STATUS0, &val);
	if (ret < 0)
		dev_err(cpu_dev, "couldn't read GRF_PVTM_STATUS0\n");
	while (!(val & PVTM_CORE_FREQ_DONE) && cnt < 100) {
		udelay(10);
		regmap_read(grf, GRF_PVTM_STATUS0, &val);
		cnt++;
	}
	if (cnt >= 100) {
		dev_err(cpu_dev, "couldn't get pvtm value\n");
		return -1;
	}

	/* read pvtm value */
	ret = regmap_read(grf, GRF_PVTM_STATUS1, value);
	if (ret < 0)
		dev_err(cpu_dev, "couldn't read GRF_PVTM_STATUS1\n");

	/* disable pvtm */
	regmap_read(grf, GRF_PVTM_CON0, &val);
	val = (val & PVTM_CORE_DISABLE) | (PVTM_CORE_MASK << 16);
	ret = regmap_write(grf, GRF_PVTM_CON0, val);
	if (ret < 0)
		dev_err(cpu_dev, "couldn't update GRF_PVTM_CON0\n");
	return ret;
}

static int get_pvtm_training_value(int *value)
{
	int pvtm_value[5];
	int i;

	for (i = 0; i < 5; i++) {
		get_pvtm_value(&pvtm_value[i]);
		mdelay(1);
		*value += pvtm_value[i];
	}
	*value = *value / 5;
}

static int pvtm_training(void)
{
	int ret;
	unsigned long volt = 0;
	int i, j = 0;
	int count = 0;
	int pvtm_value;
	int chip_version;
	struct cpufreq_pvtm_table *pvtm_info;

	#ifdef DEBUG_GET_PVTM
		return -1;
	#endif

	ret = clk_set_rate(cpu_clk, TRANING_KHZ * 1000);
	if (ret) {
		pr_err("failed to set clock rate: %d\n", ret);
		return ret;
	}

	rockchip_efuse_chipversion(&chip_version);
	pvtm_info = core_pvtm_table[chip_version];

	/* we use 25mv as core_vdd step */
	pvtm_table_count = (CORE_MAX_MV - CORE_MIN_MV) / CORE_VDD_STEP;
	traing_table = kzalloc(sizeof(struct pvtm_traning_table) *
				pvtm_table_count, GFP_KERNEL);

	for (volt = CORE_MAX_MV; volt >= CORE_MIN_MV; ) {
		regulator_set_voltage_tol(cpu_reg, volt, volt);
		udelay(100); /* wait for voltage stable */
		ret = get_pvtm_training_value(&traing_table[i].pvtm_value);
		if (ret) {
			pr_err("failed to get pvtm value: %d\n", ret);
			return ret;
		}
		traing_table[i].voltage = volt;
		traing_table[i].voltage_margin = CORE_VDD_MARGIN;
		volt = volt - CORE_VDD_STEP;
		i++;
	}

	for (i = 0; freq_table[i].frequency != CPUFREQ_TABLE_END; i++) {
		for (j = 0; pvtm_info[j].frequency != CPUFREQ_TABLE_END; j++) {
			if (pvtm_info[j].frequency ==
				freq_table[i].frequency) {
				pvtm_value = pvtm_info[j].pvtm_value;
				count = pvtm_table_count - 1;
				while (count >= 0) {
					if (pvtm_value < traing_table[count].pvtm_value) {
						traing_table[count].frequency =
							freq_table[i].frequency;
						break;
					}
					count--;
				}
				break;
			}
		}
	}

	ret = regulator_set_voltage_time(cpu_reg, CORE_MIN_MV, CORE_MAX_MV);
	if (ret > 0)
		transition_latency += ret * 1000;

	for (i = 0; i < pvtm_table_count; i++) {
		printk("traing_table[%d].voltage = %d "
			"traing_table[%d].pvtm_value=%d "
			"traing_table[%d].frequency=%d\n",
				i, (int)traing_table[i].voltage, i,
				traing_table[i].pvtm_value, i,
				(int)traing_table[i].frequency);
	}

	for (i = 0; i < pvtm_table_count; i++) {

		if(traing_table[i].frequency) {
			printk("traing_table[%d].voltage = %d "
				"traing_table[%d].frequency=%d\n",
					i, (int)traing_table[i].voltage +
					(int)traing_table[i].voltage_margin, i,
					(int)traing_table[i].frequency);
		}
	}

	return ret;
}

static ssize_t pvtm_value_show(struct device *dev,
				    struct device_attribute *attr, char *buf)
{
	int value[20];
	int pvtm_value = 0;
	int i;

	for (i = 0; i < 20; i++) {
		get_pvtm_value(&value[i]);
		mdelay(5);
		pvtm_value += value[i];
	}
	pvtm_value = pvtm_value / 20;

	return sprintf(buf, "%d\n", pvtm_value);
}

static DEVICE_ATTR(pvtm_value_show, 0444, pvtm_value_show, NULL);

static int rk3288_cpufreq_probe(struct platform_device *pdev)
{
	struct device_node *np;
	int ret;
	struct clk *pvtmcore_clk;
	int error;

	cpu_dev = get_cpu_device(0);
	if (!cpu_dev) {
		pr_err("failed to get cpu0 device\n");
		return -ENODEV;
	}
	np = of_node_get(cpu_dev->of_node);
	if (!np) {
		pr_err("failed to find cpu0 node\n");
		return -ENOENT;
	}
	cpu_reg = regulator_get_optional(cpu_dev, "cpu0");
	if (IS_ERR(cpu_reg)) {
		/*
		 * If cpu0 regulator supply node is present, but regulator is
		 * not yet registered, we should try defering probe.
		 */
		if (PTR_ERR(cpu_reg) == -EPROBE_DEFER) {
			dev_dbg(cpu_dev, "cpu0 regulator not ready, retry\n");
			ret = -EPROBE_DEFER;
			goto out_put_node;
		}
		pr_warn("failed to get cpu0 regulator: %ld\n",
			PTR_ERR(cpu_reg));
	}

	cpu_clk = clk_get(cpu_dev, "armclk");
	if (IS_ERR(cpu_clk)) {
		ret = PTR_ERR(cpu_clk);
		pr_err("failed to get cpu0 clock: %d\n", ret);
		goto out_put_reg;
	}

	pvtmcore_clk = clk_get(cpu_dev, "pvtmcore_clk");
	if (IS_ERR(pvtmcore_clk)) {
		ret = PTR_ERR(pvtmcore_clk);
		pr_err("failed to get pvtm core clock: %d\n", ret);
		goto out_put_reg;
	}

	ret = clk_prepare_enable(pvtmcore_clk);
	if (ret) {
		dev_err(&pdev->dev, "failed to enable converter clock: %d\n",
			error);
		goto out_put_reg;
	}

	grf = syscon_regmap_lookup_by_phandle(np, "rockchip,grf");
	if (IS_ERR(grf)) {
		dev_err(&pdev->dev, "couldn't find grf regmap\n");
		return PTR_ERR(grf);
	}

	/* OPPs might be populated at runtime, don't check for error here */
	of_init_opp_table(cpu_dev);
	ret = dev_pm_opp_init_cpufreq_table(cpu_dev, &freq_table);
	if (ret) {
		pr_err("failed to init cpufreq table: %d\n", ret);
		goto out_put_clk;
	}
	of_property_read_u32(np, "voltage-tolerance", &voltage_tolerance);

	if (of_property_read_u32(np, "clock-latency", &transition_latency))
		transition_latency = CPUFREQ_ETERNAL;

	if (pvtm_training() && !IS_ERR(cpu_reg)) {
		struct dev_pm_opp *opp;
		unsigned long min_uV, max_uV;
		int i;

		/*
		 * OPP is maintained in order of increasing frequency, and
		 * freq_table initialised from OPP is therefore sorted in the
		 * same order.
		 */
		for (i = 0; freq_table[i].frequency != CPUFREQ_TABLE_END; i++)
			;
		rcu_read_lock();
		opp = dev_pm_opp_find_freq_exact(cpu_dev,
				freq_table[0].frequency * 1000, true);
		min_uV = dev_pm_opp_get_voltage(opp);
		opp = dev_pm_opp_find_freq_exact(cpu_dev,
				freq_table[i-1].frequency * 1000, true);
		max_uV = dev_pm_opp_get_voltage(opp);
		rcu_read_unlock();
		ret = regulator_set_voltage_time(cpu_reg, min_uV, max_uV);
		if (ret > 0)
			transition_latency += ret * 1000;
	}
	ret = cpufreq_register_driver(&cpu0_cpufreq_driver);
	if (ret) {
		pr_err("failed register driver: %d\n", ret);
		goto out_free_table;
	}

	ret = device_create_file(cpu_dev, &dev_attr_pvtm_value_show);
	if (ret < 0) {
		pr_err("=====failed creat dev_attr_pvtm_value_show: %d\n", ret);
		goto out_free_table;
	}

	/*
	 * For now, just loading the cooling device;
	 * thermal DT code takes care of matching them.
	 */
	if (of_find_property(np, "#cooling-cells", NULL)) {
		cdev = of_cpufreq_cooling_register(np, cpu_present_mask);
		if (IS_ERR(cdev))
			pr_err("running cpufreq without cooling device: %ld\n",
			       PTR_ERR(cdev));
	}

	of_node_put(np);
	return 0;

out_free_table:
	dev_pm_opp_free_cpufreq_table(cpu_dev, &freq_table);
out_put_clk:
	if (!IS_ERR(cpu_clk))
		clk_put(cpu_clk);
	if (!IS_ERR(pvtmcore_clk))
		clk_put(pvtmcore_clk);
out_put_reg:
	if (!IS_ERR(cpu_reg))
		regulator_put(cpu_reg);
out_put_node:
	of_node_put(np);
	return ret;
}

static int rk3288_cpufreq_remove(struct platform_device *pdev)
{
	cpufreq_cooling_unregister(cdev);
	cpufreq_unregister_driver(&cpu0_cpufreq_driver);
	dev_pm_opp_free_cpufreq_table(cpu_dev, &freq_table);

	return 0;
}

static struct platform_driver cpu0_cpufreq_platdrv = {
	.driver = {
		.name	= "cpufreq-cpu0",
		.owner	= THIS_MODULE,
	},
	.probe		= rk3288_cpufreq_probe,
	.remove		= rk3288_cpufreq_remove,
};
module_platform_driver(cpu0_cpufreq_platdrv);

MODULE_AUTHOR("Lin Huang <hl@rock-chips.com>");
MODULE_DESCRIPTION("Rk3288 cpu freq driver");
MODULE_LICENSE("GPL");
