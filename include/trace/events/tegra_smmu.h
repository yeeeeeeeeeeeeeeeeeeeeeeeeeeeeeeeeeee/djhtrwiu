#if !defined(_TEGRA_SMMU_TRACE_H) || defined(TRACE_HEADER_MULTI_READ)
#define _TEGRA_SMMU_TRACE_H

#include <linux/stringify.h>
#include <linux/types.h>
#include <linux/tracepoint.h>

#undef TRACE_SYSTEM
#define TRACE_SYSTEM tegra_smmu
#define TRACE_SYSTEM_STRING __stringify(TRACE_SYSTEM)

TRACE_EVENT(tegra_smmu_map,
	    TP_PROTO(u32 id, u64 start_va, u64 end_va, u64 pa, u32 prot),
	    TP_ARGS(id, start_va, end_va, pa, prot),
	    TP_STRUCT__entry(
			     __field(u32, id)
			     __field(u64, start_va)
			     __field(u64, end_va)
			     __field(u64, pa)
			     __field(u32, prot)
			     ),

	    TP_fast_assign(
			   __entry->id = id;
			   __entry->start_va = start_va;
			   __entry->end_va = end_va;
			   __entry->pa = pa;
			   __entry->prot = prot;
			   ),
	    TP_printk("id=%u, va=%016llx-%016llx, pa=0x%016llx, prot=0x%08x",
			__entry->id, __entry->start_va, __entry->end_va,
			__entry->pa, __entry->prot)
);

TRACE_EVENT(tegra_smmu_unmap,
	    TP_PROTO(u32 id, u64 start_va, u64 end_va),
	    TP_ARGS(id, start_va, end_va),
	    TP_STRUCT__entry(
			     __field(u32, id)
			     __field(u64, start_va)
			     __field(u64, end_va)
			     ),

	    TP_fast_assign(
			   __entry->id = id;
			   __entry->start_va = start_va;
			   __entry->end_va = end_va;
			   ),
	    TP_printk("id=%u, va=%016llx-%016llx",
		      __entry->id, __entry->start_va, __entry->end_va)
);

#endif

/* This part must be outside protection */
#include <trace/define_trace.h>

