/*
 *  Atu Clock Maintainer
 *
 * Copyright (C) 2015 Imagination Technologies Ltd.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 */

#include <linux/atu_clk.h>
#include <linux/clocksource.h>
#include <linux/export.h>
#include <linux/fs.h>
#include <linux/io.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/timer.h>
#include <linux/uaccess.h>

#include "atu_clk_maintainer.h"
#include "atu_clk_ntp.h"
#include "img_atu_timer.h"

#define ATU_UPDATE_TIMER_INTRVL     1

/* Structure holding internal clk managing values. */
struct atu_clk_maintainer {
	struct	timespec atu_time;
	struct	timecounter *atu_timecntr;
	/* used as default/un-intialised time counter */
	struct	timecounter dummy_timecntr;
	int	shift;
	u32	mult;
	cycle_t clk_cycles_per_ntp_cycle;
	cycle_t	shifted_ns_per_ntp_cycle;
	s64	shifted_remain_ns_per_ntp_cycle;
	/* NTP_SCALE_SHIFT bit shfted error */
	s64	tm_error;
	/*
	 * error shift with respect to current clock's
	 * shift i.e (NTP_SCALE_SHIFT - clock shift)
	 */
	int	tm_error_shift;
	/* char device which holds IOCTL handler */
	struct	miscdevice miscdev;
	/*
	 * The timer structure used to update the elapsed ticks count
	 * at regular interval
	 */
	struct	timer_list atu_timer;
	unsigned long	atu_timer_data;

	spinlock_t atu_clk_lock;
};

/* forward declaration */
static void atu_time_update(void);

static struct atu_clk_maintainer *patu_clk_mtner;

/*
 * This function updates ATU wall time and
 * reschedules for next ATU wall time update.
 */
static void atu_timer_timeout(unsigned long dat)
{
	atu_time_update();
	add_timer(&patu_clk_mtner->atu_timer);
}

/* This function initialises atu wall time update scheduler */
static void atu_timer_init(void)
{
	init_timer(&patu_clk_mtner->atu_timer);
	patu_clk_mtner->atu_timer.expires  = jiffies + ATU_UPDATE_TIMER_INTRVL;
	patu_clk_mtner->atu_timer.data =
		(unsigned long)&patu_clk_mtner->atu_timer_data;
	patu_clk_mtner->atu_timer.function = atu_timer_timeout;

	add_timer(&patu_clk_mtner->atu_timer);
}

static void atu_timer_exit(void)
{
	del_timer(&patu_clk_mtner->atu_timer);
}

static int atu_adjtimex(struct timex *txc)
{
	int ret;

	spin_lock(&patu_clk_mtner->atu_clk_lock);
	ret = __atu_adjtimex(txc);
	spin_unlock(&patu_clk_mtner->atu_clk_lock);

	return ret;
}

static int atu_gettimestamp(struct atu_event *event)
{
	struct timespec timeofday;

	if (event->counter < ATU_MAX_COUNTERS) {
		event->timestamp_counter =
			patu_clk_mtner->atu_timecntr->cc->
			read(patu_clk_mtner->atu_timecntr->cc);

		event->timestamp = 0x0;
		atu_getnstimeofday(&timeofday);
		event->timeofday_sec = timeofday.tv_sec;
		event->timeofday_ns = timeofday.tv_nsec;

		spin_lock(&patu_clk_mtner->atu_clk_lock);
		event->timekeeping_shift = patu_clk_mtner->shift;
		event->timekeeping_mult = patu_clk_mtner->mult;
		spin_unlock(&patu_clk_mtner->atu_clk_lock);

		return 0;
	} else {
		return -ERANGE;
	}
}

