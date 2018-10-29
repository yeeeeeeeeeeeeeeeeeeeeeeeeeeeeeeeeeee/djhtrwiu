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
#include <media/v4l2-async.h>
#include <media/media-entity.h>
#include "seninf_reg.h"
#include "seninf_drv_def.h"

#define IS_4D1C (pCsiInfo->port < CFG_CSI_PORT_0A)
#define IS_CDPHY_COMBO (pCsiInfo->port == CFG_CSI_PORT_0A ||\
		pCsiInfo->port == CFG_CSI_PORT_0B ||\
		pCsiInfo->port == CFG_CSI_PORT_0)

#define SENINF_CSI_TYPE_MIPI(port, seninf)     {port, seninf, MIPI_SENSOR}
#define SENINF_CSI_TYPE_SERIAL(port, seninf)   {port, seninf, SERIAL_SENSOR}
#define SENINF_CSI_TYPE_PARALLEL(port, seninf) {port, seninf, PARALLEL_SENSOR}

static struct seninf_csi_info seninfCSITypeInfo[CFG_CSI_PORT_MAX_NUM] = {
	SENINF_CSI_TYPE_MIPI(CFG_CSI_PORT_0,  SENINF_1),
	SENINF_CSI_TYPE_MIPI(CFG_CSI_PORT_1,  SENINF_3),
	SENINF_CSI_TYPE_MIPI(CFG_CSI_PORT_2,  SENINF_5),
	SENINF_CSI_TYPE_MIPI(CFG_CSI_PORT_0A, SENINF_1),
	SENINF_CSI_TYPE_MIPI(CFG_CSI_PORT_0B, SENINF_2),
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
	struct media_pad pad;
	struct clk *cam_clk, *top_mux_clk;
	unsigned int idx;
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


//static int __attribute__((unused)) seninf_debug(struct seninf *priv)
static int seninf_debug(struct seninf *priv)
{
	volatile struct seninf_reg_t *pSeninf = (struct seninf_reg_t *)priv->mpSeninfHw;
	int i=0, ret=0;
	int chk_status_cnt = 100;
    static int mipi_packet_cnt[SENINF_NUM] = {0};
	volatile struct mipi_ana_reg_t *pMipirx = (struct mipi_ana_reg_t *)priv->mpCSI2Rx[CFG_CSI_PORT_1]; //louis

	for(i=0; i< 1000; i++) { /* wait 1sec for stable */
		udelay(1000);
	}
	SENINF_WRITE_REG(pMipirx, MIPI_RX_WRAPPER80_CSI0A, 0x302);

    udelay(SENINF_DRV_DEBUG_DELAY);

    PK_DBG("SENINF_TOP_MUX_CTRL(0x%x) SENINF_TOP_CAM_MUX_CTRL(0x%x)\n",
        SENINF_READ_REG(pSeninf,SENINF_TOP_MUX_CTRL), SENINF_READ_REG(pSeninf,SENINF_TOP_CAM_MUX_CTRL));

    /* sync error, crc error, frame end not sync */
    SENINF_WRITE_REG(pSeninf,SENINF1_CSI2_INT_STATUS,0xffffffff);
    udelay(SENINF_DRV_DEBUG_DELAY);
    PK_DBG("SENINF1_CSI2_INT_STATUS(0x%x), CLR SENINF1_CSI2_INT_STATUS(0x%x) \n",
        SENINF_READ_REG(pSeninf, SENINF1_CSI2_INT_STATUS), SENINF_READ_REG(pSeninf,SENINF1_CSI2_INT_STATUS));

    /* sync error, crc error, frame end not sync */
    SENINF_WRITE_REG(pSeninf,SENINF2_CSI2_INT_STATUS,0xffffffff);
    udelay(SENINF_DRV_DEBUG_DELAY);
    PK_DBG("SENINF2_CSI2_INT_STATUS(0x%x), CLR SENINF2_CSI2_INT_STATUS(0x%x) \n",
        SENINF_READ_REG(pSeninf, SENINF2_CSI2_INT_STATUS), SENINF_READ_REG(pSeninf,SENINF2_CSI2_INT_STATUS));

    /* sync error, crc error, frame end not sync */
    SENINF_WRITE_REG(pSeninf,SENINF3_CSI2_INT_STATUS,0xffffffff);
    udelay(SENINF_DRV_DEBUG_DELAY);
    PK_DBG("SENINF3_CSI2_INT_STATUS(0x%x), CLR SENINF3_CSI2_INT_STATUS(0x%x) \n",
        SENINF_READ_REG(pSeninf, SENINF3_CSI2_INT_STATUS), SENINF_READ_REG(pSeninf,SENINF3_CSI2_INT_STATUS));

    /* sync error, crc error, frame end not sync */
    SENINF_WRITE_REG(pSeninf,SENINF5_CSI2_INT_STATUS,0xffffffff);
    udelay(SENINF_DRV_DEBUG_DELAY);
    PK_DBG("SENINF5_CSI2_INT_STATUS(0x%x), CLR SENINF5_CSI2_INT_STATUS(0x%x)\n",
        SENINF_READ_REG(pSeninf, SENINF5_CSI2_INT_STATUS), SENINF_READ_REG(pSeninf,SENINF5_CSI2_INT_STATUS));

    /*Sensor Interface Control */
     PK_DBG("SENINF1_CSI2_CTL(0x%x), SENINF2_CSI2_CTL(0x%x), SENINF3_CSI2_CTL(0x%x), SENINF5_CSI2_CTL(0x%x)\n",
         SENINF_READ_REG(pSeninf,SENINF1_CSI2_CTL), SENINF_READ_REG(pSeninf,SENINF2_CSI2_CTL), SENINF_READ_REG(pSeninf,SENINF3_CSI2_CTL), SENINF_READ_REG(pSeninf,SENINF5_CSI2_CTL));

    for(i = 0; i < 50; i++) {
        mipi_packet_cnt[SENINF_1] = SENINF_READ_REG(pSeninf,SENINF1_CSI2_DBG_PORT);
        mipi_packet_cnt[SENINF_2] = SENINF_READ_REG(pSeninf,SENINF2_CSI2_DBG_PORT);
        mipi_packet_cnt[SENINF_3] = SENINF_READ_REG(pSeninf,SENINF3_CSI2_DBG_PORT);
        mipi_packet_cnt[SENINF_5] = SENINF_READ_REG(pSeninf,SENINF5_CSI2_DBG_PORT);

        PK_DBG("SENINF1_PkCnt(0x%x), SENINF2_PkCnt(0x%x), SENINF3_PkCnt(0x%x), SENINF5_PkCnt(0x%x)\n",
            mipi_packet_cnt[SENINF_1], mipi_packet_cnt[SENINF_2], mipi_packet_cnt[SENINF_3], mipi_packet_cnt[SENINF_5]);

        udelay(SENINF_DRV_DEBUG_DELAY);

        /*Sensor Interface IRQ */
        if (SENINF_READ_REG(pSeninf,SENINF1_CSI2_CTL) & 0x1) {
            if (SENINF_READ_REG(pSeninf,SENINF1_CSI2_DBG_PORT) == (unsigned int)mipi_packet_cnt[SENINF_1]){
                ret = -1;
            } else if ((SENINF_READ_REG(pSeninf,SENINF1_CSI2_INT_STATUS) & 0xb0)!= 0){
                ret = -2;
            }
        }
        if (SENINF_READ_REG(pSeninf,SENINF2_CSI2_CTL) & 0x1) {
            if (SENINF_READ_REG(pSeninf,SENINF2_CSI2_DBG_PORT) == (unsigned int)mipi_packet_cnt[SENINF_2]){
                ret = -1;
            } else if ((SENINF_READ_REG(pSeninf,SENINF2_CSI2_INT_STATUS) & 0xb0)!= 0){
                ret = -2;
            }
        }
        if (SENINF_READ_REG(pSeninf,SENINF3_CSI2_CTL) & 0x1) {
            if (SENINF_READ_REG(pSeninf,SENINF3_CSI2_DBG_PORT) == (unsigned int)mipi_packet_cnt[SENINF_3]) {
                ret = -1;
            } else if ((SENINF_READ_REG(pSeninf,SENINF3_CSI2_INT_STATUS) & 0xb0)!= 0) {
                ret = -2;
            }
        }
        if (SENINF_READ_REG(pSeninf,SENINF5_CSI2_CTL) & 0x1){
            if (SENINF_READ_REG(pSeninf,SENINF5_CSI2_DBG_PORT) == (unsigned int)mipi_packet_cnt[SENINF_5]){
                ret = -1;
            } else if ((SENINF_READ_REG(pSeninf,SENINF5_CSI2_INT_STATUS) & 0xb0)!= 0) {
                ret = -2;
            }
        }
    }



    /*Sensor Interface Control */
     PK_DBG("SENINF1_CSI2_CTL(0x%x), SENINF2_CSI2_CTL(0x%x), SENINF3_CSI2_CTL(0x%x), SENINF5_CSI2_CTL(0x%x)\n",
         SENINF_READ_REG(pSeninf,SENINF1_CSI2_CTL), SENINF_READ_REG(pSeninf,SENINF2_CSI2_CTL), SENINF_READ_REG(pSeninf,SENINF3_CSI2_CTL), SENINF_READ_REG(pSeninf,SENINF5_CSI2_CTL));

    do{
	/*read width/height*/
	/*read interrupt status*/
	PK_DBG("SENINF1_IRQ(0x%x), SENINF2_IRQ(0x%x), SENINF3_IRQ(0x%x), SENINF5_IRQ(0x%x),\n",
		SENINF_READ_REG(pSeninf, SENINF1_CSI2_INT_STATUS),
		SENINF_READ_REG(pSeninf, SENINF2_CSI2_INT_STATUS),
		SENINF_READ_REG(pSeninf, SENINF3_CSI2_INT_STATUS),
		SENINF_READ_REG(pSeninf, SENINF5_CSI2_INT_STATUS));
	/*Mux1 */
	PK_DBG("SENINF1_MUX_CTRL(0x%x), SENINF1_MUX_INTSTA(0x%x), SENINF1_MUX_DEBUG_2(0x%x)\n",
		SENINF_READ_REG(pSeninf, SENINF1_MUX_CTRL), SENINF_READ_REG(pSeninf, SENINF1_MUX_INTSTA),
		SENINF_READ_REG(pSeninf, SENINF1_MUX_DEBUG_2));
	if (SENINF_READ_REG(pSeninf, SENINF1_MUX_INTSTA) & 0x1) {
		SENINF_WRITE_REG(pSeninf, SENINF1_MUX_INTSTA, 0xffffffff);
		udelay(SENINF_DRV_DEBUG_DELAY);
		PK_DBG("after reset overrun, [SENINF1] MUX_CTRL(0x%x), MUX_INTSTA(0x%x), MUX_DEBUG_2(0x%x)\n",
		SENINF_READ_REG(pSeninf, SENINF1_MUX_CTRL), SENINF_READ_REG(pSeninf, SENINF1_MUX_INTSTA),
		SENINF_READ_REG(pSeninf, SENINF1_MUX_DEBUG_2));
	}
#if 0
	/*Mux2 */
	PK_DBG("[SENINF2] MUX_CTRL(0x%x), MUX_INTSTA(0x%x), MUX_DEBUG_2(0x%x)\n",
		SENINF_READ_REG(pSeninf, SENINF2_MUX_CTRL), SENINF_READ_REG(pSeninf, SENINF2_MUX_INTSTA),
		SENINF_READ_REG(pSeninf, SENINF2_MUX_DEBUG_2));
	if (SENINF_READ_REG(pSeninf, SENINF2_MUX_INTSTA) & 0x1) {
		SENINF_WRITE_REG(pSeninf, SENINF2_MUX_INTSTA, 0xffffffff);
		udelay(SENINF_DRV_DEBUG_DELAY);
		PK_DBG("after reset overrun, [SENINF2] MUX_CTRL(0x%x), MUX_INTSTA(0x%x), MUX_DEBUG_2(0x%x)\n",
		SENINF_READ_REG(pSeninf, SENINF2_MUX_CTRL), SENINF_READ_REG(pSeninf, SENINF2_MUX_INTSTA),
		SENINF_READ_REG(pSeninf, SENINF2_MUX_DEBUG_2));
	}
	/*Mux3 for HDR*/
	SENINF_WRITE_REG(pSeninf, SENINF3_CSI2_INT_STATUS, 0xffffffff);
	PK_DBG("[SENINF3] MUX_CTRL(0x%x), MUX_INTSTA(0x%x), MUX_DEBUG_2(0x%x)\n",
		   SENINF_READ_REG(pSeninf, SENINF3_MUX_CTRL), SENINF_READ_REG(pSeninf, SENINF3_MUX_INTSTA),
		   SENINF_READ_REG(pSeninf, SENINF3_MUX_DEBUG_2));


	if (SENINF_READ_REG(pSeninf, SENINF3_MUX_INTSTA) & 0x1) {
		SENINF_WRITE_REG(pSeninf, SENINF3_MUX_INTSTA, 0xffffffff);
		udelay(SENINF_DRV_DEBUG_DELAY);
		PK_DBG("after reset overrun, [SENINF3] MUX_CTRL(0x%x), MUX_INTSTA(0x%x), MUX_DEBUG_2(0x%x)\n",
		SENINF_READ_REG(pSeninf, SENINF3_MUX_CTRL), SENINF_READ_REG(pSeninf, SENINF3_MUX_INTSTA),
		SENINF_READ_REG(pSeninf, SENINF3_MUX_DEBUG_2));
	}
#endif
	//PK_DBG("@@ 0x%x\n",SENINF_READ_REG(pMipirx, MIPI_RX_WRAPPER84_CSI0A));

#if 0
	/*Mux4  for PDAF*/
	PK_DBG("[SENINF4] MUX_CTRL(0x%x), MUX_INTSTA(0x%x), MUX_DEBUG_2(0x%x)\n",
		   SENINF_READ_REG(pSeninf, SENINF4_MUX_CTRL), SENINF_READ_REG(pSeninf, SENINF4_MUX_INTSTA),
		   SENINF_READ_REG(pSeninf, SENINF4_MUX_DEBUG_2));
	SENINF_WRITE_REG(pSeninf, SENINF4_MUX_INTSTA, 0xffffffff);
	/*Mux5 for HDR*/
	PK_DBG("[SENINF5] MUX_CTRL(0x%x), MUX_INTSTA(0x%x), MUX_DEBUG_2(0x%x)\n",
		   SENINF_READ_REG(pSeninf, SENINF5_MUX_CTRL), SENINF_READ_REG(pSeninf, SENINF5_MUX_INTSTA),
		   SENINF_READ_REG(pSeninf, SENINF5_MUX_DEBUG_2));
	SENINF_WRITE_REG(pSeninf, SENINF5_MUX_INTSTA, 0xffffffff);
	/*Mux6  for PDAF*/
	PK_DBG("[SENINF6] MUX_CTRL(0x%x), MUX_INTSTA(0x%x), MUX_DEBUG_2(0x%x)\n",
		   SENINF_READ_REG(pSeninf, SENINF6_MUX_CTRL), SENINF_READ_REG(pSeninf, SENINF6_MUX_INTSTA),
		   SENINF_READ_REG(pSeninf, SENINF6_MUX_DEBUG_2));
	SENINF_WRITE_REG(pSeninf, SENINF6_MUX_INTSTA, 0xffffffff);
#endif
	  chk_status_cnt--;

	}while(1); //(chk_status_cnt); //louis
	return 0;
}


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
	volatile struct seninf_reg_t *pSeninf = (struct seninf_reg_t *)priv->mpSeninfHw;

