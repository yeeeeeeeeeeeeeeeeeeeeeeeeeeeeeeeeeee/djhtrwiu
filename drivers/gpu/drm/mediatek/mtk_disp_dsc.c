// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#include <linux/clk.h>
#include <linux/component.h>
#include <linux/of_device.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/soc/mediatek/mtk-cmdq.h>

#include "mtk_drm_crtc.h"
#include "mtk_drm_ddp_comp.h"
#include "mtk_drm_gem.h"
#include "mtk_disp_drv.h"
#ifdef CONFIG_MTK_DPTX_SUPPORT
#include "mtk_dp_api.h"
#endif

#define DISP_REG_DSC_CON			0x0000
#define DSC_EN						BIT(0)
#define DSC_DUAL_INOUT				BIT(2)
#define DSC_IN_SRC_SEL				BIT(3)
#define DSC_BYPASS					BIT(4)
#define DSC_RELAY					BIT(5)
#define DSC_EMPTY_FLAG_SEL			0xc000
#define DSC_UFOE_SEL				BIT(16)
#define DISP_REG_DSC_OBUF			0x0070

struct mtk_disp_dsc_data {
	bool support_shadow;
};

/**
 * struct mtk_disp_dsc - DISP_DSC driver structure
 * @clk - clk of dsc hardware
 * @regs - hardware register address of dsc
 * @ddp_comp - structure containing type enum and hardware resources
 * @cmdq_reg - structure containing cmdq hardware resource
 * @data - dsc driver data
 * @enable - enable dsc hardward
 */
struct mtk_disp_dsc {
	struct clk *clk;
	void __iomem *regs;
	struct mtk_ddp_comp	ddp_comp;
	struct cmdq_client_reg		cmdq_reg;
	const struct mtk_disp_dsc_data *data;
	int enable;
};

void mtk_dsc_start(struct device *dev)
{
	struct mtk_disp_dsc *dsc = dev_get_drvdata(dev);
	void __iomem *baddr = dsc->regs;
	int ret = 0;

	ret = pm_runtime_get_sync(dev);
	if (ret < 0)
		DRM_ERROR("Failed to enable power domain: %d\n", ret);

	if (dsc->enable) {
		int high = BIT(14);
		int obud_sw = BIT(31);
		int obud_size = 706; /* unit is 6 byte */

		/* DSC Empty flag always high */
		mtk_ddp_write_mask(NULL, high,
			&dsc->cmdq_reg, baddr,
			DISP_REG_DSC_CON, DSC_EMPTY_FLAG_SEL);

		/* DSC output buffer as FHD(plus) */
		mtk_ddp_write_mask(NULL, (obud_sw | obud_size),
			&dsc->cmdq_reg, baddr,
			DISP_REG_DSC_OBUF, ~0);
	}

	mtk_ddp_write_mask(NULL, DSC_EN,
		&dsc->cmdq_reg, baddr,
		DISP_REG_DSC_CON, DSC_EN);

	pr_debug("dsc_start:0x%x\n", readl(baddr + DISP_REG_DSC_CON));
}

void mtk_dsc_stop(struct device *dev)
{
	struct mtk_disp_dsc *dsc = dev_get_drvdata(dev);
	void __iomem *baddr = dsc->regs;
	int ret = 0;

	mtk_ddp_write_mask(NULL, 0x0, &dsc->cmdq_reg, baddr,
		DISP_REG_DSC_CON, DSC_EN);

	pr_debug("dsc_stop:0x%x\n", readl(baddr + DISP_REG_DSC_CON));

	ret = pm_runtime_put(dev);
	if (ret < 0)
		DRM_ERROR("Failed to disable power domain: %d\n", ret);
}

int mtk_dsc_clk_enable(struct device *dev)
{
	struct mtk_disp_dsc *dsc = dev_get_drvdata(dev);

	return clk_prepare_enable(dsc->clk);
}

void mtk_dsc_clk_disable(struct device *dev)
{
	struct mtk_disp_dsc *dsc = dev_get_drvdata(dev);

	clk_disable_unprepare(dsc->clk);
}

static struct mtk_panel_dsc_params *mtk_dsc_default_setting(void)
{
	static struct mtk_panel_dsc_params dsc_params = {
		.enable = 0, /* 0: bypass mode */
		.ver = 2,
		.slice_mode = 1,
		.rgb_swap = 0,
		.dsc_cfg = 0x12, /* flatness_det_thr, 8bit */
		.rct_on = 1, // default
		.bit_per_channel = 8,
		.dsc_line_buf_depth = 13, /* 9, 11: for 10bit */
		.bp_enable = 1, /* align vend */
		.bit_per_pixel = 128, /* 16 x bpp */
		.pic_height = 2160,
		.pic_width = 3840, /* for dp port 4k scenario */
		.slice_height = 8,
		.slice_width = 1920, /* frame_width/slice mode */
		.chunk_size = 1920,
		.xmit_delay = 512,
		.dec_delay = 1216,
		.scale_value = 32,
		.increment_interval = 286,
		.decrement_interval = 26,
		.line_bpg_offset = 12,
		.nfl_bpg_offset = 3511,
		.slice_bpg_offset = 916,
		.initial_offset = 6144,
		.final_offset = 4336,
		.flatness_minqp = 3,
		.flatness_maxqp = 12,
		.rc_model_size = 8192,
		.rc_edge_factor = 6,
		.rc_quant_incr_limit0 = 11,
		.rc_quant_incr_limit1 = 11,
		.rc_tgt_offset_hi = 3,
		.rc_tgt_offset_lo = 3,
	};
#ifdef CONFIG_MTK_DPTX_SUPPORT
	u8 dsc_cap[16];

