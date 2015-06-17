/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: Daniel Hsiao <daniel.hsiao@mediatek.com>
 *         Jungchang Tsao <jungchang.tsao@mediatek.com>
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

#include <linux/slab.h>

#include "venc_drv_if.h"
#include "venc_drv_base.h"
#include "venc_drv_vp8_if.h"

int venc_if_create(void *ctx, unsigned long *handle,
		   enum venc_video_fmt enc_fmt)
{
	struct venc_handle *h;

	pr_debug("%s() enc_fmt=%d\n", __func__, enc_fmt);

	h = kzalloc(sizeof(*h), GFP_KERNEL);
	if (!h)
		return -ENOMEM;

	h->enc_fmt = enc_fmt;

	switch (enc_fmt) {
	case VENC_DRV_VIDEO_FORMAT_VP8:
		h->enc_if = get_vp8_enc_comm_if();
		break;

	default:
		kfree(h);
		(*handle) = 0;
		pr_err("%s() enc_fmt=%d not support\n", __func__, enc_fmt);
		return -EINVAL;
	}

	h->ctx = ctx;
	*handle = (unsigned long)h;

	return 0;
}

int venc_if_init(unsigned long handle)
{
	struct venc_handle *h = (struct venc_handle *)handle;

	pr_debug("%s()\n", __func__);

	if (!h)
		return -EINVAL;

	return h->enc_if->init((unsigned long *)&h->drv_handle, h->ctx);
}

int venc_if_set_param(unsigned long handle,
		      enum venc_set_type type, void *in, void *out)
{
	struct venc_handle *h = (struct venc_handle *)handle;

	pr_debug("%s()\n", __func__);

	if (!h)
		return -EINVAL;

	return h->enc_if->set_param(h->drv_handle, type, in, out);
}

int venc_if_encode(unsigned long handle,
		   enum venc_start_opt opt, struct venc_frm_buf *frm_buf,
		   struct venc_bs_buf *bs_buf, struct venc_done_result *result)
{
	struct venc_handle *h = (struct venc_handle *)handle;

	pr_debug("%s()\n", __func__);

	if (!h)
		return -EINVAL;

	return h->enc_if->encode(h->drv_handle, opt, frm_buf, bs_buf, result);
}

int venc_if_deinit(unsigned long handle)
{
	struct venc_handle *h = (struct venc_handle *)handle;

	pr_debug("%s()\n", __func__);

	if (!h)
		return -EINVAL;

	return h->enc_if->deinit(h->drv_handle);
}

int venc_if_release(unsigned long handle)
{
	struct venc_handle *h = (struct venc_handle *)handle;

	pr_debug("%s()\n", __func__);

	kfree(h);

	return 0;
}
