/*
 * Rockchip SoC Mali-T764 DVFS driver
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software FoundatIon.
 */

#include <mali_kbase.h>
#include <mali_kbase_uku.h>
#include <mali_kbase_mem.h>
#include <mali_midg_regmap.h>
#include <mali_kbase_mem_linux.h>

#include <linux/clk.h>
#include <linux/cpufreq.h>
#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/fb.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/list.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/pci.h>
#include <linux/platform_device.h>
#include <linux/pm_opp.h>
#include <linux/poll.h>
#include <linux/regulator/consumer.h>
#include <linux/regulator/driver.h>
#include <linux/semaphore.h>
#include <linux/uaccess.h>

#include <platform/rk/mali_kbase_dvfs.h>
#include <platform/rk/mali_kbase_rk.h>
#include <mali_kbase_gator.h>

#include <linux/platform_data/rk3288_dmcs.h>
static struct regulator *midgard_regulator;
static int midgard_gpu_vol = 1250000;	/* 1.25V @ 480 MHz */

#define level0_min 0
#define level0_max 70
#define levelf_max 100
static u32 div_dvfs;

static struct mali_dvfs_info mali_dvfs_infotbl[] = {
	{ 800000,  100000, 0, 50, 0 },
	{ 850000,  200000, 50, 65, 0 },
	{ 950000,  300000, 40, 80, 0 },
	{ 1000000, 400000, 65, 85, 0 },
	{ 1150000, 600000, 85, 100, 0 },
};

unsigned int MALI_DVFS_STEP = ARRAY_SIZE(mali_dvfs_infotbl);

static struct cpufreq_frequency_table *mali_freq_table;

struct mali_dvfs_status_type {
	kbase_device *kbdev;
	int step;
	int utilisation;
	bool dvfs_enabled;
};

static struct workqueue_struct *mali_dvfs_wq;
spinlock_t mali_dvfs_spinlock;
struct mutex mali_set_clock_lock;
struct mutex mali_enable_clock_lock;

/*dvfs status*/
static struct mali_dvfs_status_type mali_dvfs_status_current;

#define ROCKCHIP_PM_POLICY_NORMAL 0
#define ROCKCHIP_PM_POLICY_PERFORMANCE 1

int kbase_platform_dvfs_clk_set(struct kbase_device *kbdev,
				unsigned int rate)
{
	int ret;

	ret = kbase_dvfs_set_clock(kbdev, rate);
	if (ret)
		dev_err(kbdev->dev, "kbase_platform_dvfs_clk_set error\r\n");

	return ret;
}

static int kbase_platform_dvfs_get_enable_status(void)
{
	struct kbase_device *kbdev;
	unsigned long flags;
	int enable;

	kbdev = mali_dvfs_status_current.kbdev;
	spin_lock_irqsave(&kbdev->pm.metrics.lock, flags);
	enable = kbdev->pm.metrics.timer_active;
	spin_unlock_irqrestore(&kbdev->pm.metrics.lock, flags);

	return enable;
}

static void mali_dvfs_event_proc(struct work_struct *w)
{
	unsigned long flags;
	struct mali_dvfs_status_type *dvfs_status;
	static int level_down_time;
	static int level_up_time;
	u32 policy;

	mutex_lock(&mali_enable_clock_lock);
	dvfs_status = &mali_dvfs_status_current;

	if (!kbase_platform_dvfs_get_enable_status()) {
		mutex_unlock(&mali_enable_clock_lock);
		return;
	}

	spin_lock_irqsave(&mali_dvfs_spinlock, flags);

	policy = ROCKCHIP_PM_POLICY_NORMAL;
	if (ROCKCHIP_PM_POLICY_PERFORMANCE == policy) {
		dvfs_status->step = MALI_DVFS_STEP - 1;
	} else {
		if ((dvfs_status->utilisation >
		mali_dvfs_infotbl[dvfs_status->step].max_threshold) &&
		(dvfs_status->step < MALI_DVFS_STEP-1)) {
			level_up_time++;
			if (level_up_time == MALI_DVFS_TIME_INTERVAL) {
				dvfs_status->step++;
				level_up_time = 0;
				BUG_ON(dvfs_status->step >= MALI_DVFS_STEP);
			}
			level_down_time = 0;
		} else if ((dvfs_status->step > 0) &&
		(dvfs_status->utilisation <
		mali_dvfs_infotbl[dvfs_status->step].min_threshold)) {
			level_down_time++;
			if (level_down_time == MALI_DVFS_TIME_INTERVAL) {
				BUG_ON(dvfs_status->step <= 0);
				dvfs_status->step--;
				level_down_time = 0;
			}
			level_up_time = 0;
		} else {
			level_down_time = 0;
			level_up_time = 0;
		}
	}
	spin_unlock_irqrestore(&mali_dvfs_spinlock, flags);
	kbase_dvfs_set_level(dvfs_status->kbdev, dvfs_status->step);

	mutex_unlock(&mali_enable_clock_lock);

	//printk("mali_dvfs_event_proc:%ld\n",mali_dvfs_infotbl[dvfs_status->step].clock);
	if(mali_dvfs_infotbl[dvfs_status->step].clock > 300000)
		rk3288_dmcs_set_floor(528000000,2);
	else
		rk3288_dmcs_set_floor(200000000,2);
}

