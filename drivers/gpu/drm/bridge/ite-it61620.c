// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright 2017-2019 ITE
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 * for more details.
 */
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/of_graph.h>
#include <linux/regmap.h>
#include <drm/drm_drv.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_bridge.h>
#include <drm/drm_probe_helper.h>
#include <drm/drm_edid.h>
#include <video/videomode.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_print.h>
#include <sound/hdmi-codec.h>
#include <linux/pm_runtime.h>

#include <crypto/hash.h>
#include <drm/display/drm_hdcp_helper.h>

#define EDID_BLOCK_SIZE 128
#define EDID_NUM_BLOCKS_MAX 2
#define EDID_R_BURST_NUM 16
#define DDC_FIFO_DEPTH 32

#define MIPIRX_I2C_ADDRESS (0x78 >> 1)
#define TX_I2C_ADDRESS (0xC0 >> 1)
#define CEC_I2C_ADDRESS (0xC8 >> 1)

#define REG_CTRL_PW 0xFF

#define REG_VENDER_ID_L 0x00
#define REG_VENDER_ID_H 0x01
#define REG_DEVICE_ID_L 0x02
#define REG_DEVICE_ID_H 0x03
#define REG_DEV_VERSION 0x04

#define RX_REG_BANK 0x0F
#define M_MIPIRX_BANK 0x01

#define RX_REG_RESET_CTRL 0x05
#define B_REF_CLOCK_RESET BIT(3)
#define RX_REG_CLK_CTRL 0x10
#define B_MIPI_INT_STATUS BIT(7)
#define RX_REG_D_RST 0x1A
#define B_D_RST BIT(0)
#define RX_REG_INT_STATUS_01 0x0A
#define B_INI_V_CHG BIT(0)
#define RX_REG_INT_POL 0x11
#define RX_REG_INT_MASK 0x114
#define B_V_CHG BIT(0)
#define RX_REG_INT_STATUS_02 0x22
#define B_INI_V_STB BIT(5)

#define RX_REG_HFP_L 0x30
#define RX_REG_HFP_H 0x31
#define RX_REG_HSW_L 0x32
#define RX_REG_HSW_H 0x33
#define RX_REG_HBP_L 0x34
#define RX_REG_HBP_H 0x35
#define RX_REG_HDEW_L 0x36
#define RX_REG_HDEW_H 0x37
#define RX_REG_HTOTAL_L 0x48
#define RX_REG_HTOTAL_H 0x49

#define RX_REG_VFP_L 0x3A
#define RX_REG_VFP_H 0x3B
#define RX_REG_VSW_L 0x3C
#define RX_REG_VSW_H 0x3D
#define RX_REG_VBP_L 0x3E
#define RX_REG_VBP_H 0x3F
#define RX_REG_VDEW_L 0x40
#define RX_REG_VDEW_H 0x41
#define RX_REG_POL 0x4E
#define B_MIPI_H_POL BIT(0)
#define B_MIPI_V_POL BIT(1)

#define RX_REG_D2P_RESET 0xA0
#define RX_REG_D2P_CTRL 0xA1
#define RX_REG_AUTO_D2P_RESET 0xA2
#define RX_REG_TUNEOPT 0xA9
#define RX_REG_DSC_RESET 0xAB
#define RX_REG_DSC_VFRD 0xAC

#define RX_REG_MIPI_CONFIG 0x112
#define B_MIPI_LANE_NUM 0x03
#define B_MIPI_PN_SWAP BIT(2)
#define B_MIPI_LANE_SWAP BIT(3)
#define RX_REG_HS_CTRL 0x118
#define RX_REG_LP_CTRL 0x119 /*TODO CHECK NEED OR NOT*/
#define RX_REG_MIPI_CTRL01 0x44
#define RX_REG_AUTO_SYNC 0x144
#define RX_REG_MV_MAX 0x146
#define RX_REG_FORCE_M 0x147/*TODO CHECK NEED OR NOT*/
#define B_FORCE_MHT_STB BIT(0)
#define RX_REG_MIPI_CTRL02 0x14E
#define B_FIFO_RST BIT(5)

#define TX_REG_STATUS01 0x07
#define B_INT_STATUS BIT(0)
#define B_HPD_STATUS BIT(1)
#define B_VIDEO_STB  BIT(2)

#define TX_REG_HDMITX_BANK 0x0F
#define M_HDMITX_BANK 0x03
#define B_INT_EVENT_HDMI BIT(4)
#define B_INT_EVENT_CEC BIT(5)
#define TX_REG_RESET_1_CTRL 0x05
#define B_REFERENCE_CLOCK_RESET BIT(0)
#define B_VIDEO_RESET BIT(1)
#define B_AUDIO_RESET BIT(2)
#define B_AUX_RESET BIT(3)
#define B_IPCLK_RESET BIT(4)
#define B_SDM_RESET BIT(5)
#define B_TCLK_RESET BIT(6)

#define TX_REG_RESET_2_CTRL 0x06

#define TX_REG_V_STS 0x09
#define B_V_STABLE BIT(2)
#define B_TMDS_STABLE BIT(3)

#define TX_REG_SYS_CONFIG 0x0C
#define B_EN_HDMI BIT(6)
#define B_INT_POL BIT(0)
#define B_INT_MODE BIT(1)
#define B_INT_OUT_STATUS BIT(2)
#define B_INT_OUTPUT BIT(3)

#define TX_REG_INT1 0x10
#define TX_REG_INT_MASK1 0x18
#define B_HPD_CHG BIT(0)
#define B_RXSEN_CHANGE BIT(2)
#define B_INT_AUTH_F BIT(3)
#define B_INT_AUTH_D BIT(4)

#define TX_REG_INT2 0x11
#define TX_REG_INT_MASK2 0x19
#define B_KSV_CHECK BIT(1)

#define REG_TX_INT_CTRL 0x21
#define B_DIS_INT_OUTPUT BIT(5)
#define TX_REG_CLOCK_PWD_CTRL 0x2B

#define TX_REG_AFE0E 0x0E
#define TX_REG_AFE30 0x30
#define TX_REG_AFE33 0x33
#define TX_REG_AFE34 0x34
#define TX_REG_AFE35 0x35
#define TX_REG_AFEE9 0xE9
#define TX_REG_AFE_XP 0x219
#define TX_REG_AFE_XLC1 0x220
#define TX_REG_AFE_XLC2 0x223
#define TX_REG_AFE_XLC3 0x226
#define TX_REG_AFE_DRV 0x23B

#define TX_REG_CR_1_CTRL 0x3A /*TODO*/
#define TX_REG_CR_2_CTRL 0x3F /*TODO*/

#define TX_REG_R0TM 0x5A
#define TX_REG_SHA_SEL 0x5D

#define TX_REG_HDCP_CTRL1 0x60
#define B_CPDESIRED BIT(0)
#define TX_REG_HDCP_PRO 0x61
#define B_AUTH_FIRE BIT(0)
#define B_LIST_CHK_DONE BIT(4)
#define B_LIST_CHK_FAIL BIT(5)
#define TX_REG_HDCP_CTRL2 0x62
#define TX_REG_AUTOMUTE 0x65
#define B_AN_SEL BIT(0)
#define B_EN_AN_GEN BIT(1)
#define B_EN_M0_RD BIT(5)
#define TX_REG_HDCP_CTRL3 0x1BA
#define B_PAUSE BIT(7)

#define TX_REG_VD_CTRL1 0xA8
#define TX_REG_VD_CTRL2 0xA4
#define B_VIDEO_FIFO_REST BIT(0)
#define TX_REG_VD_CTRL3 0xB7

#define TX_REG_AUD_SPDIF 0x23
#define TX_REG_AUD_CTRL 0xB8
#define TX_REG_AUD_FMT 0xBA
#define TX_REG_EN_AUDIO 0xBB
#define TX_REG_AUD_FIFO1 0xBC
#define TX_REG_AUD_FIFO2 0xBD
#define TX_REG_AUD_STS1 0x1F0
#define B_EN_AUD_NLPCM BIT(1)
#define TX_REG_AUD_STS2 0x1F3
#define TX_REG_AUD_STS3 0x1F4

#define TX_REG_LINK_CTRL0 0xD3 /*TODO AUDIO MUTE*/
#define B_EN_AUDIO_MUTE BIT(5)

#define TX_REG_V_QUEUE 0xE7 /*TODO*/
#define TX_REG_V_TU 0xEB /*TODO*/

#define TX_REG_HPD_CONFIG 0xF6

#define TX_REG_CEC_CONFIG 0xFA
#define B_EN_CEC BIT(0)

#define TX_REG_DDC_CTRL1 0x1A0
#define TX_REG_DDC_ADDR 0x1A1
#define DDC_HDCP_ADDR 0x74
#define DDC_EDID_ADDR 0xA0
#define TX_REG_DDC_OFFSET 0x1A2
#define TX_REG_DDC_NUM_L 0x1A3
#define TX_REG_DDC_NUM_H 0x1A4
#define TX_REG_DDC_SEGMENT 0x1A5
#define TX_REG_DDC_COMMAND 0x1A6
#define DDC_COMMAND_BURST_R 0X00
#define DDC_COMMAND_BURST_W 0X01
#define DDC_COMMAND_EDID_RD 0X03
#define DDC_COMMAND_FIFO_CLR 0X09
#define DDC_COMMAND_ABORT 0X0F
#define TX_REG_DDC_CTRL2 0x1AD
#define B_DDC_REST BIT(4)
#define TX_REG_DDC_STATUS 0x1A7
#define B_DDC_TX_DONE BIT(7)
#define TX_REG_DDC_FIFO 0x1A8
#define TX_REG_DDC_FIFO_STS 0x1AE

#define TX_REG_HDMI_CTRL1 0x1B8
#define B_EN_HDMI_MODE BIT(0)
#define TX_REG_HDMI_CTRL2 0x1B9
#define B_EN_AVMUTE BIT(0)
#define TX_REG_EN_PKT1 0x1BF
#define B_EN_AVI BIT(0)
#define B_AVI_RP BIT(1)
#define B_EN_AUD BIT(2)
#define B_EN_AUD_RP BIT(3)
#define TX_REG_EN_PKT2 0x1C0
#define B_EN_GEN BIT(4)
#define B_GEN_RP BIT(5)

#define TX_REG_AVIINFO_DB00 0x1D0
#define TX_REG_AVIINFO_DB01 0x1D1
#define TX_REG_AVIINFO_DB02 0x1D2
#define TX_REG_AVIINFO_DB03 0x1D3
#define TX_REG_AVIINFO_DB04 0x1D4
#define TX_REG_AVIINFO_DB05 0x1D5
#define TX_REG_AVIINFO_DB06 0x1D6
#define TX_REG_AVIINFO_DB07 0x1D7
#define TX_REG_AVIINFO_DB08 0x1D8
#define TX_REG_AVIINFO_DB09 0x1D9
#define TX_REG_AVIINFO_DB10 0x1DA
#define TX_REG_AVIINFO_DB11 0x1DB
#define TX_REG_AVIINFO_DB12 0x1DC
#define TX_REG_AVIINFO_DB13 0x1DD
#define TX_REG_AVIINFO_DB14 0x1DE

#define TX_REG_AUDINFO_DB01 0x1E0
#define TX_REG_AUDINFO_DB02 0x1E1
#define TX_REG_AUDINFO_DB03 0x1E2
#define TX_REG_AUDINFO_DB04 0x1E3
#define TX_REG_AUDINFO_DB05 0x1E4
#define TX_REG_AUDINFO_DB06 0x1E5
#define TX_REG_AUDINFO_DB07 0x1E6
#define TX_REG_AUDINFO_DB08 0x1E7
#define TX_REG_AUDINFO_DB09 0x1E8
#define TX_REG_AUDINFO_DB10 0x1E9

#define TX_REG_SSC_PD 0x211

#define TX_REG_TXPLL_CTRL 0x218
#define TX_REG_XLC_7_CTRL 0x227

#define TX_REG_TXDRV_PD_CTRL 0x23D
#define TX_REG_TXDRV_CTRL 0x240
#define TX_REG_AUX_CTRL 0x244 /*TODO*/
#define TX_REG_IPLL_CTRL 0x248

#define TX_REG_HDCP_ARI_L 0x63
#define TX_REG_HDCP_ARI_H 0x64

#define TX_REG_HDCP_AUTH_STS 0x67

#define TX_REG_HDCP_BKSV1 0x68
#define TX_REG_HDCP_BKSV2 0x69
#define TX_REG_HDCP_BKSV3 0x6A
#define TX_REG_HDCP_BKSV4 0x6B
#define TX_REG_HDCP_BKSV5 0x6C

#define TX_REG_HDCP_BRI_L 0x6D
#define TX_REG_HDCP_BRI_H 0x6E

#define TX_REG_HDCP_AKSV1 0x6F
#define TX_REG_HDCP_AKSV2 0x70
#define TX_REG_HDCP_AKSV3 0x71
#define TX_REG_HDCP_AKSV4 0x72
#define TX_REG_HDCP_AKSV5 0x73

#define TX_REG_ANM0V1 0x74
#define TX_REG_ANM0V2 0x75
#define TX_REG_ANM0V3 0x76
#define TX_REG_HDCP_AN_M0_V4 0x77
#define TX_REG_HDCP_AN_M05 0x78
#define TX_REG_HDCP_AN_M06 0x79
#define TX_REG_HDCP_AN_M07 0x7A
#define TX_REG_HDCP_AN_M08 0x7B

#define TX_REG_HDCP_BCAPS 0x7C
#define B_KSV_READY BIT(5)
#define TX_REG_HDCP_BSTS_L 0x7D
#define TX_REG_HDCP_BSTS_H 0x7E

#define TX_REG_AUDPKT_N_0 0x3AB
#define TX_REG_AUDPKT_N_1 0x3AC
#define TX_REG_AUDPKT_N_2 0x3AD

#define SOFT_DDC_TIMEOUT_MS 100

#define MAX_HDCP_DOWN_STREAM_COUNT 10/* TODO*/
#define HDCP_SHA1_FIFO_LEN (MAX_HDCP_DOWN_STREAM_COUNT * 5 + 10)

enum video_state {
	it61620_VIDEO_OFF = 0x00,
	it61620_VIDEO_WAIT,
	it61620_VIDEO_ON,
};