static long
ioctl_img_atu(struct file *file, unsigned int cmd, unsigned long arg)
{
	void __user *argp = (void __user *)arg;
	struct atu_event event;
	int ret;
	struct timex u_txc;
	struct timeval u_tv;
	struct timespec	u_ts;

	if (!argp)
		return -EFAULT;

	switch (cmd) {
	default:
		return -EINVAL;

	case ATUIO_GETEVTS:
		if (copy_from_user(&event, argp, sizeof(event)))
			return -EFAULT;

		ret = atu_gettimestamp(&event);
		if (ret)
			return ret;

		if (copy_to_user(argp, &event, sizeof(event)))
			return -EFAULT;
		break;

	case ATUIO_ADJTIMEX:
		if (copy_from_user(&u_txc, argp, sizeof(u_txc)))
			return -EFAULT;
		ret = atu_adjtimex(&u_txc);

		if (copy_to_user(argp, &u_txc, sizeof(u_txc)))
			return -EFAULT;

		if (ret)
			return ret;
		break;

	case ATUIO_SETTIMEOFDAY:
		if (copy_from_user(&u_tv, argp, sizeof(u_tv)))
			return -EFAULT;
		u_ts.tv_sec = u_tv.tv_sec;
		u_ts.tv_nsec = u_tv.tv_usec * NSEC_PER_USEC;
		ret = atu_settimeofday(&u_ts);
		if (ret)
			return ret;
		break;

	case ATUIO_GETTIMESPEC:
		atu_getnstimeofday(&u_ts);

		if (copy_to_user(argp, &u_ts, sizeof(u_ts)))
			return -EFAULT;
		break;
	}

	return 0;
}

static const struct file_operations atu_dev_fops = {
	.unlocked_ioctl		= ioctl_img_atu,
};

static int atu_chardev_init(void)
{
	int error;

	patu_clk_mtner->miscdev.minor = MISC_DYNAMIC_MINOR;
	patu_clk_mtner->miscdev.fops = &atu_dev_fops;
	patu_clk_mtner->miscdev.name = "img-atu";
	error = misc_register(&patu_clk_mtner->miscdev);
	if (error) {
		pr_err("unable to register misc device\n");
		goto err_misc_reg;
	}

	pr_info("ATU Timer Registered\n");

	atu_timer_init();

	return 0;

err_misc_reg:
	return error;
}

static int atu_chardev_remove(void)
{
	misc_deregister(&patu_clk_mtner->miscdev);

	pr_info("ATU Timer Un-Registered\n");

	atu_timer_exit();
	return 0;
}

static u64 do_div_round_closest(u64 numerator, u32 denominator)
{
	u64 result = 0;

	result = denominator >> 1;
	result += numerator;
	do_div(result, denominator);

	return result;
}

static void atu_clk_mtner_setup_internals(struct timecounter *patu_timecntr)
{
	cycle_t clk_cycle;
	u64 tmp, ntp_ns_per_cycle;

	if (!patu_timecntr) {
		pr_info("ATU Clock timecounter is NULL\n");
		return;
	}

	patu_clk_mtner->atu_timecntr = patu_timecntr;

	/* clear the error */
	patu_clk_mtner->tm_error = 0;
	patu_clk_mtner->tm_error_shift = NTP_SCALE_SHIFT -
					patu_timecntr->cc->shift;

	tmp = NTP_INTERVAL_LENGTH;
	tmp <<= patu_timecntr->cc->shift;
	ntp_ns_per_cycle = tmp;

	tmp = do_div_round_closest(tmp, patu_timecntr->cc->mult);
	if (tmp == 0)
		tmp = 1;

	clk_cycle = (cycle_t) tmp;
	patu_clk_mtner->clk_cycles_per_ntp_cycle = clk_cycle;

	patu_clk_mtner->shifted_ns_per_ntp_cycle =
		(u64) clk_cycle * patu_timecntr->cc->mult;
	patu_clk_mtner->shifted_remain_ns_per_ntp_cycle =
		ntp_ns_per_cycle - patu_clk_mtner->shifted_ns_per_ntp_cycle;

	patu_clk_mtner->shift = patu_timecntr->cc->shift;

	patu_clk_mtner->mult = patu_timecntr->cc->mult;

	/* Update cycle_last with current read value */
	patu_timecntr->cycle_last = patu_timecntr->cc->read(patu_timecntr->cc);
}

