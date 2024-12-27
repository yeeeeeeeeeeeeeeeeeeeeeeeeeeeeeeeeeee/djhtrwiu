// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <drm/drm_fourcc.h>
#include <drm/drm_framebuffer.h>
#include <drm/drm_vblank.h>
#include <linux/clk.h>
#include <linux/component.h>
#include <linux/dma-mapping.h>
#include <linux/of_device.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/reset.h>
#include <linux/soc/mediatek/mtk-cmdq.h>
#include <linux/soc/mediatek/mtk-mmsys.h>

#include "mtk_crtc.h"
#include "mtk_ddp_comp.h"
#include <linux/of.h>
#include "mtk_drm_drv.h"
#include "mtk_disp_outproc.h"

#define DISP_REG_OVL_OUTPROC_INTEN				0x004
#define OVL_OUTPROC_FME_CPL_INTEN					BIT(1)
#define OVL_OUTPROC_START_INTEN						BIT(6)
#define DISP_REG_OVL_OUTPROC_INTSTA				0x008
#define DISP_REG_OVL_OUTPROC_DATAPATH_CON			0x010
#define DATAPATH_CON_OUTPUT_CLAMP					BIT(26)
#define DISP_REG_OVL_OUTPROC_TRIG				0x00c
#define OVL_OUTPROC_SW_TRIG						BIT(0)
#define OVL_OUTPROC_CRC_EN						BIT(8)
#define OVL_OUTPROC_CRC_CLR						BIT(9)
#define DISP_REG_OVL_OUTPROC_EN					0x020
#define OVL_OUTPROC_OVL_EN						BIT(0)
#define DISP_REG_OVL_OUTPROC_RST				0x024
#define OVL_OUTPROC_RST							BIT(0)
#define DISP_REG_OVL_OUTPROC_SHADOW_CTRL			0x028
#define OVL_OUTPROC_BYPASS_SHADOW					BIT(2)
#define DISP_REG_OVL_OUTPROC_ROI_SIZE				0x030
#define DISP_REG_OVL_OUTPROC_CRC				0x100
#define DISP_REG_OVL_OUTPROC_MODE				0x114
#define OVL_OUTPROC_OP_8BIT_MODE					BIT(4)
#define OVL_OUTPROC_HG_FOVL_CK_ON					BIT(8)
#define OVL_OUTPROC_HF_FOVL_CK_ON					BIT(10)

struct mtk_disp_outproc {
	void __iomem		*regs;
	struct clk		*clk;
	void			(*vblank_cb)(void *data);
	void			*vblank_cb_data;
	int			irq;
	struct cmdq_client_reg	cmdq_reg;
	struct mtk_crtc_crc crc;
};

static const u32 outproc_crc_ofs[] = {
	DISP_REG_OVL_OUTPROC_CRC,
};

size_t mtk_disp_outproc_crc_cnt(struct device *dev)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(dev);

	return priv->crc.cnt;
}

u32 *mtk_disp_outproc_crc_entry(struct device *dev)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(dev);

	return priv->crc.va;
}

u32 *mtk_disp_outproc_crc_valid(struct device *dev)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(dev);

	return priv->crc.valid_va;
}

void mtk_disp_outproc_crc_read(struct device *dev)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(dev);
	struct mtk_crtc_crc *crc = &priv->crc;

	if (!crc->cnt || !crc->ofs || !crc->va)
		return;

#if IS_REACHABLE(CONFIG_MTK_CMDQ)
	/* sync to see the most up-to-date copy of the DMA buffer */
	dma_sync_single_for_cpu(crc->cmdq_client->chan->mbox->dev,
				crc->pa, crc->cnt * sizeof(*crc->va),
				DMA_FROM_DEVICE);
	dma_sync_single_for_cpu(crc->cmdq_client->chan->mbox->dev,
				crc->valid_pa, crc->cnt * sizeof(*crc->valid_va),
				DMA_FROM_DEVICE);
#endif
}

