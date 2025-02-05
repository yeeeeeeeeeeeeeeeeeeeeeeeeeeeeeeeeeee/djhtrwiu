/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __MTK_EDP_DEBUG_H__
#define __MTK_EDP_DEBUG_H__
#include <linux/types.h>

#define VDO0_DP_INTF0_BASE	0x14017000
#define EDP_PHY_ADDRESS		0x11e10000
#define EDP_MAC_ADDRESS		0x11b70000
#define VDO0_DP_INTF0_SIZE	0x1000
#define EDP_PHY_SIZE		0x5000
#define EDP_MAC_SIZE		0x4000
#define PHY_OFFSET			0x1400
#define PHYD_DIG_LAN0_OFFSET	0x1000
#define PHYD_DIG_LAN1_OFFSET	0x1100
#define PHYD_DIG_LAN2_OFFSET	0x1200
#define PHYD_DIG_LAN3_OFFSET	0x1300

#define MTK_eDP_TRANS_P0_3400				0x3400
#define MTK_eDP_TRANS_P0_3440				0x3440
#define MTK_eDP_TRANS_P0_3478				0x3478
#define MTK_eDP_TRANS_4P_3580				0x3580

#define MTK_DP_PHY_DIG_PLL_CTL_1		(PHY_OFFSET + 0x014)
#define TPLL_SSC_EN				BIT(8)

#define MTK_DP_PHY_DIG_CTRL_00			(PHY_OFFSET + 0x030)

#define MTK_DP_PHY_DIG_BIT_RATE			(PHY_OFFSET + 0x03C)
#define BIT_RATE_RBR			0x0
#define BIT_RATE_HBR			0x1
#define BIT_RATE_HBR2			0x2
#define BIT_RATE_HBR3			0x3

#define MTK_DP_PHY_DIG_SW_RST			(PHY_OFFSET + 0x038)
#define DP_GLB_SW_RST_PHYD			BIT(0)

#define MTK_DRIVING_FORCE			0x30

#define MTK_DP_PHY_DIG_TX_CTL_0		(PHY_OFFSET + 0x44)
#define TX_LN_EN_FLDMASK				0xf0

int mtk_edp_debugfs_init(void);
void mtk_edp_debugfs_deinit(void);

#define eDPTXFUNC(fmt, arg...)		\
	pr_info("[eDPTX][%s line:%d]"pr_fmt(fmt), __func__, __LINE__, ##arg)

#define eDPTXDBG(fmt, arg...)              \
	do {                                 \
		if (mtk_edp_debug_get())                  \
			pr_info("[eDPTX]"pr_fmt(fmt), ##arg);     \
	} while (0)

#define eDPTXMSG(fmt, arg...)                                  \
		pr_info("[eDPTX]"pr_fmt(fmt), ##arg)

#define eDPTXERR(fmt, arg...)                                   \
		pr_info("[eDPTX][ERROR]"pr_fmt(fmt), ##arg)


#endif
