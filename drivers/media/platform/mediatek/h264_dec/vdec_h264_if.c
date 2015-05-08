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

#include <linux/slab.h>

#include "vdec_drv_base.h"
#include "vdec_h264_if.h"
#include "vdec_h264_decode.h"

#define H264_DRV_IF_MAGIC_CODE		0xabba4321

static int vdec_if_h264_init(struct mtk_vcodec_ctx *ctx,
			     struct vdec_ringbuf *bs, enum vdec_video_fmt fmt,
			     unsigned long *h_vdec, struct vdec_seq_info *seq)
{
	struct vdec_h264 *h = NULL;
	int err = 0;

	pr_debug("->%s()\n", __func__);

	h = kzalloc(sizeof(*h), GFP_KERNEL);
	if (!h)
		return -ENOMEM;

	h->magic = H264_DRV_IF_MAGIC_CODE;
	h->ctx = ctx;

	memset(seq, 0, sizeof(struct vdec_seq_info));

	err = vdec_h264_open(h, (unsigned char *)bs->base.va, bs->base.size,
			     (unsigned int)bs->base.pa, &h->h_inst, seq);
	if (err != 0) {
		pr_err("%s: fail to open vdec_h264 = %d!\n", __func__, err);
		goto error;
	}

	*h_vdec = (unsigned long)h;

	return 0;
error:
	kfree(h);
	return err;
}

static int vdec_if_h264_deinit(unsigned long h_vdec)
{
	struct vdec_h264 *h = (struct vdec_h264 *)h_vdec;

	if (H264_DRV_IF_MAGIC_CODE != h->magic) {
		pr_err("%s: invalid magic code !\n", __func__);
		return -EINVAL;
	}

	vdec_h264_destroy(h->h_inst);
	kfree(h);

	return 0;
}

static int vdec_if_h264_decode(unsigned long h_vdec, struct vdec_ringbuf *bs,
			       struct vdec_fb *fb, enum vdec_status *status)
{
	struct vdec_h264 *h = (struct vdec_h264 *)h_vdec;
	int err;

	if (H264_DRV_IF_MAGIC_CODE != h->magic) {
		pr_err("invalid magic code !\n");
		return -EINVAL;
	}

	*status = 0;

	/* bs == NULL means EOS, flush all frame buffers */
	if (NULL == bs) {
		pr_debug("%s(): flush all\n", __func__);
		return vdec_h264_decode(h->h_inst, NULL, 0, bs, fb);
	}

	err = vdec_h264_decode(h->h_inst, (unsigned char *)bs->base.va,
			       bs->base.size, bs, fb);
	if (err != 0)
		pr_err("vdec_h264_decode err=%d\n", err);

	return err;
}

static struct vdec_fb *vdec_if_h264_get_display_buffer(unsigned long h_vdec)
{
	struct vdec_h264 *h = (struct vdec_h264 *)h_vdec;
	struct vdec_fb *fb;

	pr_debug("%s()+\n", __func__);

	if (H264_DRV_IF_MAGIC_CODE != h->magic) {
		pr_err("invalid magic code !\n");
		return NULL;
	}

	vdec_h264_get_disp_fb(h->h_inst, &fb);
	return fb;
}

static struct vdec_fb *vdec_if_h264_get_free_buffer(unsigned long h_vdec)
{
	struct vdec_h264 *h = (struct vdec_h264 *)h_vdec;
	struct vdec_fb *fb = NULL;

	pr_debug("%s()+\n", __func__);

	if (H264_DRV_IF_MAGIC_CODE != h->magic) {
		pr_err("%s(): invalid magic code !\n", __func__);
		return NULL;
	}

	vdec_h264_get_free_fb(h->h_inst, &fb);
	return fb;
}

static int vdec_if_h264_get_param(unsigned long h_vdec,
				  enum vdec_get_param_type type, void *in,
				  void *out)
{
	struct vdec_h264 *h = (struct vdec_h264 *)h_vdec;

	if (H264_DRV_IF_MAGIC_CODE != h->magic) {
		pr_err("%s: invalid magic code !\n", __func__);
		return -EINVAL;
	}

	return vdec_h264_get_param(h->h_inst, type, in, out);
}

struct vdec_common_if vdec_h264_if = {
	vdec_if_h264_init,
	vdec_if_h264_decode,
	vdec_if_h264_get_param,
	vdec_if_h264_deinit,
	vdec_if_h264_get_display_buffer,
	vdec_if_h264_get_free_buffer,
};

struct vdec_common_if *get_h264_dec_comm_if(void)
{
	return &vdec_h264_if;
}