enum hdcp_state {
	CP_NONE = 0x00,
	CP_GOING = 0x01,
	CP_DONE = 0x02,
	CP_PAUSE = 0x82,
	CP_FAIL = 0x03,
	CP_SKIP_NOT_VAILD = 0x83,
};

enum it61620_audio_select {
	I2S = 0,
	SPDIF,
};

enum it61620_audio_word_length {
	WORD_LENGTH_16BIT = 0x0,
	WORD_LENGTH_18BIT = 0x1,
	WORD_LENGTH_20BIT = 0x2,
	WORD_LENGTH_24BIT = 0x3,
};

enum it61620_audio_sample_rate {
	SAMPLE_RATE_32K = 0x3,
	SAMPLE_RATE_48K = 0x2,
	SAMPLE_RATE_64K = 0xB,
	SAMPLE_RATE_96K = 0xA,
	SAMPLE_RATE_192K = 0xE,
	SAMPLE_RATE_44_1K = 0x0,
	SAMPLE_RATE_88_2K = 0x8,
	SAMPLE_RATE_176_4K = 0xC,
};

enum it61620_audio_type {
	LPCM = 0,
	NLPCM,
};

struct it61620_audio {
	enum it61620_audio_select select;
	enum it61620_audio_type type;
	enum it61620_audio_sample_rate sample_rate;
	u8 word_length;
	u8 channel_count;
	u8 audfmt;
	unsigned int audio_enable;
	unsigned int sample_width;
	unsigned int channel_number;
	unsigned int user_cts;
	u8 infoframe[HDMI_INFOFRAME_SIZE(AUDIO)];
	unsigned char channel_status[AES_IEC958_STATUS_SIZE];
};

struct it61620_mipirx {
	u8 lane_num;
	u8 pn_swap;
	u8 lane_swap;
};

struct hdmi_afe_setting {
	unsigned int clock;
	unsigned int h2on_pll;
	unsigned int hs;
	unsigned int reg280_297[24];
};

struct it61620_platform_data {
	struct regulator *pwr18;
	struct regulator *ovdd;
	struct gpio_desc *gpiod_hdmi_pwr;
	struct gpio_desc *gpiod_reset;
	struct gpio_desc *gpiod_hpd;
};

struct it61620 {
	struct drm_bridge bridge;
	struct drm_connector connector;
	struct device *dev;
	enum drm_connector_status connector_status;
	struct drm_device *drm;

	struct i2c_client *it61620_i2c;
	struct i2c_client *mipirx_i2c;
	struct i2c_client *tx_i2c;
	struct i2c_client *cec_i2c;
	struct regmap *it61620_regmap;
	struct regmap *mipirx_regmap;
	struct regmap *tx_regmap;
	struct regmap *cec_regmap;

	struct work_struct hdcp_wait_ksv_list;
	struct delayed_work hdcp_work;

	bool en_ext_hpd_irq;
	int ext_hpd_irq;
	int ext_hpd_value;
	bool bridge_hpd_enable;

	struct it61620_platform_data pdata;
	bool powered;
	bool is_hdmi;
	bool en_audio;

	wait_queue_head_t wq;

	/* operations can only be served one at the time */
	struct mutex lock;

	enum drm_connector_status status;

	enum video_state video_state;
	struct hdmi_avi_infoframe avi_info;

	struct it61620_audio audio_config;

	/* it61620 DSI RX related params */
	struct drm_display_mode curr_mode;
	struct device_node *host_node;
	struct mipi_dsi_device *dsi;
	struct it616200_brg *brg;
	struct device_node *dsi_node;

	struct it61620_mipirx mipirx_config;

	struct videomode vm;

	struct platform_device *audio_pdev;
	hdmi_codec_plugged_cb plugged_cb;
	struct device *codec_dev;

	struct i2c_adapter	ddc;

	enum hdcp_state hdcp_state;
	u8 hdcp_down_stream_count;
	u8 sha1_input[HDCP_SHA1_FIFO_LEN];
};

static struct edid *it61620_bridge_edid_read(struct drm_bridge *bridge,
					     struct drm_connector *connector);
static enum drm_mode_status
		it61620_mode_valid(struct it61620 *it61620,
				   const struct drm_display_mode *mode);
static void it61620_show_drm_video_mode(struct it61620 *it61620,
					const struct videomode *vm);
static void it61620_stop_hdcp(struct it61620 *it61620);
static void it61620_start_hdcp(struct it61620 *it61620);
static inline void hdmi_enable_avmute(struct it61620 *it61620, bool enable);
static void it61620_notify_hpd(struct it61620 *it61620);

static struct it61620 *bridge_to_it61620(struct drm_bridge *bridge)
{
	return container_of(bridge, struct it61620, bridge);
}

static struct it61620 *connector_to_it61620(struct drm_connector *con)
{
	return container_of(con, struct it61620, connector);
}

static const struct regmap_config it61620_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,
	.max_register = 0xff,
	.cache_type = REGCACHE_NONE,
};

static const struct regmap_range it61620_tx_volatile_ranges[] = {
	{ .range_min = 0, .range_max = 0x3ff},
};

static const struct regmap_access_table it61620_tx_volatile_table = {
	.yes_ranges = it61620_tx_volatile_ranges,
	.n_yes_ranges = ARRAY_SIZE(it61620_tx_volatile_ranges),
};

static const struct regmap_range_cfg it61620_tx_regmap_ranges[] = {
	{
		.range_min = 0,
		.range_max = 0x3ff,
		.selector_reg = TX_REG_HDMITX_BANK,
		.selector_mask = M_HDMITX_BANK,
		.selector_shift = 0,
		.window_start = 0x00,
		.window_len = 0x100,
	},
};

static const struct regmap_config hdmi_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,
	.volatile_table = &it61620_tx_volatile_table,
	.ranges = it61620_tx_regmap_ranges,
	.num_ranges = ARRAY_SIZE(it61620_tx_regmap_ranges),
	.max_register = 0x3FF,
	.cache_type = REGCACHE_NONE,
};

static const struct regmap_range it61620_mipirx_volatile_ranges[] = {
	{ .range_min = 0, .range_max = 0x1ff },
};

static const struct regmap_access_table it61620_mipirx_volatile_table = {
	.yes_ranges = it61620_mipirx_volatile_ranges,
	.n_yes_ranges = ARRAY_SIZE(it61620_mipirx_volatile_ranges),
};

static const struct regmap_range_cfg it61620_mipirx_regmap_ranges[] = {
	{
		.range_min = 0,
		.range_max = 0x1ff,
		.selector_reg = RX_REG_BANK,
		.selector_mask = M_MIPIRX_BANK,
		.selector_shift = 0,
		.window_start = 0x00,
		.window_len = 0x100,
	},
};

static const struct regmap_config mipi_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,
	.volatile_table = &it61620_mipirx_volatile_table,
	.ranges = it61620_mipirx_regmap_ranges,
	.num_ranges = ARRAY_SIZE(it61620_mipirx_regmap_ranges),
	.max_register = 0x1FF,
	.cache_type = REGCACHE_NONE,
};

static const struct regmap_config it61620_cec_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,
	.max_register = 0xff,
	.cache_type = REGCACHE_NONE,
};

static unsigned int mipi_reg_read(struct it61620 *it61620, unsigned int reg)
{
	unsigned int val;
	int err;
	struct device *dev = it61620->dev;

	err = regmap_read(it61620->mipirx_regmap, reg, &val);
	if (err < 0) {
		dev_err(dev, "read failed rx reg[0x%x] err: %d", reg, err);
		return err;
	}

	return val;
}

static int mipi_reg_write(struct it61620 *it61620, unsigned int reg,
			  unsigned int val)
{
	int err;
	struct device *dev = it61620->dev;

	err = regmap_write(it61620->mipirx_regmap, reg, val);

	if (err < 0) {
		dev_err(dev, "write failed rx reg[0x%x] = 0x%x err = %d",
			reg, val, err);
		return err;
	}

	return 0;
}

static int mipi_reg_set(struct it61620 *it61620, unsigned int reg,
			unsigned int mask, unsigned int val)
{
	int err;
	struct device *dev = it61620->dev;

	err = regmap_update_bits(it61620->mipirx_regmap, reg, mask, val);
	if (err < 0) {
		dev_err(dev,
			"write rx reg[0x%x] = 0x%x mask = 0x%x failed err %d",
			reg, val, mask, err);
		return err;
	}

	return 0;
}

static unsigned int hdmi_reg_read(struct it61620 *it61620, unsigned int reg)
{
	unsigned int val;
	int err;
	struct device *dev = it61620->dev;

	err = regmap_read(it61620->tx_regmap, reg, &val);
	if (err < 0) {
		dev_err(dev, "read failed tx reg[0x%x] err: %d", reg, err);
		return err;
	}

	return val;
}

static int hdmi_reg_write(struct it61620 *it61620, unsigned int reg,
			  unsigned int val)
{
	int err;
	struct device *dev = it61620->dev;

	err = regmap_write(it61620->tx_regmap, reg,  val);

	if (err < 0) {
		dev_err(dev, "write failed tx reg[0x%x] = 0x%x err = %d",
			reg, val, err);
		return err;
	}

	return 0;
}

static int hdmi_reg_set(struct it61620 *it61620, unsigned int reg,
			unsigned int mask, unsigned int val)
{
	int err;
	struct device *dev = it61620->dev;

	err = regmap_update_bits(it61620->tx_regmap, reg, mask, val);
	if (err < 0) {
		dev_err(dev,
			"write tx reg[0x%x] = 0x%x mask = 0x%x failed err %d",
			reg, val, mask, err);
		return err;
	}

	return 0;
}

static void mipi_reset_video(struct it61620 *it61620)
{
	mipi_reg_write(it61620, RX_REG_DSC_RESET, 0x38);
	usleep_range(100, 200);
	mipi_reg_set(it61620, RX_REG_D2P_RESET, 0x70, 0x70);
	mipi_reg_write(it61620, RX_REG_DSC_RESET, 0x00);

	mipi_reg_set(it61620, RX_REG_RESET_CTRL, 0x57, 0x00);
	usleep_range(1000, 2000);
}

static void mipi_m2p_reset(struct it61620 *it61620)
{
	mipi_reg_set(it61620, RX_REG_MIPI_CTRL02, B_FIFO_RST, B_FIFO_RST);
	usleep_range(1000, 2000);
	mipi_reg_set(it61620, RX_REG_MIPI_CTRL02, B_FIFO_RST, 0x00);
}

static void mipi_d2p_reset_fifo(struct it61620 *it61620)
{
	mipi_reg_set(it61620, RX_REG_D2P_RESET, 0x70, 0x70);
	usleep_range(1000, 2000);
	mipi_reg_set(it61620, RX_REG_D2P_RESET, 0x70, 0x50);
	usleep_range(100, 200);
	mipi_reg_set(it61620, RX_REG_D2P_RESET, 0x70, 0x10);
	usleep_range(100, 200);
	mipi_reg_set(it61620, RX_REG_D2P_RESET, 0x70, 0x00);
}

static void mipi_d2p_reset(struct it61620 *it61620)
{
	mipi_m2p_reset(it61620);
	mipi_reg_set(it61620, RX_REG_D_RST, B_D_RST, B_D_RST);
	usleep_range(1000, 2000);
	mipi_reg_set(it61620, RX_REG_D_RST, B_D_RST, 0x00);
	mipi_d2p_reset_fifo(it61620);
}

static void mipi_reset(struct it61620 *it61620)
{
	unsigned int val;
	struct it61620_mipirx *mipirx = &it61620->mipirx_config;

	mipi_reg_set(it61620, RX_REG_RESET_CTRL, B_REF_CLOCK_RESET,
		     B_REF_CLOCK_RESET);
	usleep_range(1000, 2000);
	mipi_reg_set(it61620, RX_REG_RESET_CTRL, B_REF_CLOCK_RESET, 0x00);
	usleep_range(1000, 2000);

	mipi_d2p_reset(it61620);

	mipi_reg_write(it61620, RX_REG_HS_CTRL, 0x93);
	mipi_reg_write(it61620, RX_REG_LP_CTRL, 0x0C);
	mipi_reg_write(it61620, RX_REG_AUTO_SYNC, 0x01);
	mipi_reg_write(it61620, RX_REG_MV_MAX, 0x0F);
	mipi_reg_write(it61620, RX_REG_MIPI_CTRL02, B_FIFO_RST);
	mipi_reg_write(it61620, RX_REG_FORCE_M, B_FORCE_MHT_STB);

	mipi_reg_write(it61620, RX_REG_MIPI_CTRL01, 0x2C);
	mipi_reg_write(it61620, RX_REG_AUTO_D2P_RESET, 0x13);
	mipi_reg_write(it61620, RX_REG_D2P_CTRL, 0x28);
	mipi_reg_write(it61620, RX_REG_TUNEOPT, 0x9C);
	mipi_reg_write(it61620, RX_REG_DSC_VFRD, 0x00);

	mipi_reg_set(it61620, RX_REG_CLK_CTRL, 0x30, 0x20);

	val = (mipirx->lane_num - 1) |
	      (mipirx->pn_swap ? B_MIPI_PN_SWAP : 0x00) |
	      (mipirx->lane_swap ? B_MIPI_LANE_SWAP : 0x00);

	mipi_reg_set(it61620, RX_REG_MIPI_CONFIG, 0x0F, val);

	mipi_reset_video(it61620);
}

static void mipi_video_change_irq(struct it61620 *it61620)
{
	unsigned int reg22;
	unsigned int stable = 0;

	reg22 = mipi_reg_read(it61620, RX_REG_INT_STATUS_02);
	stable = reg22 & B_INI_V_STB;

	if (stable) {
		mipi_m2p_reset(it61620);
		mipi_d2p_reset_fifo(it61620);
	} else {
		mipi_reg_set(it61620, RX_REG_D_RST, 0x01, 0x01);
		usleep_range(1000, 2000);
		mipi_reg_set(it61620, RX_REG_D_RST, 0x01, 0x00);
		mipi_reg_set(it61620, RX_REG_D2P_RESET, 0x70, 0x70);
	}
}

static void mipi_irq(struct it61620 *it61620)
{
	unsigned int reg0a, reg_val;
	struct device *dev = it61620->dev;

	reg_val = mipi_reg_read(it61620, RX_REG_CLK_CTRL) & B_MIPI_INT_STATUS;
	if (reg_val == 0)
		return;

	reg0a = mipi_reg_read(it61620, RX_REG_INT_STATUS_01);
	mipi_reg_write(it61620, RX_REG_INT_STATUS_01, reg0a);
	if (reg0a & B_INI_V_CHG)
		mipi_video_change_irq(it61620);
}

