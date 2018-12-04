/*
 * Copyright (C) 2016 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See http://www.gnu.org/licenses/gpl-2.0.html for more details.
 */

#include <linux/types.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/io.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/pm_runtime.h>
#include <linux/clk.h>
#include <linux/interrupt.h>
#include <linux/of_platform.h>
#include <linux/of.h>
#include <linux/of_graph.h>
#include <linux/of_irq.h>
#include <linux/of_address.h>
#include <linux/vmalloc.h>
#ifdef CONFIG_COMPAT
#include <linux/compat.h>
#endif
#include <linux/videodev2.h>
#include <media/v4l2-common.h>
#include <media/v4l2-dev.h>
#include <media/v4l2-device.h>
#include <media/v4l2-subdev.h>
#include <media/v4l2-fwnode.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-async.h>
#include <media/media-entity.h>
#include "seninf_reg.h"
#include "seninf_drv_def.h"

#define IS_4D1C (pCsiInfo->port < CFG_CSI_PORT_0A)
#define IS_CDPHY_COMBO (pCsiInfo->port == CFG_CSI_PORT_0A ||\
		pCsiInfo->port == CFG_CSI_PORT_0B ||\
		pCsiInfo->port == CFG_CSI_PORT_0)

static struct seninf_csi_info seninfCsiInfo[CFG_CSI_PORT_MAX_NUM] = {
	{CFG_CSI_PORT_0,  SENINF_1},
	{CFG_CSI_PORT_1,  SENINF_3},
	{CFG_CSI_PORT_2,  SENINF_5},
	{CFG_CSI_PORT_0A, SENINF_1},
	{CFG_CSI_PORT_0B, SENINF_2},
};

static struct sensor_vc_info_struct SENSOR_VC_INFO[2] = {
	/* Preview mode setting */
	{
		0x02, 0x0A, 0x00, 0x08, 0x40, 0x00,
		0x00, 0x2B, 0x0500, 0x02D0, 0x00, 0x00, 0x0000, 0x0000,
		0x00, 0x00, 0x0000, 0x0000, 0x00, 0x00, 0x0000, 0x0000
	},
	/* Capture mode setting */
	{
		0x02, 0x0A, 0x00, 0x08, 0x40, 0x00,
		0x00, 0x2B, 0x1080, 0x0C40, 0x00, 0x00, 0x0000, 0x0000,
		0x01, 0x2B, 0x0100, 0x0300, 0x00, 0x00, 0x0000, 0x0000
	}
};

struct seninf {
	struct v4l2_subdev subdev;
	struct device *dev;
	struct v4l2_fwnode_endpoint ep[2];
	struct v4l2_ctrl_handler ctrl_handler;
	struct v4l2_ctrl *test_pattern;  //louis
	struct media_pad pads[NUM_PADS];
	struct clk *cam_clk, *top_mux_clk;
	unsigned int port;
	int format;
	int dpcm;
	int muxSelect;
	void __iomem *base_reg;
	void __iomem *rx_reg;
	unsigned char *mpSeninfHw;
	unsigned char *mpSeninfCtrl[SENINF_NUM];
	unsigned char *mpSeninfMux[SENINF_MUX_NUM];
	unsigned char *mpCSI2Rx[CFG_CSI_PORT_MAX_NUM];
	unsigned char *mpSeninfCSIRxConf[SENINF_NUM];
};

static int seninf_s_power(struct v4l2_subdev *sd, int on)
{
	return 0;
}


static int setSeninfTopMuxCtrl(
	struct seninf *priv,
	unsigned int seninfMuXIdx, unsigned int seninfSrc
)
{
	int ret = 0;
	void *pSeninf = priv->mpSeninfHw;

	SENINF_WRITE_REG(pSeninf, SENINF_TOP_MUX_CTRL, ((SENINF_READ_REG(pSeninf,
			 SENINF_TOP_MUX_CTRL) & (~(0xF << (seninfMuXIdx * 4)))) | ((seninfSrc & 0xF)
					 << (seninfMuXIdx * 4))));
	return ret;
}

static int __attribute__((unused)) setSeninfCamTGMuxCtrl(
	struct seninf *priv, unsigned int targetCamTG, unsigned int muxSrc
)
{
	int ret = 0;
	void *pSeninf = priv->mpSeninfHw;

	SENINF_WRITE_REG(pSeninf, SENINF_TOP_CAM_MUX_CTRL, ((SENINF_READ_REG(pSeninf,
			 SENINF_TOP_CAM_MUX_CTRL) & (~(0xF << (targetCamTG * 4)))) | ((muxSrc & 0xF)
					 << (targetCamTG * 4))));
	return ret;
}

static int setSeninfVC(struct seninf *priv, unsigned int SenInfsel,
		       unsigned int vc0Id, unsigned int vc1Id, unsigned int vc2Id,
		       unsigned int vc3Id, unsigned int vc4Id, unsigned int vc5Id)
{
	int ret = 0;
	void *pSeninf =  NULL;

	return 0; //mark temporary

	pSeninf = priv->mpSeninfCtrl[SenInfsel];

	/* General Long Packet Data Types: 0x10-0x17 */
	if ((0x10 <= (vc0Id >> 2) && (vc0Id >> 2) <= 0x17) ||
	    (0x10 <= (vc1Id >> 2) && (vc1Id >> 2) <= 0x17) ||
	    (0x10 <= (vc2Id >> 2) && (vc2Id >> 2) <= 0x17) ||
	    (0x10 <= (vc3Id >> 2) && (vc3Id >> 2) <= 0x17) ||
	    (0x10 <= (vc4Id >> 2) && (vc4Id >> 2) <= 0x17) ||
	    (0x10 <= (vc5Id >> 2) && (vc5Id >> 2) <= 0x17))
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_CTL, (1 << 12), 0x00001000);


	PK_PR_ERR("VC Data set :0x%x 0x%x\n", ((vc3Id) << 24) | ((vc2Id) << 16) | ((vc1Id) << 8) |
		  (vc0Id), (vc5Id << 8) | (vc4Id));

	/* 0x1a04_0a3c for VC0~VC3 */
	SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_DI, ((vc3Id) << 24) | ((vc2Id) << 16) |
			 ((vc1Id) << 8) | (vc0Id));
	/* 0x1a04_0af0 for VC4~VC5 */
	SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_DI_EXT, (vc5Id << 8) | (vc4Id));
	/* Clear */
	SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_DI_CTRL, 0x00);
	SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_DI_CTRL_EXT, 0x00);
	if ((vc0Id == 0) && (vc1Id == 0) && (vc2Id == 0) && (vc3Id == 0) && (vc4Id == 0) && (vc5Id == 0))
		return ret;

	if ((vc0Id & 0xfc) != 0) {
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_DI_CTRL, ((1 << 0) | (1 << 1)), 0x00000007);
	}
	if ((vc1Id & 0xfc) != 0) {
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_DI_CTRL, ((1 << 8) | (1 << 9)), 0x00000700);
	}
	if ((vc2Id & 0xfc) != 0) {
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_DI_CTRL, ((1 << 16) | (1 << 17)), 0x00070000);
	}
	if ((vc3Id & 0xfc) != 0) {
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_DI_CTRL, ((1 << 24) | (1 << 25)), 0x07000000);
	}
	if ((vc4Id & 0xfc) != 0) {
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_DI_CTRL_EXT, ((1 << 0) | (1 << 1)), 0x00000007);
	}
	if ((vc5Id & 0xfc) != 0) {
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_DI_CTRL_EXT, ((1 << 8) | (1 << 9)), 0x00000700);
	}
	PK_PR_ERR("VC Data(0x%x,0x%x), VC Ctrl(0x%x,0x%x)",
		  SENINF_READ_REG(pSeninf, SENINF1_CSI2_DI), SENINF_READ_REG(pSeninf, SENINF1_CSI2_DI_EXT),
		  SENINF_READ_REG(pSeninf, SENINF1_CSI2_DI_CTRL),
		  SENINF_READ_REG(pSeninf, SENINF1_CSI2_DI_CTRL_EXT));
	return ret;
}


