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

#ifndef _VDEC_H264_DECODE_
#define _VDEC_H264_DECODE_

#include "mtk_vcodec_util.h"

#include "vdec_drv_base.h"
#include "vdec_h264_if.h"
#include "vdec_h264_vpu.h"

extern bool vdec_h264_debug;
#define H264_DEC_LOGE(h, fmt, ...)\
	pr_err("[%d] "fmt, (h)->ctx_id, ##__VA_ARGS__)

#define H264_DEC_LOGD(h, fmt, ...)					\
	do {								\
		if (vdec_h264_debug)					\
			pr_info("[%d] "fmt, (h)->ctx_id, ##__VA_ARGS__);\
	} while (0)

#define H264_MAX_FB_NUM				17
#define START_CODE				0x00000001
#define NAL_TYPE(value)				(value & 0x1F)
#define NAL_REF_IDC(value)			((value & 0x60) >> 5)

#define NON_IDR_SLICE				0x01
#define IDR_SLICE				0x05
#define H264_PPS				0x08

#define BUF_HDR_PARSING_SZ			1024
#define BUF_PREDICTION_SZ			(32 * 1024)
#define BUF_PP_SZ				(30 * 4096)
#define BUF_LD_SZ				(15 * 4096)

struct h264_fb_list {
	struct vdec_fb *fb;
	unsigned int fb_pa;
	int poc;
};

/**
 * struct h264_ring_fb_list - ring frame buffer list
 * @r        : read pointer
 * @w        : write pointer
 * @fb_list  : frame buffer arrary
 */
struct h264_ring_fb_list {
	struct h264_fb_list fb_list[H264_MAX_FB_NUM];
	unsigned int r;
	unsigned int w;
	unsigned int count;
	unsigned int reserved;
};

/**
 * struct vdec_h264_vsi - shared memory for decode information exchange
 *                        between VPU and Host.
 *                        The memory is allocated by VPU and mapping to Host
 *                        in vpu_dec_init()
 * @ppl_buf_pa : ppl buffer physical address
 * @mv_buf_pa  : mv buffer physical address
 * @list_free  : free frmae buffer ring list
 * @list_disp  : display frame buffer ring list
 */
struct vdec_h264_vsi {
	unsigned int ppl_buf_pa;
	unsigned int mv_buf_pa[H264_MAX_FB_NUM];
	struct h264_ring_fb_list list_free;
	struct h264_ring_fb_list list_disp;
};

struct vdec_h264_inst {
	int ctx_id;
	void *ctx;
	unsigned int num_nalu;
	struct platform_device *dev;
	struct mtk_vcodec_mem ppl_buf;
	struct mtk_vcodec_mem m_mvbuf[H264_MAX_FB_NUM];
	struct vdec_h264_vsi *vsi;
	struct vdec_h264_vpu_inst vpu;
};

int vdec_h264_open(struct vdec_h264 *h, unsigned char *bs_buf,
		   unsigned int buf_sz, unsigned int bs_pa,
		   unsigned long *h_inst, struct vdec_seq_info *seq);
int vdec_h264_destroy(unsigned long h_inst);
int vdec_h264_decode(unsigned long h_inst, unsigned char *buf,
		     unsigned int buf_sz, struct vdec_ringbuf *bs,
		     struct vdec_fb *fb);
void vdec_h264_get_disp_fb(unsigned long h_inst, struct vdec_fb **pp_fb);
void vdec_h264_get_free_fb(unsigned long h_inst, struct vdec_fb **pp_fb);
int vdec_h264_get_param(unsigned long h_inst, enum vdec_get_param_type type,
			void *in, void *out);
#endif
