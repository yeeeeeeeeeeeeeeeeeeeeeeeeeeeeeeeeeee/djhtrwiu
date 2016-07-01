/*
* Copyright (C) Fuzhou Rockchip Electronics Co.Ltd
* Author:
*      Chris Zhong <zyw@rock-chips.com>
*
* This program is free software; you can redistribute it and/or modify it
* under the terms of the GNU General Public License as published by the
* Free Software Foundation; either version 2 of the License, or (at your
* option) any later version.
*/

#ifndef _CDN_DP_REG_H
#define _CDN_DP_REG_H

#include <linux/bitops.h>

#define ADDR_IMEM		0x10000
#define ADDR_DMEM		0x20000

/* APB CFG addr: 0*/
#define APB_CTRL			0
#define XT_INT_CTRL			0x04
#define MAILBOX_FULL_ADDR		0x08
#define MAILBOX_EMPTY_ADDR		0x0c
#define MAILBOX0_WR_DATA		0x10
#define MAILBOX0_RD_DATA		0x14
#define KEEP_ALIVE			0x18
#define VER_L				0x1c
#define VER_H				0x20
#define VER_LIB_L_ADDR			0x24
#define VER_LIB_H_ADDR			0x28
#define SW_DEBUG_L			0x2c
#define SW_DEBUG_H			0x30
#define MAILBOX_INT_MASK		0x34
#define MAILBOX_INT_STATUS		0x38
#define SW_CLK_L			0x3c
#define SW_CLK_H			0x40
#define SW_EVENTS0			0x44
#define SW_EVENTS1			0x48
#define SW_EVENTS2			0x4c
#define SW_EVENTS3			0x50
#define XT_OCD_CTRL			0x60
#define APB_INT_MASK			0x6c
#define APB_STATUS_MASK			0x70

/* audio decoder addr 0x30000 */
#define AUDIO_SRC_CNTL			0x30000
#define AUDIO_SRC_CNFG			0x30004
#define COM_CH_STTS_BITS		0x30008
#define STTS_BIT_CH(x)			(0x3000c + (x << 2))
#define SPDIF_CTRL_ADDR			0x3004c
#define SPDIF_CH1_CS_3100_ADDR		0x30050
#define SPDIF_CH1_CS_6332_ADDR		0x30054
#define SPDIF_CH1_CS_9564_ADDR		0x30058
#define SPDIF_CH1_CS_12796_ADDR		0x3005c
#define SPDIF_CH1_CS_159128_ADDR	0x30060
#define SPDIF_CH1_CS_191160_ADDR	0x30064
#define SPDIF_CH2_CS_3100_ADDR		0x30068
#define SPDIF_CH2_CS_6332_ADDR		0x3006c
#define SPDIF_CH2_CS_9564_ADDR		0x30070
#define SPDIF_CH2_CS_12796_ADDR		0x30074
#define SPDIF_CH2_CS_159128_ADDR	0x30078
#define SPDIF_CH2_CS_191160_ADDR	0x3007c
#define SMPL2PKT_CNTL			0x30080
#define SMPL2PKT_CNFG			0x30084
#define FIFO_CNTL			0x30088
#define FIFO_STTS			0x3008c

/* source pif addr: 0x30800*/
#define SOURCE_PIF_WR_ADDR		0x30800
#define SOURCE_PIF_WR_REQ		0x30804
#define SOURCE_PIF_RD_ADDR		0x30808
#define SOURCE_PIF_RD_REQ		0x3080c
#define SOURCE_PIF_DATA_WR		0x30810
#define SOURCE_PIF_DATA_RD		0x30814
#define SOURCE_PIF_FIFO1_FLUSH		0x30818
#define SOURCE_PIF_FIFO2_FLUSH		0x3081c
#define SOURCE_PIF_STATUS		0x30820
#define SOURCE_PIF_INTERRUPT_SOURCE	0x30824
#define SOURCE_PIF_INTERRUPT_MASK	0x30828
#define SOURCE_PIF_PKT_ALLOC_REG	0x3082c
#define SOURCE_PIF_PKT_ALLOC_WR_EN	0x30830
#define SOURCE_PIF_SW_RESET		0x30834