void mtk_disp_outproc_crc_attach(struct device *dev, struct cmdq_client *cmdq_client)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(dev);
	struct mtk_crtc_crc *crc = &priv->crc;

	if (!crc->cnt)
		return;

	crc->va = kcalloc(crc->cnt, sizeof(*crc->va), GFP_KERNEL);
	if (!crc->va) {
		dev_err(dev, "%s: failed to allocate memory for crc\n", __func__);
		crc->cnt = 0;
		return;
	}

#if IS_REACHABLE(CONFIG_MTK_CMDQ)
	/* map the entry to get a dma address for cmdq to store the crc */
	crc->pa = dma_map_single(cmdq_client->chan->mbox->dev,
				 crc->va, crc->cnt * sizeof(*crc->va),
				 DMA_FROM_DEVICE);
	if (dma_mapping_error(cmdq_client->chan->mbox->dev, crc->pa)) {
		dev_err(cmdq_client->chan->mbox->dev,
			"%s: failed to map dma\n", __func__);
		return;
	}

	crc->valid_pa = dma_map_single(cmdq_client->chan->mbox->dev,
				 crc->valid_va, crc->cnt * sizeof(*crc->valid_va),
				 DMA_FROM_DEVICE);
	if (dma_mapping_error(cmdq_client->chan->mbox->dev, crc->valid_pa)) {
		dev_err(cmdq_client->chan->mbox->dev,
			"%s: failed to map dma\n", __func__);
		return;
	}

	if (cmdq_addr_need_offset(cmdq_client->chan, crc->pa))
		crc->gce_ofs = cmdq_get_offset_pa(cmdq_client->chan);

	crc->cmdq_client = cmdq_client;
#endif

	crc->attached = true;
}

void mtk_disp_outproc_crc_dettach(struct device *dev)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(dev);
	struct mtk_crtc_crc *crc = &priv->crc;

	if (!crc->cnt)
		return;

#if IS_REACHABLE(CONFIG_MTK_CMDQ)
	if (crc->pa) {
		dma_unmap_single(crc->cmdq_client->chan->mbox->dev,
				 crc->pa, crc->cnt * sizeof(*crc->va),
				 DMA_TO_DEVICE);
		crc->pa = 0;
	}
	if (crc->valid_pa) {
		dma_unmap_single(crc->cmdq_client->chan->mbox->dev,
				 crc->valid_pa, crc->cnt * sizeof(*crc->valid_va),
				 DMA_TO_DEVICE);
		crc->valid_pa = 0;
	}

	crc->cmdq_client = NULL;
#endif

	kfree(crc->va);
	crc->va = NULL;
	kfree(crc->valid_va);
	crc->valid_va = NULL;
	crc->cnt = 0;
	crc->attached = false;
}

void mtk_disp_outproc_crc_store(struct device *dev, struct cmdq_pkt *cmdq_pkt)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(dev);
	struct mtk_crtc_crc *crc = &priv->crc;
	int i;
	struct drm_crtc *crtc = priv->vblank_cb_data;
	u64 vblank = drm_crtc_vblank_count(crtc);

	if (crc->cmdq_event == 0) {
		dev_err(dev, "%s: no crc->cmdq_event\n", __func__);
		return;
	}
	pr_err("%s: get/reset CRC, vblank=%llu\n", __func__, vblank);
	cmdq_pkt_wfe(cmdq_pkt, crc->cmdq_event, true);

	for (i = 0; i < crc->cnt; i++) {
		dma_addr_t crc_pa = crc->pa + crc->gce_ofs + i * sizeof(*crc->va);
		dma_addr_t crc_valid_pa = crc->valid_pa + crc->gce_ofs + i * sizeof(*crc->valid_va);

		/* put crc to spr1 register */
		cmdq_pkt_assign(cmdq_pkt, CMDQ_THR_SPR_IDX0,
				CMDQ_ADDR_HIGH(priv->cmdq_reg.pa_base));
		cmdq_pkt_read_s(cmdq_pkt, CMDQ_THR_SPR_IDX0,
				CMDQ_ADDR_LOW(priv->cmdq_reg.offset + crc->ofs[i]),
				CMDQ_THR_SPR_IDX1);

		/* copy spr1 register to physical address of the crc */
		cmdq_pkt_assign(cmdq_pkt, CMDQ_THR_SPR_IDX0,
				CMDQ_ADDR_HIGH(crc_pa));
		cmdq_pkt_write_s(cmdq_pkt, CMDQ_THR_SPR_IDX0,
				 CMDQ_ADDR_LOW(crc_pa), CMDQ_THR_SPR_IDX1);

		cmdq_pkt_assign(cmdq_pkt, CMDQ_THR_SPR_IDX0,
				CMDQ_ADDR_HIGH(crc_valid_pa));
		cmdq_pkt_write_s_value(cmdq_pkt, CMDQ_THR_SPR_IDX0,
				 CMDQ_ADDR_LOW(crc_valid_pa), 0x1);
	}

	/* reset crc */
	mtk_ddp_write_mask(cmdq_pkt, GENMASK(31, 0), &priv->cmdq_reg, priv->regs,
			   crc->rst_ofs, crc->rst_msk);

	/* clear reset bit */
	mtk_ddp_write_mask(cmdq_pkt, 0, &priv->cmdq_reg, priv->regs,
			   crc->rst_ofs, crc->rst_msk);
}

