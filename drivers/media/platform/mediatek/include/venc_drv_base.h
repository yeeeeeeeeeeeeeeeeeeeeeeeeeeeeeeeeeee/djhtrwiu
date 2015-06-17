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

#ifndef _VENC_DRV_BASE_
#define _VENC_DRV_BASE_

#include <linux/time.h>
#include "venc_drv_if.h"
#include "mtk_vcodec_util.h"

struct venc_common_if {
	int (*init)(unsigned long *handle, void *ctx);
	int (*encode)(unsigned long handle, enum venc_start_opt opt,
		      struct venc_frm_buf *frm_buf,
		      struct venc_bs_buf *bs_buf,
		      struct venc_done_result *result);
	int (*set_param)(unsigned long handle, enum venc_set_type type,
			 void *in, void *out);
	int (*deinit)(unsigned long handle);
};

struct venc_handle {
	enum venc_video_fmt enc_fmt;
	struct venc_common_if *enc_if;
	unsigned long drv_handle;
	void *ctx;
};

#endif