static int setSeninfMuxCtrl(
	struct seninf *priv,
	unsigned int mux, unsigned int hsPol, unsigned int vsPol,
	unsigned int inSrcTypeSel, unsigned int inDataType,
	unsigned int PixelMode
)
{
	int ret = 0;
	void *pSeninf = priv->mpSeninfMux[mux];

	unsigned int temp = 0;

	SENINF_WRITE_MASTER(pSeninf, SENINF1_MUX_CTRL, (inSrcTypeSel << 12), 0x0000F000);
	temp = (inSrcTypeSel == TEST_MODEL) ? 0 : 1;
	SENINF_WRITE_MASTER(pSeninf, SENINF1_MUX_CTRL_EXT, (temp << 0), 0x00000003);
	if (PixelMode == 1) { /*2 Pixel*/
		SENINF_WRITE_MASTER(pSeninf, SENINF1_MUX_CTRL_EXT, (0 << 4), 0x00000010);
		SENINF_WRITE_MASTER(pSeninf, SENINF1_MUX_CTRL, (1 << 8), 0x00000100);

	} else if (PixelMode == 2) { /* 4 Pixel*/
		SENINF_WRITE_MASTER(pSeninf, SENINF1_MUX_CTRL_EXT, (1 << 4), 0x00000010);
		SENINF_WRITE_MASTER(pSeninf, SENINF1_MUX_CTRL, (0 << 8), 0x00000100);
	} else { /* 1 pixel*/
		SENINF_WRITE_MASTER(pSeninf, SENINF1_MUX_CTRL_EXT, (0 << 4), 0x00000010);
		SENINF_WRITE_MASTER(pSeninf, SENINF1_MUX_CTRL, (0 << 8), 0x00000100);
	}

	if (inDataType != JPEG_FMT)
		SENINF_WRITE_MASTER(pSeninf, SENINF1_MUX_CTRL, (2 << 28), 0x30000000);
	else
		SENINF_WRITE_MASTER(pSeninf, SENINF1_MUX_CTRL, (0 << 28), 0x30000000);

	if ((inSrcTypeSel == CSI2) || (inSrcTypeSel >= MIPI_SENSOR)) {
		if (inDataType != JPEG_FMT) { /*Need to use Default for New design*/
			SENINF_WRITE_MASTER(pSeninf, SENINF1_MUX_CTRL, ((0x1B << 22) | (0x1F << 16)), 0x0FFF0000);
		} else {
			SENINF_WRITE_MASTER(pSeninf, SENINF1_MUX_CTRL, ((0x18 << 22) | (0x1E << 16)), 0x0FFF0000);
		}
	}

	SENINF_WRITE_MASTER(pSeninf, SENINF1_MUX_CTRL, ((hsPol << 10) | (vsPol << 9)), 0x00000600);

	temp = SENINF_READ_REG(pSeninf, SENINF1_MUX_CTRL);
	SENINF_WRITE_REG(pSeninf, SENINF1_MUX_CTRL, temp | 0x3);
	SENINF_WRITE_REG(pSeninf, SENINF1_MUX_CTRL, temp & 0xFFFFFFFC);

	return ret;
}

static int enableMUX(struct seninf *priv, unsigned int mux)
{
	void *pSeninf = priv->mpSeninfMux[mux];

	SENINF_WRITE_MASTER(pSeninf, SENINF1_MUX_CTRL, (1 << 31), 0x80000000);
	return 0;
}

static struct seninf_csi_info *getCSIInfo(struct seninf *priv, unsigned int mipiPort)
{
	int i;

	for (i = 0; i < CFG_CSI_PORT_MAX_NUM; i++) {
		if (seninfCsiInfo[i].port == mipiPort)
			return &seninfCsiInfo[i];
	}

	return NULL;
}

