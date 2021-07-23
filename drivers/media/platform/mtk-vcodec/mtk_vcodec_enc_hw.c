// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/pm_runtime.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/of_platform.h>
#include <linux/module.h>

#include "mtk_vcodec_enc_hw.h"
#include "mtk_vcodec_enc_pm.h"
#include "mtk_vcodec_enc.h"
#define VENC_PIC_BITSTREAM_BYTE_CNT 0x0098
#define VENC_PIC_FRM_TYPE	0x0010
#define VENC_PIC_KEY_FRM	0x2

static void mtk_venc_timeout_worker(struct work_struct *work)
{
	struct mtk_venc_comp_dev *dev = container_of(work,
						     struct mtk_venc_comp_dev,
						     enc_timeout_worker.work);

	struct mtk_vcodec_ctx *ctx;
	unsigned long flags;

	spin_lock_irqsave(&dev->master_dev->irqlock, flags);
	ctx = dev->curr_ctx;

	dev_err(&dev->plat_dev->dev, "core: %d timeout\n", dev->core_id);

	mtk_venc_buf_done(ctx, dev->core_id, 0, 1, 0);

	mtk_vcodec_enc_clock_off(dev->master_dev, dev->core_id);
	dev->curr_ctx = NULL;
	spin_unlock_irqrestore(&dev->master_dev->irqlock, flags);

	mtk_venc_unlock(ctx, dev->core_id);
}
/* Wake up core context wait_queue */
static void mtk_venc_comp_wake_up_ctx(struct mtk_vcodec_ctx *ctx,
				      unsigned int hw_id)
{
	ctx->int_cond = 1;
	wake_up_interruptible(&ctx->queue);
}

static void clean_irq_status(unsigned int irq_status, void __iomem *addr)
{
	if (irq_status & MTK_VENC_IRQ_STATUS_PAUSE)
		writel(MTK_VENC_IRQ_STATUS_PAUSE, addr);

	if (irq_status & MTK_VENC_IRQ_STATUS_SWITCH)
		writel(MTK_VENC_IRQ_STATUS_SWITCH, addr);

	if (irq_status & MTK_VENC_IRQ_STATUS_DRAM)
		writel(MTK_VENC_IRQ_STATUS_DRAM, addr);

	if (irq_status & MTK_VENC_IRQ_STATUS_SPS)
		writel(MTK_VENC_IRQ_STATUS_SPS, addr);

	if (irq_status & MTK_VENC_IRQ_STATUS_PPS)
		writel(MTK_VENC_IRQ_STATUS_PPS, addr);

	if (irq_status & MTK_VENC_IRQ_STATUS_FRM)
		writel(MTK_VENC_IRQ_STATUS_FRM, addr);
}

static irqreturn_t mtk_enc_comp_irq_handler(int irq, void *priv)
{
	struct mtk_venc_comp_dev *dev = priv;
	struct mtk_vcodec_ctx *ctx;
	unsigned long flags;
	void __iomem *addr;
	unsigned int bs_size;
	unsigned int frm_type;
	bool is_key_frame = 0;

	spin_lock_irqsave(&dev->master_dev->irqlock, flags);
	ctx = dev->curr_ctx;
	spin_unlock_irqrestore(&dev->master_dev->irqlock, flags);
	if(!ctx)
		return IRQ_HANDLED;

	addr = dev->reg_base + MTK_VENC_IRQ_ACK_OFFSET;
	ctx->irq_status = readl(dev->reg_base + MTK_VENC_IRQ_STATUS_OFFSET);
	bs_size = readl(dev->reg_base + VENC_PIC_BITSTREAM_BYTE_CNT);
	frm_type = readl(dev->reg_base + VENC_PIC_FRM_TYPE);
	clean_irq_status(ctx->irq_status, addr);
	if (ctx->irq_status & MTK_VENC_IRQ_STATUS_FRM) {
		cancel_delayed_work(&dev->enc_timeout_worker);
		if (ctx->hdr_size != 0) {
			bs_size += ctx->hdr_size;
			ctx->hdr_size = 0;
		}
		if (frm_type & VENC_PIC_KEY_FRM)
			is_key_frame = 1;

		mtk_venc_buf_done(ctx, dev->core_id, bs_size, 0, is_key_frame);
		mtk_vcodec_enc_clock_off(dev->master_dev, dev->core_id);

		spin_lock_irqsave(&dev->master_dev->irqlock, flags);
		dev->curr_ctx = NULL;
		spin_unlock_irqrestore(&dev->master_dev->irqlock, flags);

		mtk_venc_unlock(ctx, dev->core_id);
	} else {
		mtk_venc_comp_wake_up_ctx(ctx, dev->core_id);
	}

	return IRQ_HANDLED;
}

