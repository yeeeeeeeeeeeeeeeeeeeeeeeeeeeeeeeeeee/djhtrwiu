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

static inline bool mtk_cam_feature_is_time_shared(int feature)
{
	return !!(feature & MTK_CAM_FEATURE_TIMESHARE_MASK);
}

static inline bool mtk_cam_feature_is_stagger_m2m(int feature)
{
	int is_hdr = feature & MTK_CAM_FEATURE_HDR_MASK;

	return !!((feature & MTK_CAM_FEATURE_OFFLINE_M2M_MASK) &&
		(is_hdr >= STAGGER_2_EXPOSURE_LE_SE &&
		is_hdr <= STAGGER_3_EXPOSURE_SE_NE_LE));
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

static inline bool mtk_cam_feature_is_stagger(int feature)
{
	int is_hdr = feature & MTK_CAM_FEATURE_HDR_MASK;

	if (feature & MTK_CAM_FEATURE_OFFLINE_M2M_MASK)
		return false;

	return !!(is_hdr && is_hdr >= STAGGER_2_EXPOSURE_LE_SE &&
		is_hdr <= STAGGER_3_EXPOSURE_SE_NE_LE);
}

static inline bool mtk_cam_feature_is_subsample(int feature)
{
	return !!(feature & MTK_CAM_FEATURE_SUBSAMPLE_MASK);
}

static inline bool mtk_cam_feature_is_2_exposure(int feature)
{
	u32 raw_feature = feature & 0x0000000F;

	return !!(raw_feature == STAGGER_2_EXPOSURE_LE_SE ||
		raw_feature == STAGGER_2_EXPOSURE_SE_LE ||
		mtk_cam_feature_is_mstream(feature));
}

static inline bool mtk_cam_feature_is_3_exposure(int feature)
{
	u32 raw_feature = feature & 0x0000000F;

	return !!(raw_feature == STAGGER_3_EXPOSURE_LE_NE_SE ||
		raw_feature == STAGGER_3_EXPOSURE_SE_NE_LE);
}

static inline bool mtk_cam_feature_change_is_mstream(int feature_change)
{
	return !!(feature_change & MSTREAM_EXPOSURE_CHANGE);
}

static inline bool mtk_cam_feature_is_switchable_hdr(int feature)
{
	return mtk_cam_feature_is_stagger(feature) || mtk_cam_feature_is_mstream(feature);
}

bool mtk_cam_is_time_shared(struct mtk_cam_ctx *ctx);
bool mtk_cam_is_m2m(struct mtk_cam_ctx *ctx);
bool mtk_cam_is_pure_m2m(struct mtk_cam_ctx *ctx);
bool mtk_cam_is_stagger(struct mtk_cam_ctx *ctx);
bool mtk_cam_is_stagger_m2m(struct mtk_cam_ctx *ctx);
bool mtk_cam_is_mstream(struct mtk_cam_ctx *ctx);
bool mtk_cam_is_mstream_m2m(struct mtk_cam_ctx *ctx);
bool mtk_cam_feature_is_mstream(int feature);
bool mtk_cam_feature_change_is_mstream(int feature_change);
bool mtk_cam_is_subsample(struct mtk_cam_ctx *ctx);
bool mtk_cam_is_2_exposure(struct mtk_cam_ctx *ctx);
bool mtk_cam_is_3_exposure(struct mtk_cam_ctx *ctx);
bool mtk_cam_is_with_w_channel(struct mtk_cam_ctx *ctx);
int mtk_cam_get_sensor_exposure_num(u32 raw_feature);
int mtk_cam_get_feature_switch(struct mtk_raw_pipeline *raw_pipe,
			       int prev);
#endif /*__MTK_CAM_FEATURE_H */