static int setSeninfCsiMipi(struct seninf *priv, struct seninf_csi_mipi *pCsiMipi)
{
	int ret = 0;
	void *pSeninf = NULL;
	void *pSeninf_base = priv->mpSeninfHw;
	void *pMipirx = NULL;
	void *pMipiRx_base = priv->mpCSI2Rx[CFG_CSI_PORT_0];
	void *pMipiRxConf = NULL;
	struct seninf_csi_info *pCsiInfo = pCsiMipi->pCsiInfo;
	unsigned int CalSel;
	unsigned int temp = 0;

	PK_DBG("IS_CDPHY_COMBO(%d) IS_4D1C(%d) csi_type(%d) port(%d) enable(%d)\n",
	       IS_CDPHY_COMBO, IS_4D1C, pCsiMipi->csi_type, pCsiInfo->port, pCsiMipi->enable);

	pMipirx = priv->mpCSI2Rx[pCsiInfo->port];
	pSeninf = priv->mpSeninfCtrl[pCsiInfo->seninf];
	pMipiRxConf = priv->mpSeninfCSIRxConf[pCsiInfo->seninf];

	if (pCsiInfo->port == CFG_CSI_PORT_1) {
		SENINF_WRITE_MASTER(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI1, ((0 << 0) | (2 << 8) |
			(pCsiMipi->enable << 31)), 0x80000701);
		CalSel = 1;
	} else if (pCsiInfo->port == CFG_CSI_PORT_2) {
		SENINF_WRITE_MASTER(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI2, ((0 << 0) | (2 << 8) |
			(pCsiMipi->enable << 31)), 0x80000701);
		CalSel = 2;
	} else if (pCsiInfo->port == CFG_CSI_PORT_0) {
		CalSel = 0;
		SENINF_WRITE_MASTER(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0, ((0 << 0) | (2 << 8) |
			(pCsiMipi->enable << 31)), 0x80000701);
	} else if (pCsiInfo->port == CFG_CSI_PORT_0A) {
		CalSel = 0;
		SENINF_WRITE_MASTER(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0,
				    ((0 << 1) | (1 << 8) | (1 << 12) | (pCsiMipi->enable << 31)), 0x80003701);
	} else if (pCsiInfo->port == CFG_CSI_PORT_0B) {
		CalSel = 0;
		SENINF_WRITE_MASTER(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0,
				    ((0 << 1) | (1 << 8) | (1 << 12) | (pCsiMipi->enable << 31)), 0x80003701);
	} else {
		PK_PR_ERR("unsupported CSI configuration\n"); /*should never here, handle as SENINF_CSI2_IP_0 */
		CalSel = 0;
		SENINF_WRITE_MASTER(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0, ((0 << 0) | (2 << 8) |
			(pCsiMipi->enable << 31)), 0x80000701);
	}

	/*First Enable Sensor interface and select pad (0x1a04_0200)*/
	SENINF_WRITE_MASTER(pSeninf, SENINF1_CTRL, pCsiMipi->enable << 0, 0x00000001);
	SENINF_WRITE_MASTER(pSeninf, SENINF1_CTRL, pCsiMipi->padSel << 28, 0x70000000);

	if ((pCsiMipi->csi_type == CSI2_1_5G) || (pCsiMipi->csi_type == CSI2_2_5G)) {
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CTRL, 0 << 12, 0x0000F000);
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CTRL_EXT, (pCsiMipi->enable << 6) | (0 << 5), 0x00000060);
	}
	if (!pCsiMipi->enable) {
		SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_CTL, SENINF_READ_REG(pSeninf, SENINF1_CSI2_CTL) & 0xFFFFFFE0);
		/* disable mipi BG */
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0A, (0 << 3) | (0 << 2), 0x0000000C);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0B, (0 << 3) | (0 << 2), 0x0000000C);
		return ret;
	}

	if (pCsiMipi->csi_type != CSI2_2_5G_CPHY) { /* Dphy */
		/* set analog phy mode to DPHY */
		if (IS_CDPHY_COMBO)
			SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0A, (0 << 0), 0x00000001);

		if (IS_4D1C) { /* 4D1C (MIPIRX_ANALOG_A_BASE) = 0x00001A42 */
			SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0A, (0 << 5) | (1 << 6) | (0 << 8) | (1 << 9) |
				(1 << 11) | (1 << 12), 0x00001B60);
		} else {/*(MIPIRX_ANALOG_BASE) = 0x102;*/
			SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0A, (0 << 5) | (0 << 6) | (1 << 8) | (0 << 9) |
				(0 << 11) | (0 << 12), 0x00001B60);
		}
		if (IS_CDPHY_COMBO)
			SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0B, (0 << 0), 0x00000001);

		if (IS_4D1C) {/*only 4d1c need set CSIB (MIPIRX_ANALOG_B_BASE) = 0x00001242*/
			SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0B, (0 << 5) | (1 << 6) | (0 << 8) | (1 << 9) |
				(0 << 11) | (1 << 12), 0x00001B60);
		} else {/*(MIPIRX_ANALOG_BASE) = 0x102;*/
			SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0B, (0 << 6) | (1 << 8) | (1 << 9) | (0 << 11) |
				(0 << 12), 0x00001B40);
		}
		/* byte clock invert*/
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANAA8_CSI0A, (1 << 0) | (1 << 1) | (1 << 2), 0x00000007);
		if (IS_4D1C) {
			SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANAA8_CSI0B, (1 << 0) | (1 << 1) | (1 << 2), 0x00000007);
		}
		/*start ANA EQ tuning*/
		if (IS_CDPHY_COMBO) {
			SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA18_CSI0A, (1 << 4) | (1 << 6), 0x000000F0);
			SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA1C_CSI0A, (1 << 20) | (1 << 22), 0x00F00000);
			SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA20_CSI0A, (1 << 20) | (1 << 22), 0x00F00000);



			if (IS_4D1C) { /* 4d1c */
				SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA18_CSI0B, (1 << 4) | (1 << 6), 0x000000F0);
				SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA1C_CSI0B, (1 << 20) | (1 << 22), 0x00F00000);
				SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA20_CSI0B, (1 << 20) | (1 << 22), 0x00F00000);
			}
		} else {
			void *pDphy_ana_base = pMipirx;
			SENINF_WRITE_MASTER(pDphy_ana_base, MIPI_RX_ANA18_CSI1A, (1 << 4) | (1 << 6) |
				(1 << 20) |	(1 << 22), 0x00F000F0);
			SENINF_WRITE_MASTER(pDphy_ana_base, MIPI_RX_ANA1C_CSI1A, (1 << 4) | (1 << 6), 0x000000F0);

			if (IS_4D1C) { /* 4d1c */
				SENINF_WRITE_MASTER(pDphy_ana_base, MIPI_RX_ANA18_CSI1B, (1 << 4) | (1 << 6) |
					(1 << 20) |	(1 << 22), 0x00F000F0);
				SENINF_WRITE_MASTER(pDphy_ana_base, MIPI_RX_ANA1C_CSI1B, (1 << 4) |
					(1 << 6), 0x000000F0);
			}
		}
		/*end ANA EQ tuning*/
		SENINF_WRITE_REG(pMipiRx_base, MIPI_RX_ANA40_CSI0A, 0x90);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA24_CSI0A, (0x40 << 24), 0xFF000000);
		if (IS_4D1C)
			SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA24_CSI0B, (0x40 << 24), 0xFF000000);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_WRAPPER80_CSI0A, (0 << 16), 0x00030000);
		if (IS_4D1C)
			SENINF_WRITE_MASTER(pMipirx, MIPI_RX_WRAPPER80_CSI0B, (0 << 16), 0x00030000);
#ifdef CSI2_EFUSE_SET
		/*Read Efuse value : termination control registers*/
		Efuse(CalSel);
#endif
		/*ANA power on*/
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0A, (1 << 3), 0x00000008);
		if (IS_4D1C)
			SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0B, (1 << 3), 0x00000008);
		udelay(30);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0A, (1 << 3), 0x00000008);
		if (IS_4D1C)
			SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0B, (1 << 2), 0x00000004);
		udelay(1);