/* csc addr: 0x40000*/
#define VIDEO_CORE_CSC_B2Y_L1		0x40000
#define VIDEO_CORE_CSC_B2Y_L2		0x40004
#define VIDEO_CORE_CSC_R2Y_L1		0x40008
#define VIDEO_CORE_CSC_R2Y_L2		0x4000c
#define VIDEO_CORE_CSC_R2CB_CB2G_L1	0x40010
#define VIDEO_CORE_CSC_R2CB_CB2G_L2	0x40014
#define VIDEO_CORE_CSC_B2CR_CR2G_L1	0x40018
#define VIDEO_CORE_CSC_B2CR_CR2G_L2	0x4001c
#define VIDEO_CORE_DTV_OPTION_L1	0x40020
#define VIDEO_CORE_DTV_OPTION_L2	0x40024
#define VIDEO_CORE_FILTER_OPTION	0x40028
#define VIDEO_CORE_DITHER_OPTION	0x4002c
#define VIDEO_CORE_DEDITHER_OPTION	0x40030
#define VIDEO_CORE_CONFIG_L1		0x40034
#define VIDEO_CORE_CONFIG_L2		0x40038
#define VIDEO_CORE_CONFIG_L3		0x4003c
#define VIDEO_CORE_CONFIG_L4		0x40040
#define VIDEO_CORE_BYPASS		0x40044

/* bellow registers need access by mailbox */
/* source car addr: 0x900*/
#define SOURCE_HDTX_CAR			0x0900
#define SOURCE_DPTX_CAR			0x0904
#define SOURCE_PHY_CAR			0x0908
#define SOURCE_CEC_CAR			0x090c
#define SOURCE_CBUS_CAR			0x0910
#define SOURCE_PKT_CAR			0x0918
#define SOURCE_AIF_CAR			0x091c
#define SOURCE_CIPHER_CAR		0x0920
#define SOURCE_CRYPTO_CAR		0x0924

/* clock meters addr: 0xa00 */
#define CM_CTRL				0x0a00
#define CM_I2S_CTRL			0x0a04
#define CM_SPDIF_CTRL			0x0a08
#define CM_VID_CTRL			0x0a0c
#define CM_LANE_CTRL			0x0a10
#define I2S_NM_STABLE			0x0a14
#define I2S_NCTS_STABLE			0x0a18
#define SPDIF_NM_STABLE			0x0a1c
#define SPDIF_NCTS_STABLE		0x0a20
#define NMVID_MEAS_STABLE		0x0a24
#define I2S_MEAS			0x0a40
#define SPDIF_MEAS			0x0a80
#define NMVID_MEAS			0x0ac0

/* source vif addr: 0xb00*/
#define BND_HSYNC2VSYNC			0x0b00
#define HSYNC2VSYNC_F1_L1		0x0b04
#define HSYNC2VSYNC_F2_L1		0x0b08
#define HSYNC2VSYNC_STATUS		0x0b0c
#define HSYNC2VSYNC_POL_CTRL		0x0b10

/* dptx phy addr: 0x2000 */
#define DP_TX_PHY_CONFIG_REG		0x2000
//#define DP_TX_PHY_STATUS_REG		0x2004
#define DP_TX_PHY_SW_RESET		0x2004
#define DP_TX_PHY_SCRAMBLER_SEED	0x2008
#define DP_TX_PHY_TRAINING_01_04	0x200c
#define DP_TX_PHY_TRAINING_05_08	0x2010
#define DP_TX_PHY_TRAINING_09_10	0x2014
#define TEST_COR			0x23fc

/* dptx hpd addr: 0x2100 */
#define HPD_IRQ_DET_MIN_TIMER		0x2100
#define HPD_IRQ_DET_MAX_TIMER		0x2104
#define HPD_UNPLGED_DET_MIN_TIMER	0x2108
#define HPD_STABLE_TIMER		0x210c
#define HPD_FILTER_TIMER		0x2110
#define HPD_EVENT_MASK			0x211c
#define HPD_EVENT_DET			0x2120