	SENINF_WRITE_REG(pSeninf, SENINF_TOP_MUX_CTRL, ((SENINF_READ_REG(pSeninf,
	SENINF_TOP_MUX_CTRL) & (~(0xF << (seninfMuXIdx * 4)))) | ((seninfSrc & 0xF)
	<< (seninfMuXIdx * 4))));
	return ret;
}


static int setSeninfCamTGMuxCtrl(
	struct seninf *priv, unsigned int targetCamTG, unsigned int muxSrc
)
{
	int ret = 0;
	volatile struct seninf_reg_t *pSeninf = (struct seninf_reg_t *)priv->mpSeninfHw;

	SENINF_WRITE_REG(pSeninf, SENINF_TOP_CAM_MUX_CTRL, ((SENINF_READ_REG(pSeninf,
	SENINF_TOP_CAM_MUX_CTRL) & (~(0xF << (targetCamTG * 4)))) | ((muxSrc & 0xF)
	<< (targetCamTG * 4))));
	return ret;
}


static int __attribute__((unused)) getSeninfTopMuxCtrl(struct seninf *priv, unsigned int mux)
{
	volatile struct seninf_reg_t *pSeninf = (struct seninf_reg_t *)priv->mpSeninfHw;

	return (SENINF_READ_REG(pSeninf, SENINF_TOP_MUX_CTRL) & (0xF << (mux * 4))) >> (mux * 4);
}