	mtk_dp_get_dsc_capability(dsc_cap);
	dsc_params.bp_enable = dsc_cap[6];
	dsc_params.ver = dsc_cap[1];
	pr_debug("dsc_params.ver:%d\n", dsc_params.ver);
#endif

	return &dsc_params;
}

void mtk_dsc_config(struct device *dev, unsigned int w,
				unsigned int h, unsigned int vrefresh,
				unsigned int bpc, struct cmdq_pkt *handle)
{
	struct mtk_disp_dsc *dsc = dev_get_drvdata(dev);
	struct mtk_ddp_comp *comp = &dsc->ddp_comp;
	struct mtk_panel_dsc_params *dsc_params;

	dsc_params = mtk_dsc_default_setting();

	if (dsc_params->enable == 1) {
		/* dsc enable mode not support yet */
		pr_debug("comp_id:%d, w:%d, h:%d\n",
			comp->id, w, h);
		pr_debug("slice_mode:%d, slice(%d,%d), bpp:%d\n",
			dsc_params->slice_mode, dsc_params->slice_width,
			dsc_params->slice_height, dsc_params->bit_per_pixel);
	} else {
		/* dsc bypass mode */
		mtk_ddp_write_mask(handle, DSC_BYPASS,
			&dsc->cmdq_reg, dsc->regs,
			DISP_REG_DSC_CON, DSC_BYPASS);
		mtk_ddp_write_mask(handle, DSC_UFOE_SEL,
			&dsc->cmdq_reg, dsc->regs,
			DISP_REG_DSC_CON, DSC_UFOE_SEL);
		mtk_ddp_write_mask(handle, DSC_DUAL_INOUT,
			&dsc->cmdq_reg, dsc->regs,
			DISP_REG_DSC_CON, DSC_DUAL_INOUT);
		dsc->enable = false;
	}
}

static int mtk_disp_dsc_bind(struct device *dev, struct device *master,
				  void *data)
{
	return 0;
}

static void mtk_disp_dsc_unbind(struct device *dev, struct device *master,
				 void *data)
{
}

static const struct component_ops mtk_disp_dsc_component_ops = {
	.bind = mtk_disp_dsc_bind,
	.unbind = mtk_disp_dsc_unbind,
};

static int mtk_disp_dsc_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct resource *res;
	struct mtk_disp_dsc *priv;
	int irq;
	int ret;

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return irq;

	priv->clk = devm_clk_get(dev, NULL);
	if (IS_ERR(priv->clk)) {
		dev_err(dev, "failed to get dsc clk\n");
		return PTR_ERR(priv->clk);
	}

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	priv->regs = devm_ioremap_resource(dev, res);
	if (IS_ERR(priv->regs)) {
		dev_err(dev, "failed to ioremap dsc\n");
		return PTR_ERR(priv->regs);
	}

#if IS_REACHABLE(CONFIG_MTK_CMDQ)
	ret = cmdq_dev_get_client_reg(dev, &priv->cmdq_reg, 0);
	if (ret)
		dev_dbg(dev, "get mediatek,gce-client-reg fail!\n");
#endif

	priv->data = of_device_get_match_data(dev);
	platform_set_drvdata(pdev, priv);

	pm_runtime_enable(dev);

	ret = component_add(dev, &mtk_disp_dsc_component_ops);
	if (ret != 0) {
		dev_err(dev, "Failed to add component: %d\n", ret);
		pm_runtime_disable(dev);
	}

	return ret;
}

static int mtk_disp_dsc_remove(struct platform_device *pdev)
{
	component_del(&pdev->dev, &mtk_disp_dsc_component_ops);

	pm_runtime_disable(&pdev->dev);

	return 0;
}

static const struct mtk_disp_dsc_data mt8195_dsc_driver_data = {
	.support_shadow = false,
};

static const struct of_device_id mtk_disp_dsc_driver_dt_match[] = {
	{
		.compatible = "mediatek,mt8195-disp-dsc",
		.data = &mt8195_dsc_driver_data
	},
	{},
};

MODULE_DEVICE_TABLE(of, mtk_disp_dsc_driver_dt_match);

struct platform_driver mtk_disp_dsc_driver = {
	.probe = mtk_disp_dsc_probe,
	.remove = mtk_disp_dsc_remove,
	.driver = {
		.name = "mediatek-disp-dsc",
		.owner = THIS_MODULE,
		.of_match_table = mtk_disp_dsc_driver_dt_match,
	},
};
