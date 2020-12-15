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

#ifndef MTK_DRM_DEBUG_H
#define MTK_DRM_DEBUG_H

struct drm_device;
struct mtk_drm_private;

#ifdef CONFIG_DEBUG_FS
void mtk_drm_dbg_init(struct platform_device *pdev);
void mtk_drm_dbg_deinit(void);
void mtk_drm_dbg_create_node(void);
void mtk_drm_dbg_dump_path(u32 pipe);
#else
static inline void mtk_drm_dbg_init(struct platform_device *pdev) {}
static inline void mtk_drm_dbg_deinit(void) {}
#endif

extern u32 mtk_ovl_bg_clr_enable;

#define mtk_drm_dbg(fmt, ...)\
pr_info("[mtkdrm] %s:%d: " fmt, __func__, __LINE__,\
	##__VA_ARGS__)

#define mtk_drm_err(fmt, ...)\
pr_err("[mtkdrm] error %s:%d: " fmt, __func__, __LINE__,\
##__VA_ARGS__)


#endif /* MTK_DRM_DEBUGFS_H */
