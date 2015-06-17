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

#include <linux/delay.h>

#include "vdec_drv_vp8_if.h"
#include "vdec_drv_vp8.h"
#include "vdec_drv_vp8_utility.h"

#if VP8_DEC_LOG_EN
#if (VP8_DEC_LOG_DUMP || VP8_DEC_CRC_DUMP)
int vp8_klib_fwrite(char *buf, int len, struct file *filp)
{
	int writelen;
	mm_segment_t oldfs;

	if (filp == NULL)
		return -ENOENT;
	if (filp->f_op->write == NULL)
		return -ENOSYS;
	if (((filp->f_flags & O_ACCMODE) & (O_WRONLY | O_RDWR)) == 0)
		return -EACCES;

	oldfs = get_fs();
	set_fs(KERNEL_DS);
	writelen = filp->f_op->write(filp, buf, len, &filp->f_pos);
	set_fs(oldfs);

	return 0;
}

void vp8_klib_fputs(char *str, struct file *filp)
{
	vp8_klib_fwrite(str, strlen(str), filp);
}

void vp8_dec_fprintf(struct file *filp, const char *fmt, ...)
{
	static char s_buf[1024];

	va_list args;

	va_start(args, fmt);
	vsprintf(s_buf, fmt, args);
	va_end(args);

	vp8_klib_fputs(s_buf, filp);
}
#endif
#endif

unsigned int vp8_read_misc(struct vdec_vp8_handle *handle,
			   unsigned int addr)
{
	return readl(handle->hw_reg_base.misc + addr);
}

unsigned int vp8_read_ld(struct vdec_vp8_handle *handle,
			 unsigned int addr)
{
	return readl(handle->hw_reg_base.ld + addr);
}

unsigned int vp8_read_top(struct vdec_vp8_handle *handle,
			  unsigned int addr)
{
	return readl(handle->hw_reg_base.top + addr);
}

unsigned int vp8_read_hwd(struct vdec_vp8_handle *handle,
			  unsigned int addr)
{
	return readl(handle->hw_reg_base.hwd + addr);
}

unsigned int vp8_read_hwb(struct vdec_vp8_handle *handle,
			  unsigned int addr)
{
	return readl(handle->hw_reg_base.hwb + addr);
}

unsigned int vp8_read_av(struct vdec_vp8_handle *handle,
			 unsigned int addr)
{
	return readl(handle->hw_reg_base.av + addr);
}

unsigned int vp8_read_cm(struct vdec_vp8_handle *handle,
			 unsigned int addr)
{
	return readl(handle->hw_reg_base.cm + addr);
}

unsigned int vp8_read_hwp(struct vdec_vp8_handle *handle,
			  unsigned int addr)
{
	return readl(handle->hw_reg_base.hwp + addr);
}

int vp8_dump_reg(struct vdec_vp8_handle *handle)
{
	unsigned int i;

	VP8_DEC_LOGE(handle->log, "vp8_dump_reg +\n");

	VP8_DEC_LOGE(handle->log, "<hwd>\n");

	usleep_range(200, 210);
	for (i = 41; i < 68; i++) {
		VP8_DEC_LOGE(handle->log, "%04d (0x%04X) = 0x%08X\n", i,
			     (i << 2), vp8_read_hwd(handle, i * 4));
		usleep_range(100, 110);
	}

	usleep_range(200, 210);
	for (i = 72; i < 97; i++) {
		VP8_DEC_LOGE(handle->log, "%04d (0x%04X) = 0x%08X\n", i,
			     (i << 2), vp8_read_hwd(handle, i * 4));
		usleep_range(100, 110);
	}

	usleep_range(100, 110);
	VP8_DEC_LOGE(handle->log, "<ld>\n");
	for (i = 33; i < 256; i++) {
		VP8_DEC_LOGE(handle->log, "%04d (0x%04X) = 0x%08X\n", i,
			     (i << 2), vp8_read_ld(handle, i * 4));
		usleep_range(100, 110);
	}

	VP8_DEC_LOGE(handle->log, "<hwb>\n");
	for (i = 33; i < 256; i++) {
		VP8_DEC_LOGE(handle->log, "%04d (0x%04X) = 0x%08X\n", i,
			     (i << 2), vp8_read_hwb(handle, i * 4));
		usleep_range(100, 110);
	}

	VP8_DEC_LOGE(handle->log, "<cm>\n");
	for (i = 0; i < 700; i++) {
		VP8_DEC_LOGE(handle->log, "%04d (0x%04X) = 0x%08X\n", i,
			     (i << 2), vp8_read_cm(handle, i * 4));
		usleep_range(100, 110);
	}

	VP8_DEC_LOGE(handle->log, "<top>\n");
	for (i = 0; i < 129; i++) {
		VP8_DEC_LOGE(handle->log, "%04d (0x%04X) = 0x%08X\n", i,
			     (i << 2), vp8_read_top(handle, i * 4));
		usleep_range(100, 110);
	}

	VP8_DEC_LOGE(handle->log, "<av>\n");
	for (i = 0; i < 256; i++) {
		VP8_DEC_LOGE(handle->log, "%04d (0x%04X) = 0x%08X\n", i,
			     (i << 2), vp8_read_av(handle, i * 4));
		usleep_range(100, 110);
	}

	VP8_DEC_LOGE(handle->log, "<hwp>\n");
	for (i = 0; i < 1025; i++) {
		VP8_DEC_LOGE(handle->log, "%04d (0x%04X) = 0x%08X\n", i,
			     (i << 2), vp8_read_hwp(handle, i * 4));
		usleep_range(100, 110);
	}

	VP8_DEC_LOGE(handle->log, "<misc>\n");
	for (i = 0; i < 129; i++) {
		VP8_DEC_LOGE(handle->log, "%04d (0x%04X) = 0x%08X\n", i,
			     (i << 2), vp8_read_misc(handle, i * 4));
		usleep_range(100, 110);
	}

	VP8_DEC_LOGE(handle->log, "vp8_dump_reg -\n");

	return 0;
}