static int __attribute__((unused)) getSeninfCamTGMuxCtrl(struct seninf *priv, unsigned int targetCam)
{
	volatile struct seninf_reg_t *pSeninf = (struct seninf_reg_t *)priv->mpSeninfHw;

	return (SENINF_READ_REG(pSeninf, SENINF_TOP_CAM_MUX_CTRL) &
		(0xF << (targetCam * 4))) >> (targetCam * 4);
}


static int setSeninfVC(struct seninf *priv, unsigned int SenInfsel,
				unsigned int vc0Id, unsigned int vc1Id, unsigned int vc2Id,
				unsigned int vc3Id, unsigned int vc4Id, unsigned int vc5Id)
{
	int ret = 0;
	volatile struct seninf_reg_t *pSeninf = NULL;

	return 0; //louis mark

	pSeninf = (struct seninf_reg_t *)priv->mpSeninfCtrl[SenInfsel];

	/* General Long Packet Data Types: 0x10-0x17 */
	if ((0x10 <= (vc0Id >> 2) && (vc0Id >> 2) <= 0x17) ||
		(0x10 <= (vc1Id >> 2) && (vc1Id >> 2) <= 0x17) ||
		(0x10 <= (vc2Id >> 2) && (vc2Id >> 2) <= 0x17) ||
		(0x10 <= (vc3Id >> 2) && (vc3Id >> 2) <= 0x17) ||
		(0x10 <= (vc4Id >> 2) && (vc4Id >> 2) <= 0x17) ||
		(0x10 <= (vc5Id >> 2) && (vc5Id >> 2) <= 0x17))
		SENINF_BITS(pSeninf, SENINF1_CSI2_CTL, GENERIC_LONG_PACKET_EN, 1);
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
		SENINF_BITS(pSeninf, SENINF1_CSI2_DI_CTRL, VC0_INTERLEAVING, 1);
		SENINF_BITS(pSeninf, SENINF1_CSI2_DI_CTRL, DT0_INTERLEAVING, 1);
	}
	if ((vc1Id & 0xfc) != 0) {
		SENINF_BITS(pSeninf, SENINF1_CSI2_DI_CTRL, VC1_INTERLEAVING, 1);
		SENINF_BITS(pSeninf, SENINF1_CSI2_DI_CTRL, DT1_INTERLEAVING, 1);
	}
	if ((vc2Id & 0xfc) != 0) {
		SENINF_BITS(pSeninf, SENINF1_CSI2_DI_CTRL, VC2_INTERLEAVING, 1);
		SENINF_BITS(pSeninf, SENINF1_CSI2_DI_CTRL, DT2_INTERLEAVING, 1);
	}
	if ((vc3Id & 0xfc) != 0) {
		SENINF_BITS(pSeninf, SENINF1_CSI2_DI_CTRL, VC3_INTERLEAVING, 1);
		SENINF_BITS(pSeninf, SENINF1_CSI2_DI_CTRL, DT3_INTERLEAVING, 1);
	}
	if ((vc4Id & 0xfc) != 0) {
		SENINF_BITS(pSeninf, SENINF1_CSI2_DI_CTRL_EXT, VC4_INTERLEAVING, 1);
		SENINF_BITS(pSeninf, SENINF1_CSI2_DI_CTRL_EXT, DT4_INTERLEAVING, 1);
	}
	if ((vc5Id & 0xfc) != 0) {
		SENINF_BITS(pSeninf, SENINF1_CSI2_DI_CTRL_EXT, VC5_INTERLEAVING, 1);
		SENINF_BITS(pSeninf, SENINF1_CSI2_DI_CTRL_EXT, DT5_INTERLEAVING, 1);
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
	volatile struct seninf_mux_reg_t_base *pSeninf = (struct seninf_mux_reg_t_base *)priv->mpSeninfMux[mux];
	unsigned int temp = 0;

	SENINF_BITS(pSeninf, SENINF1_MUX_CTRL, SENINF_SRC_SEL, inSrcTypeSel);
	temp = (inSrcTypeSel == TEST_MODEL) ? 0 : 1;
	SENINF_BITS(pSeninf, SENINF1_MUX_CTRL_EXT, SENINF_SRC_SEL_EXT, temp);

	if (PixelMode == 1) { /*2 Pixel*/
		SENINF_BITS(pSeninf, SENINF1_MUX_CTRL_EXT, SENINF_PIX_SEL_EXT, 0);
		SENINF_BITS(pSeninf, SENINF1_MUX_CTRL, SENINF_PIX_SEL, 1);
	} else if (PixelMode == 2) { /* 4 Pixel*/
		SENINF_BITS(pSeninf, SENINF1_MUX_CTRL_EXT, SENINF_PIX_SEL_EXT, 1);
		SENINF_BITS(pSeninf, SENINF1_MUX_CTRL, SENINF_PIX_SEL, 0);
	} else { /* 1 pixel*/
		SENINF_BITS(pSeninf, SENINF1_MUX_CTRL_EXT, SENINF_PIX_SEL_EXT, 0);
		SENINF_BITS(pSeninf, SENINF1_MUX_CTRL, SENINF_PIX_SEL, 0);
	}

	if (inDataType != JPEG_FMT)
		SENINF_BITS(pSeninf, SENINF1_MUX_CTRL, FIFO_FULL_WR_EN, 2);
	else
		SENINF_BITS(pSeninf, SENINF1_MUX_CTRL, FIFO_FULL_WR_EN, 0);

	if ((inSrcTypeSel == CSI2) || (inSrcTypeSel >= MIPI_SENSOR)) {
		if (inDataType != JPEG_FMT) { /*Need to use Default for New design*/
			SENINF_BITS(pSeninf, SENINF1_MUX_CTRL, FIFO_FLUSH_EN, 0x1B);
			SENINF_BITS(pSeninf, SENINF1_MUX_CTRL, FIFO_PUSH_EN, 0x1F);
		} else {
			SENINF_BITS(pSeninf, SENINF1_MUX_CTRL, FIFO_FLUSH_EN, 0x18);
			SENINF_BITS(pSeninf, SENINF1_MUX_CTRL, FIFO_PUSH_EN, 0x1E);
		}
	}

	SENINF_BITS(pSeninf, SENINF1_MUX_CTRL, SENINF_HSYNC_POL, hsPol);
	SENINF_BITS(pSeninf, SENINF1_MUX_CTRL, SENINF_VSYNC_POL, vsPol);

	temp = SENINF_READ_REG(pSeninf, SENINF1_MUX_CTRL);
	SENINF_WRITE_REG(pSeninf, SENINF1_MUX_CTRL, temp | 0x3);
	SENINF_WRITE_REG(pSeninf, SENINF1_MUX_CTRL, temp & 0xFFFFFFFC);

	return ret;
}


