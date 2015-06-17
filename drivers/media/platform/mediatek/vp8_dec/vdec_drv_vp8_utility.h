/*
* Copyright (c) 2015 MediaTek Inc.
* Author: Jungchang Tsao <jungchang.tsao@mediatek.com>
*
* This program is free software; you can redistribute it and/or
* modify
* it under the terms of the GNU General Public License version 2 as
* published by the Free Software Foundation.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*/

#ifndef _VDEC_DRV_VP8_UTILITY_H_
#define _VDEC_DRV_VP8_UTILITY_H_

#include <linux/file.h>
#include <linux/fs.h>

#define VP8_DEC_LOG_EN 1
#define VP8_DEC_LOG_DUMP 0
#define VP8_DEC_CRC_DUMP 0

#if VP8_DEC_LOG_EN

#if VP8_DEC_LOG_DUMP
void vp8_dec_fprintf(struct file *filp, const char *fmt, ...);
#define VP8_DEC_LOGE(output, fmt, ...) \
	vp8_dec_fprintf(output, fmt, ##__VA_ARGS__)
#define VP8_DEC_LOGI(output, fmt, ...) \
	vp8_dec_fprintf(output, fmt, ##__VA_ARGS__)
#define VP8_DEC_LOGD(output, fmt, ...) \
	vp8_dec_fprintf(output, fmt, ##__VA_ARGS__)
#else
#define VP8_DEC_LOGE(output, fmt, ...) pr_err(fmt, ##__VA_ARGS__)
#define VP8_DEC_LOGI(output, fmt, ...) pr_info(fmt, ##__VA_ARGS__)
#define VP8_DEC_LOGD(output, fmt, ...) pr_debug(fmt, ##__VA_ARGS__)
#endif
#if VP8_DEC_CRC_DUMP
void vp8_dec_fprintf(struct file *filp, const char *fmt, ...);
#define VP8_DEC_LOG_CRC(output, fmt, ...) \
	vp8_dec_fprintf(output, fmt, ##__VA_ARGS__)
#endif

#else

#define VP8_DEC_LOGE(output, ...)
#define VP8_DEC_LOGI(output, ...)
#define VP8_DEC_LOGD(output, ...)

#endif

unsigned int vp8_read_misc(struct vdec_vp8_handle *handle,
			   unsigned int addr);
unsigned int vp8_read_ld(struct vdec_vp8_handle *handle,
			 unsigned int addr);
unsigned int vp8_read_top(struct vdec_vp8_handle *handle,
			  unsigned int addr);
unsigned int vp8_read_hwd(struct vdec_vp8_handle *handle,
			  unsigned int addr);
unsigned int vp8_read_hwb(struct vdec_vp8_handle *handle,
			  unsigned int addr);
unsigned int vp8_read_av(struct vdec_vp8_handle *handle,
			 unsigned int addr);
unsigned int vp8_read_cm(struct vdec_vp8_handle *handle,
			 unsigned int addr);
unsigned int vp8_read_hwp(struct vdec_vp8_handle *handle,
			  unsigned int addr);
int vp8_dump_reg(struct vdec_vp8_handle *handle);

#endif