/* dpyx framer addr: 0x2200 */
#define DP_FRAMER_GLOBAL_CONFIG		0x2200
#define DP_SW_RESET			0x2204
#define DP_FRAMER_TU			0x2208
#define DP_FRAMER_PXL_REPR		0x220c
#define DP_FRAMER_SP			0x2210
#define AUDIO_PACK_CONTROL		0x2214
#define DP_VC_TABLE(x)			(0x2218 + (x << 2))
#define DP_VB_ID			0x2258
#define DP_MTPH_LVP_CONTROL		0x225c
#define DP_MTPH_SYMBOL_VALUES		0x2260
#define DP_MTPH_ECF_CONTROL		0x2264
#define DP_MTPH_ACT_CONTROL		0x2268
#define DP_MTPH_STATUS			0x226c
#define DP_INTERRUPT_SOURCE		0x2270
#define DP_INTERRUPT_MASK		0x2274
#define DP_FRONT_BACK_PORCH		0x2278
#define DP_BYTE_COUNT			0x227c

/* dptx stream addr: 0x2200 */
#define MSA_HORIZONTAL_0		0x2280
#define MSA_HORIZONTAL_1		0x2284
#define MSA_VERTICAL_0			0x2288
#define MSA_VERTICAL_1			0x228c
#define MSA_MISC			0x2290
#define STREAM_CONFIG			0x2294
#define AUDIO_PACK_STATUS		0x2298
#define VIF_STATUS			0x229c
#define PCK_STUFF_STATUS_0		0x22a0
#define PCK_STUFF_STATUS_1		0x22a4
#define INFO_PACK_STATUS		0x22a8
#define RATE_GOVERNOR_STATUS		0x22ac
#define DP_HORIZONTAL			0x22b0
#define DP_VERTICAL_0			0x22b4
#define DP_VERTICAL_1			0x22b8
#define DP_BLOCK_SDP			0x22bc

/* dptx glbl addr: 0x2300 */
#define DPTX_LANE_EN			0x2300
#define DPTX_ENHNCD			0x2304
#define DPTX_INT_MASK			0x2308
#define DPTX_INT_STATUS			0x230c

/* dp aux addr: 0x2800 */
#define DP_AUX_HOST_CONTROL		0x2800
#define DP_AUX_INTERRUPT_SOURCE		0x2804
#define DP_AUX_INTERRUPT_MASK		0x2808
#define DP_AUX_SWAP_INVERSION_CONTROL	0x280c
#define DP_AUX_SEND_NACK_TRANSACTION	0x2810
#define DP_AUX_CLEAR_RX			0x2814
#define DP_AUX_CLEAR_TX			0x2818
#define DP_AUX_TIMER_STOP		0x281c
#define DP_AUX_TIMER_CLEAR		0x2820
#define DP_AUX_RESET_SW			0x2824
#define DP_AUX_DIVIDE_2M		0x2828
#define DP_AUX_TX_PREACHARGE_LENGTH	0x282c
#define DP_AUX_FREQUENCY_1M_MAX		0x2830
#define DP_AUX_FREQUENCY_1M_MIN		0x2834
#define DP_AUX_RX_PRE_MIN		0x2838
#define DP_AUX_RX_PRE_MAX		0x283c
#define DP_AUX_TIMER_PRESET		0x2840
#define DP_AUX_NACK_FORMAT		0x2844
#define DP_AUX_TX_DATA			0x2848
#define DP_AUX_RX_DATA			0x284c
#define DP_AUX_TX_STATUS		0x2850
#define DP_AUX_RX_STATUS		0x2854
#define DP_AUX_RX_CYCLE_COUNTER		0x2858
#define DP_AUX_MAIN_STATES		0x285c
#define DP_AUX_MAIN_TIMER		0x2860
#define DP_AUX_AFE_OUT			0x2864

