/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_X86_KVM_CLOCK_H
#define _ASM_X86_KVM_CLOCK_H

#include <linux/timekeeper_internal.h>

extern struct clocksource kvm_clock;

unsigned long kvm_get_tsc_khz(void);

#ifdef CONFIG_KVM_HOSTCLOCK
void kvm_hostclock_init(void);
#else
static inline void kvm_hostclock_init(void)
{
}
#endif /* KVM_HOSTCLOCK */

#endif /* _ASM_X86_KVM_CLOCK_H */