static DECLARE_WORK(mali_dvfs_work, mali_dvfs_event_proc);

int kbase_platform_dvfs_event(struct kbase_device *kbdev, u32 utilisation)
{
	unsigned long flags;

	spin_lock_irqsave(&mali_dvfs_spinlock, flags);
	mali_dvfs_status_current.utilisation = utilisation;
	spin_unlock_irqrestore(&mali_dvfs_spinlock, flags);
	queue_work_on(0, mali_dvfs_wq, &mali_dvfs_work);
	return MALI_TRUE;
}

int kbase_platform_dvfs_enable(bool enable, int freq)
{
	struct mali_dvfs_status_type *dvfs_status;
	struct kbase_device *kbdev;
	unsigned long flags;

	dvfs_status = &mali_dvfs_status_current;
	kbdev = mali_dvfs_status_current.kbdev;

	if (!dvfs_status->dvfs_enabled) {
		dev_dbg(kbdev->dev, "kbase dvfs not enabled\n");
		return MALI_TRUE;
	}

	mutex_lock(&mali_enable_clock_lock);

	if (enable != kbdev->pm.metrics.timer_active) {
		if (enable) {
			spin_lock_irqsave(&kbdev->pm.metrics.lock, flags);
			kbdev->pm.metrics.timer_active = MALI_TRUE;
			spin_unlock_irqrestore(&kbdev->pm.metrics.lock, flags);
			hrtimer_start(&kbdev->pm.metrics.timer,
				HR_TIMER_DELAY_MSEC(KBASE_PM_DVFS_FREQUENCY),
				HRTIMER_MODE_REL);
		} else {
			spin_lock_irqsave(&kbdev->pm.metrics.lock, flags);
			kbdev->pm.metrics.timer_active = MALI_FALSE;
			spin_unlock_irqrestore(&kbdev->pm.metrics.lock, flags);
			hrtimer_cancel(&kbdev->pm.metrics.timer);
		}
	}

	if (freq != MALI_DVFS_CURRENT_FREQ) {
		spin_lock_irqsave(&mali_dvfs_spinlock, flags);
		dvfs_status->step = kbase_dvfs_get_level(freq);
		spin_unlock_irqrestore(&mali_dvfs_spinlock, flags);
		kbase_dvfs_set_level(
						dvfs_status->kbdev,
						dvfs_status->step);
	}
	mutex_unlock(&mali_enable_clock_lock);

	return MALI_TRUE;
}
#define dividend 7
#define fix_float(a) ((((a)*dividend)%10) ? \
					((((a)*dividend)/10)+1) : \
					(((a)*dividend)/10))