#ifdef CSI2_SW_OFFSET_CAL
		PK_DBG("CSI offset calibration start");
		if (IS_CDPHY_COMBO) {
			SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA18_CSI0A, (1 << 0), 0x00000001);
			SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA1C_CSI0A, (1 << 0), 0x00000001);
			SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA20_CSI0A, (1 << 0), 0x00000001);

			if (IS_4D1C) {
				SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA18_CSI0B, (1 << 0), 0x00000001);
				SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA1C_CSI0B, (1 << 0), 0x00000001);
				SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA20_CSI0B, (1 << 0), 0x00000001);
			}
		} else {
			void *pDphy_ana_base = pMipirx;

			SENINF_WRITE_MASTER(pDphy_ana_base, MIPI_RX_ANA18_CSI1A, (1 << 0) |
				(1 << 16), 0x00010001);
			SENINF_WRITE_MASTER(pDphy_ana_base, MIPI_RX_ANA1C_CSI1A, (1 << 0), 0x00000001);
			if (IS_4D1C) {
				SENINF_WRITE_MASTER(pDphy_ana_base, MIPI_RX_ANA18_CSI1B, (1 << 0) |
					(1 << 16), 0x00010001);
				SENINF_WRITE_MASTER(pDphy_ana_base, MIPI_RX_ANA1C_CSI1B, (1 << 0), 0x00000001);
			}
		}
		udelay(1);
		int status = 0;
		int i = 0;

		while (1) {
			status = SENINF_READ_REG(pMipirx, MIPI_RX_ANA48_CSI0A);
			if ((IS_CDPHY_COMBO) &&
			    (status & (1 << 0)) && (status & (1 << 3)) && (status & (1 << 5)))
				break;
			else if ((status & (1 << 3)) && (status & (1 << 4)) && (status & (1 << 5)))
				break;

			PK_DBG("CSIA offset calibration ongoing");
			i++;
			if (i > 100) {
				PK_DBG("CSIA offset calibration timeout");
				break;
			}
			udelay(30);
		}
		if (IS_4D1C) {
			i = 0;
			status = 0;
			while (1) {
				status = SENINF_READ_REG(pMipirx, MIPI_RX_ANA48_CSI0B);
				if ((IS_CDPHY_COMBO) &&
				    (status & (1 << 0)) && (status & (1 << 3)) && (status & (1 << 5)))
					break;
				else if ((status & (1 << 3)) && (status & (1 << 4)) && (status & (1 << 5)))
					break;

				PK_DBG("CSIB offset calibration ongoing");
				i++;
				if (i > 100) {
					PK_DBG("CSIB offset calibration timeout");
					break;
				}
				udelay(30);
			}
		}
		PK_DBG("CSI offset calibration end MIPI_RX_ANA48_CSI0A 0x%x, MIPI_RX_ANA48_CSI0B 0x%x",
		       SENINF_READ_REG(pMipirx, MIPI_RX_ANA48_CSI0A),
		       SENINF_READ_REG(pMipirx, MIPI_RX_ANA48_CSI0B));
#endif
		if (IS_4D1C) { /* 4d1c (MIPIRX_CONFIG_CSI_BASE) =0xC9000000; */
			SENINF_WRITE_MASTER(pMipiRxConf, MIPI_RX_CON24_CSI0, (1 << 24) | (2 << 26) |
				(0 << 28) | (3 << 30), 0xFF000000);
		} else { /* 2d1c (MIPIRX_CONFIG_CSI_BASE) =0xE4000000; */
			SENINF_WRITE_MASTER(pMipiRxConf, MIPI_RX_CON24_CSI0, (0 << 24) | (1 << 26) |
				(2 << 28) | (3 << 30), 0xFF000000);
		}
		PK_DBG("pCsiMipi->CSI2_IP %d, MIPI_RX_CON24_CSI0 0x%x",
		       pCsiInfo->port, SENINF_READ_REG(pMipiRxConf, MIPI_RX_CON24_CSI0));
		udelay(30);
		/*D-PHY SW Delay Line calibration*/
	} else { /*Cphy  setting for CSI0 */
		/* byte clock invert*/
		int status = 0;
		int i = 0;

		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANAA8_CSI0A, (1 << 0) | (1 << 2), 0x00000005);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANAA8_CSI0B, (1 << 0) | (1 << 2), 0x00000005);
		/*EQ Power to Enhance Speed*/
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA18_CSI0A, (1 << 6) | (1 << 22), 0x00C000C0);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA1C_CSI0A, (1 << 6) | (1 << 22), 0x00C000C0);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA20_CSI0A, (1 << 6) | (1 << 22), 0x00C000C0);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA18_CSI0B, (1 << 6) | (1 << 22), 0x00C000C0);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA1C_CSI0B, (1 << 6) | (1 << 22), 0x00C000C0);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA20_CSI0B, (1 << 6) | (1 << 22), 0x00C000C0);

		/*CDR register setting*/

		*((int *)(priv->mpCSI2Rx[pCsiInfo->port] + 0x30)) = 0x06040404;
		*((int *)(priv->mpCSI2Rx[pCsiInfo->port] + 0x3c)) = 0x06040404;
		*((int *)(priv->mpCSI2Rx[pCsiInfo->port] + 0x34)) = 0x1;
		*((int *)(priv->mpCSI2Rx[pCsiInfo->port] + 0x28)) = 0x1;


		*((int *)(priv->mpCSI2Rx[pCsiInfo->port] + 0x1030)) = 0x06040404;
		*((int *)(priv->mpCSI2Rx[pCsiInfo->port] + 0x103c)) = 0x06040404;
		*((int *)(priv->mpCSI2Rx[pCsiInfo->port] + 0x1034)) = 0x1;
		*((int *)(priv->mpCSI2Rx[pCsiInfo->port] + 0x1028)) = 0x1;

		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0A,
				    (1 << 0) | (0 << 5) | (0 << 6) | (0 << 8) | (0 << 9) | (0 < 11) |
				    (0 < 12), 0x00001B61);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0B,
				    (1 << 0) | (0 << 5) | (0 << 6) | (0 << 8) | (0 << 9) | (0 < 11) |
				    (0 < 12), 0x00001B61);

#ifdef CSI2_EFUSE_SET
		/*Read Efuse value : termination control registers*/
		Efuse(CalSel);