static void mipi_set_d2v_video_timing(struct it61620 *it61620)
{
	int htotal, hfp, hsw, hbp, hdew;
	int vtotal, vfp, vsw, vbp, vdew;
	int hpol = 0, vpol = 0, prog = true;
	int clock;
	struct videomode *vm = &it61620->vm;

	it61620_show_drm_video_mode(it61620, &it61620->vm);

	if (vm->flags & DISPLAY_FLAGS_HSYNC_HIGH)
		hpol = 1;

	if (vm->flags & DISPLAY_FLAGS_VSYNC_HIGH)
		vpol = 1;

	if (vm->flags & DISPLAY_FLAGS_INTERLACED)
		prog = false;

	clock = vm->pixelclock / 1000;
	hdew = vm->hactive;

	hfp = vm->hfront_porch;
	hsw = vm->hsync_len;
	hbp = vm->hback_porch;
	htotal = vm->hactive + vm->hfront_porch + vm->hsync_len +
		 vm->hback_porch;

	vdew = vm->vactive;
	vfp = vm->vfront_porch;
	vsw = vm->vsync_len;
	vbp = vm->vback_porch;
	vtotal = vm->vactive + vm->vfront_porch + vm->vsync_len +
		 vm->vback_porch;

	if (hdew > 1920)
		mipi_reg_write(it61620, RX_REG_DSC_VFRD, 0x50);
	else
		mipi_reg_write(it61620, RX_REG_DSC_VFRD, hdew / 24);

	mipi_reg_write(it61620, RX_REG_HFP_L, hfp & 0xFF);
	mipi_reg_write(it61620, RX_REG_HFP_H, (hfp >> 8) & 0x3F);

	mipi_reg_write(it61620, RX_REG_HSW_L, hsw & 0xFF);
	mipi_reg_write(it61620, RX_REG_HSW_H, (hsw >> 8) & 0x3F);

	mipi_reg_write(it61620, RX_REG_HBP_L, hbp & 0xFF);
	mipi_reg_write(it61620, RX_REG_HBP_H, (hbp >> 8) & 0x3F);

	mipi_reg_write(it61620, RX_REG_HDEW_L, hdew & 0xFF);
	mipi_reg_write(it61620, RX_REG_HDEW_H, (hdew >> 8) & 0x3F);

	mipi_reg_write(it61620, RX_REG_HTOTAL_L, htotal & 0xFF);
	mipi_reg_write(it61620, RX_REG_HTOTAL_H, (htotal >> 8) & 0x3F);

	mipi_reg_write(it61620, RX_REG_VFP_L, vfp & 0xFF);
	mipi_reg_write(it61620, RX_REG_VFP_H, (vfp >> 8) & 0x3F);

	mipi_reg_write(it61620, RX_REG_VSW_L, vsw & 0xFF);
	mipi_reg_write(it61620, RX_REG_VSW_H, (vsw >> 8) & 0x3F);

	mipi_reg_write(it61620, RX_REG_VBP_L, vbp & 0xFF);
	mipi_reg_write(it61620, RX_REG_VBP_H, (vbp >> 8) & 0x3F);

	mipi_reg_write(it61620, RX_REG_VDEW_L, vdew & 0xFF);
	mipi_reg_write(it61620, RX_REG_VDEW_H, (vdew >> 8) & 0x3F);

	mipi_reg_set(it61620, RX_REG_POL, 0x03, ((!vpol) << 1) | (!hpol));

	mipi_d2p_reset(it61620);
}

static void hdmi_reset(struct it61620 *it61620)
{
	hdmi_reg_set(it61620, TX_REG_RESET_1_CTRL, 0x7E, 0x7E);
	hdmi_reg_set(it61620, TX_REG_RESET_2_CTRL, 0x37, 0x37);
	usleep_range(1000, 2000);

	hdmi_reg_set(it61620, TX_REG_RESET_1_CTRL, 0x1F, 0x00);
	usleep_range(1000, 2000);
	hdmi_reg_set(it61620, TX_REG_RESET_1_CTRL, 0x40, 0x00);

	hdmi_reg_set(it61620, TX_REG_SYS_CONFIG, B_EN_HDMI, B_EN_HDMI);

	/* Reset AFE */
	hdmi_reg_set(it61620, TX_REG_XLC_7_CTRL, 0x04, 0x00);
	hdmi_reg_set(it61620, TX_REG_IPLL_CTRL, 0x02, 0x00);
	hdmi_reg_set(it61620, TX_REG_TXPLL_CTRL, 0x04, 0x00);
	hdmi_reg_set(it61620, TX_REG_TXDRV_CTRL, 0x01, 0x00);

	hdmi_reg_set(it61620, TX_REG_XLC_7_CTRL, 0x04, 0x04);
	hdmi_reg_set(it61620, TX_REG_IPLL_CTRL, 0x02, 0x02);
	hdmi_reg_set(it61620, TX_REG_TXPLL_CTRL, 0x04, 0x04);

	hdmi_reg_set(it61620, TX_REG_TXDRV_CTRL, 0x01, 0x01);

	hdmi_reg_set(it61620, TX_REG_TXDRV_CTRL, 0x08, 0x08);

	hdmi_reg_write(it61620, TX_REG_V_QUEUE, 0x08);
	hdmi_reg_write(it61620, TX_REG_V_TU, 0x07);

	hdmi_reg_write(it61620, TX_REG_CR_1_CTRL, 0x09);

	hdmi_reg_write(it61620, TX_REG_CR_2_CTRL, 0x16);

	hdmi_reg_write(it61620, TX_REG_VD_CTRL1, 0x04);

	hdmi_reg_write(it61620, TX_REG_HDCP_CTRL2, 0x04);

	hdmi_reg_write(it61620, TX_REG_VD_CTRL3, 0x84);
	hdmi_reg_write(it61620, TX_REG_HPD_CONFIG, 0x06);
	usleep_range(1000, 2000);

	hdmi_reg_write(it61620, TX_REG_VD_CTRL2, 0x2E);
	hdmi_reg_write(it61620, TX_REG_HDMI_CTRL1, 0x30);

	hdmi_reg_write(it61620, TX_REG_HDMI_CTRL2, 0x04);
}

static void hdmi_poweron(struct it61620 *it61620)
{
	hdmi_reg_set(it61620, TX_REG_TXDRV_PD_CTRL, 0x70, 0x00);

	hdmi_reg_set(it61620, TX_REG_XLC_7_CTRL, 0x07, 0x06);
	hdmi_reg_set(it61620, TX_REG_IPLL_CTRL, 0x12, 0x12);
	hdmi_reg_set(it61620, TX_REG_TXPLL_CTRL, 0xc6, 0x84);
	hdmi_reg_set(it61620, TX_REG_SSC_PD, 0x03, 0x03);

	hdmi_reg_set(it61620, TX_REG_CLOCK_PWD_CTRL, 0x0F, 0x00);
	hdmi_reg_set(it61620, TX_REG_VD_CTRL2, B_VIDEO_FIFO_REST,
		     B_VIDEO_FIFO_REST);
	usleep_range(1000, 2000);
	hdmi_reg_set(it61620, TX_REG_VD_CTRL2, B_VIDEO_FIFO_REST, 0x00);
}

static void hdmi_powerdown(struct it61620 *it61620)
{
	hdmi_reg_set(it61620, TX_REG_TXDRV_PD_CTRL, 0x70, 0x70);

	hdmi_reg_set(it61620, TX_REG_SSC_PD, 0x03, 0x00);
	hdmi_reg_set(it61620, TX_REG_IPLL_CTRL, 0x12, 0x00);
	hdmi_reg_set(it61620, TX_REG_TXPLL_CTRL, 0xc6, 0xc2);
	hdmi_reg_set(it61620, TX_REG_XLC_7_CTRL, 0x07, 0x01);

	hdmi_reg_set(it61620, TX_REG_TXDRV_CTRL, 0xf9, 0x00);
	hdmi_reg_set(it61620, TX_REG_AUX_CTRL, 0x90, 0x00);

	hdmi_reg_set(it61620, TX_REG_CLOCK_PWD_CTRL, 0x0F, 0x0a);
	hdmi_reg_set(it61620, TX_REG_CEC_CONFIG, B_EN_CEC, 0x00);
}

static int hdmi_get_hpd_status(struct it61620 *it61620)
{
	int val;

	val = hdmi_reg_read(it61620, TX_REG_STATUS01);
	if (val < 0)
		return false;

	return (val & B_HPD_STATUS) ? true : false;
}

static void hdmi_ddc_abort(struct it61620 *it61620)
{
	struct device *dev = it61620->dev;

	hdmi_reg_set(it61620, TX_REG_DDC_CTRL2, B_DDC_REST, B_DDC_REST);
	usleep_range(1000, 2000);
	hdmi_reg_set(it61620, TX_REG_DDC_CTRL2, B_DDC_REST, 0x00);
	hdmi_reg_write(it61620, TX_REG_DDC_COMMAND, DDC_COMMAND_ABORT);
	usleep_range(1000, 2000);
	dev_info(dev, "tx ddc ststus %02X\n",
		 hdmi_reg_read(it61620, TX_REG_DDC_STATUS));
}

static int hdmi_ddc_wait(struct it61620 *it61620)
{
	struct drm_device *drm = it61620->drm;
	unsigned int ddc_status;
	int ret = 0;
	unsigned long timeout;

	timeout = jiffies + msecs_to_jiffies(SOFT_DDC_TIMEOUT_MS) + 1;

	for (;;) {
		usleep_range(1000, 2000);
		ddc_status = hdmi_reg_read(it61620, TX_REG_DDC_STATUS);

		if (ddc_status & B_DDC_TX_DONE)
			break;

		if (time_after(jiffies, timeout)) {
			drm_dbg(drm, "DDC SOFT timeout %x\n", ddc_status);
			ret = -ETIMEDOUT;
			break;
		}
	}

	return ret;
}

static inline void hdmi_get_ddc_fifo(struct it61620 *it61620, u8 *buf,
				     size_t len)
{
	regmap_bulk_read(it61620->tx_regmap, TX_REG_DDC_FIFO, buf, len);
}

static inline void hdmi_set_ddc_fifo(struct it61620 *it61620, u8 *buf,
				     size_t len)
{
	regmap_bulk_write(it61620->tx_regmap, TX_REG_DDC_FIFO, buf, len);
}

static const struct hdmi_afe_setting hdmi_afe[4] = {
	{375000, 0x01, 0x02,
		{0x03, 0x53, 0x1A, 0x03, 0x00, 0x04,
		0x03, 0x53, 0x1A, 0x03, 0x00, 0x04,
		0x03, 0x53, 0x1A, 0x03, 0x00, 0x04,
		0x01, 0x4B, 0x0F, 0x00, 0x07, 0x04}},
	{340000, 0x01, 0x02,
		{0x03, 0x53, 0x1A, 0x03, 0x00, 0x04,
		0x03, 0x53, 0x1A, 0x03, 0x00, 0x04,
		0x03, 0x53, 0x1A, 0x03, 0x00, 0x04,
		0x01, 0x4B, 0x0F, 0x00, 0x07, 0x04}},
	{150000, 0x00, 0x00,
		{0x03, 0x43, 0x18, 0x03, 0x00, 0x04,
		0x03, 0x43, 0x18, 0x03, 0x00, 0x04,
		0x03, 0x43, 0x18, 0x03, 0x00, 0x04,
		0x03, 0x43, 0x18, 0x03, 0x00, 0x04}},
	{0, 0x00, 0x00,
		{0x03, 0x43, 0x18, 0x03, 0x00, 0x04,
		0x03, 0x43, 0x18, 0x03, 0x00, 0x04,
		0x03, 0x43, 0x18, 0x03, 0x00, 0x04,
		0x03, 0x43, 0x18, 0x03, 0x00, 0x04}}
};

static void hdmi_setup_afe(struct it61620 *it61620, int clock)
{
	int i;
	unsigned int reg_ofset;
	const struct hdmi_afe_setting *afe;

	hdmi_reg_set(it61620, TX_REG_AFE30, 0x1F, 0x07);
	hdmi_reg_write(it61620, TX_REG_AFEE9, 0x10);
	hdmi_reg_write(it61620, TX_REG_AFE33, 0x00);
	hdmi_reg_write(it61620, TX_REG_AFE34, 0xE4);

	hdmi_reg_write(it61620, TX_REG_AFE35, 0x00);
	hdmi_reg_write(it61620, TX_REG_AFEE9, 0x10);

	for (i = 0; i < sizeof(hdmi_afe); i++) {
		if (clock > hdmi_afe[i].clock || hdmi_afe[i].clock == 0)
			break;
	}

	afe = &hdmi_afe[i];

	hdmi_reg_write(it61620, TX_REG_AFE0E, 0xF0);

	if (clock > 100000)
		hdmi_reg_set(it61620, TX_REG_TXPLL_CTRL, 0x19, 0x08);
	else
		hdmi_reg_set(it61620, TX_REG_TXPLL_CTRL, 0x19, 0x11);

	if (afe->h2on_pll) {
		hdmi_reg_write(it61620, TX_REG_AFE_XP, 0x48);
		hdmi_reg_set(it61620, TX_REG_AFE_XLC1, 0x87, 0x81);
		hdmi_reg_set(it61620, TX_REG_AFE_XLC2, 0x40, 0x00);
		hdmi_reg_write(it61620, TX_REG_AFE_XLC3, 0x32);
		hdmi_reg_set(it61620, TX_REG_XLC_7_CTRL, 0xFF, 0xB6);
	} else {
		hdmi_reg_write(it61620, TX_REG_AFE_XP, 0x00);
	}

	hdmi_reg_write(it61620, TX_REG_AFE_DRV, 0x00);
	hdmi_reg_set(it61620, TX_REG_TXDRV_CTRL, 0x02, afe->hs);

	for (i = 0, reg_ofset = 0x280; reg_ofset <= 0x297; reg_ofset++)
		hdmi_reg_write(it61620, reg_ofset, afe->reg280_297[i++]);
}

static inline void hdmi_fire_afe(struct it61620 *it61620)
{
	hdmi_reg_set(it61620, TX_REG_TXDRV_CTRL, 0xF1, 0xF1);
}

