/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: JungChang Tsao <jungchang.tsao@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/printk.h>

#include "vdec_drv_if.h"
#include "vdec_drv_util.h"

int vdec_add_fb_to_list(void *fb, void *list[], unsigned int max)
{
	unsigned int i;

	for (i = 0; i < max; i++) {
		if (list[i] == NULL) {
			list[i] = fb;
			return 0;
		}
	}
	pr_err("vdec_add_fb_to_list: fb %p fail\n", fb);
	return -EINVAL;
}

void *vdec_rm_fb_from_list(void *list[], unsigned int max)
{
	unsigned int i;
	void *fb;

	for (i = 0; i < max; i++) {
		if (list[i] != NULL) {
			fb = list[i];
			list[i] = NULL;
			return fb;
		}
	}
	pr_debug("vdec_rm_fb_from_list: fail\n");
	return NULL;
}

void *vdec_rm_fb_by_addr_from_list(void *addr, void *list[], unsigned int max)
{
	unsigned int i;
	struct vdec_fb *fb;

	for (i = 0; i < max; i++) {
		fb = list[i];
		if (fb != NULL && fb->base.va == (unsigned long)addr) {
			list[i] = NULL;
			return fb;
		}
	}
	pr_err("vdec_rm_fb_by_addr_from_list: addr %p fail\n", addr);
	return NULL;
}

int vdec_mv_fb_between_lists(void *from_list[], void *to_list[],
			     unsigned int max)
{
	unsigned int i;
	void *fb;

	for (i = 0; i < max; i++) {
		if (from_list[i] != NULL) {
			fb = from_list[i];
			from_list[i] = NULL;
			if (0 != vdec_add_fb_to_list(fb, to_list, max)) {
				pr_err("vdec_mv_fb_between_lists %d %p fail\n",
				       i, fb);
				return -EINVAL;
			}
		}
	}
	return 0;
}
