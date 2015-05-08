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

#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/slab.h>

#include "mtk_vcodec_drv.h"
#include "mtk_vcodec_dec.h"
#include "mtk_vcodec_pm.h"
#include "mtk_vcodec_util.h"

#include "vdec_drv_base.h"
#include "vdec_drv_if.h"
#include "vdec_h264_if.h"
#include "vdec_drv_vp8_if.h"

int vdec_if_create(void *ctx, enum vdec_video_fmt fmt, unsigned long *handle)
{
	struct vdec_handle *h_vdec;

	mtk_vcodec_debug(3, "%s()->fmt=%x", __func__, fmt);

	h_vdec = kzalloc(sizeof(*h_vdec), GFP_KERNEL);
	if (!h_vdec)
		return -ENOMEM;

	mtk_vcodec_debug(3, "vdec_handle = 0x%lx", (unsigned long)h_vdec);

	switch (fmt) {
	case VIDEO_FMT_H264:
		h_vdec->dec_if = get_h264_dec_comm_if();
		break;
	case VIDEO_FMT_VP8:
		h_vdec->dec_if = get_vp8_dec_comm_if();
		break;
	default:
		mtk_vcodec_err("invalid format %d", fmt);
		goto err_out;
	}

	h_vdec->fmt = fmt;
	h_vdec->drv_init_flag = false;
	h_vdec->ctx = ctx;
	*handle = (unsigned long)h_vdec;
	return 0;

err_out:
	kfree(h_vdec);
	return -EINVAL;
}

int vdec_if_init(unsigned long handle, struct vdec_ringbuf *bs,
		 struct vdec_seq_info *seq)
{
	struct vdec_handle *h = ((struct vdec_handle *)handle);
	int err = 0;

	mtk_vcodec_debug(3, "->%s()", __func__);

	if (h->fmt != VIDEO_FMT_H264 &&
	    h->fmt != VIDEO_FMT_VP8) {
		mtk_vcodec_err("invalid format %d", h->fmt);
		return -EINVAL;
	}

	mtk_vdec_lock(h->ctx);
	mtk_vcodec_dec_pw_on();
	err = h->dec_if->init(h->ctx, bs, h->fmt, &h->drv_handle, seq);
	mtk_vcodec_dec_pw_off();
	mtk_vdec_unlock(h->ctx);

	if (err != 0)
		h->drv_init_flag = false;
	else
		h->drv_init_flag = true;

	return err;
}

int vdec_if_decode(unsigned long handle, struct vdec_ringbuf *bs,
		   struct vdec_fb *fb, unsigned int *dec_status)
{
	int ret = 0;
	struct vdec_handle *h = ((struct vdec_handle *)handle);

	mtk_vcodec_debug(3, "decode type -> %d",
			 ((struct vdec_handle *)handle)->fmt);

	if (bs) {
		if ((bs->base.va & 63) != 0 || (bs->base.pa & 63) != 0) {
			mtk_vcodec_err("in buf not 64 align, 0x%lx, 0x%lx",
				       bs->base.va, bs->base.pa);
			return -EINVAL;
		}

		if ((fb->base.va & 511) != 0 || (fb->base.pa & 511) != 0) {
			mtk_vcodec_err("out buf not 512 align, 0x%lx, 0x%lx",
				       fb->base.va, fb->base.pa);
			return -EINVAL;
		}
	}

	if (!h->ctx) {
		mtk_vcodec_err("h->ctx == 0 !");
		return -EINVAL;
	}
	mtk_vcodec_debug(3, "ctx_id=%d", h->ctx->idx);

	mtk_vdec_lock(h->ctx);
	mtk_vcodec_dec_pw_on();
	mtk_vcodec_debug(3, "enable dec irq");
	enable_irq(h->ctx->dev->dec_irq);
	ret = h->dec_if->decode(h->drv_handle, bs, fb, dec_status);
	mtk_vcodec_debug(3, "disable dec irq");
	disable_irq(h->ctx->dev->dec_irq);
	mtk_vcodec_dec_pw_off();
	mtk_vdec_unlock(h->ctx);

	mtk_vcodec_debug(3, "ret = %d", ret);

	return ret;
}

static void vdec_get_disp_frame_buffer(struct vdec_handle *h,
				       struct vdec_fb **fb)
{
	mtk_vcodec_debug_enter();
	*fb = h->dec_if->get_display_buffer(h->drv_handle);
}

static void vdec_get_free_frame_buffer(struct vdec_handle *h,
				       struct vdec_fb **fb)
{
	mtk_vcodec_debug_enter();
	*fb = h->dec_if->get_free_buffer(h->drv_handle);
}

int vdec_if_get_param(unsigned long handle, enum vdec_get_param_type type,
		      void *in, void *out)
{
	int ret = 0;
	struct vdec_handle *h = (struct vdec_handle *)handle;

	mtk_vcodec_debug(3, "h=0x%lx++ type=%d", handle, type);

	switch (type) {
	case GET_PARAM_DISP_FRAME_BUFFER:
		vdec_get_disp_frame_buffer(h, out);
		break;

	case GET_PARAM_FREE_FRAME_BUFFER:
		vdec_get_free_frame_buffer(h, out);
		break;

	default:
		ret = h->dec_if->get_param(h->drv_handle, type, in, out);
		break;
	}

	mtk_vcodec_debug(3, "ret = %d", ret);
	return ret;
}

int vdec_if_deinit(unsigned long handle)
{
	int ret = 0;
	struct vdec_handle *h = (struct vdec_handle *)handle;

	mtk_vcodec_debug_enter();

	if (h->drv_init_flag) {
		ret = h->dec_if->deinit(h->drv_handle);
		h->drv_init_flag = false;
	}

	return ret;
}

void vdec_if_release(unsigned long handle)
{
	mtk_vcodec_debug_enter();
	kfree((struct vdec_handle *)handle);
}