static inline void hdmi_disable_afe(struct it61620 *it61620)
{
	hdmi_reg_set(it61620, TX_REG_TXDRV_CTRL, 0xF1, 0x00);
}

int hdmi_hdcprd(struct it61620 *it61620, int offset, int bytenum)
{
	int ret = 0;

	mutex_lock(&it61620->lock);

	hdmi_reg_write(it61620, TX_REG_DDC_COMMAND, DDC_COMMAND_FIFO_CLR);
	usleep_range(1000, 2000);
	hdmi_reg_write(it61620, TX_REG_DDC_ADDR, DDC_HDCP_ADDR);
	hdmi_reg_write(it61620, TX_REG_DDC_OFFSET, offset);
	hdmi_reg_write(it61620, TX_REG_DDC_NUM_L, bytenum);
	hdmi_reg_write(it61620, TX_REG_DDC_NUM_H, (bytenum & 0x300) >> 8);
	hdmi_reg_write(it61620, TX_REG_DDC_COMMAND, DDC_COMMAND_BURST_R);

	ret = hdmi_ddc_wait(it61620);

	mutex_unlock(&it61620->lock);
	return ret;
}

static void hdmi_enable_hdcp(struct it61620 *it61620)
{
	struct device *dev = it61620->dev;
	unsigned int sts;

	sts = hdmi_reg_read(it61620, TX_REG_V_STS);
	if ((sts & B_TMDS_STABLE) != B_TMDS_STABLE) {
		it61620_stop_hdcp(it61620);
		dev_err(dev, "TMDS not stable, stop hdcp %x", sts);
		it61620_start_hdcp(it61620);
		return;
	}

	hdmi_reg_set(it61620, TX_REG_HDCP_CTRL1, B_CPDESIRED, 0x00);
	usleep_range(1000, 2000);

	hdmi_reg_set(it61620, TX_REG_RESET_2_CTRL, 0x10, 0x10);
	usleep_range(1000, 2000);
	hdmi_reg_set(it61620, TX_REG_RESET_2_CTRL, 0x10, 0x00);

	hdmi_reg_set(it61620, TX_REG_R0TM, 0xC0, 0x40);
	hdmi_reg_write(it61620, TX_REG_SHA_SEL, 0x00);

	hdmi_reg_write(it61620, TX_REG_AUTOMUTE, 0x08);

	hdmi_reg_set(it61620, TX_REG_INT1, (B_INT_AUTH_F | B_INT_AUTH_D),
		     (B_INT_AUTH_F | B_INT_AUTH_D));
	hdmi_reg_set(it61620, TX_REG_INT2, B_KSV_CHECK, B_KSV_CHECK);
	hdmi_reg_set(it61620, TX_REG_INT_MASK1, (B_INT_AUTH_D | B_INT_AUTH_F),
		     (B_INT_AUTH_D | B_INT_AUTH_F));
	hdmi_reg_set(it61620, TX_REG_INT_MASK2, B_KSV_CHECK, B_KSV_CHECK);

	hdmi_reg_set(it61620, TX_REG_HDCP_CTRL2, B_AN_SEL, B_AN_SEL);
	hdmi_reg_set(it61620, TX_REG_HDCP_CTRL2, B_EN_AN_GEN, B_EN_AN_GEN);
	usleep_range(1000, 2000);
	hdmi_reg_set(it61620, TX_REG_HDCP_CTRL2, B_EN_AN_GEN, 0x00);

	hdmi_reg_set(it61620, TX_REG_HDCP_CTRL1, B_CPDESIRED, B_CPDESIRED);
	hdmi_reg_set(it61620, TX_REG_HDCP_CTRL3, B_PAUSE, 0x00);

	hdmi_reg_write(it61620, TX_REG_HDCP_PRO, B_AUTH_FIRE);
	it61620->hdcp_state = CP_GOING;
}

static void hdmi_reset_hdcp(struct it61620 *it61620)
{
	hdmi_reg_set(it61620, TX_REG_INT_MASK1,
		     (B_INT_AUTH_D | B_INT_AUTH_F), 0X00);
	hdmi_reg_set(it61620, TX_REG_INT_MASK2, B_KSV_CHECK, 0x00);

	hdmi_reg_set(it61620, TX_REG_RESET_2_CTRL, 0x18, 0x18);
	usleep_range(1000, 2000);
	hdmi_reg_set(it61620, TX_REG_RESET_2_CTRL, 0x18, 0x00);

	hdmi_reg_set(it61620, TX_REG_HDCP_CTRL1, B_CPDESIRED, 0x00);
	hdmi_reg_set(it61620, TX_REG_HDCP_CTRL3, B_PAUSE, B_PAUSE);
}

static bool hdmi_hdcp_is_ksv_valid(u8 *ksv)
{
	int i, ones = 0;

	/* KSV has 20 1's and 20 0's */
	for (i = 0; i < 5; i++)
		ones += hweight8(ksv[i]);
	if (ones != 20)
		return false;
	return true;
}

static void hdmi_disable_hdcp(struct it61620 *it61620)
{
	hdmi_reset_hdcp(it61620);
}

static void hdmi_stop_hdcp(struct it61620 *it61620)
{
	if (it61620->hdcp_state != CP_NONE) {
		hdmi_reset_hdcp(it61620);
		it61620->hdcp_state = CP_NONE;
	}
}

static void hdmi_start_hdcp(struct it61620 *it61620)
{
	struct device *dev = it61620->dev;
	u8 rx_hdmi_mode;
	u8 bksv[5];
	bool retcheck;

	if (hdmi_hdcprd(it61620, 0x41, 2) < 0) {
		dev_err(dev, "read bstatus fail!\n");
		return;
	}

	rx_hdmi_mode = (hdmi_reg_read(it61620, 0x7E) & 0x10) >> 4;

	hdmi_hdcprd(it61620, 0x00, 5);
	bksv[0] = hdmi_reg_read(it61620, TX_REG_HDCP_BKSV1);
	bksv[1] = hdmi_reg_read(it61620, TX_REG_HDCP_BKSV2);
	bksv[2] = hdmi_reg_read(it61620, TX_REG_HDCP_BKSV3);
	bksv[3] = hdmi_reg_read(it61620, TX_REG_HDCP_BKSV4);
	bksv[4] = hdmi_reg_read(it61620, TX_REG_HDCP_BKSV5);
	retcheck = hdmi_hdcp_is_ksv_valid(bksv);
	if (!retcheck) {
		dev_err(dev, "ksv valid!\n");
		return;
	}

	hdmi_enable_hdcp(it61620);
}

static int hdmi_sha1_digest(struct it61620 *it61620, u8 *sha1_input,
			    unsigned int size, u8 *output_av)
{
	struct shash_desc *desc;
	struct crypto_shash *tfm;
	int err;
	struct device *dev = it61620->dev;

	tfm = crypto_alloc_shash("sha1", 0, 0);
	if (IS_ERR(tfm)) {
		dev_err(dev, "crypto_alloc_shash sha1 failed");
		return PTR_ERR(tfm);
	}
	desc = kzalloc(sizeof(*desc) + crypto_shash_descsize(tfm), GFP_KERNEL);
	if (!desc) {
		crypto_free_shash(tfm);
		return -ENOMEM;
	}

	desc->tfm = tfm;
	err = crypto_shash_digest(desc, sha1_input, size, output_av);
	if (err)
		dev_err(dev, "crypto_shash_digest sha1 failed");

	crypto_free_shash(tfm);
	kfree(desc);
	return err;
}

static int hdmi_setup_sha1_input(struct it61620 *it61620, u8 *input)
{
	struct device *dev = it61620->dev;
	u8 bstatus[2];
	int down_stream_count, i, count = 0;

	hdmi_hdcprd(it61620, 0x41, 2);
	bstatus[0] = hdmi_reg_read(it61620, TX_REG_HDCP_BSTS_L);
	bstatus[1] = hdmi_reg_read(it61620, TX_REG_HDCP_BSTS_H);

	down_stream_count = bstatus[0] & 0x7F;
	if ((bstatus[0] & 0x80) || (bstatus[1] & 0x08)) {
		dev_err(dev, "HDCP max cascade device exceed");
		return 0;
	}
	if (!down_stream_count ||
	    down_stream_count > MAX_HDCP_DOWN_STREAM_COUNT) {
		dev_err(dev, "HDCP down stream count Error %d",
			down_stream_count);
		return 0;
	}
	dev_err(dev, "down stream count %d\n", down_stream_count);

	it61620->hdcp_down_stream_count = down_stream_count;
	hdmi_hdcprd(it61620, 0x43, (down_stream_count * DRM_HDCP_KSV_LEN));
	for (i = 0; i < (down_stream_count * DRM_HDCP_KSV_LEN);) {
		if (hdmi_reg_read(it61620, TX_REG_DDC_FIFO_STS)) {
			hdmi_get_ddc_fifo(it61620,
					  &input[count++], 1);
			i++;
		}
	}

	input[count++] = bstatus[0];
	input[count++] = bstatus[1];

	hdmi_reg_set(it61620, TX_REG_SHA_SEL, 0x70, 0x70);
	hdmi_reg_set(it61620, TX_REG_HDCP_CTRL2, B_EN_M0_RD, B_EN_M0_RD);
	for (i = 0; i < 8; i++)
		input[count++] = hdmi_reg_read(it61620, (TX_REG_ANM0V1 + i));

	hdmi_reg_set(it61620, TX_REG_HDCP_CTRL2, B_EN_M0_RD, 0x00);

	for (i = 0; i < count; i++)
		dev_err(dev, "%d %x,", i, input[i]);

	dev_err(dev, "\n");
	return count;
}

static bool hdmi_hdcp_part2_ksvlist_check(struct it61620 *it61620)
{
	struct device *dev = it61620->dev;
	u8 av[5][4], bv[5][4];
	int i, j;

	i = hdmi_setup_sha1_input(it61620, it61620->sha1_input);
	if (i <= 0) {
		dev_err(dev, "SHA-1 Input length error %d", i);
		return false;
	}

	hdmi_sha1_digest(it61620, it61620->sha1_input, i, (u8 *)av);

	for (i = 0; i < 5; i++) {
		hdmi_hdcprd(it61620, 0x20 + (i << 2), 4);
		hdmi_reg_set(it61620, TX_REG_HDCP_CTRL2,
			     B_EN_M0_RD, B_EN_M0_RD);
		hdmi_reg_set(it61620, TX_REG_SHA_SEL, 0x70, (i << 4));

		for (j = 0; j < 4; j++)
			bv[i][j] = hdmi_reg_read(it61620, TX_REG_ANM0V1 + j);
		dev_info(dev, "%d V %02X %02X ",
			 i, hdmi_reg_read(it61620, TX_REG_ANM0V1),
			 hdmi_reg_read(it61620, TX_REG_ANM0V2));
		dev_info(dev, "%02X %02X\n",
			 hdmi_reg_read(it61620, TX_REG_ANM0V3),
			 hdmi_reg_read(it61620, TX_REG_HDCP_AN_M0_V4));
	}

	for (i = 0; i < 5; i++)
		if (bv[i][3] != av[i][0] || bv[i][2] != av[i][1] ||
		    bv[i][1] != av[i][2] || bv[i][0] != av[i][3])
			break;

	if (i == 5) {
		dev_info(dev, "V' all match!!");
		return true;
	}

	dev_info(dev, "V' Not match!!");
	return false;
}

static void hdmi_hdcp_wait_ksv_list(struct work_struct *work)
{
	struct it61620 *it61620 = container_of(work, struct it61620,
					     hdcp_wait_ksv_list);
	struct device *dev = it61620->dev;
	u8 bcaps = 0;
	unsigned long timeout;

	timeout = jiffies += msecs_to_jiffies(5000) + 1;
	for (;;) {
		usleep_range(1000, 2000);
		hdmi_hdcprd(it61620, 0x40, 1);
		bcaps = hdmi_reg_read(it61620, TX_REG_HDCP_BCAPS);
		if (bcaps & B_KSV_READY)
			break;

		if (time_after(jiffies, timeout)) {
			dev_err(dev, "timeout and ksv list wait failed\n");
			break;
		}
	}

	if (bcaps & B_KSV_READY) {
		if (hdmi_hdcp_part2_ksvlist_check(it61620)) {
			hdmi_reg_write(it61620, TX_REG_HDCP_PRO,
				       B_LIST_CHK_DONE);
			return;
		}
	}

	hdmi_reg_write(it61620, TX_REG_HDCP_PRO, B_LIST_CHK_FAIL);
}

static void hdmi_irq_hdcp_auth_done(struct it61620 *it61620)
{
	it61620->hdcp_state = CP_DONE;
}

static void hdmi_irq_hdcp_auth_fail(struct it61620 *it61620)
{
	struct device *dev = it61620->dev;

	if (it61620->hdcp_state != CP_NONE) {
		if (it61620->hdcp_state == CP_DONE) {
			hdmi_enable_avmute(it61620, true);
			dev_err(dev, "auth fail after done, set avmute");
		}
		hdmi_stop_hdcp(it61620);
		it61620->hdcp_state = CP_NONE;
	}
}

static void hdmi_irq_hdcp_ksv_check(struct it61620 *it61620)
{
	schedule_work(&it61620->hdcp_wait_ksv_list);
}

static void hdmi_irq_hpd(struct it61620 *it61620)
{
	it61620_notify_hpd(it61620);
}

static void hdmi_interrupt_handler(struct it61620 *it61620)
{
	struct device *dev = it61620->dev;
	unsigned int int_status[2];

	int_status[0] = hdmi_reg_read(it61620, TX_REG_INT1);
	int_status[1] = hdmi_reg_read(it61620, TX_REG_INT2);
	dev_info(dev,
		 "hdmi_irq reg%x=%x %x\n",
		 TX_REG_INT1, int_status[0], int_status[1]);
	hdmi_reg_write(it61620, TX_REG_INT1, int_status[0]);
	hdmi_reg_write(it61620, TX_REG_INT2, int_status[1]);

	if (int_status[0] & B_HPD_CHG)
		hdmi_irq_hpd(it61620);

	if (int_status[0] & B_INT_AUTH_D)
		hdmi_irq_hdcp_auth_done(it61620);

	if (int_status[0] & B_INT_AUTH_F)
		hdmi_irq_hdcp_auth_fail(it61620);

	if (int_status[1] & B_KSV_CHECK)
		hdmi_irq_hdcp_ksv_check(it61620);
}

