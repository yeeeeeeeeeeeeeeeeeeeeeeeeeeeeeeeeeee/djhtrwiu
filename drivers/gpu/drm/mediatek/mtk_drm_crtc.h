/*
 * Copyright (c) 2015 MediaTek Inc.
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

#ifndef MTK_DRM_CRTC_H
#define MTK_DRM_CRTC_H

#include <drm/drm_crtc.h>
#include <drm/drm_sync_helper.h>
#include "mtk_drm_plane.h"

#define OVL_LAYER_NR	4

struct mtk_crtc_state {
	struct				drm_crtc_state base;
	struct drm_pending_vblank_event	*event;

	bool				pending_needs_vblank;

	bool				pending_config;
	unsigned int			pending_width;
	unsigned int			pending_height;
	unsigned int			pending_vrefresh;

	bool				pending_ovl_config[OVL_LAYER_NR];
	bool				pending_ovl_enable[OVL_LAYER_NR];
	unsigned int			pending_ovl_addr[OVL_LAYER_NR];
	unsigned int			pending_ovl_pitch[OVL_LAYER_NR];
	unsigned int			pending_ovl_format[OVL_LAYER_NR];
	int				pending_ovl_x[OVL_LAYER_NR];
	int				pending_ovl_y[OVL_LAYER_NR];
	unsigned int			pending_ovl_size[OVL_LAYER_NR];
	bool				pending_ovl_dirty[OVL_LAYER_NR];
};

static inline struct mtk_crtc_state *to_mtk_crtc_state(struct drm_crtc_state *s)
{
	return container_of(s, struct mtk_crtc_state, base);
}

int mtk_drm_crtc_enable_vblank(struct drm_device *drm, int pipe);
void mtk_drm_crtc_disable_vblank(struct drm_device *drm, int pipe);
void mtk_drm_crtc_check_flush(struct drm_crtc *crtc);
void mtk_drm_crtc_plane_config(struct drm_crtc *crtc, unsigned int idx,
			       bool enable, dma_addr_t addr);
void mtk_drm_crtc_commit(struct drm_crtc *crtc);

#endif /* MTK_DRM_CRTC_H */
