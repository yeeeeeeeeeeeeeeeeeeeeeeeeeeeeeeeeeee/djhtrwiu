/* linux/arch/arm/mach-exynos/include/mach/asv.h
 *
 * Copyright (c) 2012 Samsung Electronics Co., Ltd.
 *		http://www.samsung.com/
 *
 * EXYNOS - Adaptive Support Voltage Header file
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
*/

#ifndef __ASM_ARCH_ASV_H
#define __ASM_ARCH_ASV_H __FILE__

#include <plat/cpu.h>

/* ASV choice table based on HPM and IDS values */
struct asv_table {
	unsigned int hpm_limit; /* HPM value to decide target group */
	unsigned int ids_limit; /* IDS value to decide target group */
};

struct samsung_asv {
	unsigned int pkg_id;		/* fused value for pakage */
	unsigned int hpm_result;	/* hpm value of chip */
	unsigned int ids_result;	/* ids value of chip */
	int (*check_vdd_arm)(void);	/* check vdd_arm value */
	/* returns IDS value */
	int (*get_ids)(struct samsung_asv *asv_info);
	/* returns HPM value */
	int (*get_hpm)(struct samsung_asv *asv_info);
	/* store asv result for later use */
	int (*store_result)(struct samsung_asv *asv_info);
};

extern unsigned int exynos_result_of_asv;
extern unsigned int exynos_result_mif_asv;
extern bool exynos_lot_id;
extern bool exynos_lot_is_nzvpu;
extern int exynos5250_asv_init(struct samsung_asv *asv_info);

#endif /* __ASM_ARCH_ASV_H */
