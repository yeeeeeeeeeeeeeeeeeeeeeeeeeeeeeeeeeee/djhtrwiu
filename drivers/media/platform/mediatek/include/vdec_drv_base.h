/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: PC Chen <pc.chen@mediatek.com>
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

#ifndef _VDEC_DRV_BASE_
#define _VDEC_DRV_BASE_

#include "mtk_vcodec_drv.h"

#include "vdec_drv_if.h"

struct vdec_common_if {
	/**
	 * (*init)() - initialize decode driver
	 * @ctx     : [in] mtk v4l2 context
	 * @bs      : [in] input bitstream (contain SPS data)
	 * @fmt     : [in] video fromat, such as H264, VP8, etc
	 * @h_vdec  : [out] driver handle
	 * @seq     : [out] width and height of bitstream
	 */
	int (*init)(struct mtk_vcodec_ctx *ctx, struct vdec_ringbuf *bs,
		    enum vdec_video_fmt fmt, unsigned long *h_vdec,
		    struct vdec_seq_info *seq);

	/**
	 * (*decode)() - trigger decode
	 * @h_vdec : [in] driver handle
	 * @bs     : [in] input bitstream
	 * @fb     : [in] frame buffer to store decoded frame
	 * @status : [out] vdec_status, such as resolution change
	 */
	int (*decode)(unsigned long h_vdec, struct vdec_ringbuf *bs,
		      struct vdec_fb *fb, enum vdec_status *status);

	/**
	 * (*get_param)() - get driver's parameter
	 * @h_vdec : [in] driver handle
	 * @type   : [in] input parameter type
	 * @in     : [in] input argument for query parameter
	 * @out    : [out] buffer to store query result
	 */
	int (*get_param)(unsigned long h_vdec, enum vdec_get_param_type type,
			 void *in, void *out);

	/**
	 * (*deinit)() - deinitialize driver.
	 * @h_vdec : [in] driver handle to be deinit
	 */
	int (*deinit)(unsigned long h_vdec);

	/**
	 * (*get_display_buffer)() - get display frame buffer
	 * @h_vdec : [in] driver handle
	 *
	 * Return: frame buffer to be displayed
	 */
	struct vdec_fb *(*get_display_buffer)(unsigned long h_vdec);

	/**
	 * (*get_free_buffer)() - get free frame buffer
	 * @h_vdec : [in] driver handle
	 *
	 * Return: frame buffer to be freed
	 */
	struct vdec_fb *(*get_free_buffer)(unsigned long h_vdec);
};

/**
 * struct vdec_handle - video decode handle, return by vdec_if_create()
 * @drv_init_flag   : flag to indicate driver initialized or not
 * @vdec_video_fmt  : video format H264, VP8, ect.
 * @dec_if          : driver common intefrace
 * @drv_handle      : driver handle, return by (*init)() in vdec_common_if
 * @ctx             : mtk v4l2 context
 */
struct vdec_handle {
	bool drv_init_flag;
	enum vdec_video_fmt fmt;
	struct vdec_common_if *dec_if;
	unsigned long drv_handle;
	struct mtk_vcodec_ctx *ctx;
};

#endif