static int __attribute__((unused)) isMUXUsed(struct seninf *priv, unsigned int mux)
{
	volatile struct seninf_mux_reg_t_base *pSeninf = (struct seninf_mux_reg_t_base *)priv->mpSeninfMux[mux];

	return pSeninf->SENINF1_MUX_CTRL.Bits.SENINF_MUX_EN;
}

static int enableMUX(struct seninf *priv, unsigned int mux)
{
	volatile struct seninf_mux_reg_t_base *pSeninf = (struct seninf_mux_reg_t_base *)priv->mpSeninfMux[mux];

	SENINF_BITS(pSeninf, SENINF1_MUX_CTRL, SENINF_MUX_EN, 1);
	return 0;
}


static int __attribute__((unused)) disableMUX(struct seninf *priv, unsigned int mux)
{
	volatile struct seninf_mux_reg_t_base *pSeninf = (struct seninf_mux_reg_t_base *)priv->mpSeninfMux[mux];

	SENINF_BITS(pSeninf, SENINF1_MUX_CTRL, SENINF_MUX_EN, 0);
	return 0;
}


static struct seninf_csi_info *getCSIInfo(struct seninf *priv, unsigned int mipiPort)
{
	int i;

	for (i = 0; i < CFG_CSI_PORT_MAX_NUM; i++) {
		if (seninfCSITypeInfo[i].port == mipiPort)
			return &seninfCSITypeInfo[i];
	}

	return NULL;
}


static int __attribute__((unused)) getN3DDiffCnt(struct seninf *priv, unsigned int *pCnt)
{
	int ret = 0;
	volatile struct seninf_reg_t *pSeninf = (struct seninf_reg_t *)priv->mpSeninfHw;
	*pCnt = SENINF_READ_REG(pSeninf, SENINF_N3D_A_DIFF_CNT);
	*(pCnt + 1) = SENINF_READ_REG(pSeninf, SENINF_N3D_A_CNT0);
	*(pCnt + 2) = SENINF_READ_REG(pSeninf, SENINF_N3D_A_CNT1);
	*(pCnt + 3) = SENINF_READ_REG(pSeninf, SENINF_N3D_A_DBG);
	return ret;
}