static void hdmi_irq(struct it61620 *it61620)
{
	unsigned int reg_val;

	reg_val = hdmi_reg_read(it61620, TX_REG_HDMITX_BANK);
	if (reg_val & B_INT_EVENT_HDMI)
		hdmi_interrupt_handler(it61620);
}

static void hdmi_audio_set_ncts(struct it61620 *it61620)
{
	struct device *dev = it61620->dev;
	unsigned int n;

	switch (it61620->audio_config.sample_rate) {
	case SAMPLE_RATE_32K:
		n = 4096;
		break;
	case SAMPLE_RATE_44_1K:
		n = 6272;
		break;
	case SAMPLE_RATE_48K:
		n = 6144;
		break;
	case SAMPLE_RATE_64K:
		n = 8192;
		break;
	case SAMPLE_RATE_88_2K:
		n = 12544;
		break;
	case SAMPLE_RATE_96K:
		n = 12288;
		break;
	case SAMPLE_RATE_176_4K:
		n = 25088;
		break;
	case SAMPLE_RATE_192K:
		n = 24576;
		break;
	default:
		dev_err(dev, "Error: AudFmt Error !!!\n");
	}

	hdmi_reg_write(it61620, TX_REG_AUDPKT_N_0, (u8)((n) & 0xFF));
	hdmi_reg_write(it61620, TX_REG_AUDPKT_N_1, (u8)((n >> 8) & 0xFF));
	hdmi_reg_write(it61620, TX_REG_AUDPKT_N_2, (u8)((n >> 16) & 0x0F));
}

static inline void hdmi_disable_audio_infoframe(struct it61620 *it61620)
{
	hdmi_reg_set(it61620, TX_REG_EN_PKT1,
		     (B_EN_AUD | B_EN_AUD_RP), 0x00);
}

static inline void hdmi_enable_audio_infoframe(struct it61620 *it61620)
{
	hdmi_reg_set(it61620, TX_REG_EN_PKT1, (B_EN_AUD | B_EN_AUD_RP),
		     (B_EN_AUD | B_EN_AUD_RP));
}

static inline void hdmi_disable_avi_infoframe(struct it61620 *it61620)
{
	hdmi_reg_set(it61620, TX_REG_EN_PKT1, (B_EN_AVI | B_AVI_RP), 0x00);
}

static inline void hdmi_enable_avi_infoframe(struct it61620 *it61620)
{
	hdmi_reg_set(it61620, TX_REG_EN_PKT1, (B_EN_AVI | B_AVI_RP),
		     (B_EN_AVI | B_AVI_RP));
}

static inline void hdmi_enable_hdmi_mode(struct it61620 *it61620)
{
	hdmi_reg_set(it61620, TX_REG_HDMI_CTRL1, B_EN_HDMI_MODE,
		     B_EN_HDMI_MODE);
}

static inline void hdmi_enable_DVI_mode(struct it61620 *it61620)
{
	hdmi_reg_set(it61620, TX_REG_HDMI_CTRL1, B_EN_HDMI_MODE, 0x00);
}

static inline void hdmi_enable_avmute(struct it61620 *it61620, bool enable)
{
	hdmi_reg_set(it61620, TX_REG_HDMI_CTRL2, B_EN_AVMUTE, enable);
}

static int hdmi_avi_infoframe_set(struct it61620 *it61620)
{
	struct device *dev = it61620->dev;
	u8 buf[32], i, *ptr;
	int ret;

	dev_info(dev, "avinfo set\n");
	hdmi_disable_avi_infoframe(it61620);

	if (!it61620->is_hdmi) {
		hdmi_enable_DVI_mode(it61620);
		return 0;
	}
	hdmi_enable_hdmi_mode(it61620);

	ret = hdmi_avi_infoframe_pack(&it61620->avi_info, buf, sizeof(buf));
	if (ret < 0) {
		dev_err(dev, "Failed to pack AVI infoframe: %d", ret);
		return ret;
	}

	/* fill PB */
	ptr = buf + HDMI_INFOFRAME_HEADER_SIZE;
	for (i = 0; i < it61620->avi_info.length; i++)
		hdmi_reg_write(it61620, TX_REG_AVIINFO_DB01 + i, ptr[i]);

	hdmi_reg_write(it61620, TX_REG_AVIINFO_DB14, buf[3]);

	/* Enable */
	hdmi_enable_avi_infoframe(it61620);
	return 0;
}

static void hdmi_config_output(struct it61620 *it61620)
{
	struct device *dev = it61620->dev;

	hdmi_reset(it61620);
	hdmi_poweron(it61620);
	if (it61620->is_hdmi) {
		dev_info(dev, "HDMI\n");
		hdmi_reg_set(it61620, TX_REG_HDMI_CTRL2, 0x70, 0x00);
		hdmi_avi_infoframe_set(it61620);
		hdmi_enable_hdmi_mode(it61620);
		hdmi_reg_set(it61620, TX_REG_EN_PKT2, (B_EN_GEN | B_GEN_RP),
			     (B_EN_GEN | B_GEN_RP));
		hdmi_enable_avmute(it61620, false);
	} else {
		dev_info(dev, "DVI\n");
		hdmi_reg_set(it61620, TX_REG_HDMI_CTRL2, 0x70, 0x00);
		hdmi_enable_DVI_mode(it61620);
		hdmi_reg_write(it61620, TX_REG_EN_PKT2, 0x00);
		hdmi_reg_write(it61620, TX_REG_EN_PKT1, 0x00);
		hdmi_enable_avmute(it61620, false);
	}

	hdmi_setup_afe(it61620, it61620->vm.pixelclock / 1000);
	hdmi_fire_afe(it61620);
	it61620->video_state = it61620_VIDEO_ON;
}

static int hdmi_audio_infoframe_set(struct it61620 *it61620, int length)
{
	u8 *buf, i, *ptr;

	hdmi_disable_audio_infoframe(it61620);

	if (!it61620->is_hdmi)
		return 0;

	buf = it61620->audio_config.infoframe;
	/* fill PB */
	ptr = buf + HDMI_INFOFRAME_HEADER_SIZE;
	for (i = 0; i < length; i++)
		hdmi_reg_write(it61620, TX_REG_AUDINFO_DB01 + i, ptr[i]);

	hdmi_reg_write(it61620, TX_REG_AUDINFO_DB06, buf[3]);
	hdmi_reg_write(it61620, TX_REG_AUDINFO_DB07, 0x00);
	hdmi_reg_write(it61620, TX_REG_AUDINFO_DB08, 0x00);
	hdmi_reg_write(it61620, TX_REG_AUDINFO_DB09, 0x00);
	hdmi_reg_write(it61620, TX_REG_AUDINFO_DB10, 0x00);

	/* Enable */
	hdmi_enable_audio_infoframe(it61620);
	return 0;
}

static void it61620_start_hdcp(struct it61620 *it61620)
{
	it61620->hdcp_state = CP_GOING;
	hdmi_reset_hdcp(it61620);
	queue_delayed_work(system_wq, &it61620->hdcp_work,
			   msecs_to_jiffies(2400));
}

static void it61620_stop_hdcp(struct it61620 *it61620)
{
	hdmi_disable_hdcp(it61620);
	cancel_delayed_work(&it61620->hdcp_work);
}

static void it61620_hw_reset(struct it61620 *it61620)
{
	struct it61620_platform_data *pdata = &it61620->pdata;

	if (!pdata->gpiod_reset)
		return;

	gpiod_set_value_cansleep(pdata->gpiod_reset, 0);

	usleep_range(10000, 20000);
	gpiod_set_value_cansleep(pdata->gpiod_reset, 1);
	usleep_range(10000, 20000);
}

static int it61620_enable_devices(struct it61620 *it61620)
{
	struct device *dev = &it61620->it61620_i2c->dev;
	int ret;
	unsigned int device_id[5];
	unsigned int i;

	ret = mipi_reg_read(it61620, REG_VENDER_ID_L);

	if (ret < 0) {
		dev_err(dev, "unlock I2C %d\n", ret);
		regmap_write(it61620->it61620_regmap, REG_CTRL_PW, 0x55);
		regmap_write(it61620->it61620_regmap, REG_CTRL_PW, 0xAA);
		regmap_write(it61620->it61620_regmap, REG_CTRL_PW, 0xC3);
		regmap_write(it61620->it61620_regmap, REG_CTRL_PW, 0xA5);
		usleep_range(1000, 2000);
	}

	for (i = 0; i < 5; i++)
		device_id[i] = mipi_reg_read(it61620, REG_VENDER_ID_L + i);

	dev_info(dev, "IT61620 ver %02X", device_id[4]);

	return 0;
}

static void it61620_int_setup(struct it61620 *it61620)
{
	/* SET INT# to Active Low open-drain */
	mipi_reg_set(it61620, RX_REG_INT_POL, 0x08, 0x08);
	hdmi_reg_set(it61620, TX_REG_SYS_CONFIG, 0x0F, B_INT_MODE);
	hdmi_reg_set(it61620, REG_TX_INT_CTRL, B_DIS_INT_OUTPUT, 0x00);
}

static void it61620_int_enable(struct it61620 *it61620)
{
	hdmi_reg_set(it61620, TX_REG_INT_MASK1, B_HPD_CHG, B_HPD_CHG);
	//mipi_reg_set(it61620, RX_REG_INT_MASK, B_V_CHG, B_V_CHG);
}

static int it61620_rest_init(struct it61620 *it61620)
{
	struct device *dev = it61620->dev;

	if (it61620->it61620_i2c->irq) {
		disable_irq(it61620->it61620_i2c->irq);
		dev_info(dev,
			 "disable irq %d\n", it61620->it61620_i2c->irq);
	}

	 it61620_hw_reset(it61620);

	if (it61620_enable_devices(it61620) < 0)
		return -ENODEV;

	mipi_reset(it61620);
	hdmi_reset(it61620);
	it61620_int_setup(it61620);
	it61620_int_enable(it61620);
	hdmi_powerdown(it61620);

	if (it61620->it61620_i2c->irq) {
		enable_irq(it61620->it61620_i2c->irq);
		dev_info(dev,
			 "enable irq %d\n", it61620->it61620_i2c->irq);
	}

	return 0;
}

static int it61620_poweron(struct it61620 *it61620)
{
	struct it61620_platform_data *pdata = &it61620->pdata;
	struct device *dev = it61620->dev;
	int err;

	if (it61620->powered) {
		dev_err(dev, "Already powered on");
		return 0;
	}

	if (pdata->gpiod_hdmi_pwr) {
		gpiod_set_value_cansleep(pdata->gpiod_hdmi_pwr, 1);
		usleep_range(2000, 3000);
	}

	if (pdata->pwr18) {
		err = regulator_enable(pdata->pwr18);
		if (err) {
			dev_err(dev, "Failed to enable VDD18: %d",
				err);
			return err;
		}
	}

	if (pdata->ovdd) {
		err = regulator_enable(pdata->ovdd);
		if (err) {
			regulator_disable(pdata->pwr18);
			return err;
		}
	}

	if (pdata->gpiod_reset) {
		gpiod_set_value_cansleep(pdata->gpiod_reset, 0);
		usleep_range(10000, 20000);
		gpiod_set_value_cansleep(pdata->gpiod_reset, 1);
		usleep_range(10000, 20000);
	}
	it61620->powered = true;
	it61620_rest_init(it61620);
	dev_info(dev, "it61620 poweron end\n");
	return 0;
}

static int it61620_poweroff(struct it61620 *it61620)
{
	struct it61620_platform_data *pdata = &it61620->pdata;
	struct device *dev = it61620->dev;
	int err;

	if (!it61620->powered) {
		dev_err(dev, "Already powered off");
		return 0;
	}

	if (pdata->gpiod_reset)
		gpiod_set_value_cansleep(pdata->gpiod_reset, 0);

	if (pdata->gpiod_hdmi_pwr) {
		gpiod_set_value_cansleep(pdata->gpiod_hdmi_pwr, 0);
		usleep_range(2000, 3000);
	}

	if (pdata->pwr18) {
		err = regulator_disable(pdata->pwr18);
		if (err) {
			dev_err(dev,
				"Failed to enable VDD18: %d",
				err);
			return err;
		}
	}

	if (pdata->ovdd) {
		err = regulator_disable(pdata->ovdd);
		if (err) {
			regulator_disable(pdata->pwr18);
			return err;
		}
	}
	it61620->powered = false;
	it61620->ext_hpd_value = 0;
	dev_info(dev, "it61620 poweroff\n");
	return 0;
}

static void it61620_hpd_status_change(struct it61620 *it61620)
{
	unsigned int val;

	val = hdmi_get_hpd_status(it61620);
	it61620->connector_status  =  val ? connector_status_connected :
					    connector_status_disconnected;
}

static void it61620_config_default(struct it61620 *it61620)
{
	struct it61620_mipirx *mipirx = &it61620->mipirx_config;
	struct it61620_audio *audio_config = &it61620->audio_config;

	mipirx->lane_num = 4;
	mipirx->pn_swap = 0;
	mipirx->lane_swap = 0;
	it61620->status = connector_status_disconnected;

	audio_config->select = I2S;
	audio_config->sample_rate = SAMPLE_RATE_48K;
	audio_config->type = LPCM;
	audio_config->word_length = WORD_LENGTH_16BIT;
	audio_config->channel_count = 2;
	audio_config->audfmt = 0;
}

static int it61620_connector_atomic_check(struct it61620 *it61620,
					  struct drm_connector_state *state)
{
	struct device *dev = it61620->dev;
	int cp;

	cp = state->content_protection;

	if (cp == DRM_MODE_CONTENT_PROTECTION_DESIRED)
		dev_info(dev, "DRM_MODE_CONTENT_PROTECTION_DESIRED\n");

	if (cp == DRM_MODE_CONTENT_PROTECTION_UNDESIRED)
		dev_info(dev, "DRM_MODE_CONTENT_PROTECTION_UNDESIRED\n");

	if (cp == DRM_MODE_CONTENT_PROTECTION_ENABLED)
		dev_info(dev, "DRM_MODE_CONTENT_PROTECTION_ENABLED\n");

	dev_info(dev, "hdcp sts %x video sts %x",
		 it61620->hdcp_state,
		 it61620->video_state);
	if (it61620->hdcp_state != CP_GOING &&
	    it61620->video_state != it61620_VIDEO_OFF)
		it61620_start_hdcp(it61620);

