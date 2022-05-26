/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __LINUX_RESET_MEDIATEK_SYSCLK_H__
#define __LINUX_RESET_MEDIATEK_SYSCLK_H__

#include <linux/regmap.h>
#include <linux/reset-controller.h>
#include <linux/types.h>

#define RST_NR_PER_BANK 32

 /* Infra global controller reset set register */
#define INFRA_RST0_SET_OFFSET 0x120
#define INFRA_RST1_SET_OFFSET 0x130
#define INFRA_RST2_SET_OFFSET 0x140
#define INFRA_RST3_SET_OFFSET 0x150
#define INFRA_RST4_SET_OFFSET 0x730

enum {
	MTK_RST_ID_MT2701_ETH = 0,
	MTK_RST_ID_MT2701_G3D,
	MTK_RST_ID_MT2701_HIF,
	MTK_RST_ID_MT2701_INFRASYS,
	MTK_RST_ID_MT2701_PERICFG,
	MTK_RST_ID_MT2712_INFRA,
	MTK_RST_ID_MT2712_PERI,
	MTK_RST_ID_MT7622_ETH,
	MTK_RST_ID_MT7622_SSUSBSYS,
	MTK_RST_ID_MT7622_PCIESYS,
	MTK_RST_ID_MT7622_INFRASYS,
	MTK_RST_ID_MT7622_PERICFG,
	MTK_RST_ID_MT7629_ETHSYS,
	MTK_RST_ID_MT7629_SSUSBSYS,
	MTK_RST_ID_MT7629_PCIESYS,
	MTK_RST_ID_MT8135_INFRASYS,
	MTK_RST_ID_MT8135_PERICFG,
	MTK_RST_ID_MT8173_INFRACFG,
	MTK_RST_ID_MT8173_PERICFG,
	MTK_RST_ID_MT8183_INFRA,
	MTK_RST_ID_MT8186_INFRA_AO,
	MTK_RST_ID_MT8192_INFRA,
	MTK_RST_ID_MT8195_INFRA_AO,
	MTK_RST_ID_MAX,
};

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
	struct regmap *regmap;
	struct reset_controller_dev rcdev;
	const struct mtk_clk_rst_desc *desc;
};

int mtk_reset_init_with_node(struct device_node *np, const char *name);
void mtk_rst_remove_with_node(struct device_node *np, const char *name);

#endif /* __LINUX_RESET_MEDIATEK_SYSCLK_H__ */