static int get_freq_load_pair_from_dts(struct kbase_device *kbdev, int dvfs_step)
{
	struct device *dev = kbdev->dev;
	struct device_node *node = dev->of_node;
	u32 length;
	int i,j;
	int ret;
	u32 out_values[20];

	if (!of_find_property(node, "frequency-load", &length)) {
			dev_err(kbdev->dev, "can't find kbase frequency-load pair\n");
			return -1;
	}
	length = length / sizeof(u32);
	dev_info(kbdev->dev, "find %d frequency-load pair\n",length);

	if (length != dvfs_step * 3) {
		dev_err(kbdev->dev, "freq_load_pair not balance with operete-points\n");
		return -1;
	}

	ret = of_property_read_u32_array(node,"frequency-load",out_values,length);
	if (ret) {
		dev_err(kbdev->dev, "read frequency-load pair values error\n");
		return ret;
	}

	for (i = 0; i < length; i++)
		dev_info(kbdev->dev, "%d\n",out_values[i]);

	j = 0;

	for (i = 0; i < dvfs_step; i++) {
		mali_dvfs_infotbl[i].min_threshold = out_values[j+1];
		mali_dvfs_infotbl[i].max_threshold = out_values[j+2];
		j+=3;
		pr_info("mali_dvfs_infotbl[%d].clock=%d,min_threshold=%d,max_threshold=%d\n",
				i,
				mali_dvfs_infotbl[i].clock,
				mali_dvfs_infotbl[i].min_threshold,
				mali_dvfs_infotbl[i].max_threshold);
	}
	return 0;
}
#if 0
static bool calculate_dvfs_max_min_threshold(u32 level)
{
	u32 pre_level;
	u32	tmp;

	if (0 == level) {
		if ((MALI_DVFS_STEP-1) == level) {
			mali_dvfs_infotbl[level].min_threshold = level0_min;
			mali_dvfs_infotbl[level].max_threshold = levelf_max;
		} else {
			mali_dvfs_infotbl[level].min_threshold = level0_min;
			mali_dvfs_infotbl[level].max_threshold = level0_max;
		}
	} else {
		pre_level = level - 1;
		if ((MALI_DVFS_STEP-1) == level) {
			mali_dvfs_infotbl[level].max_threshold = levelf_max;
		} else {
			mali_dvfs_infotbl[level].max_threshold =
				mali_dvfs_infotbl[pre_level].max_threshold +
								 div_dvfs;
		}
		mali_dvfs_infotbl[level].min_threshold =
			(mali_dvfs_infotbl[pre_level].max_threshold *
				(mali_dvfs_infotbl[pre_level].clock/1000)) /
					(mali_dvfs_infotbl[level].clock/1000);
		tmp = mali_dvfs_infotbl[level].max_threshold -
				mali_dvfs_infotbl[level].min_threshold;

		mali_dvfs_infotbl[level].min_threshold += fix_float(tmp);
	}
	pr_info("mali_dvfs_infotbl[%d].clock=%d,min_threshold=%d,max_threshold=%d\n",
				level,
				mali_dvfs_infotbl[level].clock,
				mali_dvfs_infotbl[level].min_threshold,
				mali_dvfs_infotbl[level].max_threshold);

	return MALI_TRUE;
}
#endif
int kbase_dvfs_regulator_disable(struct kbase_device *kbdev)
{
	if (regulator_disable(midgard_regulator) != 0) {
		dev_err(kbdev->dev, "failed to disable regulator\n");
		return -1;
	}
	return 0;
}

int kbase_dvfs_regulator_init(struct kbase_device *kbdev)
{
	int ret;

	midgard_regulator = regulator_get(NULL, "vdd_gpu");
	if (IS_ERR(midgard_regulator)) {
		dev_err(kbdev->dev, "regulator get failed\n");
		return PTR_ERR(midgard_regulator);
	}
	ret = regulator_enable(midgard_regulator);
	if (ret) {
		dev_err(kbdev->dev, "regulator enabled error\n");
		return ret;
	}
	ret = regulator_set_voltage(midgard_regulator,
		midgard_gpu_vol, midgard_gpu_vol);
	if (ret) {
		dev_err(kbdev->dev, "failed to set voltage [%d]\n",
				midgard_gpu_vol);
		return ret;
	}
	return 0;
}

int kbase_platform_dvfs_init(struct kbase_device *kbdev)
{
	unsigned long flags;
	unsigned int volt;
	int ret;
	int i;
	struct dev_pm_opp *opp;

	ret = of_init_opp_table(kbdev->dev);
	if (ret) {
		dev_err(kbdev->dev, "failed to init OPP table: %d\n",
				ret);
		goto not_assigned;
	}

	ret = dev_pm_opp_init_cpufreq_table(kbdev->dev,
					&mali_freq_table);
	if (ret) {
		dev_err(kbdev->dev,
			"failed to init cpufreq table: %d\n", ret);
	} else {
		/*recalculte step*/
		MALI_DVFS_STEP = 0;
		for (i = 0; mali_freq_table[i].frequency !=
				CPUFREQ_TABLE_END; i++) {
			mali_dvfs_infotbl[i].clock =
				mali_freq_table[i].frequency;

			opp = dev_pm_opp_find_freq_exact(kbdev->dev,
				mali_freq_table[i].frequency * 1000, true);
			if (IS_ERR(opp)) {
				dev_err(kbdev->dev,
					"failed to find valid OPP for %u KHZ\n",
					mali_freq_table[i].frequency);
				return PTR_ERR(opp);
			}

			volt = dev_pm_opp_get_voltage(opp);
			mali_dvfs_infotbl[i].voltage = volt;

			MALI_DVFS_STEP++;
		}
		ret = get_freq_load_pair_from_dts(kbdev, MALI_DVFS_STEP);
		if (ret)
			return MALI_FALSE;
#if 0
		if (MALI_DVFS_STEP > 1)
			div_dvfs = round_up(((levelf_max -
							level0_max) /
						(MALI_DVFS_STEP-1)), 1);
		dev_dbg(kbdev->dev, "MALI_DVFS_STEP=%d,div_dvfs=%d\n",
				MALI_DVFS_STEP, div_dvfs);

		for (i = 0; i < MALI_DVFS_STEP; i++)
			calculate_dvfs_max_min_threshold(i);
#endif
	}
not_assigned:
	ret = kbase_dvfs_regulator_init(kbdev);
	if (ret) {
		dev_err(kbdev->dev, "regulator init error\n");
		MALI_DVFS_STEP = 0;
		return ret;
	}
	if (!mali_dvfs_wq)
		mali_dvfs_wq = create_singlethread_workqueue("mali_dvfs");

	spin_lock_init(&mali_dvfs_spinlock);
	mutex_init(&mali_set_clock_lock);
	mutex_init(&mali_enable_clock_lock);

	spin_lock_irqsave(&mali_dvfs_spinlock, flags);
	mali_dvfs_status_current.kbdev = kbdev;
	mali_dvfs_status_current.utilisation = 0;
	mali_dvfs_status_current.step = 0;
	mali_dvfs_status_current.dvfs_enabled = true;
	spin_unlock_irqrestore(&mali_dvfs_spinlock, flags);

	return MALI_TRUE;
}

