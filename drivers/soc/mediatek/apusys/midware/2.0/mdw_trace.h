/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/string.h>
#include <linux/kernel.h>
#include "apusys_trace.h"

#if IS_ENABLED(CONFIG_FTRACE)
uint8_t mdw_get_cfg_apusys_trace(void);
void mdw_set_cfg_apusys_trace(uint8_t val);
#ifdef mdw_trace_begin
#undef mdw_trace_begin
#endif
#define _mdw_trace_begin(format, args...) \
	{ \
		char buf[256]; \
		int len; \
		if (mdw_get_cfg_apusys_trace()) { \
			len = snprintf(buf, sizeof(buf), \
				format "%s", args); \
			trace_tag_begin(buf); \
		} \
	}

#define mdw_trace_begin(...) _mdw_trace_begin(__VA_ARGS__, "")
#ifdef mdw_trace_end
#undef mdw_trace_end
#endif
#define mdw_trace_end() \
	{ \
		if (mdw_get_cfg_apusys_trace()) { \
			trace_tag_end(); \
		} \
	}
#else
#define mdw_trace_begin(...)
#define mdw_trace_end(...)
#endif /* CONFIG_FTRACE */