#endif
		/*Power on DPHY*/
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0A, (1 << 3), 0x00000008);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0B, (1 << 3), 0x00000008);
		udelay(30);
		/*Enable LPF*/
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0A, (1 << 2), 0x00000004);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0B, (1 << 2), 0x00000004);
		udelay(1);
		/*offset calibration*/
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA18_CSI0A, (1 << 0) | (1 << 16), 0x00010001);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA1C_CSI0A, (1 << 0) | (1 << 16), 0x00010001);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA20_CSI0A, (1 << 0) | (1 << 16), 0x00010001);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA18_CSI0B, (1 << 0) | (1 << 16), 0x00010001);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA1C_CSI0B, (1 << 0) | (1 << 16), 0x00010001);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA20_CSI0B, (1 << 0) | (1 << 16), 0x00010001);


		udelay(1);
		while (1) {
			status = SENINF_READ_REG(pMipirx, MIPI_RX_ANA48_CSI0A);
			if ((status & 0x3f) == 0x3f)
				break;
			i++;
			if (i > 100) {
				PK_DBG("CSIA offset calibration timeout");
				break;
			}
			udelay(30);
		}

		i = 0;
		status = 0;
		while (1) {
			status = SENINF_READ_REG(pMipirx, MIPI_RX_ANA48_CSI0B);
			if ((status & 0x3f) == 0x3f)
				break;
			i++;
			if (i > 100) {
				PK_DBG("CSIB offset calibration timeout");
				break;
			}
			udelay(30);
		}
	}
	/* End of CSI MIPI */
	/* DPCM Enable */
	SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_DPCM, 1 << ((pCsiMipi->dpcm == 0x2a)
			 ? 15 : ((pCsiMipi->dpcm & 0xF) + 7)));

	PK_DBG("CSI2-%d (cnt:%d) LaneNum:%d NCSI2_EN:%d HeadOrder:%d dpcm:%d\n",
	       CalSel, SENINF_SETTLE_DELAY, (int)(pCsiMipi->dlaneNum + 1),
	       (int)pCsiMipi->enable, (int)pCsiMipi->dataheaderOrder, (int)pCsiMipi->dpcm);

	/*Settle delay*/
	SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_LNRD_TIMING, (SENINF_SETTLE_DELAY << 8), 0x0000FF00);
	/*CSI2 control*/
	if (pCsiMipi->csi_type != CSI2_2_5G_CPHY) { /*DPhy*/
		SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_CTL, (SENINF_READ_REG(pSeninf, SENINF1_CSI2_CTL)
				 | (pCsiMipi->dataheaderOrder << 16) | (pCsiMipi->enable << 4) | (((1 <<
						 (pCsiMipi->dlaneNum + 1)) - 1))));
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_RESYNC_MERGE_CTL, (0 << 10) | (0 << 11) |
			(3 << 0), 0x00000C07);
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_MODE, (0 << 0) | (0 << 8), 0x000007FF);
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_DPHY_SYNC, (0xff00 << 0) |
			(0x001d << 16), 0xFFFFFFFF);
		SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_SPARE0,
				 SENINF_READ_REG(pSeninf, SENINF1_CSI2_SPARE0) & 0xFFFFFFFE);
	} else { /*CPhy*/
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_LNRD_TIMING, (0 << 0), 0x000000FF);
		SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_CTL, (SENINF_READ_REG(pSeninf,
				 SENINF1_CSI2_CTL) | pCsiMipi->dataheaderOrder << 16));
		temp =
			(pCsiMipi->dlaneNum == SENSOR_MIPI_1_LANE) ? 1 :
			(pCsiMipi->dlaneNum == SENSOR_MIPI_2_LANE) ? 2 :
			(pCsiMipi->dlaneNum == SENSOR_MIPI_3_LANE) ? 4 : 5;
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_MODE, (temp << 8), 0x00000700);
		temp = pCsiMipi->dlaneNum >= SENSOR_MIPI_1_LANE;
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_CTRL_TRIO_CON, (temp << 0), 0x00000001);
		temp = pCsiMipi->dlaneNum >= SENSOR_MIPI_2_LANE;
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_CTRL_TRIO_CON, (temp << 2), 0x00000004);
		temp = pCsiMipi->dlaneNum >= SENSOR_MIPI_3_LANE;
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_CTRL_TRIO_CON, (temp << 4), 0x00000010);
		temp = pCsiMipi->dlaneNum >= SENSOR_MIPI_4_LANE;
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_CTRL_TRIO_CON, (temp << 6), 0x00000040);
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_MODE, (0x2 << 0), 0x000000FF);
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_RESYNC_MERGE_CTL, (3 << 0) | (0 << 10) |
			(1 << 11), 0x00000C07);
		SENINF_WRITE_MASTER(pSeninf, SENINF1_SYNC_RESYNC_CTL, (1 << 0), 0x00000007);
		SENINF_WRITE_MASTER(pSeninf, SENINF1_POST_DETECT_CTL, (1 << 1), 0x00000002);

		SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_SPARE0,
			SENINF_READ_REG(pSeninf, SENINF1_CSI2_SPARE0) | 0x1);
	}

	SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_CTL, (0 << 27) | (0 << 7) |
		(1 << 25), 0x0A000080);
	SENINF_WRITE_MASTER(pSeninf, SENINF1_CSI2_HS_TRAIL, (SENINF_HS_TRAIL_PARAMETER << 0),
		0x000000FF);

	/* set debug port to output packet number */
	SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_DGB_SEL, 0x8000001A);
	/*Enable CSI2 IRQ mask*/
	SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_INT_EN, 0xFFFFFFFF); /* turn on all interrupt */
	/*write clear CSI2 IRQ*/
	SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_INT_STATUS, 0xFFFFFFFF);
	/*Enable CSI2 Extend IRQ mask*/
	SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_INT_EN_EXT, 0x0000001f);/* turn on all interrupt */

	SENINF_WRITE_MASTER(pSeninf, SENINF1_CTRL, (1 << 7), 0x00000080);
	udelay(1);
	SENINF_WRITE_MASTER(pSeninf, SENINF1_CTRL, (0 << 7), 0x00000080);


	return ret;
}


static int powerOff(struct seninf *priv, void *pCsi)
{
	int ret = 0;
	struct seninf_csi_mipi *pCsiMipi = (struct seninf_csi_mipi *)pCsi;
	struct seninf_csi_info *pCsiInfo = pCsiMipi->pCsiInfo;
	void *pMipirx = priv->mpCSI2Rx[pCsiInfo->port];
	void *pSeninf = priv->mpSeninfCtrl[pCsiInfo->seninf];

	/* disable CSI2(2.5G) first*/
	SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_CTL,
	SENINF_READ_REG(pSeninf, SENINF1_CSI2_CTL) & 0xFFFFFFE0);
	/* disable mipi BG */
	switch (pCsiInfo->port) {
	case CFG_CSI_PORT_0A:
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0A, (0 << 3) | (0 << 2), 0x0000000C);
		break;
	case CFG_CSI_PORT_0B:
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0B, (0 << 3) | (0 << 2), 0x0000000C);
		break;
	default:
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0A, (0 << 3) | (0 << 2), 0x0000000C);
		SENINF_WRITE_MASTER(pMipirx, MIPI_RX_ANA00_CSI0B, (0 << 3) | (0 << 2), 0x0000000C);
		break;
	}

	return ret;
}


