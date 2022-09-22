// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2014-2022 MediaTek Inc.
 */

#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/reset-controller.h>
#include <linux/slab.h>
#include <linux/types.h>

#include <dt-bindings/reset/mt8186-resets.h>
#include <dt-bindings/reset/mt8192-resets.h>
#include <dt-bindings/reset/mt8195-resets.h>

#define RST_NR_PER_BANK 32

 /* Infra global controller reset set register */
#define INFRA_RST0_SET_OFFSET 0x120
#define INFRA_RST1_SET_OFFSET 0x130
#define INFRA_RST2_SET_OFFSET 0x140
#define INFRA_RST3_SET_OFFSET 0x150
#define INFRA_RST4_SET_OFFSET 0x730

/**
 * enum mtk_reset_version - Version of MediaTek clock reset controller.
 * @MTK_RST_SIMPLE: Use the same registers for bit set and clear.
 * @MTK_RST_SET_CLR: Use separate registers for bit set and clear.
 * @MTK_RST_MAX: Total quantity of version for MediaTek clock reset controller.
 */
enum mtk_reset_version {
	MTK_RST_SIMPLE = 0,
	MTK_RST_SET_CLR,
	MTK_RST_MAX,
};

/**
 * struct mtk_clk_rst_desc - Description of MediaTek clock reset.
 * @version: Reset version which is defined in enum mtk_reset_version.
 * @rst_bank_ofs: Pointer to an array containing base offsets of the reset register.
 * @rst_bank_nr: Quantity of reset bank.
 * @rst_idx_map:Pointer to an array containing ids if input argument is index.
 *		This array is not necessary if our input argument does not mean index.
 * @rst_idx_map_nr: Quantity of reset index map.
 */
struct mtk_clk_rst_desc {
	u8 version;
	u16 *rst_bank_ofs;
	u32 rst_bank_nr;
	u16 *rst_idx_map;
	u32 rst_idx_map_nr;
};

/**
 * struct mtk_clk_rst_data - Data of MediaTek clock reset controller.
 * @regmap: Pointer to base address of reset register address.
 * @rcdev: Reset controller device.
 * @desc: Pointer to description of the reset controller.
 */
struct mtk_clk_rst_data {
	const char *name;
	struct regmap *regmap;
	struct reset_controller_dev rcdev;
	const struct mtk_clk_rst_desc *desc;
};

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

	pr_err("Rex: ofs = 0x%x, bit = %d\n",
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

static int register_rst_ctrl_with_node(struct device_node *np,
				       struct mtk_clk_rst_data *data)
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

static int register_rst_ctrl_with_dev(struct device *dev,
				      struct mtk_clk_rst_data *data)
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

/* array of reset offset */
static u16 mt2701_eth_rst_ofs[] = { 0x34, };
static u16 mt2701_g3d_rst_ofs[] = { 0xc, };
static u16 mt2701_infrasys_rst_ofs[] = { 0x30, 0x34, };
static u16 mt2701_pericfg_rst_ofs[] = { 0x0, 0x4, };
static u16 mt7622_infrasys_rst_ofs[] = { 0x30, };

static u16 mt8183_infra_ao_rst_ofs[] = {
	INFRA_RST0_SET_OFFSET,
	INFRA_RST1_SET_OFFSET,
	INFRA_RST2_SET_OFFSET,
	INFRA_RST3_SET_OFFSET,
};

static u16 mt8192_infra_ao_rst_ofs[] = {
	INFRA_RST0_SET_OFFSET,
	INFRA_RST1_SET_OFFSET,
	INFRA_RST2_SET_OFFSET,
	INFRA_RST3_SET_OFFSET,
	INFRA_RST4_SET_OFFSET,
};

/* array of reset index mapping */
static u16 mt8192_infra_ao_idx_map[] = {
	[MT8192_INFRA_RST0_THERM_CTRL_SWRST] = 0 * RST_NR_PER_BANK + 0,
	[MT8192_INFRA_RST2_PEXTP_PHY_SWRST] = 2 * RST_NR_PER_BANK + 15,
	[MT8192_INFRA_RST3_THERM_CTRL_PTP_SWRST] = 3 * RST_NR_PER_BANK + 5,
	[MT8192_INFRA_RST4_PCIE_TOP_SWRST] = 4 * RST_NR_PER_BANK + 1,
	[MT8192_INFRA_RST4_THERM_CTRL_MCU_SWRST] = 4 * RST_NR_PER_BANK + 12,
};

static u16 mt8195_infra_ao_idx_map[] = {
	[MT8195_INFRA_RST0_THERM_CTRL_SWRST] = 0 * RST_NR_PER_BANK + 0,
	[MT8195_INFRA_RST3_THERM_CTRL_PTP_SWRST] = 3 * RST_NR_PER_BANK + 5,
	[MT8195_INFRA_RST4_THERM_CTRL_MCU_SWRST] = 4 * RST_NR_PER_BANK + 10,
};

static u16 mt8186_infra_ao_idx_map[] = {
	[MT8186_INFRA_THERMAL_CTRL_RST] = 0 * RST_NR_PER_BANK + 0,
	[MT8186_INFRA_PTP_CTRL_RST] = 1 * RST_NR_PER_BANK + 0,
};

/* reset description */
static const struct mtk_clk_rst_desc mt2701_eth_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2701_eth_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2701_eth_rst_ofs),
};

