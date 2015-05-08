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

enum vdec_fb_status {
	FB_ST_NORMAL = 0,
	FB_ST_NOT_DISPLAY = (1 << 0),
};

enum vdec_video_fmt {
	VIDEO_FMT_UNKNOWN_VIDEO_FORMAT = 0,
	VIDEO_FMT_H264 = (1 << 0),
	VIDEO_FMT_VP8 = (1 << 1),
	VIDEO_FMT_VP9 = (1 << 2),
};

enum vdec_status {
	VDEC_ST_RESOULTION_CHANGED = (1 << 0)
};

enum vdec_get_param_type {
	GET_PARAM_DISP_FRAME_BUFFER,
	GET_PARAM_FREE_FRAME_BUFFER,
	GET_PARAM_PICTURE_INFO,
	GET_PARAM_FRAME_CROP_INFO,
	GET_PARAM_VIDEO_DPB_SIZE
};

struct vdec_mem_info {
	unsigned long va;
	unsigned long pa;
	unsigned long size;
};

struct vdec_ringbuf {
	struct vdec_mem_info base;
	unsigned long r_addr;
	unsigned long w_addr;
};

struct vdec_fb {
	struct vdec_mem_info base;
	unsigned int buf_w;
	unsigned int buf_h;
	unsigned int disp_w;
	unsigned int disp_h;
	unsigned int status;
};

struct vdec_pic_info {
	unsigned int pic_w;
	unsigned int pic_h;
	unsigned int buf_w;
	unsigned int buf_h;
	unsigned int pic_st;
};

/**
 * struct vdec_seq_info
 * @pic_w     : Sequence picture width
 * @pic_h     : Sequence picture height
 * @width     : Sequence buffer width
 * @height    : Sequence buffer height
 * @ref_f_num : Reference frame numbers
 */
struct vdec_seq_info {
	unsigned int pic_w;
	unsigned int pic_h;
	unsigned int width;
	unsigned int height;
	unsigned int ref_f_num;
};

struct vdec_crop_info {
	unsigned int left;
	unsigned int right;
	unsigned int top;
	unsigned int bot;
};

/**
 * vdec_if_create() - create video decode handle according video format
 * @ctx    : [in] v4l2 context
 * @fmt    : [in] video format, such as H264, VP8, etc
 * @handle : [out] video decode handle
 */
int vdec_if_create(void *ctx, enum vdec_video_fmt fmt, unsigned long *handle);

/**
 * vdec_if_release() - release decode driver.
 * @handle : [in] video decode handle to be released
 *
 * need to perform driver deinit before driver release.
 */
void vdec_if_release(unsigned long handle);

/**
 * vdec_if_init() - initialize decode driver
 * @handle : [in] video decode handle
 * @bs     : [in] input bitstream (contain SPS data)
 * @seq    : [out] width and height of bitstream
 */
int vdec_if_init(unsigned long handle, struct vdec_ringbuf *bs,
		 struct vdec_seq_info *seq);

/**
 * vdec_if_deinit() - deinitialize driver.
 * @handle : [in] video decode handle to be deinit
 */
int vdec_if_deinit(unsigned long handle);

/**
 * vdec_if_get_param() - get driver's parameter
 * @handle : [in] video decode handle
 * @type   : [in] input parameter type
 * @in     : [in] input argument for query parameter
 * @out    : [out] buffer to store query result
 */
int vdec_if_get_param(unsigned long handle, enum vdec_get_param_type type,
		      void *in, void *out);

/**
 * vdec_if_decode() - trigger decode
 * @handle : [in] video decode handle
 * @bs     : [in] input bitstream
 * @fb     : [in] frame buffer to store decoded frame
 * @dec_status : [out] vdec_status, such as resolution change
 *
 * while EOF flush decode, need to set input bitstream as NULL
 */
int vdec_if_decode(unsigned long handle, struct vdec_ringbuf *bs,
		   struct vdec_fb *fb, unsigned int *dec_status);

#endif