#if 1
static int map_fmt(struct seninf *priv)
{
	int fmtidx = 0;

	switch (priv->format) {
	case MEDIA_BUS_FMT_SBGGR8_1X8:
	case MEDIA_BUS_FMT_SGBRG8_1X8:
	case MEDIA_BUS_FMT_SGRBG8_1X8:
	case MEDIA_BUS_FMT_SRGGB8_1X8:
		fmtidx = 0;
		priv->dpcm = 0;
		break;
	case MEDIA_BUS_FMT_SGRBG10_1X10:
	case MEDIA_BUS_FMT_SRGGB10_1X10:
	case MEDIA_BUS_FMT_SBGGR10_1X10:
	case MEDIA_BUS_FMT_SGBRG10_1X10:
		fmtidx = 1;
		priv->dpcm = 0;
		break;
	case MEDIA_BUS_FMT_SGRBG10_DPCM8_1X8:
	case MEDIA_BUS_FMT_SRGGB10_DPCM8_1X8:
	case MEDIA_BUS_FMT_SBGGR10_DPCM8_1X8:
	case MEDIA_BUS_FMT_SGBRG10_DPCM8_1X8:
		fmtidx = 1;
		priv->dpcm = 1;
		break;
	case MEDIA_BUS_FMT_SBGGR12_1X12:
	case MEDIA_BUS_FMT_SGBRG12_1X12:
	case MEDIA_BUS_FMT_SGRBG12_1X12:
	case MEDIA_BUS_FMT_SRGGB12_1X12:
		fmtidx = 2;
		priv->dpcm = 0;
		break;
	case MEDIA_BUS_FMT_UYVY8_1X16:
	case MEDIA_BUS_FMT_VYUY8_1X16:
	case MEDIA_BUS_FMT_YUYV8_1X16:
	case MEDIA_BUS_FMT_YVYU8_1X16:
		fmtidx = 3;
		priv->dpcm = 0;
		break;
	default:
		WARN(1, "CSI2: pixel format %08x unsupported!\n",
		     priv->format);
	}
	return fmtidx;
}
#endif

static int seninf_set_fmt(struct v4l2_subdev *sd, struct v4l2_subdev_pad_config *cfg,
							struct v4l2_subdev_format *fmt)
{
	struct seninf *priv = container_of(sd, struct seninf, subdev);
	priv->format = fmt->format.code;
	PK_DBG("priv->format 0x%x", priv->format);
	return 0;
}

static int seninf_s_stream(struct v4l2_subdev *sd, int on)
{
	struct seninf *priv = container_of(sd, struct seninf, subdev);
	int ret = 0;
	struct seninf_csi_mipi csiMipi;
	unsigned int inDataType = RAW_10BIT_FMT;
	struct sensor_vc_info_struct vcInfo;
	unsigned int muxSelect;
	unsigned int pixelMode = ONE_PIXEL_MODE;
	struct seninf_csi_info *pCsiInfo;
	unsigned int port;
	unsigned int seninfSrc;

	unsigned char SensorHsyncPolarity = SENSOR_CLOCK_POLARITY_LOW;
	unsigned char SensorVsyncPolarity = SENSOR_CLOCK_POLARITY_LOW;
	unsigned char SensorPacketECCOrder = 1;
	unsigned char SensorMIPILaneNumber =  priv->ep[priv->port].bus.mipi_csi2.num_data_lanes;
	unsigned int MIPIsensorType = MIPI_OPHY_NCSI2;
	void *pSeninf = priv->mpSeninfHw;

	priv->muxSelect = muxSelect = 0; /* seninfMUXArbitration */
	port = priv->port;
	pCsiInfo = getCSIInfo(priv, port);
	seninfSrc = pCsiInfo->seninf;
	PK_DBG("seninf pCsiInfo->seninf(%d) port(%d)\n", pCsiInfo->seninf, pCsiInfo->port);

	/*configureMipi*/
	csiMipi.enable          = 1;
	csiMipi.dataheaderOrder = SensorPacketECCOrder;
	csiMipi.dlaneNum        = SensorMIPILaneNumber - 1;
	csiMipi.csi_type        = (MIPIsensorType == MIPI_CPHY) ? CSI2_2_5G_CPHY : CSI2_2_5G;
	csiMipi.pCsiInfo        = pCsiInfo;

	csiMipi.padSel = PAD_10BIT;
	csiMipi.dpcm = 0;
	inDataType = (unsigned int)map_fmt(priv);
	csiMipi.dpcm = priv->dpcm;

	if (on) {
		/* Configure timestamp */
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CTRL, (1 << 0), 0x00000001);
		SENINF_WRITE_MASTER(pSeninf, SENINF1_CTRL_EXT, (1 << 6), 0x00000040);
		SENINF_WRITE_REG(pSeninf, SENINF_TG1_TM_STP, SENINF_TIMESTAMP_STEP);
		memcpy((void *)&vcInfo, (void *)&SENSOR_VC_INFO[0],
		       sizeof(struct sensor_vc_info_struct));

		ret = setSeninfVC(
			      priv,
			      pCsiInfo->seninf,
			      (vcInfo.VC0_DataType << 2) | (vcInfo.VC0_ID & 0x03),
			      (vcInfo.VC1_DataType << 2) | (vcInfo.VC1_ID & 0x03),
			      (vcInfo.VC2_DataType << 2) | (vcInfo.VC2_ID & 0x03),
			      (vcInfo.VC3_DataType << 2) | (vcInfo.VC3_ID & 0x03),
			      (vcInfo.VC4_DataType << 2) | (vcInfo.VC4_ID & 0x03),
			      (vcInfo.VC5_DataType << 2) | (vcInfo.VC5_ID & 0x03));

		setSeninfCsiMipi(priv, (struct seninf_csi_mipi *)&csiMipi);

		enableMUX(priv, muxSelect);
		setSeninfMuxCtrl(priv, muxSelect,
				 SensorHsyncPolarity ? 0 : 1,
				 SensorVsyncPolarity ? 0 : 1,
				 MIPI_SENSOR,
				 inDataType,
				 pixelMode);

		setSeninfTopMuxCtrl(priv, muxSelect, seninfSrc);
		SENINF_WRITE_REG(pSeninf, SENINF_TOP_CAM_MUX_CTRL, 0x0);
	} else {
		powerOff(priv, &csiMipi);
	}
	return 0;
};

static const struct v4l2_subdev_pad_ops seninf_subdev_pad_ops = {
	.set_fmt = seninf_set_fmt,
};

static const struct v4l2_subdev_video_ops seninf_subdev_video_ops = {
	.s_stream = seninf_s_stream,
};

static struct v4l2_subdev_core_ops seninf_subdev_core_ops = {
	.s_power	= seninf_s_power,
};

static struct v4l2_subdev_ops seninf_subdev_ops = {
	.video	= &seninf_subdev_video_ops,
	.core	= &seninf_subdev_core_ops,
	.pad	= &seninf_subdev_pad_ops,
};

static int seninf_link_setup(struct media_entity *entity,
			     const struct media_pad *local,
			     const struct media_pad *remote, u32 flags)
{
	struct v4l2_subdev *sd;
	struct seninf *priv;

	sd = media_entity_to_v4l2_subdev(entity);
	priv = v4l2_get_subdevdata(sd);
	PK_DBG("@1 mtk_seninf: remote %d(%d), local %d(%d)", remote->entity->graph_obj.id,
		remote->index, local->entity->graph_obj.id, local->index);
	PK_DBG("local->flags %d flags %d", local->flags, flags);
	//link seninf-p1
	if ((local->flags & MEDIA_PAD_FL_SOURCE) &&
	    (flags & MEDIA_LNK_FL_ENABLED)) {
		PK_DBG("set seninf port %d", local->index);
		priv->muxSelect = local->index;
		//switch(local->index)	//select TG Mux
	}

	if ((local->flags & MEDIA_PAD_FL_SINK) &&
	    (flags & MEDIA_LNK_FL_ENABLED)) {
		PK_DBG("link sensor-seninf");
		priv->port = local->index;
	}
	//seninf internal use force enable create link

	return 0;
}

