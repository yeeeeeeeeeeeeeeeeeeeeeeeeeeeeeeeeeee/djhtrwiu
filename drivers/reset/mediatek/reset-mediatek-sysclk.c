// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2022 MediaTek Inc.
 */

#include <linux/auxiliary_bus.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/reset/reset-mediatek-sysclk.h>
#include <linux/slab.h>

#if defined(CONFIG_COMMON_CLK_MT2701)
#include "reset-mt2701.h"
#endif
#if defined(CONFIG_COMMON_CLK_MT2712)
#include "reset-mt2712.h"
#endif
#if defined(CONFIG_COMMON_CLK_MT7622)
#include "reset-mt7622.h"
#endif
#if defined(CONFIG_COMMON_CLK_MT7629)
#include "reset-mt7629.h"
#endif
#if defined(CONFIG_COMMON_CLK_MT8135)
#include "reset-mt8135.h"
#endif
#if defined(CONFIG_COMMON_CLK_MT8173)
#include "reset-mt8173.h"
#endif
#if defined(CONFIG_COMMON_CLK_MT8183)
#include "reset-mt8183.h"
#endif
#if defined(CONFIG_COMMON_CLK_MT8186)
#include "reset-mt8186.h"
#endif
#if defined(CONFIG_COMMON_CLK_MT8192)
#include "reset-mt8192.h"
#endif
#if defined(CONFIG_COMMON_CLK_MT8195)
#include "reset-mt8195.h"
#endif

static inline struct mtk_clk_rst_data *to_mtk_clk_rst_data(struct reset_controller_dev *rcdev)
{
	return container_of(rcdev, struct mtk_clk_rst_data, rcdev);
}

static int mtk_reset_update(struct reset_controller_dev *rcdev,
			    unsigned long id, bool deassert)
{
	struct mtk_clk_rst_data *data = to_mtk_clk_rst_data(rcdev);
	unsigned int val = deassert ? 0 : ~0;

	return regmap_update_bits(data->regmap,
				  data->desc->rst_bank_ofs[id / RST_NR_PER_BANK],
				  BIT(id % RST_NR_PER_BANK), val);
}

static int mtk_reset_assert(struct reset_controller_dev *rcdev,
			    unsigned long id)
{
	return mtk_reset_update(rcdev, id, false);
}

static int mtk_reset_deassert(struct reset_controller_dev *rcdev,
			      unsigned long id)
{
	return mtk_reset_update(rcdev, id, true);
}

static int mtk_reset(struct reset_controller_dev *rcdev, unsigned long id)
{
	int ret;

	ret = mtk_reset_assert(rcdev, id);
	if (ret)
		return ret;

	return mtk_reset_deassert(rcdev, id);
}

static int mtk_reset_update_set_clr(struct reset_controller_dev *rcdev,
				    unsigned long id, bool deassert)
{
	struct mtk_clk_rst_data *data = to_mtk_clk_rst_data(rcdev);
	unsigned int deassert_ofs = deassert ? 0x4 : 0;

	pr_err("AAARex: ofs = 0x%x, bit = %d\n",
	       data->desc->rst_bank_ofs[id / RST_NR_PER_BANK] + deassert_ofs,
	       BIT(id % RST_NR_PER_BANK));

	return regmap_write(data->regmap,
			    data->desc->rst_bank_ofs[id / RST_NR_PER_BANK] +
			    deassert_ofs,
			    BIT(id % RST_NR_PER_BANK));
}

static int mtk_reset_assert_set_clr(struct reset_controller_dev *rcdev,
				    unsigned long id)
{
	return mtk_reset_update_set_clr(rcdev, id, false);
}

static int mtk_reset_deassert_set_clr(struct reset_controller_dev *rcdev,
				      unsigned long id)
{
	return mtk_reset_update_set_clr(rcdev, id, true);
}

static int mtk_reset_set_clr(struct reset_controller_dev *rcdev,
			     unsigned long id)
{
	int ret;

	ret = mtk_reset_assert_set_clr(rcdev, id);
	if (ret)
		return ret;
	return mtk_reset_deassert_set_clr(rcdev, id);
}

static const struct reset_control_ops mtk_reset_ops = {
	.assert = mtk_reset_assert,
	.deassert = mtk_reset_deassert,
	.reset = mtk_reset,
};

static const struct reset_control_ops mtk_reset_ops_set_clr = {
	.assert = mtk_reset_assert_set_clr,
	.deassert = mtk_reset_deassert_set_clr,
	.reset = mtk_reset_set_clr,
};

