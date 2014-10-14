/*
 * Rockchip SoC Mali-T764 DVFS driver
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software FoundatIon.
 */

#include "mali_kbase_rk.h"
#include "mali_kbase_rk_dvfs.h"

#define KBASE_RK_PM_DVFS_FREQUENCY                 100

struct kbase_rk_dvfs_threshold {
	unsigned int min;
	unsigned int max;
};

/*
 * if current_utilisation > max
 * level++
 * if current_utilisation < min
 * level--
 * Length of kbase_rk_dvfs_threshold_table must
 * equal to the length of the gpu's operating-point table
 */
static const struct kbase_rk_dvfs_threshold kbase_rk_dvfs_threshold_table[] = {
	{ 0, 50 },
	{ 20, 40 },
	{ 20, 40 },
	{ 20, 40 },
	{ 20, 100 },
};

#define work_to_dvfs(w) container_of(w, struct kbase_rk_dvfs, work)
#define dvfs_to_kbase_rk(dvfs) container_of(dvfs, struct kbase_rk, dvfs)

static void kbase_rk_dvfs_event_proc(struct work_struct *w)
{
	struct kbase_rk_dvfs *dvfs = work_to_dvfs(w);
	struct kbase_rk *kbase_rk = dvfs_to_kbase_rk(dvfs);
	struct kbase_device *kbdev = kbase_rk->kbdev;
	unsigned int utilisation = dvfs->utilisation;
	unsigned int level = kbase_rk_get_level(kbdev);
	const struct kbase_rk_dvfs_threshold *threshold =
				&kbase_rk_dvfs_threshold_table[level];

	if (utilisation > threshold->max &&
	    level < ARRAY_SIZE(kbase_rk_dvfs_threshold_table) - 1)
		level += 1;
	else if (level > 0 && utilisation < threshold->min)
		level -= 1;

	mutex_lock(&kbase_rk->set_level_lock);
	kbase_rk_set_level(kbdev, level);
	mutex_unlock(&kbase_rk->set_level_lock);
}

void kbase_rk_set_dvfs(struct kbase_device *kbdev, bool enable)
{
	unsigned long flags;

	if (enable != kbdev->pm.metrics.timer_active) {
		spin_lock_irqsave(&kbdev->pm.metrics.lock, flags);
		kbdev->pm.metrics.timer_active = enable;
		spin_unlock_irqrestore(&kbdev->pm.metrics.lock, flags);
		if (enable)
			hrtimer_start(&kbdev->pm.metrics.timer,
				HR_TIMER_DELAY_MSEC(KBASE_RK_PM_DVFS_FREQUENCY),
				HRTIMER_MODE_REL);
		else
			hrtimer_cancel(&kbdev->pm.metrics.timer);
	}
}

int kbase_platform_dvfs_event(struct kbase_device *kbdev, u32 utilisation)
{
	struct kbase_rk *kbase_rk = kbdev->platform_context;

	kbase_rk->dvfs.utilisation = utilisation;
	schedule_work(&kbase_rk->dvfs.work);

	return MALI_TRUE;
}

int kbase_rk_dvfs_init(struct kbase_device *kbdev)
{
	struct kbase_rk *kbase_rk = kbdev->platform_context;

	if (ARRAY_SIZE(kbase_rk_dvfs_threshold_table) !=
	    kbase_rk->fv_table_length) {
		dev_err(kbdev->dev,
			"Error: GPU DVFS threshold table length (%u) must match gpu operating point size (%u).\n",
			ARRAY_SIZE(kbase_rk_dvfs_threshold_table),
			kbase_rk->fv_table_length);
		return -EINVAL;
	}

	mutex_init(&kbase_rk->set_level_lock);
	INIT_WORK(&kbase_rk->dvfs.work, kbase_rk_dvfs_event_proc);

	return 0;
}

void kbase_rk_dvfs_term(struct kbase_device *kbdev)
{
	struct kbase_rk *kbase_rk = kbdev->platform_context;

	cancel_work_sync(&kbase_rk->dvfs.work);
}
