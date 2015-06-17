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

#ifndef VENC_DRV_VP8_VPU_H_
#define VENC_DRV_VP8_VPU_H_

int vp8_enc_vpu_init(struct venc_vp8_handle *hndl);
int vp8_enc_vpu_set_param(struct venc_vp8_handle *hndl, unsigned int id,
			  void *param);
int vp8_enc_vpu_encode(struct venc_vp8_handle *hndl,
		       struct venc_frm_buf *frm_buf,
		       struct venc_bs_buf *bs_buf);
int vp8_enc_vpu_deinit(struct venc_vp8_handle *hndl);

#endif
