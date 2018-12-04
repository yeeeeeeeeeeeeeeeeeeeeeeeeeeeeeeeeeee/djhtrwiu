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

#ifndef __SENINF_DRV_DEF_H__
#define __SENINF_DRV_DEF_H__

#define PREFIX "[seninf]"
#define DEBUG_SENINF
#ifdef DEBUG_SENINF
#define PK_DBG(fmt, arg...)  pr_err(PREFIX fmt, ##arg)
#define PK_PR_ERR(fmt, arg...)  pr_err(fmt, ##arg)
#define PK_INFO(fmt, arg...) pr_debug(PREFIX fmt, ##arg)
#else
#define PK_DBG(fmt, arg...)
#define PK_PR_ERR(fmt, arg...)  pr_err(fmt, ##arg)
#define PK_INFO(fmt, arg...) pr_debug(PREFIX fmt, ##arg)
#endif
#if defined(SENINF_CLK_208M)
#define SENINF_TIMESTAMP_STEP     0x67
#define SENINF_SETTLE_DELAY       0x15
#define SENINF_HS_TRAIL_PARAMETER 0x8
#elif defined(SENINF_CLK_312M)
#define SENINF_TIMESTAMP_STEP     0x9b
#define SENINF_SETTLE_DELAY       0x20
#define SENINF_HS_TRAIL_PARAMETER 0xa
#else
#define SENINF_TIMESTAMP_STEP     0x67
#define SENINF_SETTLE_DELAY       0x15
#define SENINF_HS_TRAIL_PARAMETER 0x8
#endif

#define SENINF_DRV_DEBUG_DELAY 1000

#define SENSOR_CLOCK_POLARITY_HIGH     0
#define SENSOR_CLOCK_POLARITY_LOW      1
#define NUM_PADS	12

enum {
	MIPI_OPHY_NCSI2 = 0,
	MIPI_OPHY_CSI2  = 1,
	MIPI_CPHY       = 2,
};

struct sensor_vc_info_struct {
	unsigned short VC_Num;
	unsigned short VC_PixelNum;
	unsigned short ModeSelect;   /* 0: auto mode, 1:direct mode  */
	unsigned short EXPO_Ratio;   /* 1/1, 1/2, 1/4, 1/8 */
	unsigned short ODValue;      /* OD Value */
	unsigned short RG_STATSMODE; /* STATS divistion mdoe 0: 16x16, 1:8x8, 2:4x4, 3:1x1*/
	unsigned short VC0_ID;
	unsigned short VC0_DataType;
	unsigned short VC0_SIZEH;
	unsigned short VC0_SIZEV;
	unsigned short VC1_ID;
	unsigned short VC1_DataType;
	unsigned short VC1_SIZEH;
	unsigned short VC1_SIZEV;
	unsigned short VC2_ID;
	unsigned short VC2_DataType;
	unsigned short VC2_SIZEH;
	unsigned short VC2_SIZEV;
	unsigned short VC3_ID;
	unsigned short VC3_DataType;
	unsigned short VC3_SIZEH;
	unsigned short VC3_SIZEV;
	unsigned short VC4_ID;
	unsigned short VC4_DataType;
	unsigned short VC4_SIZEH;
	unsigned short VC4_SIZEV;
	unsigned short VC5_ID;
	unsigned short VC5_DataType;
	unsigned short VC5_SIZEH;
	unsigned short VC5_SIZEV;
};

enum {
	TEST_DISABLED = 0X0,
	TEST_PATTERN_MODE,
	TEST_DEBUG_MODE,
};

enum {
	CFG_CSI_PORT_0 = 0x0,/* 4D1C */
	CFG_CSI_PORT_1,      /* 4D1C */
	CFG_CSI_PORT_2,      /* 4D1C */
	CFG_CSI_PORT_0A,     /* 2D1C */
	CFG_CSI_PORT_0B,     /* 2D1C */
	CFG_CSI_PORT_MAX_NUM,
	CFG_CSI_PORT_NONE    /*for non-MIPI sensor */
};

