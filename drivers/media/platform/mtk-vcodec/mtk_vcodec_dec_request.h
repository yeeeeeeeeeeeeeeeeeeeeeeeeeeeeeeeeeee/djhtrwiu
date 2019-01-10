/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Yunfei Dong <yunfei.dong@mediatek.com>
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

#ifndef _MTK_VCODEC_DEC_REQUEST_H_
#define _MTK_VCODEC_DEC_REQUEST_H_

#define VALID_CID_CONTROL(ctx, ctrl)					\
	do { \
		if (!ctx->ctrls[(ctrl)]) {					\
			mtk_v4l2_err("Invalid " #ctrl " control\n"); \
			ret = -EINVAL; \
		} \
	} while(0)

/**
 * enum mtk_vcodec_type - MTK video decoder codec type
 */
enum mtk_vdec_type {
	MTK_VDEC_H264,
	MTK_VDEC_VP9,
	MTK_VDEC_VP8,
	MTK_VDEC_MAX,
};

/**
 * struct mtk_slice_control  - CID control type
 * @id	: CID control id
 * @v4l2_ctrl_type	: CID control type
 * @name      : CID control name
 * @codec_type      : current codec type for CID control type
 */
struct mtk_slice_control {
	u32	id;
	enum v4l2_ctrl_type	type;
	const char	*name;
	enum mtk_vdec_type	codec_type;
};

/**
 * enum mtk_slice_control_id - MTK CID controls id
 */
enum mtk_slice_control_id {
	MTK_SLICE_CTRL_DEC_H264_SPS = 0,
	MTK_SLICE_CTRL_DEC_H264_PPS,
	MTK_SLICE_CTRL_DEC_H264_SCALING_MATRIX,
	MTK_SLICE_CTRL_DEC_H264_SLICE_PARAM,
	MTK_SLICE_CTRL_DEC_H264_DECODE_PARAM,
	MTK_MIN_BUFFERS_FOR_CAPTURE,
	MTK_SLICE_CTRL_MAX,
};

#endif /* _MTK_VCODEC_DEC_REQUEST_H_ */

