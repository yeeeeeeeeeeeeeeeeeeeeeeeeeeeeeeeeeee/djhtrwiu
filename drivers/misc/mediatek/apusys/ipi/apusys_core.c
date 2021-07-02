// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/kernel.h>

#include "apusys_core.h"

static struct apusys_core_info *apu_ctrl_core_info;

int apusys_post_init(void)
{
	int i, j, ret = 0;
	int func_num = sizeof(apusys_post_init_func) / sizeof(int *);

	for (i = 0; i < func_num; i++) {
		if (apusys_post_init_func[i] == NULL)
			break;

		ret = apusys_post_init_func[i](apu_ctrl_core_info);
		if (ret) {
			pr_err("%s: init function(%d) fail(%d)", __func__,
			       i, ret);
			goto err_out;
		}
	}

	return 0;

err_out:
	for (j = i - 1; j >= 0; j--)
		apusys_post_exit_func[i]();

	return ret;
	return 0;
}

void apusys_post_exit(void)
{
	int func_num = sizeof(apusys_post_exit_func) / sizeof(int *);
	int i;

	for (i = 0; i < func_num; i++)
		apusys_post_exit_func[i]();
}

