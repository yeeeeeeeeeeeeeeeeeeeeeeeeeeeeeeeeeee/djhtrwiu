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

struct mtk_drm_dbg_buf_info {
	void			*cookie;
	void			*kvaddr;
	dma_addr_t		dma_addr;
	size_t			size;
};

extern u32 mtk_ovl_bg_clr_enable;

void mtk_drm_dbg_init(struct platform_device *pdev);
void mtk_drm_dbg_dump_path(u32 pipe);
void mtk_drm_dbg_record_buf_info(void *kvaddr, dma_addr_t dma_addr, size_t size);
void mtk_drm_dbg_remove_buf_info(void *kvaddr, dma_addr_t dma_addr);
void mtk_drm_dbg_dump_frame(dma_addr_t cur_addr);

#define mtk_drm_dbg(fmt, ...) pr_info("[mtkdrm] %s %d " fmt, __func__, __LINE__, ##__VA_ARGS__)

#define mtk_drm_err(fmt, ...) pr_err("[mtkdrm] %s %d error " fmt, __func__, __LINE__, ##__VA_ARGS__)

#endif /* MTK_DRM_DEBUGFS_H */
