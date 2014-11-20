/*
 * This header provides constants for the binding rockchip,rkxxxx-pmu
 *
 * Copyright 2014 Google, Inc
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#ifndef _DT_BINDINGS_ROCKCHIP_PMU_H_
#define _DT_BINDINGS_ROCKCHIP_PMU_H_


/* Reserve 0 as an "invalid" command */
#define ROCKCHIP_PMU_CMD_INVALID	0

/*
 * Restore to value at time SDRAM settings were saved:
 *  *mem = (*mem & ~mask) | (saved & mask)
 */
#define ROCKCHIP_PMU_CMD_RESTORE	1

/*
 * Set to the value specified:
 *  *mem = (*mem & ~mask) | (val & mask)
 */
#define ROCKCHIP_PMU_CMD_SET		2

#endif /* _DT_BINDINGS_ROCKCHIP_PMU_H_ */