/* crypto addr: 0x5800 */
#define CRYPTO_HDCP_REVISION		0x5800
#define HDCP_CRYPTO_CONFIG		0x5804
#define CRYPTO_INTERRUPT_SOURCE		0x5808
#define CRYPTO_INTERRUPT_MASK		0x580c
#define CRYPTO22_CONFIG			0x5818
#define CRYPTO22_STATUS			0x581c
#define SHA_256_DATA_IN			0x583c
#define SHA_256_DATA_OUT_(x)		(0x5850 + (x << 2))
#define AES_32_KEY_(x)			(0x5870 + (x << 2))
#define AES_32_DATA_IN			0x5880
#define AES_32_DATA_OUT_(x)		(0x5884 + (x << 2))
#define CRYPTO14_CONFIG			0x58a0
#define CRYPTO14_STATUS			0x58a4
#define CRYPTO14_PRNM_OUT		0x58a8
#define CRYPTO14_KM_0			0x58ac
#define CRYPTO14_KM_1			0x58b0
#define CRYPTO14_AN_0			0x58b4
#define CRYPTO14_AN_1			0x58b8
#define CRYPTO14_YOUR_KSV_0		0x58bc
#define CRYPTO14_YOUR_KSV_1		0x58c0
#define CRYPTO14_MI_0			0x58c4
#define CRYPTO14_MI_1			0x58c8
#define CRYPTO14_TI_0			0x58cc
#define CRYPTO14_KI_0			0x58d0
#define CRYPTO14_KI_1			0x58d4
#define CRYPTO14_BLOCKS_NUM		0x58d8
#define CRYPTO14_KEY_MEM_DATA_0		0x58dc
#define CRYPTO14_KEY_MEM_DATA_1		0x58e0
#define CRYPTO14_SHA1_MSG_DATA		0x58e4
#define CRYPTO14_SHA1_V_VALUE_(x)	(0x58e8 + (x << 2))
#define TRNG_CTRL			0x58fc
#define TRNG_DATA_RDY			0x5900
#define TRNG_DATA			0x5904

/* cipher addr: 0x60000  */
#define HDCP_REVISION			0x60000
#define INTERRUPT_SOURCE		0x60004
#define INTERRUPT_MASK			0x60008
#define HDCP_CIPHER_CONFIG		0x6000c
#define AES_128_KEY_0			0x60010
#define AES_128_KEY_1			0x60014
#define AES_128_KEY_2			0x60018
#define AES_128_KEY_3			0x6001c
#define AES_128_RANDOM_0		0x60020
#define AES_128_RANDOM_1		0x60024
#define CIPHER14_KM_0			0x60028
#define CIPHER14_KM_1			0x6002c
#define CIPHER14_STATUS			0x60030
#define CIPHER14_RI_PJ_STATUS		0x60034
#define CIPHER_MODE			0x60038
#define CIPHER14_AN_0			0x6003c
#define CIPHER14_AN_1			0x60040
#define CIPHER22_AUTH			0x60044
#define CIPHER14_R0_DP_STATUS		0x60048
#define CIPHER14_BOOTSTRAP		0x6004c

/* mailbox */
#define MB_OPCODE_ID			0
#define MB_MODULE_ID			1
#define MB_SIZE_MSB_ID			2
#define MB_SIZE_LSB_ID			3
#define MB_DATA_ID			4

#define MB_MODULE_ID_DP_TX      	0x01
#define MB_MODULE_ID_HDCP_TX    	0x07
#define MB_MODULE_ID_HDCP_RX    	0x08
#define MB_MODULE_ID_HDCP_GENERAL	0x09
#define MB_MODULE_ID_GENERAL    	0x0A

/* general opcode defines host->controller */
#define GENERAL_MAIN_CONTROL            0x01
#define GENERAL_TEST_ECHO               0x02
#define GENERAL_BUS_SETTINGS            0x03
#define GENERAL_TEST_ACCESS             0x04

#define GENERAL_MAIN_CONTROL_SET_ACTIVE_BIT         0