static int setSeninfCsiMipi(struct seninf *priv, struct seninf_csi_mipi *pCsiMipi)
{
	int ret = 0;
	volatile struct seninf_reg_t *pSeninf = NULL;
	volatile struct seninf_reg_t *pSeninf_base = (struct seninf_reg_t *)priv->mpSeninfHw;
	volatile struct mipi_ana_reg_t *pMipirx = NULL;
	volatile struct mipi_ana_reg_t *pMipiRx_base = (struct mipi_ana_reg_t *)priv->mpCSI2Rx[CFG_CSI_PORT_0];
	volatile struct mipi_rx_con_reg_base *pMipiRxConf = NULL;
	struct seninf_csi_info *pCsiInfo = pCsiMipi->pCsiInfo;
	unsigned int CalSel;
	unsigned int temp = 0;
	printk("IS_CDPHY_COMBO(%d) IS_4D1C(%d) csi_type(%d) port(%d) enable(%d)\n",
		IS_CDPHY_COMBO, IS_4D1C, pCsiMipi->csi_type, pCsiInfo->port, pCsiMipi->enable);

	pMipirx = (struct mipi_ana_reg_t *)priv->mpCSI2Rx[pCsiInfo->port];
	pSeninf = (struct seninf_reg_t *)priv->mpSeninfCtrl[pCsiInfo->seninf];
	pMipiRxConf = (struct mipi_rx_con_reg_base *)priv->mpSeninfCSIRxConf[pCsiInfo->seninf];
	if (pCsiInfo->port == CFG_CSI_PORT_1) {
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI1, DPHY_MODE, 0);
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI1, CK_SEL_1, 2);/* 4d1c */
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI1, phy_seninf_lane_mux_csi1_en, pCsiMipi->enable);
		CalSel = 1;
	} else if (pCsiInfo->port == CFG_CSI_PORT_2) {
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI2, DPHY_MODE, 0);
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI2, CK_SEL_1, 2); /* 4d1c */
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI2, phy_seninf_lane_mux_csi2_en, pCsiMipi->enable);
		CalSel = 2;
	} else if (pCsiInfo->port == CFG_CSI_PORT_0) {
		CalSel = 0;
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0, DPHY_MODE, 0);
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0, CK_SEL_1, 2); /* 4d1c */
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0, phy_seninf_lane_mux_csi0_en, pCsiMipi->enable);
	} else if (pCsiInfo->port == CFG_CSI_PORT_0A) {
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0, DPHY_MODE, 0x1);
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0, CK_SEL_1, 0x1); /* 2d1c */
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0, CK_SEL_2, 0x1); /* 2d1c */
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0, phy_seninf_lane_mux_csi0_en, pCsiMipi->enable);
		CalSel = 0;
	} else if (pCsiInfo->port == CFG_CSI_PORT_0B) {
		CalSel = 0;
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0, DPHY_MODE, 0x1);
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0, CK_SEL_1, 0x1); /* 2d1c */
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0, CK_SEL_2, 0x1); /* 2d1c */
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0, phy_seninf_lane_mux_csi0_en, pCsiMipi->enable);
	} else {
		PK_PR_ERR("unsupported CSI configuration\n"); /*should never here, handle as SENINF_CSI2_IP_0 */
		CalSel = 0;
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0, DPHY_MODE, 0);
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0, CK_SEL_1, 2); /* 4d1c */
		SENINF_BITS(pSeninf_base, SENINF_TOP_PHY_SENINF_CTL_CSI0, phy_seninf_lane_mux_csi0_en, pCsiMipi->enable);
	}

	/*First Enable Sensor interface and select pad (0x1a04_0200)*/
	SENINF_BITS(pSeninf, SENINF1_CTRL, SENINF_EN, pCsiMipi->enable);
	SENINF_BITS(pSeninf, SENINF1_CTRL, PAD2CAM_DATA_SEL, pCsiMipi->padSel);
	if ((pCsiMipi->csi_type == CSI2_1_5G) || (pCsiMipi->csi_type == CSI2_2_5G)) {
		SENINF_BITS(pSeninf, SENINF1_CTRL, SENINF_SRC_SEL, 0);
		SENINF_BITS(pSeninf, SENINF1_CTRL_EXT, SENINF_CSI2_IP_EN, pCsiMipi->enable);
		SENINF_BITS(pSeninf, SENINF1_CTRL_EXT, SENINF_NCSI2_IP_EN, 0);
	}
	if (!pCsiMipi->enable) {
		SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_CTL, SENINF_READ_REG(pSeninf, SENINF1_CSI2_CTL) & 0xFFFFFFE0);
		/* disable mipi BG */
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_BG_CORE_EN, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_BG_LPF_EN, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_BG_CORE_EN, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_BG_LPF_EN, 0);
		return ret;
	}

	if (pCsiMipi->csi_type != CSI2_2_5G_CPHY) { /* Dphy */
		/* set analog phy mode to DPHY */
		if (IS_CDPHY_COMBO)
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_CPHY_EN, 0);
		if (IS_4D1C) { /* 4D1C (MIPIRX_ANALOG_A_BASE) = 0x00001A42 */
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L0_CKMODE_EN, 0);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L0_CKSEL, 1);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L1_CKMODE_EN, 0);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L1_CKSEL, 1);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L2_CKMODE_EN, 1);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L2_CKSEL, 1);
		} else {/*(MIPIRX_ANALOG_BASE) = 0x102;*/
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L0_CKMODE_EN, 0);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L0_CKSEL, 0);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L1_CKMODE_EN, 1);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L1_CKSEL, 0);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L2_CKMODE_EN, 0);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L2_CKSEL, 0);
		}
		if (IS_CDPHY_COMBO)
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_CPHY_EN, 0);
		if (IS_4D1C) {/*only 4d1c need set CSIB (MIPIRX_ANALOG_B_BASE) = 0x00001242*/
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_DPHY_L0_CKMODE_EN, 0);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_DPHY_L0_CKSEL, 1);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_DPHY_L1_CKMODE_EN, 0);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_DPHY_L1_CKSEL, 1);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_DPHY_L2_CKMODE_EN, 0);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_DPHY_L2_CKSEL, 1);
		} else {/*(MIPIRX_ANALOG_BASE) = 0x102;*/
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_DPHY_L0_CKSEL, 0);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_DPHY_L1_CKMODE_EN, 1);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_DPHY_L1_CKSEL, 0);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_DPHY_L2_CKMODE_EN, 0);
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_DPHY_L2_CKSEL, 0);
		}
		/* byte clock invert*/
		SENINF_BITS(pMipirx, MIPI_RX_ANAA8_CSI0A, RG_CSI0A_CDPHY_L0_T0_BYTECK_INVERT, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANAA8_CSI0A, RG_CSI0A_DPHY_L1_BYTECK_INVERT, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANAA8_CSI0A, RG_CSI0A_CDPHY_L2_T1_BYTECK_INVERT, 1);
		if (IS_4D1C) {
			SENINF_BITS(pMipirx, MIPI_RX_ANAA8_CSI0B, RG_CSI0B_CDPHY_L0_T0_BYTECK_INVERT, 1);
			SENINF_BITS(pMipirx, MIPI_RX_ANAA8_CSI0B, RG_CSI0B_DPHY_L1_BYTECK_INVERT, 1);
			SENINF_BITS(pMipirx, MIPI_RX_ANAA8_CSI0B, RG_CSI0B_CDPHY_L2_T1_BYTECK_INVERT, 1);
		}
		/*start ANA EQ tuning*/
		if (IS_CDPHY_COMBO) {
			SENINF_BITS(pMipirx, MIPI_RX_ANA18_CSI0A, RG_CSI0A_L0_T0AB_EQ_IS, 1);
			SENINF_BITS(pMipirx, MIPI_RX_ANA18_CSI0A, RG_CSI0A_L0_T0AB_EQ_BW, 1);
			SENINF_BITS(pMipirx, MIPI_RX_ANA1C_CSI0A, RG_CSI0A_L1_T1AB_EQ_IS, 1);
			SENINF_BITS(pMipirx, MIPI_RX_ANA1C_CSI0A, RG_CSI0A_L1_T1AB_EQ_BW, 1);
			SENINF_BITS(pMipirx, MIPI_RX_ANA20_CSI0A, RG_CSI0A_L2_T1BC_EQ_IS, 1);
			SENINF_BITS(pMipirx, MIPI_RX_ANA20_CSI0A, RG_CSI0A_L2_T1BC_EQ_BW, 1);

			if (IS_4D1C) { /* 4d1c */
				SENINF_BITS(pMipirx, MIPI_RX_ANA18_CSI0B, RG_CSI0B_L0_T0AB_EQ_IS, 1);
				SENINF_BITS(pMipirx, MIPI_RX_ANA18_CSI0B, RG_CSI0B_L0_T0AB_EQ_BW, 1);
				SENINF_BITS(pMipirx, MIPI_RX_ANA1C_CSI0B, RG_CSI0B_L1_T1AB_EQ_IS, 1);
				SENINF_BITS(pMipirx, MIPI_RX_ANA1C_CSI0B, RG_CSI0B_L1_T1AB_EQ_BW, 1);
				SENINF_BITS(pMipirx, MIPI_RX_ANA20_CSI0B, RG_CSI0B_L2_T1BC_EQ_IS, 1);
				SENINF_BITS(pMipirx, MIPI_RX_ANA20_CSI0B, RG_CSI0B_L2_T1BC_EQ_BW, 1);
			}
		} else {
			struct mipi_ana_dphy_reg_t *pDphy_ana_base = (struct mipi_ana_dphy_reg_t *)pMipirx;

			SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA18_CSI1A, RG_CSI1A_L0_EQ_IS, 1);
			SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA18_CSI1A, RG_CSI1A_L0_EQ_BW, 1);
			SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA18_CSI1A, RG_CSI1A_L1_EQ_IS, 1);
			SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA18_CSI1A, RG_CSI1A_L1_EQ_BW, 1);
			SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA1C_CSI1A, RG_CSI1A_L2_EQ_IS, 1);
			SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA1C_CSI1A, RG_CSI1A_L2_EQ_BW, 1);
			if (IS_4D1C) { /* 4d1c */
				SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA18_CSI1B, RG_CSI1B_L0_EQ_IS, 1);
				SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA18_CSI1B, RG_CSI1B_L0_EQ_BW, 1);
				SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA18_CSI1B, RG_CSI1B_L1_EQ_IS, 1);
				SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA18_CSI1B, RG_CSI1B_L1_EQ_BW, 1);
				SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA1C_CSI1B, RG_CSI1B_L2_EQ_IS, 1);
				SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA1C_CSI1B, RG_CSI1B_L2_EQ_BW, 1);
			}
		}
		/*end ANA EQ tuning*/
		SENINF_WRITE_REG(pMipiRx_base, MIPI_RX_ANA40_CSI0A, 0x90);
		SENINF_BITS(pMipirx, MIPI_RX_ANA24_CSI0A, RG_CSI0A_RESERVE, 0x40);
		if (IS_4D1C)
			SENINF_BITS(pMipirx, MIPI_RX_ANA24_CSI0B, RG_CSI0B_RESERVE, 0x40);
		SENINF_BITS(pMipirx, MIPI_RX_WRAPPER80_CSI0A, CSR_CSI_RST_MODE, 0);
		if (IS_4D1C)
			SENINF_BITS(pMipirx, MIPI_RX_WRAPPER80_CSI0B, CSR_CSI_RST_MODE, 0);
#ifdef CSI2_EFUSE_SET
		/*Read Efuse value : termination control registers*/
		Efuse(CalSel);
#endif
		/*ANA power on*/
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_BG_CORE_EN, 1);
		if (IS_4D1C)
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_BG_CORE_EN, 1);
		udelay(30);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_BG_LPF_EN, 1);
		if (IS_4D1C)
			SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_BG_LPF_EN, 1);
		udelay(1);