void mtk_disp_outproc_crc_reset(struct device *dev, struct cmdq_pkt *cmdq_pkt)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(dev);
	struct mtk_crtc_crc *crc = &priv->crc;

	/* reset crc */
	mtk_ddp_write_mask(cmdq_pkt, GENMASK(31, 0), &priv->cmdq_reg, priv->regs,
			   crc->rst_ofs, crc->rst_msk);

	/* clear reset bit */
	mtk_ddp_write_mask(cmdq_pkt, 0, &priv->cmdq_reg, priv->regs,
			   crc->rst_ofs, crc->rst_msk);
}

void mtk_disp_outproc_register_vblank_cb(struct device *dev,
					 void (*vblank_cb)(void *),
					 void *vblank_cb_data)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(dev);

	priv->vblank_cb = vblank_cb;
	priv->vblank_cb_data = vblank_cb_data;
}

void mtk_disp_outproc_unregister_vblank_cb(struct device *dev)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(dev);

	priv->vblank_cb = NULL;
	priv->vblank_cb_data = NULL;
}

void mtk_disp_outproc_enable_vblank(struct device *dev)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(dev);

	writel(OVL_OUTPROC_FME_CPL_INTEN /*| OVL_OUTPROC_START_INTEN*/,
		priv->regs + DISP_REG_OVL_OUTPROC_INTEN);
	//writel(GENMASK(6, 0), priv->regs + DISP_REG_OVL_OUTPROC_INTEN);
}

void mtk_disp_outproc_disable_vblank(struct device *dev)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(dev);

	writel(0x0, priv->regs + DISP_REG_OVL_OUTPROC_INTEN);
}

static irqreturn_t mtk_disp_outproc_irq_handler(int irq, void *dev_id)
{
	struct mtk_disp_outproc *priv = dev_id;
	//struct mtk_crtc_crc *crc = &priv->crc;
	u32 val;

	val = readl(priv->regs + DISP_REG_OVL_OUTPROC_INTSTA);
	if (!val)
		return IRQ_NONE;

	writel(0x0, priv->regs + DISP_REG_OVL_OUTPROC_INTSTA);

	if (priv->vblank_cb && (val & OVL_OUTPROC_FME_CPL_INTEN))
		priv->vblank_cb(priv->vblank_cb_data);

	/*if (val & OVL_OUTPROC_START_INTEN) {
		// reset crc
		mtk_ddp_write_mask(NULL, crc->rst_msk, &priv->cmdq_reg, priv->regs,
				   crc->rst_ofs, crc->rst_msk);
		// clear reset bit
		mtk_ddp_write_mask(NULL, 0, &priv->cmdq_reg, priv->regs,
				   crc->rst_ofs, crc->rst_msk);
	}*/

	return IRQ_HANDLED;
}

