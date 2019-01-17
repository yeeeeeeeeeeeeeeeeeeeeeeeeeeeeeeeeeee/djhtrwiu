#if 1
/*
 * Copyright (c) 2019 MediaTek Inc.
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

#ifndef _MTK_VCODEC_IPI_MSG_H_
#define _MTK_VCODEC_IPI_MSG_H_

#include <linux/platform_data/mtk_scp.h>
#include <linux/remoteproc.h>
#include "mtk_vpu.h"

typedef void (*mtk_vcodec_ipi_handler) (void *data,
	unsigned int len, void *priv);

void *mtk_vcodec_set_ipi_msg_handle(int flags);

int mtk_vcodec_load_firmware(struct platform_device *pdev, void *rproc,
	void *ipi_msg_handle);

unsigned int mtk_get_vdec_hw_capa(struct platform_device *pdev,
	void *ipi_msg_handle);

unsigned int mtk_get_venc_hw_capa(struct platform_device *pdev,
	void *ipi_msg_handle);

void *mtk_vcodec_mapping_dm_addr(struct platform_device *pdev,
	u32 mem_addr, void *ipi_msg_handle);

int mtk_vcodec_ipi_register(struct platform_device *pdev, int id,
	mtk_vcodec_ipi_handler handler, const char *name, void *priv,
	void *ipi_msg_handle);

int mtk_vcodec_ipi_send(struct platform_device *pdev,
	int id, void *buf, unsigned int len, unsigned int wait,
	void *ipi_msg_handle);

struct platform_device *mtk_vcodec_get_plat_dev(struct platform_device *pdev,
	void *ipi_msg_handle);

#endif /* _MTK_VCODEC_IPI_MSG_H_ */

#else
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

#ifndef _MTK_VCODEC_IPI_MSG_H_
#define _MTK_VCODEC_IPI_MSG_H_

#include <linux/platform_data/mtk_scp.h>
#include <linux/remoteproc.h>
#include "mtk_vpu.h"

typedef void (*mtk_vcodec_ipi_handler) (void *data,
	unsigned int len, void *priv);

int mtk_vcodec_load_firmware(struct platform_device *pdev,
	void *rproc, int flags);
unsigned int mtk_get_vdec_hw_capa(struct platform_device *pdev, int flags);
unsigned int mtk_get_venc_hw_capa(struct platform_device *pdev, int flags);
void *mtk_vcodec_mapping_dm_addr(struct platform_device *pdev,
	u32 dtcm_dmem_addr, int flags);
int mtk_vcodec_ipi_register(struct platform_device *pdev,
	int id, mtk_vcodec_ipi_handler handler,
	const char *name, int flags);
int mtk_vcodec_ipi_send(struct platform_device *pdev,
	int id, void *buf, unsigned int len,
	unsigned int wait, int flags);
struct platform_device *mtk_vcodec_get_plat_device(
	struct platform_device *pdev, int flags);

#endif /* _MTK_VCODEC_IPI_MSG_H_ */
#endif