#ifdef CSI2_SW_OFFSET_CAL
		PK_DBG("CSI offset calibration start");
		if (IS_CDPHY_COMBO) {
			SENINF_BITS(pMipirx, MIPI_RX_ANA18_CSI0A, RG_CSI0A_L0_T0AB_EQ_OS_CAL_EN, 1);
			SENINF_BITS(pMipirx, MIPI_RX_ANA1C_CSI0A, RG_CSI0A_L1_T1AB_EQ_OS_CAL_EN, 1);
			SENINF_BITS(pMipirx, MIPI_RX_ANA20_CSI0A, RG_CSI0A_L2_T1BC_EQ_OS_CAL_EN, 1);
			if (IS_4D1C) {
				SENINF_BITS(pMipirx, MIPI_RX_ANA18_CSI0B, RG_CSI0B_L0_T0AB_EQ_OS_CAL_EN, 1);
				SENINF_BITS(pMipirx, MIPI_RX_ANA1C_CSI0B, RG_CSI0B_L1_T1AB_EQ_OS_CAL_EN, 1);
				SENINF_BITS(pMipirx, MIPI_RX_ANA20_CSI0B, RG_CSI0B_L2_T1BC_EQ_OS_CAL_EN, 1);
			}
		} else {
			struct mipi_ana_dphy_reg_t *pDphy_ana_base = (struct mipi_ana_dphy_reg_t *)pMipirx;

			SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA18_CSI1A, RG_CSI1A_L0_EQ_OS_CAL_EN, 1);
			SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA18_CSI1A, RG_CSI1A_L1_EQ_OS_CAL_EN, 1);
			SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA1C_CSI1A, RG_CSI1A_L2_EQ_OS_CAL_EN, 1);
			if (IS_4D1C) {
				SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA18_CSI1B, RG_CSI1B_L0_EQ_OS_CAL_EN, 1);
				SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA18_CSI1B, RG_CSI1B_L1_EQ_OS_CAL_EN, 1);
				SENINF_BITS(pDphy_ana_base, MIPI_RX_ANA1C_CSI1B, RG_CSI1B_L2_EQ_OS_CAL_EN, 1);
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
			SENINF_BITS(pMipiRxConf, MIPI_RX_CON24_CSI0, CSI0_BIST_LN0_MUX, 1);
			SENINF_BITS(pMipiRxConf, MIPI_RX_CON24_CSI0, CSI0_BIST_LN1_MUX, 2);
			SENINF_BITS(pMipiRxConf, MIPI_RX_CON24_CSI0, CSI0_BIST_LN2_MUX, 0);
			SENINF_BITS(pMipiRxConf, MIPI_RX_CON24_CSI0, CSI0_BIST_LN3_MUX, 3);
		} else { /* 2d1c (MIPIRX_CONFIG_CSI_BASE) =0xE4000000; */
			SENINF_BITS(pMipiRxConf, MIPI_RX_CON24_CSI0, CSI0_BIST_LN0_MUX, 0);
			SENINF_BITS(pMipiRxConf, MIPI_RX_CON24_CSI0, CSI0_BIST_LN1_MUX, 1);
			SENINF_BITS(pMipiRxConf, MIPI_RX_CON24_CSI0, CSI0_BIST_LN2_MUX, 2);
			SENINF_BITS(pMipiRxConf, MIPI_RX_CON24_CSI0, CSI0_BIST_LN3_MUX, 3);
		}
		PK_DBG("pCsiMipi->CSI2_IP %d, MIPI_RX_CON24_CSI0 0x%x",
			pCsiInfo->port, SENINF_READ_REG(pMipiRxConf, MIPI_RX_CON24_CSI0));
		udelay(30);
		/*D-PHY SW Delay Line calibration*/
	} else { /*Cphy  setting for CSI0 */
		/* byte clock invert*/
		int status = 0;
		int i = 0;

		SENINF_BITS(pMipirx, MIPI_RX_ANAA8_CSI0A, RG_CSI0A_CDPHY_L0_T0_BYTECK_INVERT, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANAA8_CSI0A, RG_CSI0A_CDPHY_L2_T1_BYTECK_INVERT, 1);

		SENINF_BITS(pMipirx, MIPI_RX_ANAA8_CSI0B, RG_CSI0B_CDPHY_L0_T0_BYTECK_INVERT, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANAA8_CSI0B, RG_CSI0B_CDPHY_L2_T1_BYTECK_INVERT, 1);


		SENINF_BITS(pMipirx, MIPI_RX_ANA18_CSI0A, RG_CSI0A_L0_T0AB_EQ_BW, 1);/*EQ Power to Enhance Speed*/
		SENINF_BITS(pMipirx, MIPI_RX_ANA18_CSI0A, RG_CSI0A_XX_T0CA_EQ_BW, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA1C_CSI0A, RG_CSI0A_XX_T0BC_EQ_BW, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA1C_CSI0A, RG_CSI0A_L1_T1AB_EQ_BW, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA20_CSI0A, RG_CSI0A_XX_T1CA_EQ_BW, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA20_CSI0A, RG_CSI0A_L2_T1BC_EQ_BW, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA18_CSI0B, RG_CSI0B_L0_T0AB_EQ_BW, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA18_CSI0B, RG_CSI0B_XX_T0CA_EQ_BW, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA1C_CSI0B, RG_CSI0B_XX_T0BC_EQ_BW, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA1C_CSI0B, RG_CSI0B_L1_T1AB_EQ_BW, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA20_CSI0B, RG_CSI0B_XX_T1CA_EQ_BW, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA20_CSI0B, RG_CSI0B_L2_T1BC_EQ_BW, 1);


		/*CDR register setting*/

		*((int *)(priv->mpCSI2Rx[pCsiInfo->port] + 0x30)) = 0x06040404;
		*((int *)(priv->mpCSI2Rx[pCsiInfo->port] + 0x3c)) = 0x06040404;
		*((int *)(priv->mpCSI2Rx[pCsiInfo->port] + 0x34)) = 0x1;
		*((int *)(priv->mpCSI2Rx[pCsiInfo->port] + 0x28)) = 0x1;


		*((int *)(priv->mpCSI2Rx[pCsiInfo->port] + 0x1030)) = 0x06040404;
		*((int *)(priv->mpCSI2Rx[pCsiInfo->port] + 0x103c)) = 0x06040404;
		*((int *)(priv->mpCSI2Rx[pCsiInfo->port] + 0x1034)) = 0x1;
		*((int *)(priv->mpCSI2Rx[pCsiInfo->port] + 0x1028)) = 0x1;


		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_CPHY_EN, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L0_CKMODE_EN, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L0_CKSEL, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L1_CKMODE_EN, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L1_CKSEL, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L2_CKMODE_EN, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_DPHY_L2_CKSEL, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_CPHY_EN, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_DPHY_L0_CKMODE_EN, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_DPHY_L0_CKSEL, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_DPHY_L1_CKMODE_EN, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_DPHY_L1_CKSEL, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_DPHY_L2_CKMODE_EN, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_DPHY_L2_CKSEL, 0);
#ifdef CSI2_EFUSE_SET
		/*Read Efuse value : termination control registers*/
		Efuse(CalSel);