static s64 atu_tm_get_ns(void)
{
	cycle_t ticks_now, ticks_delta;

	/* read present clock ticks */
	ticks_now = patu_clk_mtner->atu_timecntr->
		cc->read(patu_clk_mtner->atu_timecntr->cc);

	/* calculate the ticks delta since the last atu_update_clk_time: */
	ticks_delta = (ticks_now - patu_clk_mtner->atu_timecntr->cycle_last) &
			patu_clk_mtner->atu_timecntr->cc->mask;

	/* convert to nanoseconds */
	return clocksource_cyc2ns(ticks_delta, patu_clk_mtner->mult,
				  patu_clk_mtner->shift);
}

/* It will update the latest clock's tick to the clk time */
static void atu_time_refresh(void)
{
	cycle_t cycle_now, cycle_delta;
	s64 nsec;

	if (!patu_clk_mtner->atu_timecntr) {
		pr_debug("ATU clock timecounter is NULL\n");
		return;
	}

	cycle_now = patu_clk_mtner->atu_timecntr->
		cc->read(patu_clk_mtner->atu_timecntr->cc);

	cycle_delta = (cycle_now - patu_clk_mtner->atu_timecntr->cycle_last) &
			patu_clk_mtner->atu_timecntr->cc->mask;
	patu_clk_mtner->atu_timecntr->cycle_last = cycle_now;

	nsec = clocksource_cyc2ns(cycle_delta, patu_clk_mtner->mult,
				  patu_clk_mtner->shift);

	timespec_add_ns(&patu_clk_mtner->atu_time, nsec);
}

void atu_getnstimeofday(struct timespec *ts)
{
	s64 nsecs;

	spin_lock(&patu_clk_mtner->atu_clk_lock);
	*ts = patu_clk_mtner->atu_time;
	nsecs = atu_tm_get_ns();
	spin_unlock(&patu_clk_mtner->atu_clk_lock);

	timespec_add_ns(ts, nsecs);
}

u64 atu_get_current_time(void)
{
	u64 nsecs;
	struct timespec ts;

	spin_lock(&patu_clk_mtner->atu_clk_lock);
	ts = patu_clk_mtner->atu_time;
	nsecs = atu_tm_get_ns();
	spin_unlock(&patu_clk_mtner->atu_clk_lock);

	nsecs += ((u64)ts.tv_sec * NSEC_PER_SEC) + ((u64)ts.tv_nsec);

	/* convert nsecs to atu units */
	nsecs = nsecs * (ATU_UNIT/NSEC_PER_SEC);

	return nsecs;
}
EXPORT_SYMBOL(atu_get_current_time);

int atu_settimeofday(const struct timespec *ts)
{
	if (ts->tv_nsec >= NSEC_PER_SEC)
		return -EINVAL;

	spin_lock(&patu_clk_mtner->atu_clk_lock);

	/*
	 * refresh the time so that it will update
	 * clock's last cycle to present value
	 */
	atu_time_refresh();

	patu_clk_mtner->atu_time = *ts;

	patu_clk_mtner->tm_error = 0;
	atu_ntp_reset();

	spin_unlock(&patu_clk_mtner->atu_clk_lock);

	return 0;
}

int atu_tm_add_offset(struct timespec *ts)
{
	if (ts->tv_nsec >= NSEC_PER_SEC)
		return -EINVAL;

	spin_lock(&patu_clk_mtner->atu_clk_lock);

	atu_time_refresh();

	patu_clk_mtner->atu_time = timespec_add(patu_clk_mtner->atu_time, *ts);

	patu_clk_mtner->tm_error = 0;
	atu_ntp_reset();

	spin_unlock(&patu_clk_mtner->atu_clk_lock);

	return 0;
}

unsigned long atu_get_seconds(void)
{
	return patu_clk_mtner->atu_time.tv_sec;
}

