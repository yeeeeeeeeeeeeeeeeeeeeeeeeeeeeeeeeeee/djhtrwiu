// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#include <linux/bits.h>
#include <linux/interrupt.h>
#include <linux/mailbox_controller.h>
#include <linux/platform_device.h>
#include <linux/remoteproc/mediatek_apusys/mtk_apu_ipi.h>

#define INBOX		(0x0)
#define OUTBOX		(0x20)
#define INBOX_IRQ	(0xc0)
#define OUTBOX_IRQ	(0xc4)
#define INBOX_IRQ_MASK	(0xd0)
#define THERMAL_SYNC (0x444)

#define MSG_MBOX_SLOTS	(4)

struct mtk_apu_mailbox {
	struct device *dev;
	void __iomem *regs;
	struct mbox_controller controller;
	u32 msgs[MSG_MBOX_SLOTS];
};

static void (*apu_bottom_half_handler)(void);

static irqreturn_t mtk_apu_mailbox_irq_top_half(int irq, void *dev_id)
{
	struct mtk_apu_mailbox *mbox = dev_id;
	struct mbox_chan *link = &mbox->controller.chans[0];
	int i;

	for (i = 0; i < MSG_MBOX_SLOTS; i++)
		mbox->msgs[i] = readl(mbox->regs + OUTBOX + i * sizeof(u32));

	mbox_chan_received_data(link, &mbox->msgs);

	return IRQ_WAKE_THREAD;
}

static irqreturn_t mtk_apu_mailbox_irq_btm_half(int irq, void *dev_id)
{
	struct mtk_apu_mailbox *mbox = dev_id;

	if (apu_bottom_half_handler != NULL)
		apu_bottom_half_handler();
	else
		pr_err("MTK APU mailbox: bottom half handler is not registered\n");

	writel(readl(mbox->regs + OUTBOX_IRQ), mbox->regs + OUTBOX_IRQ);

	return IRQ_HANDLED;
}

void register_mtk_mbox_bottom_half_handler(void (*handler)(void))
{
	if (apu_bottom_half_handler == NULL)
		apu_bottom_half_handler = handler;
	else
		pr_err("MTK APU mailbox: bottom half handler already registered\n");
}
EXPORT_SYMBOL_NS(register_mtk_mbox_bottom_half_handler, MTK_APU_MBOX);

static int mtk_apu_mailbox_send_data(struct mbox_chan *chan, void *data)
{
	struct mtk_apu_mailbox *mbox = container_of(chan->mbox,
						    struct mtk_apu_mailbox,
						    controller);
	int i, temp;
	unsigned int ipi_id = ((u32 *)data)[0];

	if (ipi_id < APU_IPI_MAX) {
		/*
		 *	Set lowest MSG_MBOX_SLOTS-1 bits to 1, trigger the mtk_apu_mailbox
		 *	to send data after write MSG_MBOX_SLOT message.
		 */
		writel(GENMASK(MSG_MBOX_SLOTS-2, 0), mbox->regs + INBOX_IRQ_MASK);
		for (i = 0; i < MSG_MBOX_SLOTS; i++)
			writel(((u32 *)data)[i], mbox->regs + INBOX + i * sizeof(u32));
	}
	else if (ipi_id == APU_TEMP_SYNC) {
		temp = ((u32 *)data)[1];
		pr_info("[Karl] temp = %d\n", temp);
		writel(temp, mbox->regs + THERMAL_SYNC);
	}
	else {
		pr_err("%s: Invalid ipi_id = %d\n", __func__, ipi_id);
	}

	return 0;
}

static bool mtk_apu_mailbox_last_tx_done(struct mbox_chan *chan)
{
	struct mtk_apu_mailbox *mbox = container_of(chan->mbox,
						    struct mtk_apu_mailbox,
						    controller);

	return readl(mbox->regs + INBOX_IRQ) == 0;
}

static const struct mbox_chan_ops mtk_apu_mailbox_ops = {
	.send_data = mtk_apu_mailbox_send_data,
	.last_tx_done = mtk_apu_mailbox_last_tx_done,
};

static int mtk_apu_mailbox_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mtk_apu_mailbox *mbox;
	int irq = -1, ret = 0;

	mbox = devm_kzalloc(dev, sizeof(*mbox), GFP_KERNEL);
	if (!mbox)
		return -ENOMEM;

	mbox->dev = dev;
	platform_set_drvdata(pdev, mbox);

	mbox->regs = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(mbox->regs))
		return PTR_ERR(mbox->regs);

	mbox->controller.txdone_irq = false;
	mbox->controller.txdone_poll = true;
	mbox->controller.txpoll_period = 1;
	mbox->controller.ops = &mtk_apu_mailbox_ops;
	mbox->controller.dev = dev;
	mbox->controller.num_chans = 8;
	mbox->controller.chans = devm_kcalloc(dev, mbox->controller.num_chans,
					      sizeof(*mbox->controller.chans),
					      GFP_KERNEL);
	if (!mbox->controller.chans)
		return -ENOMEM;

	ret = devm_mbox_controller_register(dev, &mbox->controller);
	if (ret)
		return ret;

	dev_info(dev, "registered mtk apu mailbox\n");

	irq = platform_get_irq(pdev, 0);
	if (irq < 0) {
		dev_err(dev, "Failed to get mtk apu mailbox IRQ\n");
		return irq;
	}

	ret = devm_request_threaded_irq(dev, irq, mtk_apu_mailbox_irq_top_half,
					mtk_apu_mailbox_irq_btm_half, IRQF_ONESHOT,
					dev_name(dev), mbox);
	if (ret) {
		dev_err(dev, "Failed to register mtk apu mailbox IRQ: %d\n", ret);
		return -ENODEV;
	}

	return 0;
}

static const struct of_device_id mtk_apu_mailbox_of_match[] = {
	{.compatible = "mediatek,mt8188-apu-mailbox"},
	{}
};
MODULE_DEVICE_TABLE(of, mtk_apu_mailbox_of_match);

static struct platform_driver mtk_apu_mailbox_driver = {
	.probe = mtk_apu_mailbox_probe,
	.driver = {
		.name = "mtk-apu-mailbox",
		.of_match_table = mtk_apu_mailbox_of_match,
	},
};

module_platform_driver(mtk_apu_mailbox_driver);
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("MediaTek APU Mailbox Driver");