	return 0;
}

static int it61620_connector_get_modes(struct drm_connector *connector)
{
	struct it61620 *it61620 = connector_to_it61620(connector);
	//const struct drm_edid *drm_edid;
	int num = 0;
	//int ret;

	/*
	 *drm_edid = it61620_bridge_edid_read(&it61620->bridge, connector);
	 *drm_edid_connector_update(connector, drm_edid);
	 *if (drm_edid) {
	 *	num = drm_edid_connector_add_modes(connector);
	 *	const struct edid *edid = drm_edid_raw(drm_edid);
	 *	it61620->is_hdmi = drm_detect_hdmi_monitor(edid);
	 *	drm_edid_free(drm_edid);
	 *}
	 */
	drm_dbg(it61620->drm, "connector_get_modes = %d\n", num);

	return num;
}

static enum drm_mode_status
		it61620_connector_mode_valid(struct drm_connector *connector,
					     struct drm_display_mode *mode)
{
	struct it61620 *it61620 = connector_to_it61620(connector);

	return it61620_mode_valid(it61620, mode);
}

static const struct drm_connector_helper_funcs
	it61620_connector_helper_funcs = {
	.get_modes = it61620_connector_get_modes,
	.mode_valid = it61620_connector_mode_valid,
};

static enum drm_connector_status
		it61620_connector_detect(struct drm_connector *connector,
					 bool force)
{
	enum drm_connector_status status;

	status = connector_status_connected;

	return status;
}

static const struct drm_connector_funcs it61620_connector_funcs = {
	.detect = it61620_connector_detect,
	.fill_modes = drm_helper_probe_single_connector_modes,
	.destroy = drm_connector_cleanup,
	.reset = drm_atomic_helper_connector_reset,
	.atomic_duplicate_state = drm_atomic_helper_connector_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_connector_destroy_state,
};

static int it61620_connector_init(struct it61620 *it61620)
{
	struct drm_bridge *bridge = &it61620->bridge;
	struct device *dev = it61620->dev;
	int ret;

	if (!bridge->encoder) {
		dev_err(dev, "Parent encoder object not found\n");
		return -ENODEV;
	}

	it61620->connector.polled = DRM_CONNECTOR_POLL_DISCONNECT;
	ret = drm_connector_init(bridge->dev, &it61620->connector,
				 &it61620_connector_funcs,
				 DRM_MODE_CONNECTOR_HDMIA);
	if (ret) {
		dev_err(dev,
			"Failed to initialize connector with drm\n");
		return ret;
	}

	drm_connector_helper_add(&it61620->connector,
				 &it61620_connector_helper_funcs);

	ret = drm_connector_attach_encoder(&it61620->connector,
					   bridge->encoder);

	dev_info(dev,	"connect attach encoder %d\n", ret);
	return ret;
}

static enum drm_connector_status it61620_detect(struct it61620 *it61620)
{
	enum drm_connector_status status =  connector_status_disconnected;
	struct device *dev = it61620->dev;

	if (!it61620->powered) {
		pm_runtime_get_sync(dev);
		dev_info(dev, "get sync %s\n", __func__);
	}

	status =  hdmi_get_hpd_status(it61620) ? connector_status_connected :
					       connector_status_disconnected;

	if (it61620->connector_status != status)
		it61620_hpd_status_change(it61620);

	return it61620->connector_status;
}

static void it61620_show_drm_video_mode(struct it61620 *it61620,
					const struct videomode *vm)
{
	drm_dbg(it61620->drm, "HActive = %u\n", vm->hactive);
	drm_dbg(it61620->drm, "VActive = %u\n", vm->vactive);
	drm_dbg(it61620->drm, "HTotal =  %u\n",
		vm->hactive + vm->hfront_porch + vm->hsync_len +
		vm->hback_porch);
	drm_dbg(it61620->drm, "VTotal =  %u\n",
		vm->vactive + vm->vfront_porch + vm->vsync_len +
		vm->vback_porch);
	drm_dbg(it61620->drm, "PCLK =	 %lukhz\n", vm->pixelclock / 1000);
	drm_dbg(it61620->drm, "HFP = %u\n", vm->hfront_porch);
	drm_dbg(it61620->drm, "HSW =	 %u\n", vm->hsync_len);
	drm_dbg(it61620->drm, "HBP =	 %u\n",	vm->hback_porch);
	drm_dbg(it61620->drm, "VFP =	 %u\n",	vm->vfront_porch);
	drm_dbg(it61620->drm, "VSW =	 %u\n",	vm->vsync_len);
	drm_dbg(it61620->drm, "VBP =	 %u\n",	vm->vback_porch);
	if (vm->flags & DISPLAY_FLAGS_HSYNC_HIGH)
		drm_dbg(it61620->drm, "HPOL +\n");
	else
		drm_dbg(it61620->drm, "HPOL -\n");

	if (vm->flags & DISPLAY_FLAGS_VSYNC_HIGH)
		drm_dbg(it61620->drm, "VPOL +\n");
	else
		drm_dbg(it61620->drm, "VPOL -\n");

	if (vm->flags & DISPLAY_FLAGS_INTERLACED)
		drm_dbg(it61620->drm, "Intelaced\n");
	else
		drm_dbg(it61620->drm, "Progressive\n");
}

static enum drm_mode_status
		it61620_mode_valid(struct it61620 *it61620,
				   const struct drm_display_mode *mode)
{
	if (mode->clock > 300000)
		return MODE_CLOCK_HIGH;

	return MODE_OK;
}

static int it61620_get_edid_block(void *data, u8 *buf, unsigned int block,
				  size_t len)
{
	struct it61620 *it61620 = data;
	unsigned int edid_offset;
	unsigned int cnt;
	unsigned int i;
	int ret = 0;

	if (len > EDID_BLOCK_SIZE)
		return -EINVAL;

	if (block > EDID_NUM_BLOCKS_MAX)
		return -EINVAL;

	mutex_lock(&it61620->lock);

	hdmi_reg_write(it61620, TX_REG_DDC_COMMAND, DDC_COMMAND_FIFO_CLR);

	hdmi_reg_write(it61620, TX_REG_DDC_ADDR, DDC_EDID_ADDR);
	hdmi_reg_write(it61620, TX_REG_DDC_SEGMENT, block / 2);

	cnt = 0;
	edid_offset = block * 128;

	for (i = 0; i < EDID_BLOCK_SIZE; i += EDID_R_BURST_NUM,
	     edid_offset +=  EDID_R_BURST_NUM,
	     cnt += EDID_R_BURST_NUM) {
		hdmi_reg_write(it61620, TX_REG_DDC_OFFSET, edid_offset);
		hdmi_reg_write(it61620, TX_REG_DDC_NUM_L, EDID_R_BURST_NUM);
		hdmi_reg_write(it61620, TX_REG_DDC_NUM_H,
			       (EDID_R_BURST_NUM >> 8));
		hdmi_reg_write(it61620, TX_REG_DDC_COMMAND,
			       DDC_COMMAND_EDID_RD);

		if (hdmi_ddc_wait(it61620) < 0) {
			hdmi_ddc_abort(it61620);
			ret = -EIO;
			goto end_get_edid_block;
		}

		hdmi_get_ddc_fifo(it61620, &buf[cnt], EDID_R_BURST_NUM);
	}

end_get_edid_block:
	mutex_unlock(&it61620->lock);
	return ret;
}

static void it61620_set_capability_from_edid_parse
		(struct it61620 *it61620, struct edid *edid)
{
	struct device *dev = it61620->dev;

	it61620->is_hdmi = drm_detect_hdmi_monitor(edid);
	it61620->en_audio = drm_detect_monitor_audio(edid);

	dev_info(dev, "%s mode, monitor %ssupport audio",
		 it61620->is_hdmi ? "HDMI" : "DVI",
		 it61620->en_audio ? "" : "not ");
}

static int it61620_ddc_xfer_write(struct it61620 *it61620,
				  u8 *buf, unsigned int num)
{
	hdmi_set_ddc_fifo(it61620, buf, num);

	hdmi_reg_write(it61620, TX_REG_DDC_COMMAND, DDC_COMMAND_BURST_W);
	if (hdmi_ddc_wait(it61620) < 0) {
		hdmi_ddc_abort(it61620);
		return -EIO;
	}

	return num;
}

static int it61620_ddc_xfer_read(struct it61620 *it61620, u8 *buf,
				 unsigned int num)
{
	hdmi_reg_write(it61620, TX_REG_DDC_COMMAND, DDC_COMMAND_BURST_R);
	if (hdmi_ddc_wait(it61620) < 0) {
		hdmi_ddc_abort(it61620);
		return -EIO;
	}
	hdmi_get_ddc_fifo(it61620, buf, num);
	return num;
}

static int it61620_ddc_xfer(struct it61620 *it61620, struct i2c_msg *msgs)
{
	int ret;

	if (msgs->len > DDC_FIFO_DEPTH)
		return -EINVAL;

	mutex_lock(&it61620->lock);

	hdmi_reg_write(it61620, TX_REG_DDC_COMMAND, DDC_COMMAND_FIFO_CLR);

	hdmi_reg_write(it61620, TX_REG_DDC_ADDR, msgs->addr << 1);
	hdmi_reg_write(it61620, TX_REG_DDC_OFFSET, 0);
	hdmi_reg_write(it61620, TX_REG_DDC_NUM_L, msgs->len);
	hdmi_reg_write(it61620, TX_REG_DDC_NUM_H, (msgs->len >> 8));
	hdmi_reg_write(it61620, TX_REG_DDC_SEGMENT, 0);

	if ((msgs->flags & I2C_M_RD) == 0)
		ret = it61620_ddc_xfer_write(it61620, msgs->buf, msgs->len);
	else
		ret = it61620_ddc_xfer_read(it61620, msgs->buf, msgs->len);

	mutex_unlock(&it61620->lock);

	return ret;
}

static void it61620_enable_audio(struct it61620 *it61620)
{
	struct it61620_audio *config = &it61620->audio_config;
	struct device *dev = it61620->dev;
	u8 infoca, audsrc, chksum;
	unsigned int i;

	hdmi_reg_set(it61620, TX_REG_AUD_FMT, 0x7F,
		     (config->word_length << 5) | config->audfmt);
	if (config->select == SPDIF) {
		hdmi_reg_write(it61620, TX_REG_AUD_FIFO1, 0x00);
		hdmi_reg_write(it61620, TX_REG_AUD_FIFO2, 0x00);
		hdmi_reg_set(it61620, TX_REG_AUD_SPDIF, 0x0F, 0x02);
		hdmi_reg_write(it61620, TX_REG_AUD_CTRL, 0X01);
	} else {
		hdmi_reg_write(it61620, TX_REG_AUD_FIFO1, 0x10);
		hdmi_reg_write(it61620, TX_REG_AUD_FIFO2, 0x32);
		hdmi_reg_write(it61620, TX_REG_AUD_CTRL, 0X00);
	}

	if (config->type == LPCM)
		hdmi_reg_write(it61620, TX_REG_AUD_STS1, 0x00);
	else
		hdmi_reg_write(it61620, TX_REG_AUD_STS1, B_EN_AUD_NLPCM);
	hdmi_reg_write(it61620, TX_REG_AUD_STS2, (config->sample_rate));
	hdmi_reg_write(it61620, TX_REG_AUD_STS3,
		       (~(config->sample_rate << 4)) & 0xF0 + 0x0B);

	switch (config->channel_count) {
	case 2:
		infoca = 0x00;
		audsrc = 0x01;
		break;
	case 3:
		infoca = 0x01;
		audsrc = 0x03;
		break;
	case 4:
		infoca = 0x03;
		audsrc = 0x03;
		break;
	case 5:
		infoca = 0x07;
		audsrc = 0x07;
		break;
	case 6:
		infoca = 0x0B;
		audsrc = 0x07;
		break;
	case 7:
		infoca = 0x0F;
		audsrc = 0x0f;
		break;
	case 8:
		infoca = 0x13;
		audsrc = 0x0f;
		break;
	default:
		dev_err(dev,
			"Error: Audio Channel Number Error !!!\n");
		infoca = 0x00;
		audsrc = 0x01;
		break;
	}

	hdmi_reg_write(it61620, TX_REG_AUDINFO_DB01,
		       config->channel_count - 1);
	hdmi_reg_write(it61620, TX_REG_AUDINFO_DB02, 0x00);

	hdmi_reg_write(it61620, TX_REG_AUDINFO_DB03, 0x00);
	hdmi_reg_write(it61620, TX_REG_AUDINFO_DB04, infoca);
	hdmi_reg_write(it61620, TX_REG_AUDINFO_DB05, 0x00);

	chksum = 0x84;
	chksum += 0x01;
	chksum += 0x0A;
	for (i = TX_REG_AUDINFO_DB01; i <= TX_REG_AUDINFO_DB05; i++)
		chksum += hdmi_reg_read(it61620, i);

	hdmi_reg_write(it61620, TX_REG_AUDINFO_DB06, 0x100 - chksum);

	hdmi_reg_write(it61620, TX_REG_AUDINFO_DB07, 0x00);
	hdmi_reg_write(it61620, TX_REG_AUDINFO_DB08, 0x00);
	hdmi_reg_write(it61620, TX_REG_AUDINFO_DB09, 0x00);
	hdmi_reg_write(it61620, TX_REG_AUDINFO_DB10, 0x00);

	hdmi_reg_write(it61620, TX_REG_EN_AUDIO, audsrc);

	hdmi_audio_set_ncts(it61620);

	hdmi_enable_audio_infoframe(it61620);
	hdmi_reg_set(it61620, TX_REG_LINK_CTRL0, B_EN_AUDIO_MUTE, 0x00);
	hdmi_reg_set(it61620, TX_REG_RESET_2_CTRL, 0x01, 0x00);
}

static void it61620_disable_audio(struct it61620 *it61620)
{
	hdmi_reg_set(it61620, TX_REG_LINK_CTRL0,
		     B_EN_AUDIO_MUTE, B_EN_AUDIO_MUTE);
}

static void it61620_notify_hpd(struct it61620 *it61620)
{
	enum drm_connector_status status = connector_status_disconnected;
	struct device *dev = it61620->dev;
	unsigned int val;

	if (it61620->bridge_hpd_enable) {
		val = hdmi_get_hpd_status(it61620);
		/* TODO */
		status =  val ? connector_status_connected :
				connector_status_disconnected;
		dev_info(dev, "hpd_notify hpd irq %d\n", status);
		drm_bridge_hpd_notify(&it61620->bridge, status);
	}
}

