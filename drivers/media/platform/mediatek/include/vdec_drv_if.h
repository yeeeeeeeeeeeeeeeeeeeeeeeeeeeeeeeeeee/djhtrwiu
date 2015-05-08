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

#ifndef _VDEC_DRV_IF_H_
#define _VDEC_DRV_IF_H_

#include <linux/videodev2.h>

enum vdec_fb_status {
	FB_ST_NORMAL = 0,
	FB_ST_NOT_DISPLAY = (1 << 0),
};

enum vdec_status {
	VDEC_ST_RESOULTION_CHANGED = (1 << 0),
	VDEC_ST_NO_FRAME = (1 << 1),
};

enum vdec_get_param_type {
	GET_PARAM_DISP_FRAME_BUFFER,
	GET_PARAM_FREE_FRAME_BUFFER,
	GET_PARAM_PIC_INFO,
	GET_PARAM_CROP_INFO,
	GET_PARAM_DPB_SIZE
};

struct vdec_mem_info {
	unsigned long va;
	unsigned long pa;
	unsigned long size;
};

struct vdec_fb {
	struct vdec_mem_info base;
	unsigned int buf_w;
	unsigned int buf_h;
	unsigned int status;
};

struct vdec_pic_info {
	unsigned int pic_w;
	unsigned int pic_h;
	unsigned int buf_w;
	unsigned int buf_h;
};

struct vdec_crop_info {
	unsigned int left;
	unsigned int right;
	unsigned int top;
	unsigned int bottom;
};

/**
 * vdec_if_create() - create video decode handle according video format
 * @ctx    : [in] v4l2 context
 * @fmt    : [in] video format fourcc, V4L2_PIX_FMT_H264/VP8/VP9..
 * @handle : [out] video decode handle
 */
int vdec_if_create(void *ctx, unsigned int fourcc, unsigned long *handle);

/**
 * vdec_if_release() - release decode driver.
 * @handle : [in] video decode handle to be released
 *
 * need to perform driver deinit before driver release.
 */
void vdec_if_release(unsigned long handle);

/**
 * vdec_if_init() - initialize decode driver
 * @handle   : [in] video decode handle
 * @bs       : [in] input bitstream
 * @pic_info : [out] width and height of bitstream
 */
int vdec_if_init(unsigned long handle, struct vdec_mem_info *bs,
		 struct vdec_pic_info *pic_info);

/**
 * vdec_if_deinit() - deinitialize driver.
 * @handle : [in] video decode handle to be deinit
 */
int vdec_if_deinit(unsigned long handle);

/**
 * vdec_if_get_param() - get driver's parameter
 * @handle : [in] video decode handle
 * @type   : [in] input parameter type
 * @out    : [out] buffer to store query result
 */
int vdec_if_get_param(unsigned long handle, enum vdec_get_param_type type,
		      void *out);

/**
 * vdec_if_decode() - trigger decode
 * @handle : [in] video decode handle
 * @bs     : [in] input bitstream
 * @fb     : [in] frame buffer to store decoded frame
 * @status : [out] enum vdec_status
 *
 * while EOF flush decode, need to set input bitstream as NULL
 */
int vdec_if_decode(unsigned long handle, struct vdec_mem_info *bs,
		   struct vdec_fb *fb, unsigned int *status);

#endif
