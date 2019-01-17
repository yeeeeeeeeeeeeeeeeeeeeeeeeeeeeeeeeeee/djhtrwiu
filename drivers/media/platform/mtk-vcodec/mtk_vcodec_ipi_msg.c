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

#include "mtk_vcodec_ipi_msg.h"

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

	vcodec_rproc = (struct rproc *)rproc;
	return rproc_boot(vcodec_rproc);
}

static int get_vpu_firmware(struct platform_device *pdev,	 void *rproc)
{
	return vpu_load_firmware(pdev);
}

static int set_vpu_ipi_send(struct platform_device *pdev, int id, void *buf,
		unsigned int len, unsigned int wait)
{
	return vpu_ipi_send(pdev, id, buf, len);
}

static int set_scp_ipi_send(struct platform_device *pdev, int id, void *buf,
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

static const struct mtk_vcodec_msg_comm mtk_vcodec_vpu_msg = {
	.load_firmware = get_vpu_firmware,
	.get_vdec_capa = vpu_get_vdec_hw_capa,
	.get_venc_capa = vpu_get_venc_hw_capa,
	.map_dm_addr = vpu_mapping_dm_addr,
	.ipi_register = set_vpu_ipi_register,
	.ipi_send = set_vpu_ipi_send,
	.get_plat_dev = vpu_get_plat_device,
};

static const struct mtk_vcodec_msg_comm mtk_vcodec_rproc_msg = {
	.load_firmware = get_rproc_firmware,
	.get_vdec_capa = scp_get_vdec_hw_capa,
	.get_venc_capa = scp_get_venc_hw_capa,
	.map_dm_addr = scp_mapping_dm_addr,
	.ipi_register = set_scp_ipi_register,
	.ipi_send = set_scp_ipi_send,
	.get_plat_dev = scp_get_plat_device,
};

void *mtk_vcodec_set_ipi_msg_handle(int flags)
{
	switch (flags) {
	case 1:
		return (void *)&mtk_vcodec_vpu_msg;
	case 2:
		return (void *)&mtk_vcodec_rproc_msg;
	default:
		printk("Not supported ipi msg handle\n");
		return NULL;
	}
}

int mtk_vcodec_load_firmware(struct platform_device *pdev, void *rproc,
	void *ipi_msg_handle)
{
	struct mtk_vcodec_msg_comm *handle =
		(struct mtk_vcodec_msg_comm *)ipi_msg_handle;

	return handle->load_firmware(pdev, rproc);
}

unsigned int mtk_get_vdec_hw_capa(struct platform_device *pdev,
	void *ipi_msg_handle)
{
	struct mtk_vcodec_msg_comm *handle =
		(struct mtk_vcodec_msg_comm *)ipi_msg_handle;

	return handle->get_vdec_capa(pdev);
}

unsigned int mtk_get_venc_hw_capa(struct platform_device *pdev,
	void *ipi_msg_handle)
{
	struct mtk_vcodec_msg_comm *handle =
		(struct mtk_vcodec_msg_comm *)ipi_msg_handle;

	return handle->get_venc_capa(pdev);
}

void *mtk_vcodec_mapping_dm_addr(struct platform_device *pdev,
	u32 mem_addr, void *ipi_msg_handle)
{
	struct mtk_vcodec_msg_comm *handle =
		(struct mtk_vcodec_msg_comm *)ipi_msg_handle;

	return handle->map_dm_addr(pdev, mem_addr);
}

int mtk_vcodec_ipi_register(struct platform_device *pdev, int id,
	mtk_vcodec_ipi_handler handler, const char *name, void *priv,
	void *ipi_msg_handle)
{
	struct mtk_vcodec_msg_comm *handle =
		(struct mtk_vcodec_msg_comm *)ipi_msg_handle;

	return handle->ipi_register(pdev, id, handler, name, priv);
}

int mtk_vcodec_ipi_send(struct platform_device *pdev,
	int id, void *buf,	unsigned int len, unsigned int wait,
	void *ipi_msg_handle)
{
	struct mtk_vcodec_msg_comm *handle =
		(struct mtk_vcodec_msg_comm *)ipi_msg_handle;

	return handle->ipi_send(pdev, id, buf, len, wait);
}

struct platform_device *mtk_vcodec_get_plat_dev(struct platform_device *pdev,
	void *ipi_msg_handle)
{
	struct mtk_vcodec_msg_comm *handle =
		(struct mtk_vcodec_msg_comm *)ipi_msg_handle;

	return handle->get_plat_dev(pdev);
}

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

#include <linux/platform_data/mtk_scp.h>
#include <linux/remoteproc.h>

#include "mtk_vcodec_ipi_msg.h"
#include "mtk_vpu.h"


int mtk_vcodec_load_firmware(struct platform_device *pdev,
	void *rproc, int flags)
{
	int ret = 0;
	struct rproc *vcodec_rproc;

	if (flags)
		ret = vpu_load_firmware(pdev);
	else {
		vcodec_rproc = (struct rproc *)rproc;
		ret = rproc_boot(vcodec_rproc);
	}

	return ret;
}

unsigned int mtk_get_vdec_hw_capa(struct platform_device *pdev, int flags)
{
	unsigned int dec_capability = 0;

	if (flags)
		dec_capability = vpu_get_vdec_hw_capa(pdev);
	else
		dec_capability = scp_get_vdec_hw_capa(pdev);

	return dec_capability;
}

unsigned int mtk_get_venc_hw_capa(struct platform_device *pdev, int flags)
{
	unsigned int enc_capability = 0;

	if (flags)
		enc_capability = vpu_get_venc_hw_capa(pdev);
	else
		enc_capability = scp_get_venc_hw_capa(pdev);

	return enc_capability;
}

void *mtk_vcodec_mapping_dm_addr(struct platform_device *pdev,
	u32 dtcm_dmem_addr, int flags)
{
	if (flags)
		return vpu_mapping_dm_addr(pdev, dtcm_dmem_addr);
	else
		return scp_mapping_dm_addr(pdev, dtcm_dmem_addr);
}

int mtk_vcodec_ipi_register(struct platform_device *pdev,
	int id, mtk_vcodec_ipi_handler handler,
	const char *name, int flags)
{
	int err = 0;

	if (flags)
		err = vpu_ipi_register(pdev, id, handler, name, NULL);
	else
		err = scp_ipi_register(pdev, id, handler, name, NULL);

	return err;
}

int mtk_vcodec_ipi_send(struct platform_device *pdev,
	int id, void *buf,	unsigned int len,
	unsigned int wait, int flags)
{
	int err = 0;

	if (flags)
		err = vpu_ipi_send(pdev, id, buf, len);
	else
		err = scp_ipi_send(pdev, id, buf, len, wait);

	return err;
}

struct platform_device *mtk_vcodec_get_plat_device(
	struct platform_device *pdev, int flags)
{
	if (flags)
		return vpu_get_plat_device(pdev);
	else
		return scp_get_plat_device(pdev);
}
#endif