static irqreturn_t it61620_int_threaded_handler(int unused, void *data)
{
	struct it61620 *it61620 = data;
	struct device *dev = it61620->dev;

	pm_runtime_get_sync(dev);
	mutex_lock(&it61620->lock);

	mipi_irq(it61620);
	hdmi_irq(it61620);

	mutex_unlock(&it61620->lock);

	pm_runtime_mark_last_busy(dev);
	pm_runtime_put_autosuspend(dev);

	return IRQ_HANDLED;
}

static irqreturn_t it61620_hpd_wakeup_handler(int unused, void *data)
{
	struct it61620 *it61620 = data;
	struct device *dev = it61620->dev;
	struct it61620_platform_data *pdata = &it61620->pdata;
	int ret;
	int hpd;

	if (!it61620->en_ext_hpd_irq)
		return IRQ_NONE;

	hpd = !gpiod_get_value_cansleep(pdata->gpiod_hpd);

	if (it61620->ext_hpd_value != hpd) {
		dev_info(dev, "GPIO hpd status change %d->%d",
			 it61620->ext_hpd_value, hpd);

		it61620->ext_hpd_value = hpd;

		if (hpd) {
			dev_info(dev, "HPD_GPIO get to wake up");

			if (!it61620->powered)
				dev_err(dev, "IT61620 not power yet");

			ret = pm_runtime_get_sync(dev);
			if (ret < 0) {
				dev_err(dev,
					"pm_runtime_get_sync error %d",
					ret);
				it61620_poweron(it61620);
			}
		} else {
			dev_info(dev, "HPD_GPIO put to sleep");
			pm_runtime_put_sync(dev);
		}

	} else {
		dev_dbg(dev, "GPIO hpd status NO change %d", hpd);
	}
	return IRQ_HANDLED;
}

static void __maybe_unused it61620_disable_hpd_int(struct it61620 *it61620)
{
	struct device *dev = it61620->dev;
	int hpd_irq = it61620->ext_hpd_irq;

	if (hpd_irq > 0 && it61620->en_ext_hpd_irq) {
		it61620->en_ext_hpd_irq = false;
		dev_info(dev, "disable irq %d\n", hpd_irq);
	}
}

static void __maybe_unused it61620_enable_hpd_int(struct it61620 *it61620)
{
	struct device *dev = it61620->dev;
	int hpd_irq = it61620->ext_hpd_irq;

	if (hpd_irq > 0 && !it61620->en_ext_hpd_irq) {
		it61620->en_ext_hpd_irq = true;
		dev_info(dev, "enable irq %d\n", hpd_irq);
	}
}

static void it61620_audio_update_connector_status(struct it61620 *it61620)
{
	enum drm_connector_status status;

	status = it61620_detect(it61620);
	if (it61620->plugged_cb && it61620->codec_dev) {
		it61620->plugged_cb(it61620->codec_dev,
				status == connector_status_connected);
	}
}

static int it61620_audio_update_hw_params(struct it61620 *it61620,
					  struct hdmi_codec_daifmt *fmt,
					  struct hdmi_codec_params *hparms)
{
	struct it61620_audio *config = &it61620->audio_config;

	hdmi_audio_infoframe_pack(&hparms->cea, &config->infoframe,
				  sizeof(config->infoframe));

	memcpy(config->channel_status, &hparms->iec.status[0],
	       AES_IEC958_STATUS_SIZE);

	config->channel_number = hparms->channels;

	switch (hparms->sample_rate) {
	case 32000:
		config->sample_rate = SAMPLE_RATE_32K;
		break;
	case 44100:
		config->sample_rate = SAMPLE_RATE_44_1K;
		break;
	case 48000:
		config->sample_rate = SAMPLE_RATE_48K;
		break;
	case 88200:
		config->sample_rate = SAMPLE_RATE_88_2K;
		break;
	case 96000:
		config->sample_rate = SAMPLE_RATE_96K;
		break;
	case 176400:
		config->sample_rate = SAMPLE_RATE_176_4K;
		break;
	case 192000:
		config->sample_rate = SAMPLE_RATE_192K;
		break;
	default:
		return -EINVAL;
	}

	switch (hparms->sample_width) {
	case 16:
		config->sample_width = WORD_LENGTH_16BIT;
		break;
	case 24:
		config->sample_width = WORD_LENGTH_18BIT;
		break;
	case 18:
		config->sample_width = WORD_LENGTH_20BIT;
		break;
	case 20:
		config->sample_width = WORD_LENGTH_24BIT;
		break;
	default:
		return -EINVAL;
	}

	switch (fmt->fmt) {
	case HDMI_I2S:
		config->select = I2S;
		break;
	case HDMI_SPDIF:
		config->select = SPDIF;
		break;
	default:
		return -EINVAL;
	}

	hdmi_audio_infoframe_set(it61620, hparms->cea.length);
	return 0;
}

static int it61620_hdmi_hw_params(struct device *dev, void *data,
				  struct hdmi_codec_daifmt *fmt,
				  struct hdmi_codec_params *hparms)
{
	struct it61620 *it61620 = dev_get_drvdata(dev);

	switch (hparms->sample_rate) {
	case 32000:
	case 44100:
	case 48000:
	case 88200:
	case 96000:
	case 176400:
	case 192000:
	case 768000:
		break;
	default:
		return -EINVAL;
	}

	switch (hparms->sample_width) {
	case 16:
	case 24:
	case 18:
	case 20:
		break;
	default:
		return -EINVAL;
	}

	switch (fmt->fmt) {
	case HDMI_I2S:
	case HDMI_SPDIF:
		break;
	default:
		return -EINVAL;
	}

	it61620_audio_update_hw_params(it61620, fmt, hparms);

	return 0;
}

static int it61620_hdmi_audio_startup(struct device *dev, void *data)
{
	struct it61620 *it61620 = dev_get_drvdata(dev);

	it61620_enable_audio(it61620);

	return 0;
}

static void it61620_hdmi_audio_shutdown(struct device *dev, void *data)
{
	struct it61620 *it61620 = dev_get_drvdata(dev);

	it61620_disable_audio(it61620);
}

static int it61620_hdmi_audio_i2s_get_dai_id(struct snd_soc_component *comp,
					     struct device_node *endpoint)
{
	struct of_endpoint of_ep;
	int ret;

	ret = of_graph_parse_endpoint(endpoint, &of_ep);
	if (ret < 0) {
		dev_err(comp->dev, "Failed to get 6162 aduio endpoint port\n");
		return ret;
	}

	return 0;
}

static int it61620_hdmi_audio_hook_plugged_cb(struct device *dev,
					      void *data,
					      hdmi_codec_plugged_cb fn,
					      struct device *codec_dev)
{
	struct it61620 *it61620 = data;

	it61620->plugged_cb = fn;
	it61620->codec_dev = codec_dev;
	it61620_audio_update_connector_status(it61620);

	return 0;
}

static const struct hdmi_codec_ops it61620_audio_codec_ops = {
	.hw_params  = it61620_hdmi_hw_params,
	.audio_shutdown = it61620_hdmi_audio_shutdown,
	.audio_startup  = it61620_hdmi_audio_startup,
	.get_dai_id = it61620_hdmi_audio_i2s_get_dai_id,
	.hook_plugged_cb = it61620_hdmi_audio_hook_plugged_cb,
};

static int it61620_hdmi_register_audio_driver(struct device *dev)
{
	struct it61620 *it61620 = dev_get_drvdata(dev);
	struct hdmi_codec_pdata codec_data = {
		.ops = &it61620_audio_codec_ops,
		.max_i2s_channels = 8,
		.i2s = 1,
		.data = it61620,
	};
	struct platform_device *audio_pdev;

	audio_pdev = it61620->audio_pdev;

	audio_pdev = platform_device_register_data(dev,
						   HDMI_CODEC_DRV_NAME,
						   PLATFORM_DEVID_AUTO,
						   &codec_data,
						   sizeof(codec_data));

	return PTR_ERR_OR_ZERO(it61620->audio_pdev);
}

void it61620_hdmi_audio_dev_exit(struct it61620 *it61620)
{
	if (it61620->audio_pdev) {
		platform_device_unregister(it61620->audio_pdev);
		it61620->audio_pdev = NULL;
	}
}

static void it61620_hdcp_work(struct work_struct *work)
{
	struct it61620 *it61620 = container_of(work, struct it61620,
					     hdcp_work.work);

	hdmi_start_hdcp(it61620);
}

static int it61620_hdmi_i2c_xfer(struct i2c_adapter *adap,
				 struct i2c_msg *msgs, int num)
{
	struct it61620 *it61620 = i2c_get_adapdata(adap);
	struct device *dev = it61620->dev;
	int i, j;

	dev_info(dev, "%s %d\n", __func__, num);
	for (i = 0 ; i < num ; i++) {
		dev_info(dev,
			 " msg [%d] addr = %X, flag = %X, len = %d\n",
			 i, msgs[i].addr, msgs[i].flags, msgs[i].len);

		if ((msgs[i].flags & I2C_M_RD) == 0)
			for (j = 0 ; j < msgs[i].len ; j++)
				dev_info(dev,
					 "buf[%d] = %x\n", j, msgs[i].buf[j]);

		num = it61620_ddc_xfer(it61620, &msgs[i]);
	}

	return num;
}

static u32 it61620_hdmi_i2c_func(struct i2c_adapter *adapter)
{
	return I2C_FUNC_I2C | I2C_FUNC_SMBUS_EMUL;
}

static const struct i2c_algorithm hdmi_ddc_algorithm = {
	.master_xfer	= it61620_hdmi_i2c_xfer,
	.functionality	= it61620_hdmi_i2c_func,
};

static struct i2c_adapter *it61620_add_ddc_i2c_adapter(struct it61620 *it61620)
{
	struct i2c_adapter *adap = &it61620->ddc;
	struct device *dev = it61620->dev;
	int ret;

	adap->owner = THIS_MODULE;
	adap->dev.parent = dev;
	adap->algo = &hdmi_ddc_algorithm;
	strscpy(adap->name, "ITE 61620 HDMI", sizeof(adap->name));
	i2c_set_adapdata(adap, it61620);

	ret = i2c_add_adapter(adap);
	if (ret) {
		dev_warn(dev,
			 "cannot add %s I2C adapter\n", adap->name);
		return ERR_PTR(ret);
	}

	dev_info(dev, "registered %s I2C bus driver\n", adap->name);

	return 0;
}

static int it61620_regmap_init(struct i2c_client *client,
			       struct it61620 *it61620)
{
	struct device *dev = it61620->dev;

	it61620->it61620_i2c = client;

	it61620->tx_i2c = devm_i2c_new_dummy_device(dev,
						    client->adapter,
						    TX_I2C_ADDRESS);
	if (IS_ERR(it61620->tx_i2c))
		return PTR_ERR(it61620->tx_i2c);

	it61620->mipirx_i2c = devm_i2c_new_dummy_device(dev,
							client->adapter,
							MIPIRX_I2C_ADDRESS);
	if (IS_ERR(it61620->mipirx_i2c))
		return PTR_ERR(it61620->mipirx_i2c);

	it61620->cec_i2c = devm_i2c_new_dummy_device(dev,
						     client->adapter,
						     CEC_I2C_ADDRESS);
	if (IS_ERR(it61620->cec_i2c))
		return PTR_ERR(it61620->cec_i2c);

	it61620->it61620_regmap = devm_regmap_init_i2c(it61620->it61620_i2c,
						       &it61620_regmap_config);
	if (IS_ERR(it61620->it61620_regmap))
		return PTR_ERR(it61620->it61620_regmap);

	it61620->tx_regmap = devm_regmap_init_i2c(it61620->tx_i2c,
						  &hdmi_regmap_config);
	if (IS_ERR(it61620->tx_regmap))
		return PTR_ERR(it61620->tx_regmap);

	it61620->mipirx_regmap = devm_regmap_init_i2c(it61620->mipirx_i2c,
						      &mipi_regmap_config);
	if (IS_ERR(it61620->mipirx_regmap))
		return PTR_ERR(it61620->mipirx_regmap);

	it61620->cec_regmap = devm_regmap_init_i2c(it61620->cec_i2c,
						   &it61620_cec_regmap_config);
	if (IS_ERR(it61620->cec_regmap))
		return PTR_ERR(it61620->cec_regmap);

	return 0;
}

static int  it61620_attach_dsi(struct it61620 *it61620)
{
	struct device *dev = it61620->dev;
	const struct mipi_dsi_device_info info = {"it61620",
						  0,
						  dev->of_node};
	struct mipi_dsi_host *host;
	struct mipi_dsi_device *dsi;
	int ret = 0;

	host = of_find_mipi_dsi_host_by_node(it61620->host_node);

	dsi = devm_mipi_dsi_device_register_full(dev, host, &info);
	if (IS_ERR(dsi)) {
		dev_err(dev, "failed to create dsi device\n");
		ret = PTR_ERR(dsi);
		return -ENODEV;
	}

	it61620->dsi = dsi;
	dsi->lanes = 4;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_VIDEO |
			  MIPI_DSI_MODE_VIDEO_SYNC_PULSE;
	ret = devm_mipi_dsi_attach(dev, dsi);

	return ret;
}

static void it61620_detach_dsi(struct it61620 *it61620)
{
	if (!it61620->dsi)
		return;

	mipi_dsi_detach(it61620->dsi);
}

static unsigned int it61620_parse_dt(struct it61620 *it61620)
{
	struct device *dev = it61620->dev;
	struct device_node *np = it61620->dev->of_node;

	u32 num_lanes = 0;

	it61620->en_audio = 0;
	 it61620->mipirx_config.lane_num = 4;

	if (!dev->of_node)
		return -EINVAL;

	it61620->en_audio = of_property_present(np, "support-audio");

	if (of_property_read_u32(np, "dsi-lanes", &num_lanes))
		dev_info(dev,
			 "cannot read dsi-lanes reg property\n");

	dev_info(dev, "num_lanes = %x\n", num_lanes);

	return 0;
}

