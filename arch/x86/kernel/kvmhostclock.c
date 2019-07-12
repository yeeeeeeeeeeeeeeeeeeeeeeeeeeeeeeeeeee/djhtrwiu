// SPDX-License-Identifier: GPL-2.0-only
/*
 * KVM clocksource that uses host timekeeping.
 * Copyright (c) 2019 Suleiman Souhlal, Google LLC
 */

#include <linux/clocksource.h>
#include <linux/kvm_para.h>
#include <asm/pvclock.h>
#include <asm/msr.h>
#include <asm/kvmclock.h>
#include <linux/timekeeper_internal.h>

struct pvclock_timekeeper pv_timekeeper;

static bool pv_timekeeper_enabled;
static bool pv_timekeeper_present;

static u64
kvm_hostclock_get_cycles(struct clocksource *cs)
{
	return rdtsc_ordered();
}

static int
kvm_hostclock_enable(struct clocksource *cs)
{
	pv_timekeeper_enabled = 1;

	return 0;
}

static void
kvm_hostclock_disable(struct clocksource *cs)
{
	pv_timekeeper_enabled = 0;
}

struct clocksource kvm_hostclock = {
	.name = "kvm-hostclock",
	.read = kvm_hostclock_get_cycles,
	.enable = kvm_hostclock_enable,
	.disable = kvm_hostclock_disable,
	.rating = 401, /* Higher than kvm-clock */
	.archdata = { .vclock_mode = VCLOCK_TSC },
	.mask = CLOCKSOURCE_MASK(64),
	.flags = CLOCK_SOURCE_IS_CONTINUOUS,
};

static void
pvclock_copy_into_read_base(struct pvclock_timekeeper *pvtk,
    struct tk_read_base *tkr, struct pvclock_read_base *pvtkr)
{
	int shift_diff;

	tkr->mask = pvtkr->mask;
	tkr->cycle_last = pvtkr->cycle_last + pvtk->tsc_offset;
	tkr->mult = pvtkr->mult;
	shift_diff = tkr->shift - pvtkr->shift;
	tkr->shift = pvtkr->shift;
	tkr->xtime_nsec = pvtkr->xtime_nsec;
	tkr->base = pvtkr->base;
}

static u64
pvtk_read_begin(struct pvclock_timekeeper *pvtk)
{
	u64 gen;

	gen = pvtk->gen & ~1;
	/* Make sure that the gen count is read before the data. */
	virt_rmb();

	return gen;
}

static bool
pvtk_read_retry(struct pvclock_timekeeper *pvtk, u64 gen)
{
	/* Make sure that the gen count is re-read after the data. */
	virt_rmb();
	return unlikely(gen != pvtk->gen);
}

void
kvm_clock_copy_into_tk(struct timekeeper *tk)
{
	struct pvclock_timekeeper *pvtk;
	u64 gen;

	if (!pv_timekeeper_enabled)
		return;

	pvtk = &pv_timekeeper;
	do {
		gen = pvtk_read_begin(pvtk);
		if (!(pvtk->flags & PVCLOCK_TIMEKEEPER_ENABLED))
			return;

		pvclock_copy_into_read_base(pvtk, &tk->tkr_mono,
		    &pvtk->tkr_mono);
		pvclock_copy_into_read_base(pvtk, &tk->tkr_raw, &pvtk->tkr_raw);

		tk->xtime_sec = pvtk->xtime_sec;
		tk->ktime_sec = pvtk->ktime_sec;
		tk->wall_to_monotonic.tv_sec = pvtk->wall_to_monotonic_sec;
		tk->wall_to_monotonic.tv_nsec = pvtk->wall_to_monotonic_nsec;
		tk->offs_real = pvtk->offs_real;
		tk->offs_boot = pvtk->offs_boot;
		tk->offs_tai = pvtk->offs_tai;
		tk->raw_sec = pvtk->raw_sec;
	} while (pvtk_read_retry(pvtk, gen));
}

void __init
kvm_hostclock_init(void)
{
	unsigned long pa;
	unsigned int eax, ebx, ecx, edx;

	/* Invariant TSC */
	cpuid(0x80000007, &eax, &ebx, &ecx, &edx);
	if (!(edx & (1 << 8)))
		return;

	if (!kvm_para_has_feature(KVM_FEATURE_PV_TIMEKEEPER))
		return;

	pa = __pa(&pv_timekeeper) | 1; /* Bit 0 is enable */
	wrmsrl(MSR_KVM_TIMEKEEPER_EN, pa);
	if (pv_timekeeper.flags & PVCLOCK_TIMEKEEPER_ENABLED) {
		pv_timekeeper_present = 1;

		clocksource_register_khz(&kvm_hostclock, kvm_get_tsc_khz());
	}
}
