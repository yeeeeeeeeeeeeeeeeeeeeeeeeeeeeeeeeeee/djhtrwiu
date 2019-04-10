/* SPDX-License-Identifier: GPL-2.0 */
/* Copyright 2019 Google LLC. */

#undef TRACE_SYSTEM
#define TRACE_SYSTEM sdhci

#if !defined(_TRACE_SDHCI_H) || defined(TRACE_HEADER_MULTI_READ)
#define _TRACE_SDHCI_H

#include <linux/mmc/host.h>
#include <linux/tracepoint.h>
#include "sdhci.h"

TRACE_EVENT(sdhci_read,

	TP_PROTO(struct sdhci_host *host, u32 reg, u32 val, u32 mask),

	TP_ARGS(host, reg, val, mask),

	TP_STRUCT__entry(
		__field(u32,	reg)
		__field(u32,	val)
		__field(u32,	mask)
		__string(name,	mmc_hostname(host->mmc))
	),

	TP_fast_assign(
		__entry->reg = reg;
		__entry->val = val;
		__entry->mask = mask;
		__assign_str(name, mmc_hostname(host->mmc));
	),

	TP_printk("%s: %#x [%s] => %#x: %s",
		  __get_str(name),
		  __entry->reg,
		  __print_symbolic(__entry->reg & ~3UL, SDHCI_REGS),
		  __entry->val,
		  sdhci_decode_register(
			p,
			__entry->reg,
			__entry->val,
			__entry->mask
		  )
	)
);

TRACE_EVENT(sdhci_write,

	TP_PROTO(struct sdhci_host *host, u32 reg, u32 val, u32 mask),

	TP_ARGS(host, reg, val, mask),

	TP_STRUCT__entry(
		__field(u32,	reg)
		__field(u32,	val)
		__field(u32,	mask)
		__string(name,	mmc_hostname(host->mmc))
	),

	TP_fast_assign(
		__entry->reg = reg;
		__entry->val = val;
		__entry->mask = mask;
		__assign_str(name, mmc_hostname(host->mmc));
	),

	TP_printk("%s: %#x [%s] <= %#x: %s",
		  __get_str(name),
		  __entry->reg,
		  __print_symbolic(__entry->reg & ~3UL, SDHCI_REGS),
		  __entry->val,
		  sdhci_decode_register(
			p,
			__entry->reg,
			__entry->val,
			__entry->mask
		  )
	)
);


#endif /* _TRACE_SDHCI_H */

/* this part must be outside header guard */

#undef TRACE_INCLUDE_PATH
#define TRACE_INCLUDE_PATH .

#undef TRACE_INCLUDE_FILE
#define TRACE_INCLUDE_FILE sdhci-trace

#include <trace/define_trace.h>
