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

#include "mtk_vcodec_ipi_msg.h"

static const struct mtk_vcodec_msg_comm *cur_msg_handle;

struct mtk_vcodec_msg_comm {
	int (*load_firmware)(struct platform_device *pdev, void *rproc);
	unsigned int (*get_vdec_capa)(struct platform_device *pdev);
	unsigned int (*get_venc_capa)(struct platform_device *pdev);
	void * (*map_dm_addr)(struct platform_device *pdev, u32 dtcm_dmem_addr);
	int (*ipi_register)(struct platform_device *pdev, int id,
		mtk_vcodec_ipi_handler handler, const char *name, void *priv);
	int (*ipi_send)(struct platform_device *pdev, int id, void *buf,
		unsigned int len, unsigned int wait);
	struct platform_device * (*get_plat_dev)(struct platform_device *pdev);
};

static int get_rproc_firmware(struct platform_device *pdev, void *rproc)
{
	struct rproc *vcodec_rproc;
	int ret = 0;

	vcodec_rproc = (struct rproc *)rproc;
	ret = rproc_boot(vcodec_rproc);

	return ret;
}

static int get_vpu_firmware(struct platform_device *pdev,	 void *rproc)
{
	int ret = 0;
	
	ret = vpu_load_firmware(pdev);

	return ret;
} 

static int set_vpu_ipi_send(struct platform_device *pdev,int id, void *buf,
		unsigned int len, unsigned int wait)
{
	return vpu_ipi_send(pdev, id, buf, len);
}

static int set_scp_ipi_send(struct platform_device *pdev,int id, void *buf,
		unsigned int len, unsigned int wait)
{
	return scp_ipi_send(pdev, id, buf, len, wait);
}

static int set_vpu_ipi_register(struct platform_device *pdev, int id,
		mtk_vcodec_ipi_handler handler, const char *name, void *priv)
{
	return vpu_ipi_register(pdev, id, handler, name, priv);
}

static int set_scp_ipi_register(struct platform_device *pdev, int id,
		mtk_vcodec_ipi_handler handler, const char *name, void *priv)
{
	return scp_ipi_register(pdev, id, handler, name, priv);
}

const static struct mtk_vcodec_msg_comm mtk_vcodec_vpu_msg = {
	.load_firmware = get_vpu_firmware,
	.get_vdec_capa = vpu_get_vdec_hw_capa,
	.get_venc_capa = vpu_get_venc_hw_capa,
	.map_dm_addr = vpu_mapping_dm_addr,
	.ipi_register = set_vpu_ipi_register,
	.ipi_send = set_vpu_ipi_send,
	.get_plat_dev = vpu_get_plat_device,
};

const static struct mtk_vcodec_msg_comm mtk_vcodec_rproc_msg = {
	.load_firmware = get_rproc_firmware,
	.get_vdec_capa = scp_get_vdec_hw_capa,
	.get_venc_capa = scp_get_venc_hw_capa,
	.map_dm_addr = scp_mapping_dm_addr,
	.ipi_register = set_scp_ipi_register,
	.ipi_send = set_scp_ipi_send,
	.get_plat_dev = scp_get_plat_device,
};

void mtk_vcodec_set_ipi_msg_handle(int flags)
{
	if (flags)
		cur_msg_handle = &mtk_vcodec_vpu_msg;
	else
		cur_msg_handle = &mtk_vcodec_rproc_msg;
}

int mtk_vcodec_load_firmware(struct platform_device *pdev, void *rproc)
{
	return cur_msg_handle->load_firmware(pdev, rproc);
}

unsigned int mtk_get_vdec_hw_capa(struct platform_device *pdev)
{
	return cur_msg_handle->get_vdec_capa(pdev);
}

unsigned int mtk_get_venc_hw_capa(struct platform_device *pdev)
{
	return cur_msg_handle->get_venc_capa(pdev);
}

void *mtk_vcodec_mapping_dm_addr(struct platform_device *pdev,
	u32 mem_addr)
{
	return cur_msg_handle->map_dm_addr(pdev, mem_addr);
}

int mtk_vcodec_ipi_register(struct platform_device *pdev,int id,
	mtk_vcodec_ipi_handler handler, const char *name, void *priv)
{
	return cur_msg_handle->ipi_register(pdev, id, handler, name, priv);
}

int mtk_vcodec_ipi_send(struct platform_device *pdev,
	int id, void *buf,	unsigned int len, unsigned int wait)
{
	return cur_msg_handle->ipi_send(pdev, id, buf, len, wait);
}

struct platform_device *mtk_vcodec_get_plat_dev(struct platform_device *pdev)
{
	return cur_msg_handle->get_plat_dev(pdev);
}