#endif
		/*Power on DPHY*/
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_BG_CORE_EN, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_BG_CORE_EN, 1);
		udelay(30);
		/*Enable LPF*/
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_BG_LPF_EN, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_BG_LPF_EN, 1);
		udelay(1);
		/*offset calibration*/
		SENINF_BITS(pMipirx, MIPI_RX_ANA18_CSI0A, RG_CSI0A_L0_T0AB_EQ_OS_CAL_EN, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA18_CSI0A, RG_CSI0A_XX_T0CA_EQ_OS_CAL_EN, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA1C_CSI0A, RG_CSI0A_XX_T0BC_EQ_OS_CAL_EN, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA1C_CSI0A, RG_CSI0A_L1_T1AB_EQ_OS_CAL_EN, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA20_CSI0A, RG_CSI0A_XX_T1CA_EQ_OS_CAL_EN, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA20_CSI0A, RG_CSI0A_L2_T1BC_EQ_OS_CAL_EN, 1);

		SENINF_BITS(pMipirx, MIPI_RX_ANA18_CSI0B, RG_CSI0B_L0_T0AB_EQ_OS_CAL_EN, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA18_CSI0B, RG_CSI0B_XX_T0CA_EQ_OS_CAL_EN, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA1C_CSI0B, RG_CSI0B_XX_T0BC_EQ_OS_CAL_EN, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA1C_CSI0B, RG_CSI0B_L1_T1AB_EQ_OS_CAL_EN, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA20_CSI0B, RG_CSI0B_XX_T1CA_EQ_OS_CAL_EN, 1);
		SENINF_BITS(pMipirx, MIPI_RX_ANA20_CSI0B, RG_CSI0B_L2_T1BC_EQ_OS_CAL_EN, 1);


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
	SENINF_BITS(pSeninf, SENINF1_CSI2_LNRD_TIMING, DATA_SETTLE_PARAMETER, SENINF_SETTLE_DELAY); //louis
	/*CSI2 control*/
	if (pCsiMipi->csi_type != CSI2_2_5G_CPHY) { /*DPhy*/
		SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_CTL, (SENINF_READ_REG(pSeninf, SENINF1_CSI2_CTL)
			| (pCsiMipi->dataheaderOrder << 16) | (pCsiMipi->enable << 4) | (((1 <<
								 (pCsiMipi->dlaneNum + 1)) - 1))));
		SENINF_BITS(pSeninf, SENINF1_CSI2_RESYNC_MERGE_CTL, BYPASS_LANE_RESYNC, 0);
		SENINF_BITS(pSeninf, SENINF1_CSI2_RESYNC_MERGE_CTL, CDPHY_SEL, 0);
		SENINF_BITS(pSeninf, SENINF1_CSI2_RESYNC_MERGE_CTL, CPHY_LANE_RESYNC_CNT, 3);
		SENINF_BITS(pSeninf, SENINF1_CSI2_MODE, csr_csi2_mode, 0);
		SENINF_BITS(pSeninf, SENINF1_CSI2_MODE, csr_csi2_header_len, 0);
		SENINF_BITS(pSeninf, SENINF1_CSI2_DPHY_SYNC, SYNC_SEQ_MASK_0, 0xff00);
		SENINF_BITS(pSeninf, SENINF1_CSI2_DPHY_SYNC, SYNC_SEQ_PAT_0, 0x001d);
		SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_SPARE0,
			SENINF_READ_REG(pSeninf, SENINF1_CSI2_SPARE0) & 0xFFFFFFFE);
	} else { /*CPhy*/
		SENINF_BITS(pSeninf, SENINF1_CSI2_LNRD_TIMING, DATA_TERM_PARAMETER, 0);
		SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_CTL, (SENINF_READ_REG(pSeninf,
						 SENINF1_CSI2_CTL) | pCsiMipi->dataheaderOrder << 16));
		temp =
			(pCsiMipi->dlaneNum == SENSOR_MIPI_1_LANE) ? 1 :
			(pCsiMipi->dlaneNum == SENSOR_MIPI_2_LANE) ? 2 :
			(pCsiMipi->dlaneNum == SENSOR_MIPI_3_LANE) ? 4 : 5;
		SENINF_BITS(pSeninf, SENINF1_CSI2_MODE, csr_csi2_header_len, temp);

		temp = pCsiMipi->dlaneNum >= SENSOR_MIPI_1_LANE;
		SENINF_BITS(pSeninf, SENINF1_CSI2_CTRL_TRIO_CON, TRIO0_LPRX_EN,	temp);
		temp = pCsiMipi->dlaneNum >= SENSOR_MIPI_2_LANE;
		SENINF_BITS(pSeninf, SENINF1_CSI2_CTRL_TRIO_CON, TRIO1_LPRX_EN,	temp);
		temp = pCsiMipi->dlaneNum >= SENSOR_MIPI_3_LANE;
		SENINF_BITS(pSeninf, SENINF1_CSI2_CTRL_TRIO_CON, TRIO2_LPRX_EN,	temp);
		temp = pCsiMipi->dlaneNum >= SENSOR_MIPI_4_LANE;
		SENINF_BITS(pSeninf, SENINF1_CSI2_CTRL_TRIO_CON, TRIO3_LPRX_EN,	temp);

		SENINF_BITS(pSeninf, SENINF1_CSI2_MODE, csr_csi2_mode, 0x2);

		SENINF_BITS(pSeninf, SENINF1_CSI2_RESYNC_MERGE_CTL, CPHY_LANE_RESYNC_CNT, 3);
		SENINF_BITS(pSeninf, SENINF1_CSI2_RESYNC_MERGE_CTL, BYPASS_LANE_RESYNC, 0);
		SENINF_BITS(pSeninf, SENINF1_CSI2_RESYNC_MERGE_CTL, CDPHY_SEL, 1);
		SENINF_BITS(pSeninf, SENINF1_SYNC_RESYNC_CTL, SYNC_DETECTION_SEL, 1);
		SENINF_BITS(pSeninf, SENINF1_POST_DETECT_CTL, POST_EN, 1);
		SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_SPARE0, SENINF_READ_REG(pSeninf, SENINF1_CSI2_SPARE0) | 0x1);
	}

	SENINF_BITS(pSeninf, SENINF1_CSI2_CTL, CLOCK_HS_OPTION, 0);
	SENINF_BITS(pSeninf, SENINF1_CSI2_CTL, HSRX_DET_EN, 0);
	SENINF_BITS(pSeninf, SENINF1_CSI2_CTL, HS_TRAIL_EN, 1);
	SENINF_BITS(pSeninf, SENINF1_CSI2_HS_TRAIL, HS_TRAIL_PARAMETER, SENINF_HS_TRAIL_PARAMETER);

	/* set debug port to output packet number */
	SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_DGB_SEL, 0x8000001A);
	/*Enable CSI2 IRQ mask*/
	SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_INT_EN, 0xFFFFFFFF); /* turn on all interrupt */
	/*write clear CSI2 IRQ*/
	SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_INT_STATUS, 0xFFFFFFFF);
	/*Enable CSI2 Extend IRQ mask*/
	SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_INT_EN_EXT, 0x0000001f);/* turn on all interrupt */

	SENINF_BITS(pSeninf, SENINF1_CTRL, CSI2_SW_RST, 1);
	udelay(1);
	SENINF_BITS(pSeninf, SENINF1_CTRL, CSI2_SW_RST, 0);

	return ret;
}


static int powerOff(struct seninf *priv, void *pCsi)
{
	int ret = 0;
	struct seninf_csi_mipi *pCsiMipi = (struct seninf_csi_mipi *)pCsi;
	struct seninf_csi_info *pCsiInfo = pCsiMipi->pCsiInfo;
	volatile struct mipi_ana_reg_t *pMipirx = (struct mipi_ana_reg_t *)priv->mpCSI2Rx[pCsiInfo->port];
	volatile struct seninf_reg_t *pSeninf = (struct seninf_reg_t *)priv->mpSeninfCtrl[pCsiInfo->seninf];
	/* disable CSI2(2.5G) first*/
	SENINF_WRITE_REG(pSeninf, SENINF1_CSI2_CTL, SENINF_READ_REG(pSeninf, SENINF1_CSI2_CTL) & 0xFFFFFFE0);
	/* disable mipi BG */
	switch (pCsiInfo->port) {
	case CFG_CSI_PORT_0A:
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_BG_CORE_EN, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_BG_LPF_EN, 0);
		break;
	case CFG_CSI_PORT_0B:
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_BG_CORE_EN, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_BG_LPF_EN, 0);
		break;
	default:
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_BG_CORE_EN, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0A, RG_CSI0A_BG_LPF_EN, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_BG_CORE_EN, 0);
		SENINF_BITS(pMipirx, MIPI_RX_ANA00_CSI0B, RG_CSI0B_BG_LPF_EN, 0);
		break;
	}

	return ret;
}


static int __attribute__((unused)) seninf_reset(struct seninf *priv, unsigned int mipiPort)
{
	int i;
	volatile struct seninf_mux_reg_t_base *pMux;
	unsigned int          seninf = getCSIInfo(priv, mipiPort)->seninf;
	volatile struct seninf_reg_t  *pSeninf = (struct seninf_reg_t *)priv->mpSeninfCtrl[seninf];

	SENINF_BITS(pSeninf, SENINF1_CTRL, CSI2_SW_RST, 1);
	udelay(1);
	SENINF_BITS(pSeninf, SENINF1_CTRL, CSI2_SW_RST, 0);

	for (i = SENINF_MUX1; i < SENINF_MUX_NUM; i++)
		if (getSeninfTopMuxCtrl(priv, (unsigned int)i) == seninf && isMUXUsed(priv, (unsigned int)i)) {
			pMux = (struct seninf_mux_reg_t_base *)priv->mpSeninfMux[i];
			SENINF_BITS(pMux, SENINF1_MUX_CTRL, SENINF_MUX_SW_RST, 1);
			udelay(1);
			SENINF_BITS(pMux, SENINF1_MUX_CTRL, SENINF_MUX_SW_RST, 0);
		}

	return 0;
}