void mtk_disp_outproc_config(struct device *dev, unsigned int w,
			     unsigned int h, unsigned int vrefresh,
			     unsigned int bpc, struct cmdq_pkt *cmdq_pkt)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(dev);
	unsigned int tmp;

	dev_dbg(dev, "%s-w:%d, h:%d\n", __func__, w, h);

	tmp = readl(priv->regs + DISP_REG_OVL_OUTPROC_SHADOW_CTRL);
	tmp = tmp | OVL_OUTPROC_BYPASS_SHADOW;
	writel(tmp, priv->regs + DISP_REG_OVL_OUTPROC_SHADOW_CTRL);

	mtk_ddp_write_mask(cmdq_pkt, h << 16 | w, &priv->cmdq_reg, priv->regs,
			   DISP_REG_OVL_OUTPROC_ROI_SIZE, ~0);
	mtk_ddp_write_mask(cmdq_pkt, DATAPATH_CON_OUTPUT_CLAMP, &priv->cmdq_reg, priv->regs,
			   DISP_REG_OVL_OUTPROC_DATAPATH_CON, DATAPATH_CON_OUTPUT_CLAMP);
}

void mtk_disp_outproc_start(struct device *dev)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(dev);
	unsigned int crc_mode_en  = OVL_OUTPROC_HG_FOVL_CK_ON |
				    OVL_OUTPROC_HF_FOVL_CK_ON |
				    OVL_OUTPROC_OP_8BIT_MODE;

	mtk_ddp_write_mask(NULL, OVL_OUTPROC_RST, &priv->cmdq_reg, priv->regs,
			   DISP_REG_OVL_OUTPROC_RST, OVL_OUTPROC_RST);
	mtk_ddp_write_mask(NULL, 0, &priv->cmdq_reg, priv->regs,
			   DISP_REG_OVL_OUTPROC_RST, OVL_OUTPROC_RST);
	mtk_ddp_write(NULL, 0, &priv->cmdq_reg, priv->regs,
		      DISP_REG_OVL_OUTPROC_INTSTA);
	mtk_ddp_write_mask(NULL, OVL_OUTPROC_OVL_EN, &priv->cmdq_reg, priv->regs,
			   DISP_REG_OVL_OUTPROC_EN, OVL_OUTPROC_OVL_EN);

	if (priv->crc.attached) {
		mtk_ddp_write_mask(NULL, crc_mode_en, &priv->cmdq_reg, priv->regs,
				   DISP_REG_OVL_OUTPROC_MODE, crc_mode_en);
		mtk_ddp_write(NULL, OVL_OUTPROC_CRC_EN, &priv->cmdq_reg, priv->regs,
			      DISP_REG_OVL_OUTPROC_TRIG);
	}
}

void mtk_disp_outproc_stop(struct device *dev)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(dev);
	unsigned int crc_mode_en  = OVL_OUTPROC_HG_FOVL_CK_ON |
				    OVL_OUTPROC_HF_FOVL_CK_ON |
				    OVL_OUTPROC_OP_8BIT_MODE;

	if (priv->crc.attached) {
		mtk_ddp_write(NULL, 0, &priv->cmdq_reg, priv->regs,
			      DISP_REG_OVL_OUTPROC_TRIG);
		mtk_ddp_write_mask(NULL, 0, &priv->cmdq_reg, priv->regs,
				   DISP_REG_OVL_OUTPROC_MODE, crc_mode_en);
	}

	mtk_ddp_write(NULL, 0, &priv->cmdq_reg, priv->regs,
		      DISP_REG_OVL_OUTPROC_INTEN);
	mtk_ddp_write_mask(NULL, 0, &priv->cmdq_reg, priv->regs,
			   DISP_REG_OVL_OUTPROC_EN, OVL_OUTPROC_OVL_EN);
}

int mtk_disp_outproc_clk_enable(struct device *dev)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(dev);

	return clk_prepare_enable(priv->clk);
}

void mtk_disp_outproc_clk_disable(struct device *dev)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(dev);

	clk_disable_unprepare(priv->clk);
}

static int mtk_disp_outproc_bind(struct device *dev, struct device *master,
				 void *data)
{
	return 0;
}

static void mtk_disp_outproc_unbind(struct device *dev, struct device *master, void *data)
{
}

static const struct component_ops mtk_disp_outproc_component_ops = {
	.bind	= mtk_disp_outproc_bind,
	.unbind = mtk_disp_outproc_unbind,
};