s32 frc_cnt_to_atu(u32 frccnt, u64 *patu)
{
	if (patu == NULL)
		return -1;

	if (frccnt > patu_clk_mtner->atu_timecntr->cc->mask)
		return -1;

	spin_lock(&patu_clk_mtner->atu_clk_lock);

	*patu = ((((u64)frccnt * patu_clk_mtner->mult) >>
		patu_clk_mtner->shift) * (ATU_UNIT/NSEC_PER_SEC));

	spin_unlock(&patu_clk_mtner->atu_clk_lock);

	return 0;
}
EXPORT_SYMBOL(frc_cnt_to_atu);

s32 atu_to_frc_cnt(u64 atu_val, u32 *pfrc_cnt)
{
	u64 frc_cnt = 0;

	if (pfrc_cnt == NULL)
		return -1;

	spin_lock(&patu_clk_mtner->atu_clk_lock);

	frc_cnt = do_div_round_closest((atu_val * (NSEC_PER_SEC/ATU_UNIT)) <<
			patu_clk_mtner->shift, patu_clk_mtner->mult);

	spin_unlock(&patu_clk_mtner->atu_clk_lock);

	if (frc_cnt > patu_clk_mtner->atu_timecntr->cc->mask)
		return -1;

	*pfrc_cnt = frc_cnt;

	return 0;
}
EXPORT_SYMBOL(atu_to_frc_cnt);

s32 relative_atu_to_frc_cnt(u64 atu, u32 *pfrc)
{
	u64 cur_atu = 0, frc_cnt = 0;
	u64 atu_diff = 0;
	u32 cur_frc = 0;
	s32 dir = ATU_PAST;

	if (!pfrc)
		return -1;

	/* get current atu time and frc */
	cur_frc = patu_clk_mtner->atu_timecntr->cc->
			read(patu_clk_mtner->atu_timecntr->cc);
	cur_atu = atu_get_current_time();

	if (atu < cur_atu) {
		atu_diff = cur_atu - atu;
	} else {
		atu_diff = atu - cur_atu;
		dir = ATU_FUTURE;
	}

	spin_lock(&patu_clk_mtner->atu_clk_lock);

	frc_cnt  = do_div_round_closest(((atu_diff * (NSEC_PER_SEC/ATU_UNIT)) <<
			patu_clk_mtner->shift), patu_clk_mtner->mult);

	spin_unlock(&patu_clk_mtner->atu_clk_lock);

	*pfrc = frc_cnt & patu_clk_mtner->atu_timecntr->cc->mask;

	if (dir)
		*pfrc += cur_frc;
	else
		*pfrc -= cur_frc;

	*pfrc &= patu_clk_mtner->atu_timecntr->cc->mask;

	return dir;
}
EXPORT_SYMBOL(relative_atu_to_frc_cnt);

static int atu_tm_big_adj_clk(s64 *clk_cycle, s64 *ticks)
{
	s64 ntp_error, error;
	u32 look_ahead, shift;
	s32 mult = 1;
	s64 tm_error;

	error = patu_clk_mtner->tm_error >> patu_clk_mtner->tm_error_shift;
	tm_error = error >> patu_clk_mtner->shift;

	tm_error = abs(tm_error);

	/* we will try to adjust around 1msec in one sec */
	tm_error *= NTP_INTERVAL_LENGTH;
	tm_error = do_div_round_closest(tm_error, USEC_PER_SEC);

	for (look_ahead = 0; tm_error > 0; look_ahead++)
		tm_error >>= 1;

	ntp_error = get_ntp_shifted_nsecs_per_cycle() >>
				(patu_clk_mtner->tm_error_shift);
	ntp_error -= patu_clk_mtner->shifted_ns_per_ntp_cycle;
	error = ((error - ntp_error) >> look_ahead) + ntp_error;

	if (error < 0) {
		error = -error;
		*clk_cycle = -*clk_cycle;
		*ticks = -*ticks;
		mult = -1;
	}
	for (shift = 0;
		error > patu_clk_mtner->clk_cycles_per_ntp_cycle; shift++)
		error >>= 1;

	*clk_cycle <<= shift;
	*ticks <<= shift;
	return mult << shift;

}

