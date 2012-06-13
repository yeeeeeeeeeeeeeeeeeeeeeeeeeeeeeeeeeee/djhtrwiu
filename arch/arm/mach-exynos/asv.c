/* linux/arch/arm/mach-exynos/asv.c
 *
 * Copyright (c) 2012 Samsung Electronics Co., Ltd.
 *		http://www.samsung.com/
 *
 * EXYNOS - ASV(Adaptive Supply Voltage) driver
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
*/

#include <linux/init.h>
#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/err.h>
#include <linux/io.h>
#include <linux/slab.h>

#include <plat/cpu.h>

#include <mach/map.h>
#include <mach/asv.h>

static struct samsung_asv *exynos_asv;

static int __init exynos4_asv_init(void)
{
	int ret = -EINVAL;

	exynos_asv = kzalloc(sizeof(struct samsung_asv), GFP_KERNEL);
	if (!exynos_asv)
		goto out1;

	ret = exynos5250_asv_init(exynos_asv);
	if (ret)
		goto out2;

	if (exynos_asv->check_vdd_arm) {
		if (exynos_asv->check_vdd_arm()) {
			pr_err("%s: Invalid vdd_arm (ERR)\n", __func__);
			goto out2;
		}
	}

	/* Get HPM Delay value */
	if (exynos_asv->get_hpm) {
		if (exynos_asv->get_hpm(exynos_asv)) {
			pr_err("%s: Failed to get HPM Value (ERR)\n", __func__);
			goto out2;
		}
	} else {
		pr_info("%s: No get_hpm function (ERR)\n", __func__);
		goto out2;
	}

	/* Get IDS ARM Value */
	if (exynos_asv->get_ids) {
		if (exynos_asv->get_ids(exynos_asv)) {
			pr_err("%s: Failed to get IDS Value (ERR)\n", __func__);
			goto out2;
		}
	} else {
		pr_info("%s: No get_ids function (ERR)\n", __func__);
		goto out2;
	}

	if (exynos_asv->store_result) {
		if (exynos_asv->store_result(exynos_asv)) {
			pr_err("%s: Failed to store the asv result (ERR)\n",
					__func__);
			goto out2;
		}
	} else {
		pr_info("%s: No store_result function (ERR)\n", __func__);
		goto out2;
	}

	kfree(exynos_asv);

	return 0;
out2:
	kfree(exynos_asv);
out1:
	return ret;
}
device_initcall_sync(exynos4_asv_init);