void kbase_platform_dvfs_term(struct kbase_device *kbdev)
{
	if (mali_dvfs_wq)
		destroy_workqueue(mali_dvfs_wq);
	mali_dvfs_wq = NULL;
	kbase_dvfs_regulator_disable(kbdev);
}
int kbase_dvfs_set_voltage(struct device *dev, int vol)
{
	if (!midgard_regulator) {
		dev_dbg(dev, "midgard_regulator is not initialized\n");
		return -1;
	}
	if (regulator_set_voltage(midgard_regulator, vol, vol) != 0) {
		dev_dbg(dev, "failed to set voltage\n");
		return -1;
	}

	return 0;
}

int kbase_dvfs_set_clock(kbase_device *kbdev, unsigned int freq)
{
	int ret;
	struct kbase_rk *platform = kbdev->platform_context;

	ret = clk_set_rate(platform->sclk, freq * MALI_KHZ);
	if (ret) {
		dev_err(kbdev->dev, "kbase_dvfs_set_clock error\r\n");
		return ret;
	}
	return 0;
}

static void kbase_dvfs_set_vol(unsigned int vol)
{
	static int _vol = -1;

	if (_vol == vol)
		return;

	kbase_dvfs_set_voltage(NULL, vol);
	_vol = vol;

	return;
}

int kbase_dvfs_get_level(int freq)
{
	int i;
	for (i = 0; i < MALI_DVFS_STEP; i++) {
		if (mali_dvfs_infotbl[i].clock == freq)
			return i;
	}
	return -1;
}
void kbase_dvfs_set_level(kbase_device *kbdev, int level)
{
	static int prev_level = -1;

	if (level == prev_level)
		return;

	if (WARN_ON((level >= MALI_DVFS_STEP) || (level < 0))) {
		dev_dbg(kbdev->dev, "unkown mali dvfs level:level = %d,set clock not done\n",
				level);
		return;
	}

	mutex_lock(&mali_set_clock_lock);

	if (level > prev_level) {
		kbase_dvfs_set_vol(mali_dvfs_infotbl[level].voltage);
		kbase_dvfs_set_clock(kbdev,
				mali_dvfs_infotbl[level].clock);
	} else {
		kbase_dvfs_set_clock(kbdev,
				mali_dvfs_infotbl[level].clock);
		kbase_dvfs_set_vol(mali_dvfs_infotbl[level].voltage);
	}

	prev_level = level;
	mutex_unlock(&mali_set_clock_lock);
}

int kbase_platform_dvfs_suspend_prepare(void)
{
	int ret;

	ret = kbase_platform_dvfs_enable(false,
				mali_dvfs_infotbl[0].clock);
	return ret;
}

int kbase_platform_dvfs_post_suspend(void)
{
	int ret;

	ret = kbase_platform_dvfs_enable(true,
				mali_dvfs_infotbl[0].clock);
	return ret;
}

int kbase_platform_dvfs_runtime(bool enable)
{
	int ret;

	if (enable)
		ret = kbase_platform_dvfs_enable(true,
			mali_dvfs_infotbl[MALI_DVFS_STEP-1].clock);
	else
		ret = kbase_platform_dvfs_enable(false,
			mali_dvfs_infotbl[0].clock);
	return ret;
}