static void atu_tm_adj_clk(s64 ticks)
{
	s64 error, clk_cycle;
	int mult;

	clk_cycle = patu_clk_mtner->clk_cycles_per_ntp_cycle;

	error = patu_clk_mtner->tm_error >>
			(patu_clk_mtner->tm_error_shift - 1);

	if (error > clk_cycle) {
		if (likely(error <= clk_cycle<<2))
			mult = 1;
		else
			mult = atu_tm_big_adj_clk(&clk_cycle, &ticks);
	} else if (error < -clk_cycle) {
		if (likely(error >= -clk_cycle<<2)) {
			mult = -1;
			clk_cycle = -clk_cycle;
			ticks = -ticks;
		} else {
			mult = atu_tm_big_adj_clk(&clk_cycle, &ticks);
		}
	} else {
		return;
	}

	patu_clk_mtner->mult += mult;
	patu_clk_mtner->shifted_ns_per_ntp_cycle += clk_cycle;
	patu_clk_mtner->atu_time.tv_nsec -= (ticks >> patu_clk_mtner->shift);
	patu_clk_mtner->tm_error -= (clk_cycle - ticks) <<
				patu_clk_mtner->tm_error_shift;
}

static cycle_t calculate_remainder_ticks(cycle_t ticks)
{
	u64 no_cycles = ticks;
	u64 clk_cycle;
	s64 tick_error = 0;

	clk_cycle = patu_clk_mtner->clk_cycles_per_ntp_cycle;
	/* get the no clk cycles per ntp cycle in the given ticks */
	do_div(no_cycles, clk_cycle);

	/* subtract the no. of rounded cycles from ticks */
	ticks -= (no_cycles * patu_clk_mtner->clk_cycles_per_ntp_cycle);

	/* add the no. of clk cycles to the cycle_last */
	patu_clk_mtner->atu_timecntr->cycle_last +=
		(no_cycles * patu_clk_mtner->clk_cycles_per_ntp_cycle);

	/* add the no.of clk cycles to nano seconds */
	patu_clk_mtner->atu_time.tv_nsec += (no_cycles * patu_clk_mtner->
		shifted_ns_per_ntp_cycle) >> patu_clk_mtner->shift;

	/*
	 * if there is an overflow of nano seconds will update tv_sec and
	 * try to update/sync ntp's params
	 */
	while (patu_clk_mtner->atu_time.tv_nsec >= NSEC_PER_SEC) {
		patu_clk_mtner->atu_time.tv_nsec -= NSEC_PER_SEC;
		patu_clk_mtner->atu_time.tv_sec++;
		atu_ntp_param_update_per_second();
	}

	/* add the tick error deviation of whole ticks to ntp error */
	tick_error += get_ntp_shifted_nsecs_per_cycle();
	tick_error -=
		(patu_clk_mtner->shifted_ns_per_ntp_cycle +
		patu_clk_mtner->shifted_remain_ns_per_ntp_cycle) <<
				(patu_clk_mtner->tm_error_shift);

	patu_clk_mtner->tm_error = (no_cycles * tick_error);

	/* return the left over ticks count */
	return ticks;
}

static void atu_update_clk_time(void)
{
	cycle_t ticks;
	cycle_t curticks;

	if (!patu_clk_mtner->atu_timecntr) {
		pr_debug("ATU timecounter is NULL\n");
		return;
	}

	curticks = patu_clk_mtner->atu_timecntr->
		cc->read(patu_clk_mtner->atu_timecntr->cc);

	ticks = (curticks - patu_clk_mtner->atu_timecntr->cycle_last) &
					patu_clk_mtner->atu_timecntr->cc->mask;

	ticks = calculate_remainder_ticks(ticks);

	/* correct the clock */
	atu_tm_adj_clk(ticks);

	/* if tv_nsec is -ve we will adjust that as error */
	if (unlikely((s64)patu_clk_mtner->atu_time.tv_nsec < 0)) {
		s64 neg = -(s64)patu_clk_mtner->atu_time.tv_nsec;
		patu_clk_mtner->atu_time.tv_nsec = 0;
		patu_clk_mtner->tm_error +=
			neg << patu_clk_mtner->tm_error_shift;
	}

	/* This won't happen but as a precaution */
	if (unlikely(patu_clk_mtner->atu_time.tv_nsec >= NSEC_PER_SEC)) {
		patu_clk_mtner->atu_time.tv_nsec -= NSEC_PER_SEC;
		patu_clk_mtner->atu_time.tv_sec++;
		atu_ntp_param_update_per_second();
	}
}