#if 0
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

static long seninf_ioctl(struct v4l2_subdev *sd,
						 unsigned int cmd, void *arg)
{
	struct seninf *priv = container_of(sd, struct seninf, subdev);
	int ret = 0;
	int *val = arg;

	switch (cmd) {
	case VIDIOC_SENINF_SET_CAMTGMUX:
		/* set camtg mux */
		setSeninfCamTGMuxCtrl(priv, (*val), (unsigned int)priv->muxSelect);
		break;
    case VIDIOC_SENINF_S_STREAM:
        printk("@@v4l2 VIDIOC_S_STREAM %d\n",(*val));
        /* Start streaming on sensor */
        ret = v4l2_subdev_call(sd, video, s_stream, (*val));
    	break;
    case VIDIOC_SENINF_DEBUG:
        printk("@@v4l2 VIDIOC_SENINF_DEBUG\n");
        /* Start streaming on sensor */
        seninf_debug(priv);
    	break;
	}

	return ret;
}

static long seninf_compat_ioctl(struct v4l2_subdev *sd,
								unsigned int cmd, unsigned long arg)
{
	return seninf_ioctl(sd, cmd, compat_ptr(arg));
}

static int seninf_set_fmt(struct v4l2_subdev *sd, struct v4l2_subdev_pad_config *cfg, struct v4l2_subdev_format *fmt)
{
	struct seninf *priv = container_of(sd, struct seninf, subdev);

	priv->idx = fmt->pad;
	priv->format = fmt->format.code;
	return 0;
}

static int seninf_s_stream(struct v4l2_subdev *sd, int on)
{
	struct seninf *priv = container_of(sd, struct seninf, subdev);
	int ret = 0;
	struct seninf_csi_mipi csiMipi;
	unsigned int inDataType;
	struct sensor_vc_info_struct vcInfo;
	unsigned int muxSelect;
	unsigned int pixelMode = ONE_PIXEL_MODE;
	struct seninf_csi_info *pCsiInfo;
	unsigned int port;
	unsigned int seninfSrc;

	unsigned char SensorHsyncPolarity = SENSOR_CLOCK_POLARITY_LOW;
	unsigned char SensorVsyncPolarity = SENSOR_CLOCK_POLARITY_LOW;
	unsigned char SensorPacketECCOrder = 1;
	unsigned char SensorMIPILaneNumber = SENSOR_MIPI_2_LANE; //louis
		//priv->ep[priv->idx].bus.mipi_csi2.num_data_lanes;
	unsigned int MIPIsensorType = MIPI_OPHY_NCSI2;
	volatile struct seninf_reg_t *pSeninf = (struct seninf_reg_t *)priv->mpSeninfHw;

	priv->muxSelect = muxSelect = 0; /* seninfMUXArbitration */
	//ov2685 port =1
	//ov5695 port =0
	port = 0; //priv->idx;	//louis
	pCsiInfo = getCSIInfo(priv, port);
	seninfSrc = pCsiInfo->seninf;
	printk("seninf pCsiInfo->seninf(%d) port(%d)\n", pCsiInfo->seninf, pCsiInfo->port);

	/*configureMipi*/
	csiMipi.enable          = 1;
	csiMipi.dataheaderOrder = SensorPacketECCOrder;
	csiMipi.dlaneNum        = SensorMIPILaneNumber;
	csiMipi.csi_type        = (MIPIsensorType == MIPI_CPHY) ? CSI2_2_5G_CPHY : CSI2_2_5G;
	csiMipi.pCsiInfo        = pCsiInfo;

	csiMipi.padSel = PAD_10BIT;

	inDataType = RAW_10BIT_FMT; //louis
	csiMipi.dpcm = 0; //louis
	//inDataType = (unsigned int)map_fmt(priv);
	//csiMipi.dpcm = priv->dpcm;

	if (on) {
#if 1 //louis
		/* Configure timestamp */
		SENINF_BITS(pSeninf, SENINF1_CTRL, SENINF_EN, 1);
		SENINF_BITS(pSeninf, SENINF1_CTRL_EXT, SENINF_CSI2_IP_EN, 1);
		printk(" @@# 1 ");	SENINF_WRITE_REG(pSeninf, SENINF_TG1_TM_STP, SENINF_TIMESTAMP_STEP);
#endif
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
		SENINF_WRITE_REG(pSeninf, SENINF_TOP_CAM_MUX_CTRL, 0x0); //louis SENINF_TOP_CAM_MUX_CTRL
		//SENINF_WRITE_REG(pSeninf,SENINF3_CSI2_CTL, 0x2096173); //louis //0x2096171 //0x2096173 //0x209617f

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
	.ioctl = seninf_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl32 = seninf_compat_ioctl,
#endif
	.s_power	= seninf_s_power,
};

static struct v4l2_subdev_ops seninf_subdev_ops = {
	.video	= &seninf_subdev_video_ops,
	.core	= &seninf_subdev_core_ops,
	.pad	= &seninf_subdev_pad_ops,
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

static int seninf_probe(struct platform_device *pdev)
{
	struct resource *res;
	unsigned int irq;
	int i = 0;
	int ret = 0;
	struct seninf *priv;
//	struct device_node *endpoint = NULL;
	struct device *dev = &pdev->dev;
	unsigned int irq_info[3];	/* Record interrupts info from device tree */

	printk("seninf probe +\n");
	priv = devm_kzalloc(&pdev->dev, sizeof(struct seninf), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;
	memset(priv, 0, sizeof(struct seninf));
	priv->dev = &pdev->dev;
	/* cam0 <reg 0> */
	/* cam1 <reg 1> */
#if 0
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
#endif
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
		priv->mpSeninfMux[i] =  priv->base_reg + 0x0d00 + 0x1000 * i;
	for (i = 0; i < SENINF_NUM; i++)
		priv->mpSeninfCSIRxConf[i] =  priv->base_reg + 0x0824 + 0x1000 * i;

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

#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
	priv->subdev.internal_ops = &seninf_internal_ops;
#endif
	v4l2_subdev_init(&priv->subdev, &seninf_subdev_ops);
	priv->subdev.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	priv->subdev.owner = THIS_MODULE;
	priv->subdev.dev = &pdev->dev;
	dev_set_drvdata(priv->subdev.dev, &priv->subdev);
	v4l2_set_subdevdata(&priv->subdev, &priv);

	snprintf(priv->subdev.name, V4L2_SUBDEV_NAME_SIZE, "%s.mipi-csi",
			 dev_name(&pdev->dev));

#if defined(CONFIG_MEDIA_CONTROLLER)
	priv->subdev.entity.obj_type = MEDIA_ENTITY_TYPE_V4L2_SUBDEV;
	priv->subdev.entity.graph_obj.id = 8;
	priv->subdev.flags = V4L2_SUBDEV_FL_HAS_DEVNODE;
	priv->subdev.entity.function = MEDIA_ENT_F_V4L2_SUBDEV_UNKNOWN;
	//priv->subdev.entity.num_backlinks = 0x33;
	priv->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&priv->subdev.entity, 0, NULL);
	//priv->subdev.entity.name = (char *)"seninf-v4l2-subdev-entity";
#endif
	ret = v4l2_async_register_subdev(&priv->subdev);
	if (ret < 0)
		return ret;

	pm_runtime_set_active(dev);
	pm_runtime_enable(dev);
	pm_runtime_idle(dev);

	printk("seninf probe -\n");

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