static const struct mtk_clk_rst_desc mt2701_g3d_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2701_g3d_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2701_g3d_rst_ofs),
};

static const struct mtk_clk_rst_desc mt2701_infrasys_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2701_infrasys_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2701_infrasys_rst_ofs),
};

static const struct mtk_clk_rst_desc mt2701_pericfg_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt2701_pericfg_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt2701_pericfg_rst_ofs),
};

static const struct mtk_clk_rst_desc mt7622_infrasys_clk_rst_desc = {
	.version = MTK_RST_SIMPLE,
	.rst_bank_ofs = mt7622_infrasys_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt7622_infrasys_rst_ofs),
};

static struct mtk_clk_rst_desc mt8183_rst_desc = {
	.version = MTK_RST_SET_CLR,
	.rst_bank_ofs = mt8183_infra_ao_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt8183_infra_ao_rst_ofs),
};

static struct mtk_clk_rst_desc mt8186_rst_desc = {
	.version = MTK_RST_SET_CLR,
	.rst_bank_ofs = mt8183_infra_ao_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt8183_infra_ao_rst_ofs),
	.rst_idx_map = mt8186_infra_ao_idx_map,
	.rst_idx_map_nr = ARRAY_SIZE(mt8186_infra_ao_idx_map),
};

static struct mtk_clk_rst_desc mt8192_rst_desc = {
	.version = MTK_RST_SET_CLR,
	.rst_bank_ofs = mt8192_infra_ao_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt8192_infra_ao_rst_ofs),
	.rst_idx_map = mt8192_infra_ao_idx_map,
	.rst_idx_map_nr = ARRAY_SIZE(mt8192_infra_ao_idx_map),
};

static struct mtk_clk_rst_desc mt8195_rst_desc = {
	.version = MTK_RST_SET_CLR,
	.rst_bank_ofs = mt8192_infra_ao_rst_ofs,
	.rst_bank_nr = ARRAY_SIZE(mt8192_infra_ao_rst_ofs),
	.rst_idx_map = mt8195_infra_ao_idx_map,
	.rst_idx_map_nr = ARRAY_SIZE(mt8195_infra_ao_idx_map),
};