static const struct media_entity_operations seninf_media_ops = {
	.link_setup = seninf_link_setup,
	.link_validate = v4l2_subdev_link_validate,
};

#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
static int seninf_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct seninf *priv = container_of(sd, struct seninf, subdev);
	int ret = 0;

	ret = pm_runtime_get_sync(priv->dev);
	if (ret < 0)
		dev_err(priv->dev, "Failed to pm_runtime_get_sync: %d\n", ret);

	clk_prepare_enable(priv->cam_clk);
	clk_prepare_enable(priv->top_mux_clk);
	return 0;
}

static int seninf_close(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct seninf *priv = container_of(sd, struct seninf, subdev);

	clk_disable_unprepare(priv->top_mux_clk);
	clk_disable_unprepare(priv->cam_clk);
	pm_runtime_put(priv->dev);
	return 0;
}
#endif


#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
static const struct v4l2_subdev_internal_ops seninf_internal_ops = {
	.open = seninf_open,
	.close = seninf_close,
};
#endif

static irqreturn_t seninf_irq(int Irq, void *DeviceId)
{
#if 0
	seninf_dump_reg();
#endif
	return IRQ_HANDLED;
}

static int seninf_enable_test_pattern(struct seninf *priv, u32 pattern)
{
	void *pSeninf = priv->mpSeninfHw;

	switch (pattern) {
	case TEST_DISABLED:
	case TEST_PATTERN_MODE:
		break;
	case TEST_DEBUG_MODE:
		/*Sensor Interface Control */
		PK_DBG("SENINF_CSI2_CTL SENINF1(0x%x), SENINF2(0x%x), SENINF3(0x%x), SENINF5(0x%x)\n",
		       SENINF_READ_REG(pSeninf, SENINF1_CSI2_CTL), SENINF_READ_REG(pSeninf, SENINF2_CSI2_CTL),
		       SENINF_READ_REG(pSeninf, SENINF3_CSI2_CTL), SENINF_READ_REG(pSeninf, SENINF5_CSI2_CTL));

		do {
			/*read width/height*/
			/*read interrupt status*/
			PK_DBG("SENINF1_IRQ(0x%x), SENINF2_IRQ(0x%x), SENINF3_IRQ(0x%x), SENINF5_IRQ(0x%x),\n",
			       SENINF_READ_REG(pSeninf, SENINF1_CSI2_INT_STATUS),
			       SENINF_READ_REG(pSeninf, SENINF2_CSI2_INT_STATUS),
			       SENINF_READ_REG(pSeninf, SENINF3_CSI2_INT_STATUS),
			       SENINF_READ_REG(pSeninf, SENINF5_CSI2_INT_STATUS));
			/*Mux1 */
			PK_DBG("SENINF1_MUX_CTRL(0x%x), SENINF1_MUX_INTSTA(0x%x), SENINF1_MUX_DEBUG_2(0x%x)\n",
			       SENINF_READ_REG(pSeninf, SENINF1_MUX_CTRL),
			       SENINF_READ_REG(pSeninf, SENINF1_MUX_INTSTA),
			       SENINF_READ_REG(pSeninf, SENINF1_MUX_DEBUG_2));
			if (SENINF_READ_REG(pSeninf, SENINF1_MUX_INTSTA) & 0x1) {
				SENINF_WRITE_REG(pSeninf, SENINF1_MUX_INTSTA, 0xffffffff);
				udelay(SENINF_DRV_DEBUG_DELAY);
				PK_DBG("reset overrun, MUX_CTRL(0x%x), MUX_INTSTA(0x%x), MUX_DEBUG_2(0x%x)\n",
				       SENINF_READ_REG(pSeninf, SENINF1_MUX_CTRL),
				       SENINF_READ_REG(pSeninf, SENINF1_MUX_INTSTA),
				       SENINF_READ_REG(pSeninf, SENINF1_MUX_DEBUG_2));
			}

		} while (0);
		break;
	default:
		dev_warn(priv->dev, "%s Unhandled testcase:%d\n", __func__, pattern);
		break;
	}

	return 0;
}


static int seninf_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct seninf *priv = container_of(ctrl->handler,
					     struct seninf, ctrl_handler);
	int ret = 0;

	switch (ctrl->id) {
	case V4L2_CID_TEST_PATTERN:
		ret = seninf_enable_test_pattern(priv, ctrl->val);
		break;
	default:
		dev_warn(priv->dev, "%s Unhandled id:0x%x, val:0x%x\n",
			 __func__, ctrl->id, ctrl->val);
		break;
	}
	return ret;
}

static const struct v4l2_ctrl_ops seninf_ctrl_ops = {
	.s_ctrl = seninf_set_ctrl,
};

static const char * const seninf_test_pattern_menu[] = {
	"Disabled",
	"test_pattern_mode",
	"test_debug_mode",
};

static int seninf_initialize_controls(struct seninf *priv)
{
	struct v4l2_ctrl_handler *handler;
	int ret = 0;

	handler = &priv->ctrl_handler;
	ret = v4l2_ctrl_handler_init(handler, 2);
	if (ret)
		return ret;
	priv->test_pattern = v4l2_ctrl_new_std_menu_items(handler,
				&seninf_ctrl_ops, V4L2_CID_TEST_PATTERN,
				ARRAY_SIZE(seninf_test_pattern_menu) - 1,
				0, 0, seninf_test_pattern_menu);

	if (handler->error) {
		ret = handler->error;
		dev_err(priv->dev,
			"Failed to init controls(%d)\n", ret);
		goto err_free_handler;
	}

	priv->subdev.ctrl_handler = handler;

	return 0;

err_free_handler:
	v4l2_ctrl_handler_free(handler);

	return ret;

}


