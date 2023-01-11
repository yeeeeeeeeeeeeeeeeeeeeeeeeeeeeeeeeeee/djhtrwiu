// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/of_irq.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/mailbox_controller.h>

#define INBOX		(0x0)
#define OUTBOX		(0x20)
#define INBOX_IRQ	(0xc0)
#define OUTBOX_IRQ	(0xc4)
#define INBOX_IRQ_MASK	(0xd0)

#define MSG_MBOX_SLOTS	(4)

#undef  BIT
#define BIT(_bit_) ((unsigned int)(1 << (_bit_)))

struct mtk_apu_mailbox {
	struct device *dev;
	void __iomem *regs;
	spinlock_t lock; /* register access lock */
	struct mbox_controller controller;
	u32 msgs[MSG_MBOX_SLOTS];
};

static irqreturn_t mtk_apu_mailbox_threaded_irq(int irq, void *dev_id)
{
	/*
	 * apu_mbox_read_outbox() + apu_mbox_ack_outbox()
	 */

	struct mtk_apu_mailbox *mbox = dev_id;
	struct mbox_chan *link = &mbox->controller.chans[0];
	int i;

	for (i = 0; i < MSG_MBOX_SLOTS; i++)
		mbox->msgs[i] = readl(mbox->regs + OUTBOX + i * sizeof(u32));

	mbox_chan_received_data(link, &mbox->msgs);
	writel(readl(mbox->regs + OUTBOX_IRQ), mbox->regs + OUTBOX_IRQ);

	return IRQ_HANDLED;
}

static int mtk_apu_mailbox_send_data(struct mbox_chan *chan, void *data)
{
	struct mtk_apu_mailbox *mbox = container_of(chan->mbox,
						    struct mtk_apu_mailbox,
						    controller);
	int i;

	/*
	 * apu_mbox_inbox_init() + apu_mbox_write_inbox()
	 */

	spin_lock(&mbox->lock);
	writel(~BIT(MSG_MBOX_SLOTS - 1), mbox->regs + INBOX_IRQ_MASK);
	for (i = 0; i < MSG_MBOX_SLOTS; i++)
		writel(((u32 *)data)[i], mbox->regs + INBOX + i * sizeof(u32));
	spin_unlock(&mbox->lock);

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
	struct resource *res;
	struct mtk_apu_mailbox *mbox;
	int ret = 0;

	mbox = devm_kzalloc(dev, sizeof(*mbox), GFP_KERNEL);
	if (!mbox)
		return -ENOMEM;

	mbox->dev = dev;
	platform_set_drvdata(pdev, mbox);
	spin_lock_init(&mbox->lock);

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res)
		return -ENODEV;

	mbox->regs = devm_ioremap_resource(dev, res);
	if (IS_ERR(mbox->regs))
		return PTR_ERR(mbox->regs);

	ret = devm_request_threaded_irq(dev,
					irq_of_parse_and_map(dev->of_node, 0),
					NULL, mtk_apu_mailbox_threaded_irq,
					IRQF_ONESHOT, dev_name(dev), mbox);
	if (ret) {
		dev_err(dev, "Failed to register apu mailbox IRQ: %d\n", ret);
		return -ENODEV;
	}

	mbox->controller.txdone_irq = false;
	mbox->controller.txdone_poll = true;
	mbox->controller.txpoll_period = 1;
	mbox->controller.ops = &mtk_apu_mailbox_ops;
	mbox->controller.dev = dev;
	mbox->controller.num_chans = 1;
	mbox->controller.chans = devm_kcalloc(dev, mbox->controller.num_chans,
					      sizeof(*mbox->controller.chans),
					      GFP_KERNEL);
	if (!mbox->controller.chans)
		return -ENOMEM;

	ret = devm_mbox_controller_register(dev, &mbox->controller);
	if (ret)
		return ret;

	dev_info(dev, "registered apu mailbox\n");

	return 0;
}

static int mtk_apu_mailbox_remove(struct platform_device *pdev)
{
	return 0;
}

static const struct of_device_id mtk_apu_mailbox_of_match[] = {
	{.compatible = "mediatek,mtk-apu-mailbox"},
	{}
};
MODULE_DEVICE_TABLE(of, mtk_apu_mailbox_of_match);

static struct platform_driver mtk_apu_mailbox_driver = {
	.probe = mtk_apu_mailbox_probe,
	.remove = mtk_apu_mailbox_remove,
	.driver = {
		.name = "mtk-apu-mailbox",
		.of_match_table = mtk_apu_mailbox_of_match,
	},
};

static int __init apu_mailbox_init(void)
{
	return platform_driver_register(&mtk_apu_mailbox_driver);
}

static void __exit apu_mailbox_exit(void)
{
	platform_driver_unregister(&mtk_apu_mailbox_driver);
}

module_init(apu_mailbox_init);
module_exit(apu_mailbox_exit);
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("APU Mailbox Driver");
