// SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note
/*
 *
 * (C) COPYRIGHT 2015-2023 ARM Limited. All rights reserved.
 *
 * This program is free software and is provided to you under the terms of the
 * GNU General Public License version 2 as published by the Free Software
 * Foundation, and any use by you of this program is subject to the terms
 * of such GNU license.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, you can access it online at
 * http://www.gnu.org/licenses/gpl-2.0.html.
 *
 */

#include <linux/notifier.h>
#include <mali_kbase.h>
#include <mali_kbase_defs.h>
#include "mali_kbase_config_platform.h"

#if MALI_USE_CSF
#include <asm/arch_timer.h>
#endif

static void *enumerate_gpu_clk(struct kbase_device *kbdev, unsigned int index)
{
	CSTD_UNUSED(kbdev);

	if (index > 0)
		return NULL;

	return NULL;
}

static unsigned long get_gpu_clk_rate(struct kbase_device *kbdev,
				      void *gpu_clk_handle)
{
	CSTD_UNUSED(kbdev);

	return 0;
}

static int gpu_clk_notifier_register(struct kbase_device *kbdev,
				     void *gpu_clk_handle,
				     struct notifier_block *nb)
{
	CSTD_UNUSED(kbdev);
	return 0;
}

static void gpu_clk_notifier_unregister(struct kbase_device *kbdev,
					void *gpu_clk_handle,
					struct notifier_block *nb)
{
	CSTD_UNUSED(kbdev);
}

struct kbase_clk_rate_trace_op_conf clk_rate_trace_ops = {
	.get_gpu_clk_rate = get_gpu_clk_rate,
	.enumerate_gpu_clk = enumerate_gpu_clk,
	.gpu_clk_notifier_register = gpu_clk_notifier_register,
	.gpu_clk_notifier_unregister = gpu_clk_notifier_unregister,
};