static void atu_time_update()
{
	spin_lock(&patu_clk_mtner->atu_clk_lock);
	atu_update_clk_time();
	spin_unlock(&patu_clk_mtner->atu_clk_lock);
}

static cycle_t dummy_tc_read(const struct cyclecounter *ptc)
{
	return 0;
}

int atu_timecounter_register(struct timecounter *ptc)
{
	if (ptc == NULL || ptc->cc == NULL) {
		pr_err("%s got NULL pointer\n", __func__);
		return -1;
	}

	spin_lock(&patu_clk_mtner->atu_clk_lock);
	atu_time_refresh();
	atu_clk_mtner_setup_internals(ptc);
	atu_ntp_reset();
	spin_unlock(&patu_clk_mtner->atu_clk_lock);

	return 0;
}
EXPORT_SYMBOL(atu_timecounter_register);

int atu_timecounter_unregister(struct timecounter *ptc)
{
	if (ptc == NULL) {
		pr_err("%s got NULL pointer\n", __func__);
		return -1;
	}
	if (ptc != patu_clk_mtner->atu_timecntr) {
		pr_err("Invalid input data to %s\n", __func__);
		return -1;
	}

	spin_lock(&patu_clk_mtner->atu_clk_lock);
	atu_time_refresh();
	atu_clk_mtner_setup_internals(&patu_clk_mtner->dummy_timecntr);
	atu_ntp_reset();
	spin_unlock(&patu_clk_mtner->atu_clk_lock);

	return 0;
}
EXPORT_SYMBOL(atu_timecounter_unregister);

static int __init atu_tm_init(void)
{
	struct cyclecounter *pdummy_cycle_counter = NULL;

	patu_clk_mtner = (struct atu_clk_maintainer *)
				kmalloc(sizeof(*patu_clk_mtner), GFP_KERNEL);
	if (!patu_clk_mtner)
		return -1;

	pdummy_cycle_counter = (struct cyclecounter *)
			kmalloc(sizeof(*pdummy_cycle_counter), GFP_KERNEL);
	if (!pdummy_cycle_counter) {
		kfree(patu_clk_mtner);
		return -1;
	}

	/* initialise dummy time counter */
	pdummy_cycle_counter->mask = 0xffffff;
	pdummy_cycle_counter->mult = 0x1;
	pdummy_cycle_counter->shift = 0x1;
	pdummy_cycle_counter->read = dummy_tc_read;
	timecounter_init(&patu_clk_mtner->dummy_timecntr,
						pdummy_cycle_counter, 0x0);

	/* initialise the spin lock */
	spin_lock_init(&patu_clk_mtner->atu_clk_lock);

	atu_chardev_init();

	atu_ntp_init();

	spin_lock(&patu_clk_mtner->atu_clk_lock);

	atu_clk_mtner_setup_internals(&patu_clk_mtner->dummy_timecntr);

	/* Initialise ATU wall time */
	patu_clk_mtner->atu_time.tv_sec = 0;
	patu_clk_mtner->atu_time.tv_nsec = 0;

	spin_unlock(&patu_clk_mtner->atu_clk_lock);

	return 0;
}
module_init(atu_tm_init);

static void __exit atu_tm_exit(void)
{
	atu_chardev_remove();
	kfree(patu_clk_mtner->dummy_timecntr.cc);
	kfree(patu_clk_mtner);
}
module_exit(atu_tm_exit);

MODULE_DESCRIPTION("ATU Clock Maintainer");
MODULE_AUTHOR("Krishna.Badam@imgtec.com");
MODULE_LICENSE("GPL v2");