#define GENERAL_BUS_SETTINGS_DPCD_BUS_BIT           0
#define GENERAL_BUS_SETTINGS_DPCD_BUS_LOCK_BIT      1
#define GENERAL_BUS_SETTINGS_HDCP_BUS_BIT           2
#define GENERAL_BUS_SETTINGS_HDCP_BUS_LOCK_BIT      3
#define GENERAL_BUS_SETTINGS_CAPB_OWNER_BIT         4
#define GENERAL_BUS_SETTINGS_CAPB_OWNER_LOCK_BIT    5

/* general opcode defines controller->host */

#define GENERAL_MAIN_CONTROL_RESP        0x01
#define GENERAL_TEST_ECHO_RESP           0x02
#define GENERAL_BUS_SETTINGS_RESP        0x03

#define GENERAL_BUS_SETTINGS_RESP_DPCD_BUS_BIT      0
#define GENERAL_BUS_SETTINGS_RESP_HDCP_BUS_BIT      1
#define GENERAL_BUS_SETTINGS_RESP_CAPB_OWNER_BIT    2

#define GENERAL_BUS_SETTINGS_RESP_SUCCESS           0
#define GENERAL_BUS_SETTINGS_RESP_LOCK_ERROR        1

#define DPTX_SET_POWER_MNG			0x00
#define DPTX_SET_HOST_CAPABILITIES		0x01
#define DPTX_GET_EDID				0x02
#define DPTX_READ_DPCD				0x03
#define DPTX_WRITE_DPCD				0x04
#define DPTX_ENABLE_EVENT			0x05
#define DPTX_WRITE_REGISTER			0x06
#define DPTX_READ_REGISTER			0x07
#define DPTX_WRITE_FIELD			0x08
#define DPTX_TRAINING_CONTROL			0x09
#define DPTX_READ_EVENT				0x0A
#define DPTX_READ_LINK_STAT			0x0B
#define DPTX_SET_VIDEO				0x0C
#define DPTX_SET_AUDIO				0x0D
#define DPTX_GET_LAST_AUX_STAUS			0x0E
#define DPTX_SET_LINK_BREAK_POINT		0x0F
#define DPTX_FORCE_LANES			0x10
#define DPTX_HPD_STATE				0x11

#define DPTX_EVENT_ENABLE_HPD			BIT(0)
#define DPTX_EVENT_ENABLE_TRAINING		BIT(1)

#define LINK_TRAINING_NOT_ACTIVE		0
#define LINK_TRAINING_RUN			1
#define LINK_TRAINING_RESTART			2

#define CONTROL_VIDEO_IDLE			0
#define CONTROL_VIDEO_VALID			1

#define VIF_BYPASS_INTERLACE			BIT(13)
#define INTERLACE_FMT_DET			BIT(12)
#define INTERLACE_DTCT_WIN			0x20

#define DP_FRAMER_SP_INTERLACE_EN		BIT(2)
#define DP_FRAMER_SP_HSP			BIT(1)
#define DP_FRAMER_SP_VSP			BIT(0)

enum link_rate_type {
	LINK_RATE_1_62GBPS = 0x06,
	LINK_RATE_2_70GBPS = 0x0a,
	LINK_RATE_5_40GBPS = 0x14,
	LINK_RATE_8_10GBPS = 0x1e,
};

enum link_lane_count_type {
	LANE_COUNT1 = 1,
	LANE_COUNT2 = 2,
	LANE_COUNT4 = 4
};

enum voltage_swing_level {
	VOLTAGE_LEVEL_0,
	VOLTAGE_LEVEL_1,
	VOLTAGE_LEVEL_2,
	VOLTAGE_LEVEL_3,
};

enum pre_emphasis_level {
	PRE_EMPHASIS_LEVEL_0,
	PRE_EMPHASIS_LEVEL_1,
	PRE_EMPHASIS_LEVEL_2,
	PRE_EMPHASIS_LEVEL_3,
};

enum pattern_set {
	PRBS7		= BIT(0),
	D10_2		= BIT(1),
	TRAINING_PTN1	= BIT(2),
	TRAINING_PTN2	= BIT(3),
	DP_NONE		= BIT(4)
};