static int reset_xlate(struct reset_controller_dev *rcdev,
		       const struct of_phandle_args *reset_spec)
{
	struct mtk_clk_rst_data *data = to_mtk_clk_rst_data(rcdev);

	if (reset_spec->args[0] >= rcdev->nr_resets ||
	    reset_spec->args[0] >= data->desc->rst_idx_map_nr)
		return -EINVAL;

	return data->desc->rst_idx_map[reset_spec->args[0]];
}

static int register_rst_ctrl_with_node(struct device_node *np, struct mtk_clk_rst_data *data)
{
	struct regmap *regmap;
	const struct reset_control_ops *rcops = NULL;
	int ret;

	if (!data) {
		pr_err("invalid mtk clock reset data\n");
		return -EINVAL;
	}

	switch (data->desc->version) {
	case MTK_RST_SIMPLE:
		rcops = &mtk_reset_ops;
		break;
	case MTK_RST_SET_CLR:
		rcops = &mtk_reset_ops_set_clr;
		break;
	default:
		pr_err("Unknown reset version %d\n", data->desc->version);
		return -EINVAL;
	}

	regmap = device_node_to_regmap(np);
	if (IS_ERR(regmap)) {
		pr_err("Cannot find regmap for %pOF: %pe\n", np, regmap);
		return -EINVAL;
	}

	data->regmap = regmap;
	data->rcdev.owner = THIS_MODULE;
	data->rcdev.ops = rcops;
	data->rcdev.of_node = np;

	if (data->desc->rst_idx_map_nr > 0) {
		data->rcdev.of_reset_n_cells = 1;
		data->rcdev.nr_resets = data->desc->rst_idx_map_nr;
		data->rcdev.of_xlate = reset_xlate;
	} else {
		data->rcdev.nr_resets = data->desc->rst_bank_nr * RST_NR_PER_BANK;
	}

	ret = reset_controller_register(&data->rcdev);
	if (ret) {
		pr_err("could not register reset controller: %d\n", ret);
		kfree(data);
		return ret;
	}

	return 0;
}

static int register_rst_ctrl_with_dev(struct device *dev, struct mtk_clk_rst_data *data)
{
	struct device_node *np = dev->of_node;
	struct regmap *regmap;
	const struct reset_control_ops *rcops = NULL;
	int ret;

	if (!data) {
		dev_err(dev, "invalid mtk clock reset data\n");
		return -EINVAL;
	}

	switch (data->desc->version) {
	case MTK_RST_SIMPLE:
		rcops = &mtk_reset_ops;
		break;
	case MTK_RST_SET_CLR:
		rcops = &mtk_reset_ops_set_clr;
		break;
	default:
		dev_err(dev, "Unknown reset version %d\n", data->desc->version);
		return -EINVAL;
	}

	regmap = device_node_to_regmap(np);
	if (IS_ERR(regmap)) {
		dev_err(dev, "Cannot find regmap %pe\n", regmap);
		return -EINVAL;
	}

	data->regmap = regmap;
	data->rcdev.owner = THIS_MODULE;
	data->rcdev.ops = rcops;
	data->rcdev.of_node = np;
	data->rcdev.dev = dev;

	if (data->desc->rst_idx_map_nr > 0) {
		data->rcdev.of_reset_n_cells = 1;
		data->rcdev.nr_resets = data->desc->rst_idx_map_nr;
		data->rcdev.of_xlate = reset_xlate;
	} else {
		data->rcdev.nr_resets = data->desc->rst_bank_nr * RST_NR_PER_BANK;
	}

	ret = devm_reset_controller_register(dev, &data->rcdev);
	if (ret) {
		dev_err(dev, "could not register reset controller: %d\n", ret);
		return ret;
	}

	return 0;
}

