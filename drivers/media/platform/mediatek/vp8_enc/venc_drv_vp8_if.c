/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: Daniel Hsiao <daniel.hsiao@mediatek.com>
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

#include "mtk_vcodec_drv.h"
#include "mtk_vcodec_util.h"
#include "venc_drv_vp8_if.h"
#include "venc_drv_vp8.h"
#include "venc_drv_vp8_vpu.h"

int vp8_enc_init(unsigned long *handle, void *ctx)
{
	struct venc_vp8_handle *h;

	h = kzalloc(sizeof(*h), GFP_KERNEL);
	if (!h)
		return -ENOMEM;

	h->ctx = ctx;
	h->dev = mtk_vcodec_get_plat_dev(ctx);
	h->hw_base = mtk_vcodec_get_reg_addr(h->ctx, VENC_LT_SYS);

	if (vp8_enc_vpu_init(h)) {
		VP8_ENC_LOGE(h, "vp8_enc_vpu_init failed\n");
		return -EINVAL;
	}

	(*handle) = (unsigned long)h;

	return 0;
}

int vp8_enc_encode(unsigned long handle,
		   enum venc_start_opt opt,
		   struct venc_frm_buf *frm_buf,
		   struct venc_bs_buf *bs_buf,
		   struct venc_done_result *result)
{
	int ret = 0;
	struct venc_vp8_handle *h = (struct venc_vp8_handle *)handle;

	VP8_ENC_LOGD(h, "->\n");

	switch (opt) {
	case VENC_DRV_START_OPT_ENCODE_FRAME:
		if (vp8_enc_encode_frame(h, frm_buf, bs_buf)) {
			VP8_ENC_LOGE(h, "vp8_enc_encode_frame failed\n");
			ret = -EINVAL;
			result->msg = VENC_DRV_MESSAGE_ERR;
		} else {
			result->msg = VENC_DRV_MESSAGE_OK;
		}
		result->bs_size = bs_buf->bs_size;
		result->is_key_frm = ((*((unsigned char *)bs_buf->bs_addr.va) &
				       0x01) == 0);
		break;

	default:
		VP8_ENC_LOGE(h, "opt not support:%d\n", opt);
		ret = -EINVAL;
		break;
	}

	VP8_ENC_LOGD(h, "<-\n");
	return ret;
}

int vp8_enc_set_param(unsigned long handle,
		      enum venc_set_type type, void *in, void *out)
{
	int ret = 0;
	struct venc_vp8_handle *h = (struct venc_vp8_handle *)handle;
	struct venc_enc_prm *enc_prm;

	VP8_ENC_LOGD(h, "->type=%d\n", type);

	switch (type) {
	case VENC_DRV_SET_TYPE_PARAM_ENC:
		enc_prm = in;
		if (vp8_enc_vpu_set_param(h,
					  VENC_DRV_SET_TYPE_PARAM_ENC,
					  enc_prm)) {
			VP8_ENC_LOGE(h, "set param failed\n");
			ret = -EINVAL;
			break;
		}
		if (h->work_buf_alloc == 0) {
			if (vp8_enc_alloc_work_buf(h)) {
				VP8_ENC_LOGE(h,
					     "vp8_enc_alloc_work_buf failed\n");
				ret = -ENOMEM;
			} else {
				h->work_buf_alloc = 1;
			}
		}
		break;

	case VENC_DRV_SET_TYPE_FORCE_INTRA:
		if (vp8_enc_vpu_set_param(h,
					  VENC_DRV_SET_TYPE_FORCE_INTRA, 0)) {
			VP8_ENC_LOGE(h, "force intra failed\n");
			ret = -EINVAL;
		} else {
			h->frm_cnt = 0;
		}
		break;

	case VENC_DRV_SET_TYPE_ADJUST_BITRATE:
		enc_prm = in;
		if (vp8_enc_vpu_set_param(h, VENC_DRV_SET_TYPE_ADJUST_BITRATE,
					  &enc_prm->bitrate)) {
			VP8_ENC_LOGE(h, "adjust bitrate failed\n");
			ret = -EINVAL;
		}
		break;

	case VENC_DRV_SET_TYPE_I_FRAME_INTERVAL:
		if (vp8_enc_vpu_set_param(h,
					  VENC_DRV_SET_TYPE_I_FRAME_INTERVAL,
					  in)) {
			VP8_ENC_LOGE(h, "set I frame interval failed\n");
			ret = -EINVAL;
		} else {
			h->frm_cnt = 0; /* reset counter */
		}
		break;

	case VENC_DRV_SET_TYPE_ADJUST_FRAMERATE:
		enc_prm = in;
		if (vp8_enc_vpu_set_param(h, VENC_DRV_SET_TYPE_ADJUST_FRAMERATE,
					  &enc_prm->frm_rate)) {
			VP8_ENC_LOGE(h, "adjust frame rate failed\n");
			ret = -EINVAL;
		}
		break;

	/*
	 * VENC_DRV_SET_TYPE_TS_MODE must be called before
	 * VENC_DRV_SET_TYPE_PARAM_ENC
	 */
	case VENC_DRV_SET_TYPE_TS_MODE:
		h->ts_mode = 1;
		VP8_ENC_LOGI(h, "set ts_mode\n");
		break;

	default:
		VP8_ENC_LOGE(h, "type not support:%d\n", type);
		ret = -EINVAL;
		break;
	}

	VP8_ENC_LOGD(h, "<-\n");
	return ret;
}

int vp8_enc_deinit(unsigned long handle)
{
	int ret = 0;
	struct venc_vp8_handle *h = (struct venc_vp8_handle *)handle;

	VP8_ENC_LOGD(h, "->\n");

	if (vp8_enc_vpu_deinit(h)) {
		VP8_ENC_LOGE(h, "vp8_enc_vpu_deinit failed\n");
		ret = -EINVAL;
	}

	if (h->work_buf_alloc) {
		if (vp8_enc_free_work_buf(h)) {
			VP8_ENC_LOGE(h, "vp8_enc_free_work_buf failed\n");
			ret = -ENOMEM;
		}
	}

	VP8_ENC_LOGD(h, "<-\n");
	kfree(h);

	return ret;
}

struct venc_common_if venc_vp8_if = {
	vp8_enc_init,
	vp8_enc_encode,
	vp8_enc_set_param,
	vp8_enc_deinit,
};

struct venc_common_if *get_vp8_enc_comm_if(void)
{
	return &venc_vp8_if;
}