/* reset data */
static struct mtk_clk_rst_data clk_rst_data[] = {
	{
		.name = "mt2701-eth-rst",
		.desc = &mt2701_eth_rst_desc,
	},
	{
		.name = "mt2701-g3d-rst",
		.desc = &mt2701_g3d_clk_rst_desc,
	},
	{
		.name = "mt2701-hif-rst",
		.desc = &mt2701_eth_rst_desc,
	},
	{
		.name = "mt2701-infrasys-rst",
		.desc = &mt2701_infrasys_clk_rst_desc,
	},
	{
		.name = "mt2701-pericfg-rst",
		.desc = &mt2701_pericfg_clk_rst_desc,
	},
	{
		.name = "mt2712-infra-rst",
		.desc = &mt2701_infrasys_clk_rst_desc,
	},
	{
		.name = "mt2712-peri-rst",
		.desc = &mt2701_pericfg_clk_rst_desc,
	},
	{
		.name = "mt7622-eth-rst",
		.desc = &mt2701_eth_rst_desc,
	},
	{
		.name = "mt7622-ssusbsys-rst",
		.desc = &mt2701_eth_rst_desc,
	},
	{
		.name = "mt7622-pciesys-rst",
		.desc = &mt2701_eth_rst_desc,
	},
	{
		.name = "mt7622-infrasys-rst",
		.desc = &mt7622_infrasys_clk_rst_desc,
	},
	{
		.name = "mt7622-pericfg-rst",
		.desc = &mt2701_pericfg_clk_rst_desc,
	},
	{
		.name = "mt7629-ethsys-rst",
		.desc = &mt2701_eth_rst_desc,
	},
	{
		.name = "mt7629-ssusbsys-rst",
		.desc = &mt2701_eth_rst_desc,
	},
	{
		.name = "mt7629-pciesys-rst",
		.desc = &mt2701_eth_rst_desc,
	},
	{
		.name = "mt8135-infrasys-rst",
		.desc = &mt2701_infrasys_clk_rst_desc,
	},
	{
		.name = "mt8135-pericfg-rst",
		.desc = &mt2701_pericfg_clk_rst_desc,
	},
	{
		.name = "mt8173-infracfg-rst",
		.desc = &mt2701_infrasys_clk_rst_desc,
	},
	{
		.name = "mt8173-pericfg-rst",
		.desc = &mt2701_pericfg_clk_rst_desc,
	},
	{
		.name = "mt8183-infra-rst",
		.desc = &mt8183_rst_desc,
	},
	{
		.name = "mt8192-infra-rst",
		.desc = &mt8192_rst_desc,
	},
	{
		.name = "mt8195-infra-ao-rst",
		.desc = &mt8195_rst_desc,
	},
	{
		.name = "mt8186-infra-ao-rst",
		.desc = &mt8186_rst_desc,
	},
	{
	},
};

static struct mtk_clk_rst_data *find_rst_data(const char *name)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(clk_rst_data); i++) {
		if (clk_rst_data[i].name == name)
			break;
	}

	if (i == ARRAY_SIZE(clk_rst_data)) {
		pr_err("failed to find reset name: %s\n", name);
		return NULL;
	}

	return &clk_rst_data[i];
}

int mtk_rst_init(struct device *dev, struct device_node *np, const char *name)
{
	int ret;
	struct mtk_clk_rst_data *data;

	if (!np && !dev)
		return -1;

	data = find_rst_data(name);
	if (!data)
		return -1;

	if (dev)
		ret = register_rst_ctrl_with_dev(dev, data);
	else
		ret = register_rst_ctrl_with_node(np, data);

	return ret;
}
EXPORT_SYMBOL_GPL(mtk_rst_init);

void mtk_rst_remove(struct device *dev, struct device_node *np, const char *name)
{
	struct mtk_clk_rst_data *data;

	if (!np && !dev)
		return;

	data = find_rst_data(name);
	if (!data)
		return;

	/* only need to free register without dev */
	if (!dev)
		reset_controller_unregister(&data->rcdev);

}
EXPORT_SYMBOL_GPL(mtk_rst_remove);

MODULE_LICENSE("GPL");