static int mtk_disp_outproc_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mtk_disp_outproc *priv;
	int ret = 0;

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->regs = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(priv->regs))
		return dev_err_probe(dev, PTR_ERR(priv->regs), "failed to ioremap outproc\n");

	priv->clk = devm_clk_get(dev, NULL);
	if (IS_ERR(priv->clk))
		return dev_err_probe(dev, PTR_ERR(priv->clk), "failed to get outproc clk\n");

	/* set crc source */
	priv->crc.ofs = outproc_crc_ofs;
	priv->crc.cnt = ARRAY_SIZE(outproc_crc_ofs);
	priv->crc.rst_ofs = DISP_REG_OVL_OUTPROC_TRIG;
	priv->crc.rst_msk = OVL_OUTPROC_CRC_CLR;

#if IS_REACHABLE(CONFIG_MTK_CMDQ)
	ret = cmdq_dev_get_client_reg(dev, &priv->cmdq_reg, 0);
	if (ret)
		dev_dbg(dev, "No mediatek,gce-client-reg\n");

	/* set crc source */
	priv->crc.cnt = ARRAY_SIZE(outproc_crc_ofs);
	if (priv->crc.cnt) {
		priv->crc.ofs = outproc_crc_ofs;
		priv->crc.rst_ofs = DISP_REG_OVL_OUTPROC_TRIG;
		priv->crc.rst_msk = OVL_OUTPROC_CRC_CLR;
		priv->crc.va = kcalloc(priv->crc.cnt, sizeof(*priv->crc.va), GFP_KERNEL);
		if (!priv->crc.va) {
			dev_err(dev, "failed to allocate memory for crc\n");
			priv->crc.cnt = 0;
		}
		priv->crc.valid_va = kcalloc(priv->crc.cnt, sizeof(*priv->crc.valid_va), GFP_KERNEL);
		if (!priv->crc.valid_va) {
			dev_err(dev, "failed to allocate memory for crc\n");
			priv->crc.cnt = 0;
		}
		if (of_property_read_u32_index(dev->of_node, "mediatek,gce-events", 0,
					       &priv->crc.cmdq_event))
			dev_warn(dev, "failed to get gce-events for crc\n");
	}
#endif

	if (of_property_read_u32_index(dev->of_node, "interrupts", 0, &ret)) {
		dev_dbg(dev, "interrupts not defined\n");
	} else {
		priv->irq = platform_get_irq(pdev, 0);
		if (priv->irq < 0)
			priv->irq = 0;

		if (priv->irq) {
			ret = devm_request_irq(dev, priv->irq, mtk_disp_outproc_irq_handler,
					       IRQF_TRIGGER_NONE, dev_name(dev), priv);
			if (ret < 0) {
				dev_err(dev, "Failed to request irq %d: %d\n", priv->irq, ret);
				return ret;
			}
		}
	}

	platform_set_drvdata(pdev, priv);

	ret = component_add(dev, &mtk_disp_outproc_component_ops);
	if (ret)
		return dev_err_probe(dev, ret, "Failed to add component\n");

	return ret;
}

static int mtk_disp_outproc_remove(struct platform_device *pdev)
{
	struct mtk_disp_outproc *priv = dev_get_drvdata(&pdev->dev);

	if (priv->crc.cnt)
		memset(&priv->crc, 0, sizeof(struct mtk_crtc_crc));
	component_del(&pdev->dev, &mtk_disp_outproc_component_ops);

	return 0;
}

static const struct of_device_id mtk_disp_outproc_driver_dt_match[] = {
	{ .compatible = "mediatek,mt8196-outproc"},
	{},
};

MODULE_DEVICE_TABLE(of, mtk_disp_outproc_driver_dt_match);

struct platform_driver mtk_disp_outproc_driver = {
	.probe		= mtk_disp_outproc_probe,
	.remove		= mtk_disp_outproc_remove,
	.driver		= {
		.name	= "mediatek-disp-outproc",
		.owner	= THIS_MODULE,
		.of_match_table = mtk_disp_outproc_driver_dt_match,
	},
};

MODULE_AUTHOR("Nancy Lin <nancy.lin@mediatek.com>");
MODULE_DESCRIPTION("MediaTek Output processing Driver");
MODULE_LICENSE("GPL");