#define	FAST_LT_SUPPORT			1
#define FAST_LT_NOT_SUPPORT		0

#define LANE_MAPPING_NORMAL		0xe4
#define LANE_MAPPING_FLIPPED		0x1b

#define ENHANCED			1

#define	FULL_LT_STARTED			BIT(0)
#define FASE_LT_STARTED			BIT(1)
#define CLK_RECOVERY_FINISHED		BIT(2)
#define EQ_PHASE_FINISHED		BIT(3)
#define FASE_LT_START_FINISHED		BIT(4)
#define CLK_RECOVERY_FAILED		BIT(5)
#define EQ_PHASE_FAILED			BIT(6)
#define FASE_LT_FAILED			BIT(7)

#define DPTX_HPD_EVENT				BIT(0)
#define DPTX_TRAINING_EVENT			BIT(1)
#define HDCP_TX_STATUS_EVENT			BIT(4)
#define HDCP2_TX_IS_KM_STORED_EVENT		BIT(5)
#define HDCP2_TX_STORE_KM_EVENT			BIT(6)
#define HDCP_TX_IS_RECEIVER_ID_VALID_EVENT	BIT(7)

#define EDID_LENGTH_BYTE		0
#define EDID_SEGMENT_BUMBER		1
#define EDID_DATA			2
#define EDID_BLOCK_SIZE			128		

#define PIF_PKT_TYPE_VALID	BIT(16)
#define PIF_PKT_ALLOC_WR_EN	BIT(0)

#define F_FIFO1_FLUSH		BIT(0)
#define F_HOST_WR		BIT(0)
#define F_PACKET_TYPE(x)	(x << 8)

#define HSYNC2VSYNC_VPOL	BIT(2)
#define HSYNC2VSYNC_HPOL	BIT(1)

#define TU_SIZE			64

#define AUDIO_PACK_EN(x)	(x << 8)

#define ORIGINAL_SAMP_FREQ(x)	(x << 24)
#define SAMPLING_FREQ(x)	(x << 16)

#define SYNC_WR_TO_CH_ZERO	BIT(1)

/* register DP_TX_PHY_CONFIG_REG */
#define F_DP_TX_PHY_TRAINING_ENABLE(x) (((x) & ((1 << 1) - 1 )) << 0 )
#define F_DP_TX_PHY_TRAINING_ENABLE_RD(x) (((x) & (((1 << 1) -1 ) << 0 )) >> 0 )
#define F_DP_TX_PHY_TRAINING_TYPE(x) (((x) & ((1 << 4) - 1 )) << 1 )
#define F_DP_TX_PHY_TRAINING_TYPE_RD(x) (((x) & (((1 << 4) -1 ) << 1 )) >> 1 )
#define F_DP_TX_PHY_SCRAMBLER_BYPASS(x) (((x) & ((1 << 1) - 1 )) << 5 )
#define F_DP_TX_PHY_SCRAMBLER_BYPASS_RD(x) (((x) & (((1 << 1) -1 ) << 5 )) >> 5 )
#define F_DP_TX_PHY_ENCODER_BYPASS(x) (((x) & ((1 << 1) - 1 )) << 6 )
#define F_DP_TX_PHY_ENCODER_BYPASS_RD(x) (((x) & (((1 << 1) -1 ) << 6 )) >> 6 )
#define F_DP_TX_PHY_SKEW_BYPASS(x) (((x) & ((1 << 1) - 1 )) << 7 )
#define F_DP_TX_PHY_SKEW_BYPASS_RD(x) (((x) & (((1 << 1) -1 ) << 7 )) >> 7 )
#define F_DP_TX_PHY_DISPARITY_RST(x) (((x) & ((1 << 1) - 1 )) << 8 )
#define F_DP_TX_PHY_DISPARITY_RST_RD(x) (((x) & (((1 << 1) -1 ) << 8 )) >> 8 )
#define F_DP_TX_PHY_LANE0_SKEW(x) (((x) & ((1 << 3) - 1 )) << 9 )
#define F_DP_TX_PHY_LANE0_SKEW_RD(x) (((x) & (((1 << 3) -1 ) << 9 )) >> 9 )
#define F_DP_TX_PHY_LANE1_SKEW(x) (((x) & ((1 << 3) - 1 )) << 12 )
#define F_DP_TX_PHY_LANE1_SKEW_RD(x) (((x) & (((1 << 3) -1 ) << 12 )) >> 12 )
#define F_DP_TX_PHY_LANE2_SKEW(x) (((x) & ((1 << 3) - 1 )) << 15 )
#define F_DP_TX_PHY_LANE2_SKEW_RD(x) (((x) & (((1 << 3) -1 ) << 15 )) >> 15 )
#define F_DP_TX_PHY_LANE3_SKEW(x) (((x) & ((1 << 3) - 1 )) << 18 )
#define F_DP_TX_PHY_LANE3_SKEW_RD(x) (((x) & (((1 << 3) -1 ) << 18 )) >> 18 )
#define F_DP_TX_PHY_10BIT_ENABLE(x) (((x) & ((1 << 1) - 1 )) << 21 )
#define F_DP_TX_PHY_10BIT_ENABLE_RD(x) (((x) & (((1 << 1) -1 ) << 21 )) >> 21 )