static struct auxiliary_device_id mtk_sysclk_reset_ids[] = {
	{
		.name = "clk_mt2701_eth.mt2701-eth-rst",
		.driver_data = MTK_RST_ID_MT2701_ETH,
	},
	{
		.name = "clk_mt2701_g3d.mt2701-g3d-rst",
		.driver_data = MTK_RST_ID_MT2701_G3D,
	},
	{
		.name = "clk_mt2701_hif.mt2701-hif-rst",
		.driver_data = MTK_RST_ID_MT2701_HIF,
	},
	{
		.name = "clk_mt2701.mt2701-infrasys-rst",
		.driver_data = MTK_RST_ID_MT2701_INFRASYS,
	},
	{
		.name = "clk_mt2701.mt2701-pericfg-rst",
		.driver_data = MTK_RST_ID_MT2701_PERICFG,
	},
	{
		.name = "clk_mt2712.mt2712-infra-rst",
		.driver_data = MTK_RST_ID_MT2712_INFRA,
	},
	{
		.name = "clk_mt2712.mt2712-peri-rst",
		.driver_data = MTK_RST_ID_MT2712_PERI,
	},
	{
		.name = "clk_mt7622_eth.mt7622-eth-rst",
		.driver_data = MTK_RST_ID_MT7622_ETH,
	},
	{
		.name = "clk_mt7622_hif.mt7622-usb-rst",
		.driver_data = MTK_RST_ID_MT7622_SSUSBSYS,
	},
	{
		.name = "clk_mt7622_hif.mt7622-pcie-rst",
		.driver_data = MTK_RST_ID_MT7622_PCIESYS,
	},
	{
		.name = "clk_mt7622.mt7622-infrasys-rst",
		.driver_data = MTK_RST_ID_MT7622_INFRASYS,
	},
	{
		.name = "clk_mt7622.mt7622-pericfg-rst",
		.driver_data = MTK_RST_ID_MT7622_PERICFG,
	},
	{
		.name = "clk_mt7629_eth.mt7629-ethsys-rst",
		.driver_data = MTK_RST_ID_MT7629_ETHSYS,
	},
	{
		.name = "clk_mt7629_hif.mt7629-usb-rst",
		.driver_data = MTK_RST_ID_MT7629_SSUSBSYS,
	},
	{
		.name = "clk_mt7629_hif.mt7629-pcie-rst",
		.driver_data = MTK_RST_ID_MT7629_PCIESYS,
	},
	{
		.name = "clk_mt8135.mt8135-infrasys-rst",
		.driver_data = MTK_RST_ID_MT8135_INFRASYS,
	},
	{
		.name = "clk_mt8135.mt8135-pericfg-rst",
		.driver_data = MTK_RST_ID_MT8135_PERICFG,
	},
	{
		.name = "clk_mt8173.mt8173-infracfg-rst",
		.driver_data = MTK_RST_ID_MT8173_INFRACFG,
	},
	{
		.name = "clk_mt8173.mt8173-pericfg-rst",
		.driver_data = MTK_RST_ID_MT8173_PERICFG,
	},
	{
		.name = "clk_mt8183.mt8183-infra-rst",
		.driver_data = MTK_RST_ID_MT8183_INFRA,
	},
	{
		.name = "clk_mtk.mt8186-infra-ao-rst",
		.driver_data = MTK_RST_ID_MT8186_INFRA_AO,
	},
	{
		.name = "clk_mt8192.mt8192-infra-rst",
		.driver_data = MTK_RST_ID_MT8192_INFRA,
	},
	{
		.name = "clk_mtk.mt8195-infra-ao-rst",
		.driver_data = MTK_RST_ID_MT8195_INFRA_AO,
	},
	{
	},
};
MODULE_DEVICE_TABLE(auxiliary, mtk_sysclk_reset_ids);