static int mtk_venc_comp_bind(struct device *dev,
			      struct device *master, void *data)
{
	struct mtk_venc_comp_dev *comp_dev = dev_get_drvdata(dev);
	struct mtk_vcodec_dev *master_dev = data;
	int i;

	for (i = 0; i < MTK_VENC_HW_MAX; i++) {
		if (dev->of_node != master_dev->enc_comp_node[i])
			continue;

		/*add component device by order*/
		if (comp_dev->core_id == MTK_VENC_CORE0)
			master_dev->enc_comp_dev[MTK_VENC_CORE0] = comp_dev;
		else if (comp_dev->core_id == MTK_VENC_CORE1)
			master_dev->enc_comp_dev[MTK_VENC_CORE1] = comp_dev;
		else
			return -EINVAL;

		comp_dev->master_dev = master_dev;
		break;
	}

	if (i == MTK_VENC_HW_MAX) {
		dev_err(dev, "Failed to get component node\n");
		return -EINVAL;
	}

	return 0;
}

static void mtk_venc_comp_unbind(struct device *dev,
				 struct device *master, void *data)
{
}

static const struct component_ops mtk_venc_component_ops = {
	.bind = mtk_venc_comp_bind,
	.unbind = mtk_venc_comp_unbind,
};

static int mtk_venc_comp_probe(struct platform_device *pdev)
{
	struct mtk_venc_comp_dev *comp_dev;
	int ret;

	comp_dev = devm_kzalloc(&pdev->dev, sizeof(*comp_dev), GFP_KERNEL);
	if (!comp_dev)
		return -ENOMEM;

	comp_dev->plat_dev = pdev;

	ret = mtk_vcodec_init_enc_pm(pdev, &comp_dev->pm);
	if (ret < 0) {
		dev_err(&pdev->dev, "Failed to get venc component clock source!");
		return ret;
	}

	pm_runtime_enable(&pdev->dev);

	comp_dev->core_id =
		(enum mtk_venc_hw_id)of_device_get_match_data(&pdev->dev);

	comp_dev->reg_base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(comp_dev->reg_base)) {
		dev_err(&pdev->dev, "Failed to get reg base");
		ret = PTR_ERR(comp_dev->reg_base);
		goto err;
	}

	comp_dev->enc_irq = platform_get_irq(pdev, 0);
	if (comp_dev->enc_irq < 0) {
		dev_err(&pdev->dev, "Failed to get irq resource");
		ret = comp_dev->enc_irq;
		goto err;
	}

	ret = devm_request_irq(&pdev->dev, comp_dev->enc_irq,
			       mtk_enc_comp_irq_handler, 0,
			       pdev->name, comp_dev);
	if (ret) {
		dev_err(&pdev->dev,
			"Failed to install comp_dev->enc_irq %d (%d)",
			comp_dev->enc_irq, ret);
		ret = -EINVAL;
		goto err;
	}

	if (of_get_property(pdev->dev.of_node, "dma-ranges", NULL))
		dma_set_mask_and_coherent(&pdev->dev, DMA_BIT_MASK(34));

	platform_set_drvdata(pdev, comp_dev);

	INIT_DELAYED_WORK(&comp_dev->enc_timeout_worker,
			  mtk_venc_timeout_worker);

	ret = component_add(&pdev->dev, &mtk_venc_component_ops);
	if (ret) {
		dev_err(&pdev->dev, "Failed to add component: %d\n", ret);
		goto err;
	}

	return 0;
err:
	mtk_vcodec_release_enc_pm(&comp_dev->pm);
	return ret;
}

static int mtk_venc_comp_remove(struct platform_device *pdev)
{
	struct mtk_venc_comp_dev *comp_dev = platform_get_drvdata(pdev);

	mtk_vcodec_release_enc_pm(&comp_dev->pm);
	component_del(&pdev->dev, &mtk_venc_component_ops);
	return 0;
}

static const struct of_device_id mtk_venc_comp_ids[] = {
	{
		.compatible = "mediatek,mtk-venc-core0",
		.data = (void *)MTK_VENC_CORE0,
	},
	{
		.compatible = "mediatek,mtk-venc-core1",
		.data = (void *)MTK_VENC_CORE1,
	},
	{},
};

MODULE_DEVICE_TABLE(of, mtk_venc_comp_ids);

struct platform_driver mtk_venc_comp_driver = {
	.probe  = mtk_venc_comp_probe,
	.remove = mtk_venc_comp_remove,
	.driver = {
		.name	 = "mtk-venc-comp",
		.of_match_table = mtk_venc_comp_ids,
	},
};
