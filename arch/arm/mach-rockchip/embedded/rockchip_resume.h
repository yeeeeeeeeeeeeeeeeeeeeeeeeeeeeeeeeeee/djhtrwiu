/*
 * Rockchip resume header
 *
 * Copyright (c) 2014 Google, Inc
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#ifndef __MACH_ROCKCHIP_ROCKCHIP_RESUME_H
#define __MACH_ROCKCHIP_ROCKCHIP_RESUME_H

typedef __noreturn void (*rockchip_resume_t)(void);
typedef __noreturn void (*cpu_resume_t)(void);

/**
 * rockchip_resume_params - Parameter space for the resume code
 *
 * This structure is at the start of the resume blob and is used to communicate
 * between the resume blob and the callers.
 *
 * WARNING: In rk3288 at least, this structure is stored in PMU SRAM.  If you
 * try to write that memory using an 8-bit access you'll get an imprecise
 * data abort and it will be very hard to debug.  Keep everything in here as
 * 32-bit wide and aligned.  YOU'VE BEEN WARNED.
 *
 * @resume_loc:		The value here should be the resume address that the CPU
 *			is programmed to go to at resume time.
 *
 * @l2ctlr_f:		If non-zero we'll set l2ctlr at resume time.
 * @l2ctlr:		The value to set l2ctlr to at resume time.
 *
 * @cpu_resume:		The value to jump to when we're all done.
 */
struct rockchip_resume_params {
	/* Filled in by the resume code */
	rockchip_resume_t resume_loc;

	/* Filled in by the client of the resume code */
	u32 l2ctlr_f;		/* u32 not bool to avoid 8-bit SRAM access */
	u32 l2ctlr;

	cpu_resume_t cpu_resume;
};

#endif /* __MACH_ROCKCHIP_ROCKCHIP_RESUME_H */