static int it61620_init_pdata(struct it61620 *it61620)
{
	struct it61620_platform_data *pdata = &it61620->pdata;
	struct device *dev = it61620->dev;

	pdata->gpiod_reset = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(pdata->gpiod_reset)) {
		dev_err(dev, "gpiod_reset not found\n");
		return PTR_ERR(pdata->gpiod_reset);
	}

	pdata->gpiod_hpd = devm_gpiod_get(dev, "hpd", GPIOD_IN);
	if (IS_ERR(pdata->gpiod_hpd)) {
		dev_err(dev, "gpiod_hpd not found\n");
		return PTR_ERR(pdata->gpiod_hpd);
	}
	/** TODO:wait for mt8189
	 *pdata->gpiod_hdmi_pwr = devm_gpiod_get(dev, "pwr", GPIOD_OUT_LOW);
	 *if (IS_ERR(pdata->gpiod_hdmi_pwr)) {
	 *	dev_err(dev, "gpiod_hdmi_pwr not found\n");
	 *	return PTR_ERR(pdata->gpiod_hdmi_pwr);
	 *}
	 *
	 *pdata->pwr18 = devm_regulator_get(dev, "pwr18");
	 *if (IS_ERR(pdata->pwr18)) {
	 *	dev_err(dev, "pwr18 regulator not found");
	 *	return PTR_ERR(pdata->pwr18);
	 *}
	 *
	 *pdata->ovdd = devm_regulator_get(dev, "ovdd");
	 *if (IS_ERR(pdata->ovdd)) {
	 *	dev_err(dev, "ovdd regulator not found");
	 *	return PTR_ERR(pdata->ovdd);
	 *}
	 */

	return 0;
}

static int it61620_pm_bridge_suspend(struct device *dev)
{
	struct it61620 *it61620 = dev_get_drvdata(dev);

	it61620_poweroff(it61620);

	return 0;
}

static int it61620_pm_bridge_resume(struct device *dev)
{
	struct it61620 *it61620 = dev_get_drvdata(dev);

	it61620_poweron(it61620);

	return 0;
}

static const struct dev_pm_ops it61620_bridge_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(pm_runtime_force_suspend,
				pm_runtime_force_resume)
	SET_RUNTIME_PM_OPS(it61620_pm_bridge_suspend,
			   it61620_pm_bridge_resume, NULL)
};

static int it61620_bridge_attach(struct drm_bridge *bridge,
				 enum drm_bridge_attach_flags flags)
{
	struct it61620 *it61620 = bridge_to_it61620(bridge);
	struct device *dev = it61620->dev;
	struct drm_device *drm = bridge->dev;

	it61620->drm = drm;
	int ret = 0;

	if (!drm_core_check_feature(drm, DRIVER_ATOMIC)) {
		dev_err(dev,
			"it61620 driver only copes with atomic updates\n");
		return -EOPNOTSUPP;
	}

	if (flags != DRM_BRIDGE_ATTACH_NO_CONNECTOR) {
		ret = it61620_connector_init(it61620);
		if (ret < 0) {
			dev_err(dev,
				"Failed to initialize connector with drm\n");
			return ret;
		}
	}

	if (it61620->en_ext_hpd_irq) {
		if (it61620->powered)
			dev_err(dev, "it61620 already powered at attach\n");

		ret = pm_runtime_get_sync(dev);
	}
	return ret;
}

static void it61620_bridge_detach(struct drm_bridge *bridge)
{
	struct it61620 *it61620 = bridge_to_it61620(bridge);
	struct device *dev = it61620->dev;
	int ret;

	if (it61620->en_ext_hpd_irq) {
		if (!it61620->powered)
			dev_err(dev,
				"it61620 already power off at detach\n");

		ret = pm_runtime_put_sync(dev);
	}
}

static enum drm_mode_status
	it61620_bridge_mode_valid(struct drm_bridge *bridge,
				  const struct drm_display_info *info,
				  const struct drm_display_mode *mode)
{
	struct it61620 *it61620 = bridge_to_it61620(bridge);

	return it61620_mode_valid(it61620, mode);
}

static enum drm_connector_status
it61620_bridge_detect(struct drm_bridge *bridge)
{
	struct it61620 *it61620 = bridge_to_it61620(bridge);

	return it61620_detect(it61620);
}

static void it61620_bridge_hpd_enable(struct drm_bridge *bridge)
{
	struct it61620 *it61620 = bridge_to_it61620(bridge);

	it61620->bridge_hpd_enable = true;
}

static void it61620_bridge_hpd_disable(struct drm_bridge *bridge)
{
	struct it61620 *it61620 = bridge_to_it61620(bridge);

	it61620->bridge_hpd_enable = false;
}

static int it61620_bridge_atomic_check(struct drm_bridge *bridge,
				       struct drm_bridge_state *bridge_state,
				       struct drm_crtc_state *crtc_state,
				       struct drm_connector_state *conn_state)
{
	struct it61620 *it61620 = bridge_to_it61620(bridge);

	it61620_connector_atomic_check(it61620, conn_state);
	return 0;
}

static void it61620_bridge_atomic_pre_en(struct drm_bridge *bridge,
					 struct drm_bridge_state *old_state)
{
	struct it61620 *it61620 = bridge_to_it61620(bridge);
	struct device *dev = it61620->dev;

	pm_runtime_get_sync(dev);
}

static void it61620_bridge_atomic_enable(struct drm_bridge *bridge,
					 struct drm_bridge_state *old_state)
{
	struct it61620 *it61620 = bridge_to_it61620(bridge);
	struct device *dev = it61620->dev;
	struct drm_atomic_state *state = old_state->base.state;
	struct drm_crtc_state *crtc_state;
	struct drm_connector_state *conn_state;
	struct drm_display_mode *mode;
	struct drm_connector *connector;
	int ret;

	connector = drm_atomic_get_new_connector_for_encoder(state,
							     bridge->encoder);

	if (!connector)
		return;
	it61620->connector = *connector;

	conn_state = drm_atomic_get_new_connector_state(state, connector);
	if (WARN_ON(!conn_state))
		return;

	crtc_state = drm_atomic_get_new_crtc_state(state, conn_state->crtc);
	if (WARN_ON(!crtc_state))
		return;

	mode = &crtc_state->adjusted_mode;
	if (WARN_ON(!mode))
		return;

	if (it61620->is_hdmi) {
		ret = drm_hdmi_avi_infoframe_from_display_mode(&it61620->avi_info,
							       connector,
							       mode);
		if (ret)
			dev_err(dev, "Failed to setup AVI infoframe: %d", ret);
	}

	mipi_set_d2v_video_timing(it61620);
	hdmi_config_output(it61620);
	it61620_enable_audio(it61620);
}

static void it61620_bridge_atomic_disable(struct drm_bridge *bridge,
					  struct drm_bridge_state *old_state)
{
	struct it61620 *it61620 = bridge_to_it61620(bridge);

	if (it61620->powered) {
		hdmi_disable_afe(it61620);
		hdmi_powerdown(it61620);
		hdmi_stop_hdcp(it61620);
		it61620->video_state = it61620_VIDEO_OFF;
	}
}

static void
	it61620_bridge_atomic_post_disable(struct drm_bridge *bridge,
					   struct drm_bridge_state *old_state)
{
	struct it61620 *it61620 = bridge_to_it61620(bridge);
	struct device *dev = it61620->dev;

	pm_runtime_put_sync(dev);
}

static struct  edid *it61620_bridge_edid_read(struct drm_bridge *bridge,
					      struct drm_connector *connector)
{
	struct it61620 *it61620 = bridge_to_it61620(bridge);
	struct device *dev = it61620->dev;
	struct edid *edid;

	edid = drm_do_get_edid(connector, it61620_get_edid_block, it61620);
	if (!edid) {
		dev_err(dev, "failed to read EDID\n");
		return 0;
	}

	it61620_set_capability_from_edid_parse(it61620, edid);

	return edid;
}

static void it61620_bridge_mode_set(struct drm_bridge *bridge,
				    const struct drm_display_mode *mode,
				    const struct drm_display_mode *adj)
{
	struct it61620 *it61620 = bridge_to_it61620(bridge);

	drm_display_mode_to_videomode(adj, &it61620->vm);
}

static const struct drm_bridge_funcs it61620_bridge_funcs = {
	.attach = it61620_bridge_attach,
	.detach = it61620_bridge_detach,
	.mode_valid = it61620_bridge_mode_valid,
	.detect = it61620_bridge_detect,
	.hpd_enable = it61620_bridge_hpd_enable,
	.hpd_disable = it61620_bridge_hpd_disable,

	.atomic_check = it61620_bridge_atomic_check,
	.atomic_pre_enable = it61620_bridge_atomic_pre_en,
	.atomic_enable = it61620_bridge_atomic_enable,
	.atomic_disable = it61620_bridge_atomic_disable,
	.atomic_post_disable = it61620_bridge_atomic_post_disable,
	.atomic_duplicate_state = drm_atomic_helper_bridge_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_bridge_destroy_state,
	.atomic_reset = drm_atomic_helper_bridge_reset,

	.get_edid = it61620_bridge_edid_read,
	.mode_set = it61620_bridge_mode_set,

	.atomic_duplicate_state = drm_atomic_helper_bridge_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_bridge_destroy_state,
	.atomic_reset = drm_atomic_helper_bridge_reset,
};

static int it61620_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct device_node *np = dev->of_node;
	struct it61620 *it61620;
	int ret = 0;

	it61620 = devm_kzalloc(dev, sizeof(*it61620), GFP_KERNEL);
	if (!it61620)
		return -ENOMEM;

	it61620->dev = dev;

	it61620->dsi_node = of_graph_get_next_endpoint(dev->of_node, NULL);

	if (!it61620->dsi_node) {
		ret = dev_err_probe(dev, -ENODEV, "DSI NO endpoint at DT\n");
		return -ENODEV;
	}

	it61620->host_node = of_graph_get_remote_port_parent(it61620->dsi_node);
	if (!it61620->host_node) {
		of_node_put(it61620->dsi_node);
		ret = dev_err_probe(dev, -ENODEV, "DSI NO host node at DT\n");
		return -ENODEV;
	}

	of_node_put(it61620->dsi_node);
	of_node_put(it61620->host_node);

	if (!of_find_mipi_dsi_host_by_node(it61620->host_node)) {
		dev_err(dev, "failed to find dsi host\n");
		return -EPROBE_DEFER;
	}

	ret = it61620_regmap_init(client, it61620);
	if (ret != 0)
		return ret;

	i2c_set_clientdata(client, it61620);

	ret = it61620_init_pdata(it61620);
	if (ret) {
		dev_err(dev, "Failed to initialize pdata: %d", ret);
		return ret;
	}

	it61620_config_default(it61620);
	it61620_parse_dt(it61620);
	if (!client->irq) {
		dev_err(dev, "Failed to get INTP IRQ\n");
		return -ENODEV;
	}

	ret = devm_request_threaded_irq(&client->dev, client->irq, NULL,
					it61620_int_threaded_handler,
					IRQF_TRIGGER_LOW | IRQF_ONESHOT,
					"it61620-intp", it61620);
	if (ret) {
		dev_err(dev, "Failed to request INTP threaded IRQ: %d\n", ret);
		return ret;
	}

	it61620->ext_hpd_irq = of_irq_get_byname(np, "hpd_intp");
	if (it61620->ext_hpd_irq) {
		it61620->en_ext_hpd_irq = true;
		ret = devm_request_threaded_irq(&client->dev,
						it61620->ext_hpd_irq, NULL,
						it61620_hpd_wakeup_handler,
						IRQF_TRIGGER_RISING |
						IRQF_TRIGGER_FALLING |
						IRQF_ONESHOT,
						"it61620-intp-hpd", it61620);
		if (ret) {
			dev_err(dev,
				"request hpd_INTP threaded IRQ: %d Failed\n",
				ret);
			return ret;
		}

		dev_info(dev, "Use ext GPIO for HPD wakeup");
	}

	INIT_WORK(&it61620->hdcp_wait_ksv_list, hdmi_hdcp_wait_ksv_list);
	INIT_DELAYED_WORK(&it61620->hdcp_work, it61620_hdcp_work);

	mutex_init(&it61620->lock);
	init_waitqueue_head(&it61620->wq);

	it61620_add_ddc_i2c_adapter(it61620);

	/*register audio*/
	if (it61620->en_audio) {
		ret = it61620_hdmi_register_audio_driver(dev);
		if (ret < 0) {
			dev_err(dev,
				"Failed to register audio driver: %d", ret);
			return ret;
		}
	}

	pm_runtime_enable(dev);
	pm_runtime_set_autosuspend_delay(dev, 1000);
	pm_runtime_use_autosuspend(dev);

	it61620->bridge.funcs = &it61620_bridge_funcs;
	it61620->bridge.of_node = np;
	it61620->bridge.ops = DRM_BRIDGE_OP_DETECT | DRM_BRIDGE_OP_EDID |
			      DRM_BRIDGE_OP_MODES | DRM_BRIDGE_OP_HPD;

	it61620->bridge.type = DRM_MODE_CONNECTOR_HDMIA;

	drm_bridge_add(&it61620->bridge);

	it61620_attach_dsi(it61620);
	return 0;
}

static void it61620_remove(struct i2c_client *client)
{
	struct it61620 *it61620 = i2c_get_clientdata(client);

	disable_irq(client->irq);

	it61620_hdmi_audio_dev_exit(it61620);
	it61620_detach_dsi(it61620);
	drm_bridge_remove(&it61620->bridge);

	mutex_destroy(&it61620->lock);
}

static const struct of_device_id it61620_dt_ids[] = {
	{ .compatible = "ite,it61620", },
	{ }
};
MODULE_DEVICE_TABLE(of, it61620_dt_ids);

static const struct i2c_device_id it61620_i2c_ids[] = {
	{ "it61620", 0 },
	{ },
};
MODULE_DEVICE_TABLE(i2c, it61620_i2c_ids);

static struct i2c_driver it61620_driver = {
	.driver = {
		.name = "it61620",
		.of_match_table = it61620_dt_ids,
		.pm = &it61620_bridge_pm_ops,
	},
	.probe_new = it61620_probe,
	.remove = it61620_remove,
	.id_table = it61620_i2c_ids,
};

module_i2c_driver(it61620_driver);

MODULE_AUTHOR("Pet Weng <pet.weng@ite.com.tw>");
MODULE_AUTHOR("Hermes Wu <Hermes.Wu@ite.com.tw>");
MODULE_DESCRIPTION("it61620 mipi to hdmi driver");
MODULE_LICENSE("GPL");
