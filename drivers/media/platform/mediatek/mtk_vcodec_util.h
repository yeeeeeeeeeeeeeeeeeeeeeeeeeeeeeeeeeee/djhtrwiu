/*
* Copyright (c) 2015 MediaTek Inc.
* Author: PC Chen <pc.chen@mediatek.com>
*         Tiffany Lin <tiffany.lin@mediatek.com>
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

#ifndef _MEDIA_PLATFORM_MEDIATEK_MTK_VCODEC_UTIL_H_
#define _MEDIA_PLATFORM_MEDIATEK_MTK_VCODEC_UTIL_H_

#include <linux/types.h>
#include <linux/dma-direction.h>

struct mtk_vcodec_mem {
	void *va;
	dma_addr_t pa;
	size_t size;
};

extern int mtk_vdec_dbg_level;
extern int mtk_venc_dbg_level;

#define mtk_vcodec_debug(level, fmt, args...)\
	do {\
		if (mtk_vdec_dbg_level >= level)\
			pr_info("[MTK_VCODEC] level=%d %s,%d: " fmt "\n",\
				level, __func__, __LINE__,\
				##args);\
	} while (0)

#define mtk_vcodec_err(fmt, args...)\
	pr_err("[MTK_VCODEC][ERROR] %s:%d: " fmt "\n", __func__, __LINE__,\
		##args)

#define mtk_vcodec_debug_enter()	mtk_vcodec_debug(5, "+\n")
#define mtk_vcodec_debug_leave()	mtk_vcodec_debug(5, "-\n")

void __iomem *mtk_vcodec_get_reg_addr(void *data, unsigned int reg_idx);
int mtk_vcodec_mem_alloc(void *data, struct mtk_vcodec_mem *mem);
void mtk_vcodec_mem_free(void *data, struct mtk_vcodec_mem *mem);
int mtk_vcodec_get_ctx_id(void *data);
struct platform_device *mtk_vcodec_get_plat_dev(void *data);
void mtk_vcodec_fmt2str(u32 fmt, char *str);
#endif /* _MEDIA_PLATFORM_MEDIATEK_MTK_VCODEC_UTIL_H_ */