enum {
	ONE_PIXEL_MODE  = 0x0,
	TWO_PIXEL_MODE  = 0x1,
	FOUR_PIXEL_MODE = 0x2,
};

#define SENINF_CAM_MUX_MIN      SENINF_MUX1
#define SENINF_CAM_MUX_MAX      SENINF_MUX3
#define SENINF_CAMSV_MUX_MIN    SENINF_MUX3
#define SENINF_CAMSV_MUX_MAX    SENINF_MUX_NUM

#define SENINF_PIXEL_MODE_CAM   TWO_PIXEL_MODE
#define SENINF_PIXEL_MODE_CAMSV FOUR_PIXEL_MODE

#define SENINF_TIMESTAMP_CLK    1000

enum {
	SENSOR_MIPI_1_LANE = 0,
	SENSOR_MIPI_2_LANE,
	SENSOR_MIPI_3_LANE,
	SENSOR_MIPI_4_LANE
};

enum {
	SENINF_MUX1 = 0x0,
	SENINF_MUX2 = 0x1,
	SENINF_MUX3 = 0x2,
	SENINF_MUX4 = 0x3,
	SENINF_MUX5 = 0x4,
	SENINF_MUX6 = 0x5,
	SENINF_MUX_NUM,
	SENINF_MUX_ERROR = -1,
};

enum {
	SENINF_1 = 0x0,
	SENINF_2 = 0x1,
	SENINF_3 = 0x2,
	SENINF_4 = 0x3,
	SENINF_5 = 0x4,
	SENINF_NUM,
};

enum {
	PAD_10BIT       = 0x0,
	PAD_8BIT_7_0    = 0x3,
	PAD_8BIT_9_2    = 0x4,
};

enum { /* 0:CSI2(2.5G), 3: parallel, 8:NCSI2(1.5G) */
	CSI2            = 0x0, /* 2.5G support */
	TEST_MODEL      = 0x1,
	CCIR656         = 0x2,
	PARALLEL_SENSOR = 0x3,
	SERIAL_SENSOR   = 0x4,
	HD_TV           = 0x5,
	EXT_CSI2_OUT1   = 0x6,
	EXT_CSI2_OUT2   = 0x7,
	MIPI_SENSOR     = 0x8,/* 1.5G support */
	VIRTUAL_CHANNEL_1  = 0x9,
	VIRTUAL_CHANNEL_2  = 0xA,
	VIRTUAL_CHANNEL_3  = 0xB,
	VIRTUAL_CHANNEL_4  = 0xC,
	VIRTUAL_CHANNEL_5  = 0xD,
	VIRTUAL_CHANNEL_6  = 0xE,
};

enum { /* 0:CSI2(2.5G), 1:NCSI2(1.5G) */
	CSI2_1_5G           = 0x0, /* 1.5G support */
	CSI2_2_5G           = 0x1, /* 2.5G support*/
	CSI2_2_5G_CPHY      = 0x2, /* 2.5G support*/
};

enum {
	RAW_8BIT_FMT        = 0x0,
	RAW_10BIT_FMT       = 0x1,
	RAW_12BIT_FMT       = 0x2,
	YUV422_FMT          = 0x3,
	RAW_14BIT_FMT       = 0x4,
	RGB565_MIPI_FMT     = 0x5,
	RGB888_MIPI_FMT     = 0x6,
	JPEG_FMT            = 0x7
};

enum {
	CMD_SENINF_GET_SENINF_ADDR,
	CMD_SENINF_DEBUG_TASK,
	CMD_SENINF_DEBUG_TASK_CAMSV,
	CMD_SENINF_DEBUG_PIXEL_METER,
	CMD_SENINF_MAX
};

/* MIPI sensor pad usage */
struct seninf_csi_info {
	unsigned int port;
	unsigned int         seninf;
};

struct seninf_csi_mipi {
	unsigned int     enable;
	struct seninf_csi_info  *pCsiInfo;
	unsigned int csi_type;
	unsigned int     dlaneNum;
	unsigned int     dpcm;
	unsigned int     dataheaderOrder;
	unsigned int     padSel;
};

#endif /*__SENINF_DRV_DEF_H__ */