/* register DP_FRAMER_GLOBAL_CONFIG */
#define F_NUM_LANES(x) (((x) & ((1 << 2) - 1 )) << 0 )
#define F_NUM_LANES_RD(x) (((x) & (((1 << 2) -1 ) << 0 )) >> 0 )
#define F_MST_SST(x) (((x) & ((1 << 1) - 1 )) << 2 )
#define F_MST_SST_RD(x) (((x) & (((1 << 1) -1 ) << 2 )) >> 2 )
#define F_GLOBAL_EN(x) (((x) & ((1 << 1) - 1 )) << 3 )
#define F_GLOBAL_EN_RD(x) (((x) & (((1 << 1) -1 ) << 3 )) >> 3 )
#define F_RG_EN(x) (((x) & ((1 << 1) - 1 )) << 4 )
#define F_RG_EN_RD(x) (((x) & (((1 << 1) -1 ) << 4 )) >> 4 )
#define F_NO_VIDEO(x) (((x) & ((1 << 1) - 1 )) << 5 )
#define F_NO_VIDEO_RD(x) (((x) & (((1 << 1) -1 ) << 5 )) >> 5 )
#define F_ENC_RST_DIS(x) (((x) & ((1 << 1) - 1 )) << 6 )
#define F_ENC_RST_DIS_RD(x) (((x) & (((1 << 1) -1 ) << 6 )) >> 6 )
#define F_WR_VHSYNC_FALL(x) (((x) & ((1 << 1) - 1 )) << 7 )
#define F_WR_VHSYNC_FALL_RD(x) (((x) & (((1 << 1) -1 ) << 7 )) >> 7 )

#define F_NMVID_REF_CYC(x) (((x) & ((1 << 24) - 1 )) << 0 )
#define F_NMVID_REF_CYC_RD(x) (((x) & (((1 << 24) -1 ) << 0 )) >> 0 )
#define F_NMVID_MEAS_TOLERANCE(x) (((x) & ((1 << 4) - 1 )) << 24 )
#define F_NMVID_MEAS_TOLERANCE_RD(x) (((x) & (((1 << 4) -1 ) << 24 )) >> 24 )

typedef enum _VIC_PXL_ENCODING_FORMAT
{
    PXL_RGB = 0x1,
    YCBCR_4_4_4 = 0x2,
    YCBCR_4_2_2 = 0x4,
    YCBCR_4_2_0 = 0x8,
    Y_ONLY = 0x10,
} VIC_PXL_ENCODING_FORMAT;

typedef enum _VIC_COLOR_DEPTH
{
    BCS_6 = 0x1,
    BCS_8 = 0x2,
    BCS_10 = 0x4,
    BCS_12 = 0x8,
    BCS_16 = 0x10,
} VIC_COLOR_DEPTH;

#endif /* _CDN_DP_REG_H */
