/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2022 MediaTek Inc.
 */

#ifndef __MTK_CAM_FEATURE_H
#define __MTK_CAM_FEATURE_H

#include "mtk_cam.h"
#include "mtk_cam-raw.h"

static inline bool mtk_cam_feature_is_mstream_m2m(int feature)
{
	if (!(feature & MTK_CAM_FEATURE_OFFLINE_M2M_MASK))
		return false;

	return !!((feature & MTK_CAM_FEATURE_HDR_MASK) == MSTREAM_NE_SE ||
		  (feature & MTK_CAM_FEATURE_HDR_MASK) == MSTREAM_SE_NE);
}

static inline bool mtk_cam_feature_is_mstream(int feature)
{
	if (feature & MTK_CAM_FEATURE_OFFLINE_M2M_MASK)
		return false;

	return !!((feature & MTK_CAM_FEATURE_HDR_MASK) == MSTREAM_NE_SE ||
		  (feature & MTK_CAM_FEATURE_HDR_MASK) == MSTREAM_SE_NE);
}

static inline bool mtk_cam_feature_is_m2m(int feature)
{
	return !!(feature & MTK_CAM_FEATURE_OFFLINE_M2M_MASK) ||
			!!(feature & MTK_CAM_FEATURE_PURE_OFFLINE_M2M_MASK);
}

static inline bool mtk_cam_feature_is_pure_m2m(int feature)
{
	return !!(feature & MTK_CAM_FEATURE_PURE_OFFLINE_M2M_MASK);
}

static inline bool mtk_cam_feature_is_subsample(int feature)
{
	return !!(feature & MTK_CAM_FEATURE_SUBSAMPLE_MASK);
}

static inline bool mtk_cam_feature_is_2_exposure(int feature)
{
	return mtk_cam_feature_is_mstream(feature);
}

static inline bool mtk_cam_feature_change_is_mstream(int feature_change)
{
	return !!(feature_change & MSTREAM_EXPOSURE_CHANGE);
}

static inline bool mtk_cam_feature_is_switchable_hdr(int feature)
{
	return mtk_cam_feature_is_mstream(feature);
}

bool mtk_cam_is_m2m(struct mtk_cam_ctx *ctx);
bool mtk_cam_is_pure_m2m(struct mtk_cam_ctx *ctx);
bool mtk_cam_is_mstream(struct mtk_cam_ctx *ctx);
bool mtk_cam_is_mstream_m2m(struct mtk_cam_ctx *ctx);
bool mtk_cam_feature_is_mstream(int feature);
bool mtk_cam_feature_change_is_mstream(int feature_change);
bool mtk_cam_is_subsample(struct mtk_cam_ctx *ctx);
bool mtk_cam_is_2_exposure(struct mtk_cam_ctx *ctx);
bool mtk_cam_is_3_exposure(struct mtk_cam_ctx *ctx);
int mtk_cam_get_feature_switch(struct mtk_raw_pipeline *raw_pipe,
			       int prev);
#endif /*__MTK_CAM_FEATURE_H */
