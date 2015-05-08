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

#ifndef _VDEC_DRV_UTIL_H_
#define _VDEC_DRV_UTIL_H_

/**
 * vdec_add_fb_to_list() - add pointer to the first available slot of the list
 * fb   : frame buffer pointer
 * list : array of pointers
 * max  : size of the list
 *
 * reutrn -EINVAL if there is no empty slot
 */
int vdec_add_fb_to_list(void *fb, void *list[], unsigned int max);

/**
 * vdec_rm_fb_from_list() - remove the first none-null pointer from the list
 * list : array of pointers
 * max  : size of the list
 *
 * reutrn NULL if there is no pointer found
 */
void *vdec_rm_fb_from_list(void *list[], unsigned int max);

/**
 * vdec_rm_fb_by_addr_from_list() - remove frame buffer from the list
 * addr : address to identify the frame buffer
 * list : array of pointers
 * max  : size of the list
 *
 * reutrn NULL if no frame buffer found
 */
void *vdec_rm_fb_by_addr_from_list(void *addr, void *list[], unsigned int max);

/**
 * vdec_mv_fb_between_lists() - move frame buffer between lists
 * from_list : array of pointers to move from
 * to_list   : array of pointers to move to
 * max       : size of the list
 *
 * reutrn -EINVAL if operation failed
 */
int vdec_mv_fb_between_lists(void *from_list[], void *to_list[],
			     unsigned int max);

#endif
