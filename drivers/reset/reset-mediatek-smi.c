// SPDX-License-Identifier: GPL-2.0
/*
 * Reset driver for Mediatek SMI module
 *
 * Copyright (C) 2024 MediaTek Inc.
 */

#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/reset-controller.h>

#include <dt-bindings/reset/mt8188-resets.h>

#define SMI_LARB_RESET_NUMBER_MT8188		(10)
static const u32 mtk_smi_larb_reset_offset_mt8188[SMI_LARB_RESET_NUMBER_MT8188] = {
	[MT8188_SMI_RST_LARB10]		= 0xC, /* larb10 */
	[MT8188_SMI_RST_LARB11A]	= 0xC, /* larb11a */
	[MT8188_SMI_RST_LARB11C]	= 0xC, /* larb11c */
	[MT8188_SMI_RST_LARB12]		= 0xC, /* larb12 */
	[MT8188_SMI_RST_LARB11B]	= 0xC, /* larb11b */
	[MT8188_SMI_RST_LARB15]		= 0xC, /* larb15 */
	[MT8188_SMI_RST_LARB16B]	= 0xA0, /* larb16b */
	[MT8188_SMI_RST_LARB17B]	= 0xA0, /* larb17b */
	[MT8188_SMI_RST_LARB16A]	= 0xA0, /* larb16a */
	[MT8188_SMI_RST_LARB17A]	= 0xA0, /* larb17a */
};

static const u32 mtk_smi_larb_reset_value_mt8188[SMI_LARB_RESET_NUMBER_MT8188] = {
	[MT8188_SMI_RST_LARB10]		= BIT(0), /* larb10 */
	[MT8188_SMI_RST_LARB11A]	= BIT(0), /* larb11a */
	[MT8188_SMI_RST_LARB11C]	= BIT(0), /* larb11c */
	[MT8188_SMI_RST_LARB12]		= BIT(8), /* larb12 */
	[MT8188_SMI_RST_LARB11B]	= BIT(0), /* larb11b */
	[MT8188_SMI_RST_LARB15]		= BIT(0), /* larb15 */
	[MT8188_SMI_RST_LARB16B]	= BIT(4), /* larb16b */
	[MT8188_SMI_RST_LARB17B]	= BIT(4), /* larb17b */
	[MT8188_SMI_RST_LARB16A]	= BIT(4), /* larb16a */
	[MT8188_SMI_RST_LARB17A]	= BIT(4), /* larb17a */
};

struct mtk_smi_larb_plat {
	const u32	*larb_reset_offset;
	const u32	*larb_reset_value;
	const u32	larb_reset_nr;
};

struct mtk_smi_reset_data {
	const struct mtk_smi_larb_plat *larb_plat;
	struct reset_controller_dev rcdev;
	struct regmap *regmap;
};

static const struct mtk_smi_larb_plat mtk_smi_larb_mt8188 = {
	.larb_reset_offset = mtk_smi_larb_reset_offset_mt8188,
	.larb_reset_value = mtk_smi_larb_reset_value_mt8188,
	.larb_reset_nr = ARRAY_SIZE(mtk_smi_larb_reset_offset_mt8188),
};

#define to_mtk_smi_reset_data(_rcdev)	\
	container_of(_rcdev, struct mtk_smi_reset_data, rcdev)

static int mtk_smi_larb_reset(struct reset_controller_dev *rcdev,
			      unsigned long id)
{
	struct mtk_smi_reset_data *data = to_mtk_smi_reset_data(rcdev);
	const struct mtk_smi_larb_plat *larb_plat = data->larb_plat;
	unsigned int value, offset;
	int ret = 0;

	offset = larb_plat->larb_reset_offset[id];
	value = larb_plat->larb_reset_value[id];

	ret = regmap_set_bits(data->regmap, offset, value);
	if (ret)
		return ret;

	ret = regmap_clear_bits(data->regmap, offset, value);
	if (ret)
		return ret;

	return 0;
}

static int mtk_smi_larb_reset_set(struct reset_controller_dev *rcdev,
				  unsigned long id, bool assert)
{
	struct mtk_smi_reset_data *data = to_mtk_smi_reset_data(rcdev);
	const struct mtk_smi_larb_plat *larb_plat = data->larb_plat;
	unsigned int value, offset;
	int ret = 0;

	offset = larb_plat->larb_reset_offset[id];
	value = larb_plat->larb_reset_value[id];

	if (assert)
		ret = regmap_set_bits(data->regmap, offset, value);
	else
		ret = regmap_clear_bits(data->regmap, offset, value);
	if (ret) {
		dev_err(rcdev->dev, "[%s] Failed to %s larb %d\n", __func__,
			assert ? "shutdown" : "reopen", ret);
		return ret;
	}

	return 0;
}

static int mtk_smi_larb_reset_assert(struct reset_controller_dev *rcdev,
				     unsigned long id)
{
	return mtk_smi_larb_reset_set(rcdev, id, true);
}

static int mtk_smi_larb_reset_deassert(struct reset_controller_dev *rcdev,
				       unsigned long id)
{
	return mtk_smi_larb_reset_set(rcdev, id, false);
}

static const struct reset_control_ops mtk_smi_reset_ops = {
	.reset		= mtk_smi_larb_reset,
	.assert		= mtk_smi_larb_reset_assert,
	.deassert	= mtk_smi_larb_reset_deassert,
};

static int mtk_smi_reset_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	const struct mtk_smi_larb_plat *larb_plat = of_device_get_match_data(dev);
	struct device_node *np = dev->of_node, *reset_node;
	struct mtk_smi_reset_data *data;
	struct regmap *regmap;

	data = devm_kzalloc(dev, sizeof(*data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	reset_node = of_parse_phandle(np, "mediatek,larb-reset", 0);
	if (!reset_node)
		return -EINVAL;

	regmap = device_node_to_regmap(reset_node);
	if (IS_ERR(regmap))
		return PTR_ERR(regmap);

	data->larb_plat = larb_plat;
	data->regmap = regmap;
	data->rcdev.owner = THIS_MODULE;
	data->rcdev.ops = &mtk_smi_reset_ops;
	data->rcdev.of_node = np;
	data->rcdev.nr_resets = larb_plat->larb_reset_nr;
	platform_set_drvdata(pdev, data);

	return devm_reset_controller_register(dev, &data->rcdev);
}

static const struct of_device_id mtk_smi_larb_reset_of_match[] = {
	{ .compatible = "mediatek,smi-reset-mt8188", .data = &mtk_smi_larb_mt8188 },
	{ },
};
MODULE_DEVICE_TABLE(of, mtk_smi_larb_reset_of_match);

static struct platform_driver mtk_smi_reset_driver = {
	.probe = mtk_smi_reset_probe,
	.driver = {
		.name = "mediatek-smi-reset",
		.of_match_table = mtk_smi_larb_reset_of_match,
	},
};
module_platform_driver(mtk_smi_reset_driver);

MODULE_AUTHOR("Friday.Yang@mediatek.com");
MODULE_DESCRIPTION("Mediatek SMI Reset Driver");
MODULE_LICENSE("GPL");