/* reset data */
static struct mtk_clk_rst_data clk_rst_data[] = {
#if defined(CONFIG_COMMON_CLK_MT2701_ETHSYS)
	[MTK_RST_ID_MT2701_ETH]		= { .desc = &mt2701_eth_rst_desc, },
#endif
#if defined(CONFIG_COMMON_CLK_MT2701_G3DSYS)
	[MTK_RST_ID_MT2701_G3D]		= { .desc = &mt2701_g3d_clk_rst_desc, },
#endif
#if defined(CONFIG_COMMON_CLK_MT2701_HIFSYS)
	[MTK_RST_ID_MT2701_HIF]		= { .desc = &mt2701_hif_rst_desc, },
#endif
#if defined(CONFIG_COMMON_CLK_MT2701)
	[MTK_RST_ID_MT2701_INFRASYS]	= { .desc = &mt2701_infrasys_clk_rst_desc, },
	[MTK_RST_ID_MT2701_PERICFG]	= { .desc = &mt2701_pericfg_clk_rst_desc, },
#endif
#if defined(CONFIG_COMMON_CLK_MT2712)
	[MTK_RST_ID_MT2712_INFRA]	= { .desc = &mt2712_infrasys_clk_rst_desc, },
	[MTK_RST_ID_MT2712_PERI]	= { .desc = &mt2712_pericfg_clk_rst_desc, },
#endif
#if defined(CONFIG_COMMON_CLK_MT7622_ETHSYS)
	[MTK_RST_ID_MT7622_ETH]		= { .desc = &mt7622_eth_rst_desc, },
#endif
#if defined(CONFIG_COMMON_CLK_MT7622_HIFSYS)
	[MTK_RST_ID_MT7622_SSUSBSYS]	= { .desc = &mt7622_hif_rst_desc, },
	[MTK_RST_ID_MT7622_PCIESYS]	= { .desc = &mt7622_hif_rst_desc, },
#endif
#if defined(CONFIG_COMMON_CLK_MT7622)
	[MTK_RST_ID_MT7622_INFRASYS]	= { .desc = &mt7622_infrasys_clk_rst_desc, },
	[MTK_RST_ID_MT7622_PERICFG]	= { .desc = &mt7622_pericfg_clk_rst_desc, },
#endif
#if defined(CONFIG_COMMON_CLK_MT7629_ETHSYS)
	[MTK_RST_ID_MT7629_ETHSYS]	= { .desc = &mt7629_eth_rst_desc, },
#endif
#if defined(CONFIG_COMMON_CLK_MT7629_HIFSYS)
	[MTK_RST_ID_MT7629_SSUSBSYS]	= { .desc = &mt7629_hif_rst_desc, },
	[MTK_RST_ID_MT7629_PCIESYS]	= { .desc = &mt7629_hif_rst_desc, },
#endif
#if defined(CONFIG_COMMON_CLK_MT8135)
	[MTK_RST_ID_MT8135_INFRASYS]	= { .desc = &mt8135_infrasys_clk_rst_desc, },
	[MTK_RST_ID_MT8135_PERICFG]	= { .desc = &mt8135_pericfg_clk_rst_desc, },
#endif
#if defined(CONFIG_COMMON_CLK_MT8173)
	[MTK_RST_ID_MT8173_INFRACFG]	= { .desc = &mt8173_infrasys_clk_rst_desc, },
	[MTK_RST_ID_MT8173_PERICFG]	= { .desc = &mt8173_pericfg_clk_rst_desc, },
#endif
#if defined(CONFIG_COMMON_CLK_MT8183)
	[MTK_RST_ID_MT8183_INFRA]	= { .desc = &mt8183_rst_desc, },
#endif
#if defined(CONFIG_COMMON_CLK_MT8186)
	[MTK_RST_ID_MT8186_INFRA_AO]	= { .desc = &mt8186_rst_desc, },
#endif
#if defined(CONFIG_COMMON_CLK_MT8192)
	[MTK_RST_ID_MT8192_INFRA]	= { .desc = &mt8192_rst_desc, },
#endif
#if defined(CONFIG_COMMON_CLK_MT8195)
	[MTK_RST_ID_MT8195_INFRA_AO]	= { .desc = &mt8195_rst_desc, },
#endif
	{},
};

static struct mtk_clk_rst_data *find_rst_data(const char *name)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(mtk_sysclk_reset_ids); i++)
		if (mtk_sysclk_reset_ids[i].name == name)
			return &clk_rst_data[mtk_sysclk_reset_ids[i].driver_data];
	return NULL;
}

int mtk_reset_init_with_node(struct device_node *np, const char *name)
{
	struct mtk_clk_rst_data *data = find_rst_data(name);

	if (!np || !data)
		return -EINVAL;

	return register_rst_ctrl_with_node(np, data);
}
EXPORT_SYMBOL_GPL(mtk_reset_init_with_node);

void mtk_rst_remove_with_node(struct device_node *np, const char *name)
{
	struct mtk_clk_rst_data *data = find_rst_data(name);

	if (!np || !data)
		return;

	reset_controller_unregister(&data->rcdev);
}
EXPORT_SYMBOL_GPL(mtk_rst_remove_with_node);

static int mtk_sysclk_reset_probe(struct auxiliary_device *adev,
				  const struct auxiliary_device_id *id)
{
	if (id->driver_data >= MTK_RST_ID_MAX)
		return -EINVAL;

	return register_rst_ctrl_with_dev(adev->dev.parent, &clk_rst_data[id->driver_data]);
}

static struct auxiliary_driver mtk_sysclk_reset_driver = {
	.probe		= mtk_sysclk_reset_probe,
	.id_table	= mtk_sysclk_reset_ids,
};
module_auxiliary_driver(mtk_sysclk_reset_driver);

MODULE_DESCRIPTION("MediaTek System Clock Reset Driver");
MODULE_AUTHOR("Bo-Chen Chen <rex-bc.chen@mediatek.com>");
MODULE_LICENSE("GPL");