static int seninf_probe(struct platform_device *pdev)
{
	struct resource *res;
	unsigned int irq;
	int i = 0;
	int ret = 0;
	struct seninf *priv;
	struct v4l2_subdev *sd;
	struct device_node *endpoint = NULL;
	struct device *dev = &pdev->dev;
	struct media_pad *pads;
	unsigned int irq_info[3];	/* Record interrupts info from device tree */

	PK_DBG("seninf probe +\n");
	priv = devm_kzalloc(&pdev->dev, sizeof(struct seninf), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;
	memset(priv, 0, sizeof(struct seninf));
	priv->dev = &pdev->dev;
	sd = &priv->subdev;
	pads = priv->pads;
	/* cam0 <reg 0> */
	/* cam1 <reg 1> */
	for (i = 0; i < 2; i++) { /* support upto 2 senosrs */
		endpoint = of_graph_get_endpoint_by_regs(dev->of_node, i, i);
		if (!endpoint) {
			dev_err(dev, "endpoint node not found\n");
			return -EINVAL;
		}
		ret = v4l2_fwnode_endpoint_parse(of_fwnode_handle(endpoint),
						 &priv->ep[i]);
		of_node_put(endpoint);

		if (ret < 0) {
			pr_err("parsing endpoint node failed\n");
			return ret;
		}
		if (priv->ep[i].bus_type != V4L2_MBUS_CSI2) {
			pr_err("invalid bus type, must be CSI2\n");
			return -EINVAL;
		}
		PK_DBG("bus.mipi_csi2.num_data_lanes %d\n", priv->ep[i].bus.mipi_csi2.num_data_lanes);
	}
	/* get IRQ ID and request IRQ */
	irq = irq_of_parse_and_map(pdev->dev.of_node, 0);

	if (irq > 0) {
		/* Get IRQ Flag from device node */
		if (of_property_read_u32_array
		    (pdev->dev.of_node, "interrupts", irq_info, ARRAY_SIZE(irq_info))) {
			dev_err(&pdev->dev, "get irq flags from DTS fail!!\n");
			return -ENODEV;
		}

		ret = request_irq(irq, (irq_handler_t) seninf_irq, irq_info[2], "SENINF", NULL);
		if (ret) {
			dev_err(&pdev->dev, "request_irq fail\n");
			return ret;
		}

		PK_DBG("seninf devnode(%s), irq=%d\n", pdev->dev.of_node->name, irq);
	} else {
		PK_DBG("No IRQ!!\n");
	}

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "base_reg");
	priv->base_reg = devm_ioremap_resource(dev, res);
	if (IS_ERR(priv->base_reg))
		return PTR_ERR(priv->base_reg);
	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "rx_reg");
	priv->rx_reg = devm_ioremap_resource(dev, res);
	if (IS_ERR(priv->rx_reg))
		return PTR_ERR(priv->rx_reg);

	priv->mpCSI2Rx[CFG_CSI_PORT_0]  = priv->rx_reg;
	priv->mpCSI2Rx[CFG_CSI_PORT_0A] = priv->rx_reg;
	priv->mpCSI2Rx[CFG_CSI_PORT_0B] = priv->rx_reg + 0x1000;
	priv->mpCSI2Rx[CFG_CSI_PORT_1]  = priv->rx_reg + 0x2000;
	priv->mpCSI2Rx[CFG_CSI_PORT_2]  = priv->rx_reg + 0x4000;

	priv->mpSeninfHw = priv->base_reg;
	for (i = 0; i < SENINF_NUM; i++)
		priv->mpSeninfCtrl[i] =  priv->base_reg + 0x1000 * i;
	for (i = 0; i < SENINF_MUX_NUM; i++)
		priv->mpSeninfMux[i] =  priv->base_reg + 0x1000 * i;
	for (i = 0; i < SENINF_NUM; i++)
		priv->mpSeninfCSIRxConf[i] =  priv->base_reg + 0x1000 * i;

	priv->cam_clk = devm_clk_get(dev, "CLK_CAM_SENINF");
	if (IS_ERR(priv->cam_clk)) {
		dev_err(dev, "Failed to get cam_clk\n");
		return -EINVAL;
	}

	priv->top_mux_clk = devm_clk_get(dev, "CLK_TOP_MUX_SENINF");
	if (IS_ERR(priv->top_mux_clk)) {
		dev_err(dev, "Failed to get top_mux_clk\n");
		return -EINVAL;
	}

	v4l2_subdev_init(sd, &seninf_subdev_ops);

	ret = seninf_initialize_controls(priv);

#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
	sd->internal_ops = &seninf_internal_ops;
	sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
#endif
	priv->subdev.dev = &pdev->dev;
	snprintf(sd->name, V4L2_SUBDEV_NAME_SIZE, "%s.mipi-csi",
		 dev_name(&pdev->dev));
	v4l2_set_subdevdata(sd, priv);
#if defined(CONFIG_MEDIA_CONTROLLER)
	sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;
	sd->entity.ops = &seninf_media_ops;
	for (i = 0; i < 4; i++)
		pads[i].flags = MEDIA_PAD_FL_SINK;
	for (i = 4; i < NUM_PADS; i++)
		pads[i].flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&sd->entity, NUM_PADS, pads);
#endif
	ret = v4l2_async_register_subdev(sd);
	if (ret < 0)
		return ret;

	pm_runtime_set_active(dev);
	pm_runtime_enable(dev);
	pm_runtime_idle(dev);

	PK_DBG("seninf probe -\n");

	return 0;
}

static int seninf_pm_suspend(struct device *dev)
{
	PK_DBG("seninf_runtime_suspend\n");
	return 0;
}

static int seninf_pm_resume(struct device *dev)
{
	PK_DBG("seninf_runtime_resume\n");
	return 0;
}

static const struct dev_pm_ops runtime_pm_ops = {
	SET_RUNTIME_PM_OPS(seninf_pm_suspend,
			   seninf_pm_resume,
			   NULL)
};

static int seninf_remove(struct platform_device *pdev)
{
	struct v4l2_subdev *subdev = platform_get_drvdata(pdev);
	struct seninf *priv = container_of(subdev, struct seninf, subdev);

	v4l2_async_unregister_subdev(&priv->subdev);
	pm_runtime_disable(priv->dev);
	return 0;
}

#ifdef CONFIG_OF
static const struct of_device_id mtk_seninf_of_match[] = {
	{.compatible = "mediatek,mt8183-seninf"},
	{},
};
MODULE_DEVICE_TABLE(of, mtk_seninf_of_match);
#endif

static int seninf_suspend(struct platform_device *pDev, pm_message_t mesg)
{
	return 0;
}

static int seninf_resume(struct platform_device *pDev)
{
	return 0;
}

static struct platform_driver seninf_pdrv = {
	.probe	= seninf_probe,
	.remove	= seninf_remove,
	.suspend = seninf_suspend,
	.resume = seninf_resume,
	.driver	= {
		.name	= "seninf_0",
		.owner  = THIS_MODULE,
#ifdef CONFIG_OF
		.of_match_table = mtk_seninf_of_match,
#endif
		.pm  = &runtime_pm_ops,
	},
};


static int __init mtk_seninf_init(void)
{
	int ret;

	PK_DBG("seninf Init\n");

	ret = platform_driver_register(&seninf_pdrv);
	if (ret) {
		PK_PR_ERR("Failed to register platform driver\n");
		return ret;
	}
	return 0;
}

static void __exit mtk_seninf_exit(void)
{
	PK_DBG("seninf Exit\n");

	platform_driver_unregister(&seninf_pdrv);

}

module_init(mtk_seninf_init);
module_exit(mtk_seninf_exit);


MODULE_DESCRIPTION("MTK seninf driver");
MODULE_AUTHOR("Louis Kuo <louis.kuo@mediatek.com>");
MODULE_LICENSE("GPL v2");
MODULE_ALIAS("MTK:mtk_seninf");
