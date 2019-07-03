// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright(c) 2016, Analogix Semiconductor. All rights reserved.
 *
 */
#include <linux/extcon.h>
#include <linux/gcd.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/types.h>
#include <linux/workqueue.h>

#include <linux/of_gpio.h>
#include <linux/of_platform.h>

#include <drm/drm_atomic_helper.h>
#include <drm/drm_crtc_helper.h>
#include <drm/drm_dp_helper.h>
#include <drm/drm_edid.h>

#include <video/display_timing.h>

#include "anx7625.h"

static const struct display_timing anx7625_480p = {
	.pixelclock = {27000000, 27000000, 27000000},
	.hactive = {720, 720, 720},
	.hfront_porch = {16, 16, 16},
	.hback_porch = {62, 62, 62},
	.hsync_len = {60, 60, 60},
	.vactive = {480, 480, 480},
	.vfront_porch = {10, 10, 10},
	.vback_porch = {29, 29, 29},
	.vsync_len = {6, 6, 6},
};

static const struct display_timing anx7625_720p = {
	.pixelclock = {74250000, 74250000, 74250000},
	.hactive = {1280, 1280, 1280},
	.hfront_porch = {110, 110, 110},
	.hback_porch = {220, 220, 220},
	.hsync_len = {40, 40, 40},
	.vactive = {720, 720, 720},
	.vfront_porch = {5, 5, 5},
	.vback_porch = {20, 20, 20},
	.vsync_len = {5, 5, 5},
};

static const struct display_timing anx7625_1080p30 = {
	.pixelclock = {74000000, 74000000, 74000000},
	.hactive = {1920, 1920, 1920},
	.hfront_porch = {88, 88, 88},
	.hback_porch = {148, 148, 148},
	.hsync_len = {44, 44, 44},
	.vactive = {1080, 1080, 1080},
	.vfront_porch = {4, 4, 4},
	.vback_porch = {36, 36, 36},
	.vsync_len = {5, 5, 5},
};

static struct mipi_video_format mipi_video_timing_table[] = {
	{/* DPI */
		0, 3, 0xC00000, 0x100000, 0x0B,
		0x3B, NULL, 1, &anx7625_480p
	},
	{/* DPI */
		1, 3, 0xB00000, 0x080000, 0x07,
		0x3A, NULL, 1, &anx7625_720p
	},
	{/* DPI */
		2, 3, 0x940000, 0x06C000, 0x07,
		0x3B, NULL, 1, &anx7625_1080p30
	},
	{/* DSI */
		6, 3, 0xC00000, 0x100000, 0x0B,
		0x3B, NULL, 0, &anx7625_480p
	},
	{/* DSI */
		7, 3, 0xB00000, 0x080000, 0x07,
		0x3A, NULL, 0, &anx7625_720p
	},
	{/* DSI */
		8, 3, 0xB00000, 0x080000, 0x07,
		0x3B, NULL, 0, &anx7625_1080p30
	},
};

static struct AudioFormat audio_format_table[] = {
	{0,		AUDIO_I2S,      I2S_CH_2,	I2S_LAYOUT_0,
		AUDIO_FS_48K,	 AUDIO_W_LEN_24_24MAX},
	{1,		AUDIO_I2S,     I2S_CH_2,	I2S_LAYOUT_0,
		AUDIO_FS_441K,	 AUDIO_W_LEN_24_24MAX},
	{2,		AUDIO_I2S,     I2S_CH_2,	I2S_LAYOUT_0,
		AUDIO_FS_32K,	 AUDIO_W_LEN_24_24MAX},
	{3,		AUDIO_I2S,     I2S_CH_2,	I2S_LAYOUT_0,
		AUDIO_FS_882K,	 AUDIO_W_LEN_24_24MAX},
	{4,		AUDIO_I2S,	I2S_CH_2,	I2S_LAYOUT_0,
		AUDIO_FS_96K,  AUDIO_W_LEN_24_24MAX},
	{5,		AUDIO_I2S,	I2S_CH_2,	I2S_LAYOUT_0,
		AUDIO_FS_1764K,  AUDIO_W_LEN_24_24MAX},
	{6,		AUDIO_I2S,	I2S_CH_2,	I2S_LAYOUT_0,
		AUDIO_FS_192K,  AUDIO_W_LEN_24_24MAX},
	{7,		AUDIO_TDM,	TDM_CH_8,	I2S_LAYOUT_0,
		AUDIO_FS_48K,	 AUDIO_W_LEN_24_24MAX},
	{8,		AUDIO_TDM,	TDM_CH_8,	I2S_LAYOUT_0,
		AUDIO_FS_441K,  AUDIO_W_LEN_24_24MAX},
	{9,		AUDIO_TDM,	TDM_CH_8,	I2S_LAYOUT_0,
		AUDIO_FS_32K,	 AUDIO_W_LEN_24_24MAX},
	{10,		AUDIO_TDM,	TDM_CH_8,	I2S_LAYOUT_0,
		AUDIO_FS_882K,  AUDIO_W_LEN_24_24MAX},
	{11,		AUDIO_TDM,	TDM_CH_8,	I2S_LAYOUT_0,
		AUDIO_FS_96K,	AUDIO_W_LEN_24_24MAX},
	{12,		AUDIO_TDM,	TDM_CH_8,	I2S_LAYOUT_0,
		AUDIO_FS_1764K,  AUDIO_W_LEN_24_24MAX},
	{13,		AUDIO_TDM,	TDM_CH_8,	I2S_LAYOUT_0,
		AUDIO_FS_192K,  AUDIO_W_LEN_24_24MAX},
};

/* misc macros which are MIPI-DSI source (signal generator) dependent */
#define mipi_pixel_frequency(id)   \
	mipi_video_timing_table[id].dt->pixelclock.min
#define mipi_lane_count(id)   \
	mipi_video_timing_table[id].mipi_lane_count
#define mipi_m_value(id)   \
	mipi_video_timing_table[id].m
#define mipi_n_value(id)   \
	mipi_video_timing_table[id].n
#define mipi_post_divider(id)   \
	mipi_video_timing_table[id].post_divider
#define mipi_diff_ratio(id)   \
	mipi_video_timing_table[id].diff_ratio

#define mipi_original_htotal(id)   \
	(mipi_video_timing_table[id].dt->hactive.min + \
		mipi_video_timing_table[id].dt->hfront_porch.min + \
		mipi_video_timing_table[id].dt->hback_porch.min + \
		mipi_video_timing_table[id].dt->hsync_len.min)
#define mipi_original_hactive(id)   \
	mipi_video_timing_table[id].dt->hactive.min
#define mipi_original_vtotal(id)   \
	(mipi_video_timing_table[id].dt->vactive.min + \
		mipi_video_timing_table[id].dt->vfront_porch.min + \
		mipi_video_timing_table[id].dt->vback_porch.min + \
		mipi_video_timing_table[id].dt->vsync_len.min)
#define mipi_original_vactive(id)   \
	mipi_video_timing_table[id].dt->vactive.min
#define mipi_original_hfp(id)   \
	mipi_video_timing_table[id].dt->hfront_porch.min
#define mipi_original_hsw(id)  \
	mipi_video_timing_table[id].dt->hsync_len.min
#define mipi_original_hbp(id)   \
	mipi_video_timing_table[id].dt->hback_porch.min
#define mipi_original_vfp(id)   \
	mipi_video_timing_table[id].dt->vfront_porch.min
#define mipi_original_vsw(id)   \
	mipi_video_timing_table[id].dt->vsync_len.min
#define mipi_original_vbp(id)   \
	mipi_video_timing_table[id].dt->vback_porch.min

static const u8 anx7625_i2c_map[] = {
	[TX_P0]   = TX_P0_ADDR,
	[TX_P1]   = TX_P1_ADDR,
	[TX_P2]   = TX_P2_ADDR,
	[RX_P0]   = RX_P0_ADDR,
	[RX_P1]   = RX_P1_ADDR,
	[RX_P2]   = RX_P2_ADDR,
	[TCPC_INTERFACE] = TCPC_INTERFACE_ADDR,
};

/*
 * there is a sync issue while access I2C register between AP(CPU) and
 * internal firmware(OCM), to avoid the race condition, AP should access
 * the reserved slave address before slave address occurs changes.
 */
static void i2c_access_workaround(struct anx7625_data *ctx, u8 slave_id)
{
	u8 offset;
	struct device *dev = &ctx->i2c_dummy[slave_id]->dev;
	u8 last_slave_id = ctx->last_slave_id;
	s8 ret;

	if (slave_id != last_slave_id) {
		ctx->last_slave_id = slave_id;

		switch (slave_id) {
		case  RX_P2:
		case  TX_P2:
		default:
			offset = RSVD_00_ADDR;
			break;
		case  I2C_ADDR_58_TCPC:
			offset = RSVD_00_ADDR;
			break;
		case  TX_P0:
			offset = RSVD_D1_ADDR;
			break;
		case  TX_P1:
			offset = RSVD_60_ADDR;
			break;
		case  RX_P0:
			offset = RSVD_39_ADDR;
			break;
		case  RX_P1:
			offset = RSVD_7F_ADDR;
			break;
		}

		ret = i2c_smbus_write_byte_data(ctx->i2c_dummy[slave_id],
				offset, 0x00);
		if (ret < 0)
			DRM_DEV_ERROR(dev,
				"failed to write i2c id=%x\n:%x",
				slave_id, offset);
	}

}

static inline s8 anx7625_reg_read(struct anx7625_data *ctx,
		u8 slave_id, u8 reg_addr)
{
	s8 ret;
	struct device *dev = &ctx->client->dev;

	i2c_access_workaround(ctx, slave_id);
	ret = i2c_smbus_read_byte_data(ctx->i2c_dummy[slave_id], reg_addr);
	if (ret < 0)
		DRM_DEV_ERROR(dev, "failed to read i2c id=%x:%x\n",
			slave_id, reg_addr);

	return ret;
}

static inline s8 anx7625_reg_block_read(struct anx7625_data *ctx,
		u8 slave_id, u8 reg_addr, u8 len, u8 *buf)
{
	s8 ret;
	struct device *dev = &ctx->client->dev;

	i2c_access_workaround(ctx, slave_id);

	ret = i2c_smbus_read_i2c_block_data(ctx->i2c_dummy[slave_id],
			reg_addr, len, buf);
	if (ret < 0)
		DRM_DEV_ERROR(dev, "read i2c block failed id=%x:%x\n",
			slave_id, reg_addr);
	return ret;
}

static inline s8 anx7625_reg_write(struct anx7625_data *ctx,
		u8 slave_id, u8 reg_addr, u8 reg_val)
{
	s8 ret;
	struct device *dev = &ctx->client->dev;

	i2c_access_workaround(ctx, slave_id);

	ret = i2c_smbus_write_byte_data(ctx->i2c_dummy[slave_id],
			reg_addr, reg_val);

	if (ret < 0)
		DRM_DEV_ERROR(dev, "failed to write i2c id=%x\n:%x",
				slave_id, reg_addr);

	return ret;
}

static inline s8 anx7625_reg_block_write(struct anx7625_data *ctx,
		u8 slave_id, u8 reg_addr, u8 len, const u8 *buf)
{
	s8 ret;
	struct device *dev = &ctx->client->dev;

	i2c_access_workaround(ctx, slave_id);

	ret = i2c_smbus_write_i2c_block_data(ctx->i2c_dummy[slave_id],
			reg_addr, len, buf);

	if (ret < 0)
		DRM_DEV_ERROR(dev, "write i2c block failed id=%x\n:%x",
			slave_id, reg_addr);

	return ret;
}

static inline void anx7625_write_or(struct anx7625_data *ctx,
		u8 address, u8 offset, u8 mask)
{
	anx7625_reg_write(ctx, address, offset,
		((u8)anx7625_reg_read(ctx, address, offset)
		| (mask)));
}

static inline void anx7625_write_and(struct anx7625_data *ctx,
		u8 address, u8 offset, u8 mask)
{
	anx7625_reg_write(ctx, address, offset,
		((u8)anx7625_reg_read(ctx, address, offset)
		&(mask)));
}

static inline void anx7625_write_and_or(struct anx7625_data *ctx,
		u8 address, u8 offset, u8 and_mask, u8 or_mask)
{
	anx7625_reg_write(ctx, address, offset,
		(((u8)anx7625_reg_read(ctx, address, offset))
		&and_mask) | (or_mask));
}

static inline void anx7625_write_or_and(struct anx7625_data *ctx,
		u8 address, u8 offset, u8 or_mask, u8 and_mask)
{
	anx7625_reg_write(ctx, address, offset,
		(((u8)anx7625_reg_read(ctx, address, offset))
		| or_mask) & (and_mask));
}

static void anx7625_config_bit_matrix(struct anx7625_data *ctx)
{
	int i;

	anx7625_reg_write(ctx, TX_P2, AUDIO_CONTROL_REGISTER, 0x80);
	for (i = 0; i < 13; i++)
		anx7625_reg_write(ctx, TX_P2, VIDEO_BIT_MATRIX_12 + i,
				0x18 + i);
}

static u8 wait_aux_op_finish(struct anx7625_data *ctx)
{
	u8 cnt, c, err_flag;
	struct device *dev = &ctx->client->dev;

	err_flag = 0;
	cnt = 150;

	while (anx7625_reg_read(ctx, RX_P0, AP_AUX_CTRL_STATUS) &
			AP_AUX_CTRL_OP_EN) {
		usleep_range(2000, 2100);
		if (cnt-- == 0) {
			DRM_DEV_ERROR(dev, "aux operate failed!\n");
			err_flag = 1;
			break;
		}
	}

	c = anx7625_reg_read(ctx, RX_P0, AP_AUX_CTRL_STATUS);
	if (c & 0x0F) {
		DRM_DEV_DEBUG_DRIVER(dev, "aux operation status %02x\n", c);
		err_flag = 1;
	}

	return err_flag;
}

static inline void write_dpcd_addr(struct anx7625_data *ctx,
		u8 addrh, u8 addrm, u8 addrl)
{
	u8 temp;

	if (anx7625_reg_read(ctx, RX_P0, AP_AUX_ADDR_7_0) != (u8)addrl)
		anx7625_reg_write(ctx, RX_P0, AP_AUX_ADDR_7_0,
				(u8)addrl);
	if (anx7625_reg_read(ctx, RX_P0, AP_AUX_ADDR_15_8) != (u8)addrm)
		anx7625_reg_write(ctx, RX_P0, AP_AUX_ADDR_15_8,
				(u8)addrm);
	temp = anx7625_reg_read(ctx, RX_P0, AP_AUX_ADDR_19_16);
	if ((u8)(temp & 0x0F)  != ((u8)addrh & 0x0F))
		anx7625_reg_write(ctx, RX_P0, AP_AUX_ADDR_19_16,
			(temp  & 0xF0) | ((u8)addrh));
}

static u8 sp_tx_aux_dpcdread_bytes(struct anx7625_data *ctx,
		u8 addrh, u8 addrm,
		u8 addrl, u8 cCount,
		u8 *pBuf)
{
	u8 c;
	u8 bOK;
	struct device *dev = &ctx->client->dev;

	/* command and length */
	c = ((cCount - 1) << 4) | 0x09;
	anx7625_reg_write(ctx, RX_P0, AP_AUX_COMMAND, c);
	/* address */
	write_dpcd_addr(ctx, addrh, addrm, addrl);
	/* aux en */
	anx7625_write_or(ctx, RX_P0, AP_AUX_CTRL_STATUS, AP_AUX_CTRL_OP_EN);

	usleep_range(2000, 2100);

	bOK = wait_aux_op_finish(ctx);
	if (bOK == AUX_ERR) {
		DRM_DEV_ERROR(dev, "aux read failed\n");
		return AUX_ERR;
	}

	c = min(cCount, (u8)MAX_BUF_CNT);
	anx7625_reg_block_read(ctx, RX_P0, AP_AUX_BUFF_START,
			MAX_BUF_CNT, pBuf);

	return AUX_OK;
}

static void anx7625_video_mute_control(struct anx7625_data *ctx,
		u8 status)
{
	if (status) { /* mute on */
		/* set mute flag */
		anx7625_write_or(ctx, RX_P0, AP_AV_STATUS, AP_MIPI_MUTE);
		/* clear mipi RX en */
		anx7625_write_and(ctx, RX_P0, AP_AV_STATUS, ~AP_MIPI_RX_EN);
	} else { /* mute off */
		/* clear mute flag */
		anx7625_write_and(ctx, RX_P0, AP_AV_STATUS, ~AP_MIPI_MUTE);
		/* set MIPI RX  EN */
		anx7625_write_or(ctx, RX_P0, AP_AV_STATUS, AP_MIPI_RX_EN);
	}
}

static void anx7625_config_audio_input(struct anx7625_data *ctx,
		u8 table_id)
{
	/* channel num */
	anx7625_reg_write(ctx, TX_P2, AUDIO_CHANNEL_STATUS_6,
		audio_format_table[table_id].bAudioChNum << 5);
	/* layout */
	if (audio_format_table[table_id].bAudioChNum > I2S_CH_2)
		anx7625_write_or(ctx, TX_P2, AUDIO_CHANNEL_STATUS_6, 0x01);
	/* FS */
	anx7625_write_and_or(ctx, TX_P2, AUDIO_CHANNEL_STATUS_4, 0xf0,
		audio_format_table[table_id].bAudio_Fs);
	/* word length */
	anx7625_write_and_or(ctx, TX_P2, AUDIO_CHANNEL_STATUS_5, 0xf0,
		audio_format_table[table_id].bAudio_word_len);
	/* I2S/TDM */
	if (audio_format_table[table_id].bAudioType == AUDIO_I2S) {
		anx7625_write_or(ctx, TX_P2, AUDIO_CHANNEL_STATUS_6,
				I2S_SLAVE_MODE);
		anx7625_write_and(ctx, TX_P2, AUDIO_CONTROL_REGISTER,
				~TDM_TIMING_MODE);
	} else {
		anx7625_write_or(ctx, TX_P2, AUDIO_CHANNEL_STATUS_6,
				TDM_SLAVE_MODE);
	}
	/* audio change flag */
	anx7625_write_or(ctx, RX_P0, AP_AV_STATUS, AP_AUDIO_CHG);

}

static void anx7625_custom_register_config(struct anx7625_data *ctx,
		u8 table_id)
{
	if (mipi_video_timing_table[table_id].config_bit_matric)
		anx7625_config_bit_matrix(ctx);
}

static void anx7625_dsi_video_timing_config(struct anx7625_data *ctx,
		u8 table_id)
{
	/* configure pixel clock */
	anx7625_reg_write(ctx, RX_P0, PIXEL_CLOCK_L,
		(mipi_pixel_frequency(table_id) / 1000000) & 0xFF);
	anx7625_reg_write(ctx, RX_P0, PIXEL_CLOCK_H,
		(mipi_pixel_frequency(table_id) / 1000000) >> 8);
	/* lane count */
	anx7625_write_and(ctx, RX_P1, MIPI_LANE_CTRL_0, 0xfc);
	anx7625_write_or(ctx, RX_P1, MIPI_LANE_CTRL_0,
		mipi_lane_count(table_id));
	/* Htotal */
	anx7625_reg_write(ctx, RX_P2, HORIZONTAL_TOTAL_PIXELS_L,
		mipi_original_htotal(table_id) & 0xFF);
	anx7625_reg_write(ctx, RX_P2, HORIZONTAL_TOTAL_PIXELS_H,
		mipi_original_htotal(table_id) >> 8);
	/* Hactive */
	anx7625_reg_write(ctx, RX_P2, HORIZONTAL_ACTIVE_PIXELS_L,
		mipi_original_hactive(table_id) & 0xFF);
	anx7625_reg_write(ctx, RX_P2, HORIZONTAL_ACTIVE_PIXELS_H,
		mipi_original_hactive(table_id) >> 8);
	/* HFP */
	anx7625_reg_write(ctx, RX_P2, HORIZONTAL_FRONT_PORCH_L,
		mipi_original_hfp(table_id) & 0xFF);
	anx7625_reg_write(ctx, RX_P2, HORIZONTAL_FRONT_PORCH_H,
		mipi_original_hfp(table_id) >> 8);
	/* HWS */
	anx7625_reg_write(ctx, RX_P2, HORIZONTAL_SYNC_WIDTH_L,
		mipi_original_hsw(table_id) & 0xFF);
	anx7625_reg_write(ctx, RX_P2, HORIZONTAL_SYNC_WIDTH_H,
		mipi_original_hsw(table_id) >> 8);
	/* HBP */
	anx7625_reg_write(ctx, RX_P2, HORIZONTAL_BACK_PORCH_L,
		mipi_original_hbp(table_id) & 0xFF);
	anx7625_reg_write(ctx, RX_P2, HORIZONTAL_BACK_PORCH_H,
		mipi_original_hbp(table_id) >> 8);
	/* Vactive */
	anx7625_reg_write(ctx, RX_P2, ACTIVE_LINES_L,
		mipi_original_vactive(table_id) & 0xFF);
	anx7625_reg_write(ctx, RX_P2, ACTIVE_LINES_H,
		mipi_original_vactive(table_id)  >> 8);
	/* VFP */
	anx7625_reg_write(ctx, RX_P2, VERTICAL_FRONT_PORCH,
		mipi_original_vfp(table_id));
	/* VWS */
	anx7625_reg_write(ctx, RX_P2, VERTICAL_SYNC_WIDTH,
		mipi_original_vsw(table_id));
	/* VBP */
	anx7625_reg_write(ctx, RX_P2, VERTICAL_BACK_PORCH,
		mipi_original_vbp(table_id));
	/* M value */
	anx7625_reg_write(ctx, RX_P1, MIPI_PLL_M_NUM_23_16,
		(mipi_m_value(table_id) >> 16) & 0xff);
	anx7625_reg_write(ctx, RX_P1, MIPI_PLL_M_NUM_15_8,
		(mipi_m_value(table_id) >> 8) & 0xff);
	anx7625_reg_write(ctx, RX_P1, MIPI_PLL_M_NUM_7_0,
		mipi_m_value(table_id) & 0xff);
	/* N value */
	anx7625_reg_write(ctx, RX_P1, MIPI_PLL_N_NUM_23_16,
		(mipi_n_value(table_id) >> 16) & 0xff);
	anx7625_reg_write(ctx, RX_P1, MIPI_PLL_N_NUM_15_8,
		(mipi_n_value(table_id) >> 8) & 0xff);
	anx7625_reg_write(ctx, RX_P1, MIPI_PLL_N_NUM_7_0,
		mipi_n_value(table_id) & 0xff);
	/* diff */
	anx7625_reg_write(ctx, RX_P1, MIPI_DIGITAL_ADJ_1,
		mipi_diff_ratio(table_id));
}

static void anx7625_odfc_config(struct anx7625_data *ctx,
		u8 table_id)
{

	/* config input reference clock frequency 27MHz/19.2MHz */
	anx7625_write_and(ctx, RX_P1, MIPI_DIGITAL_PLL_16,
		~(REF_CLK_27000kHz << MIPI_FREF_D_IND));
	anx7625_write_or(ctx, RX_P1, MIPI_DIGITAL_PLL_16,
		(((XTAL_FRQ >= 26000000UL) && (XTAL_FRQ <= 27000000UL)) ?
		(REF_CLK_27000kHz << MIPI_FREF_D_IND)
		: (REF_CLK_19200kHz << MIPI_FREF_D_IND)));
	/* post divider */
	anx7625_write_and(ctx, RX_P1, MIPI_DIGITAL_PLL_8, 0x0f);
	anx7625_write_or(ctx, RX_P1, MIPI_DIGITAL_PLL_8,
		mipi_post_divider(table_id) << 4);

	/* add patch for MIS2-125 (5pcs ANX7625 fail ATE MBIST test) */
	anx7625_write_and(ctx, RX_P1, MIPI_DIGITAL_PLL_7,
	~MIPI_PLL_VCO_TUNE_REG_VAL);

	/* reset ODFC PLL */
	anx7625_write_and(ctx, RX_P1, MIPI_DIGITAL_PLL_7,
		~MIPI_PLL_RESET_N);
	anx7625_write_or(ctx, RX_P1, MIPI_DIGITAL_PLL_7,
		MIPI_PLL_RESET_N);
}

static void  anx7625_swap_dsi_lane3(struct anx7625_data *ctx)
{
	u8  RegValue;

	/* swap MIPI-DSI data lane 3 P and N */
	RegValue = anx7625_reg_read(ctx, RX_P1, MIPI_SWAP);
	RegValue |= (1 << MIPI_SWAP_CH3);
	anx7625_reg_write(ctx, RX_P1, MIPI_SWAP, RegValue);
}

static void anx7625_api_dsi_config(struct anx7625_data *ctx,
		u8 table_id)

{
	u8  RegValue;

	/* swap MIPI-DSI data lane 3 P and N */
	anx7625_swap_dsi_lane3(ctx);

	/* DSI clock settings */
	RegValue = (0 << MIPI_HS_PWD_CLK) |
		(0 << MIPI_HS_RT_CLK)  |
		(0 << MIPI_PD_CLK)     |
		(1 << MIPI_CLK_RT_MANUAL_PD_EN) |
		(1 << MIPI_CLK_HS_MANUAL_PD_EN) |
		(0 << MIPI_CLK_DET_DET_BYPASS)  |
		(0 << MIPI_CLK_MISS_CTRL)       |
		(0 << MIPI_PD_LPTX_CH_MANUAL_PD_EN);
	anx7625_reg_write(ctx, RX_P1, MIPI_PHY_CONTROL_3, RegValue);

	/*
	 * Decreased HS prepare timing delay from 160ns to 80ns work with
	 *     a) Dragon board 810 series (Qualcomm AP)
	 *     b) Moving Pixel DSI source (PG3A pattern generator +
	 *	P332 D-PHY Probe) default D-PHY timing
	 */
	anx7625_reg_write(ctx, RX_P1, MIPI_TIME_HS_PRPR, 0x10);  /* 5ns/step */

	anx7625_write_or(ctx, RX_P1, MIPI_DIGITAL_PLL_18,
		SELECT_DSI<<MIPI_DPI_SELECT); /* enable DSI mode*/

	anx7625_dsi_video_timing_config(ctx, table_id);

	anx7625_odfc_config(ctx, table_id);

	/* toggle m, n ready */
	anx7625_write_and(ctx, RX_P1, MIPI_DIGITAL_PLL_6,
		~(MIPI_M_NUM_READY | MIPI_N_NUM_READY));
	usleep_range(1000, 1100);
	anx7625_write_or(ctx, RX_P1, MIPI_DIGITAL_PLL_6,
		MIPI_M_NUM_READY | MIPI_N_NUM_READY);

	/* configure integer stable register */
	anx7625_reg_write(ctx, RX_P1, MIPI_VIDEO_STABLE_CNT, 0x02);
	/* power on MIPI RX */
	anx7625_reg_write(ctx, RX_P1, MIPI_LANE_CTRL_10, 0x00);
	anx7625_reg_write(ctx, RX_P1, MIPI_LANE_CTRL_10, 0x80);
	usleep_range(10000, 11000);
}

static void anx7625_dsi_config(struct anx7625_data *ctx,
		u8 table_id)
{
	struct device *dev = &ctx->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "Input Index = %02X\n", table_id);

	anx7625_custom_register_config(ctx, table_id);
	/* DSC disable */
	anx7625_write_and(ctx, RX_P0, R_DSC_CTRL_0, ~DSC_EN);
	anx7625_api_dsi_config(ctx, table_id);

	/* set MIPI RX  EN */
	anx7625_write_or(ctx, RX_P0, AP_AV_STATUS, AP_MIPI_RX_EN);
	/* clear mute flag */
	anx7625_write_and(ctx, RX_P0, AP_AV_STATUS, ~AP_MIPI_MUTE);
}

static void anx7625_api_dpi_config(struct anx7625_data *ctx,
		u8 table_id)
{
	/* configure pixel clock */
	anx7625_reg_write(ctx, RX_P0, PIXEL_CLOCK_L,
		(mipi_pixel_frequency(table_id) / 1000000) & 0xFF);
	anx7625_reg_write(ctx, RX_P0, PIXEL_CLOCK_H,
		(mipi_pixel_frequency(table_id) / 1000000) >> 8);
	/* set DPI mode */
	/* set to DPI PLL module sel */
	anx7625_reg_write(ctx, RX_P1, MIPI_DIGITAL_PLL_9, 0x20);
	/* power down MIPI */
	anx7625_reg_write(ctx, RX_P1, MIPI_LANE_CTRL_10, 0x08);
	/* enable DPI mode */
	anx7625_reg_write(ctx, RX_P1, MIPI_DIGITAL_PLL_18, 0x1C);
	/* set first edge */
	anx7625_reg_write(ctx, TX_P2, VIDEO_CONTROL_0, 0x05);
}

static void anx7625_dpi_config(struct anx7625_data *ctx,
		u8 table_id)
{
	struct device *dev = &ctx->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "Input Index = %02X\n", table_id);

	/* DSC disable */
	anx7625_write_and(ctx, RX_P0, R_DSC_CTRL_0, ~DSC_EN);
	anx7625_custom_register_config(ctx, table_id);
	anx7625_api_dpi_config(ctx, table_id);

	/* set MIPI RX  EN */
	anx7625_write_or(ctx, RX_P0, AP_AV_STATUS, AP_MIPI_RX_EN);
	/* clear mute flag */
	anx7625_write_and(ctx, RX_P0, AP_AV_STATUS, ~AP_MIPI_MUTE);
}

const u8 ANX_OUI[3] = { 0x00, 0x22, 0xB9 };
static u8 is_anx_dongle(struct anx7625_data *ctx)
{
	u8 buf[3];

	/* 0x0500~0x0502: BRANCH_IEEE_OUI */
	sp_tx_aux_dpcdread_bytes(ctx, 0x00, 0x05, 0x00, sizeof(buf), buf);
	if (memcmp(buf, ANX_OUI, sizeof(buf)) == 0)
		return 1;

	return 0;
}

static void sp_tx_get_rx_bw(struct anx7625_data *ctx, u8 *bw)
{
	u8 data_buf[4];
	/*
	 * When ANX dongle connected, if CHIP_ID = 0x7750, bandwidth is 6.75G,
	 * because ANX7750 DPCD 0x052x was not available.
	 */
	if (is_anx_dongle(ctx)) {
		sp_tx_aux_dpcdread_bytes(ctx, 0x00, 0x05, 0x03, 0x04, data_buf);
		if ((data_buf[0] == 0x37) && (data_buf[1] == 0x37)
			&& (data_buf[2] == 0x35) && (data_buf[3] == 0x30)) {
			/* 0x19 : 6.75G */
			*bw = 0x19;
		} else {
			sp_tx_aux_dpcdread_bytes(ctx, 0x00, 0x05, 0x21, 1, bw);
			/*
			 * some ANX dongle read out value 0,
			 * retry standard register.
			 */
			if (((*bw) == 0) || ((*bw) == 0xff))
				sp_tx_aux_dpcdread_bytes(ctx, 0x00, 0x00,
					DPCD_MAX_LINK_RATE,
					1, bw);
		}
	} else
		sp_tx_aux_dpcdread_bytes(ctx, 0x00, 0x00,
			DPCD_MAX_LINK_RATE, 1, bw);
}

static void anx7625_dp_start(struct anx7625_data *ctx)
{
	anx7625_config_audio_input(ctx, AUDIO_I2S_2CH_48K);

	if (ctx->pdata.dsi_supported) {
		if (ctx->vtotal < 720 && ctx->htotal < 1280)
			anx7625_dsi_config(ctx, RESOLUTION_480P_DSI);
		else if (ctx->vtotal < 1080 && ctx->htotal < 1920)
			anx7625_dsi_config(ctx, RESOLUTION_720P_DSI);
		else
			anx7625_dsi_config(ctx, RESOLUTION_1080P30_DSI);
	} else {
		if (ctx->vtotal < 720 && ctx->htotal < 1280)
			anx7625_dpi_config(ctx, RESOLUTION_480P);
		else if (ctx->vtotal < 1080 && ctx->htotal < 1920)
			anx7625_dpi_config(ctx, RESOLUTION_720P);
		else
			anx7625_dpi_config(ctx, RESOLUTION_1080P30);
	}
}

static void anx7625_dp_stop(struct anx7625_data *ctx)
{
	struct device *dev = &ctx->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "stop dp output\n");

	/*
	 * video disable: 0x72:08 bit 7 = 0;
	 * audio disable: 0x70:87 bit 0  = 0;
	 */
	anx7625_write_and(ctx, TX_P0, 0x87, 0xfe);
	anx7625_write_and(ctx, TX_P2, 0x08, 0x7f);

	anx7625_video_mute_control(ctx, 1);
}

static void sp_tx_rst_aux(struct anx7625_data *ctx)
{
	anx7625_write_or(ctx, TX_P2, RST_CTRL2, AUX_RST);
	anx7625_write_and(ctx, TX_P2, RST_CTRL2, ~AUX_RST);
}

static u8 sp_tx_aux_wr(struct anx7625_data *ctx, u8 offset)
{
	u8 c;

	anx7625_reg_write(ctx, RX_P0, AP_AUX_BUFF_START, offset);
	anx7625_reg_write(ctx, RX_P0, AP_AUX_COMMAND, 0x04);
	anx7625_write_or(ctx, RX_P0, AP_AUX_CTRL_STATUS, AP_AUX_CTRL_OP_EN);
	c = wait_aux_op_finish(ctx);

	return c;
}

static u8 sp_tx_aux_rd(struct anx7625_data *ctx, u8 len_cmd)
{
	u8 c = 0;

	anx7625_reg_write(ctx, RX_P0, AP_AUX_COMMAND, len_cmd);
	anx7625_write_or(ctx, RX_P0, AP_AUX_CTRL_STATUS, AP_AUX_CTRL_OP_EN);
	c = wait_aux_op_finish(ctx);

	return c;
}

static u8 sp_tx_get_edid_block(struct anx7625_data *ctx)
{
	u8 c = 0;
	struct device *dev = &ctx->client->dev;

	sp_tx_aux_wr(ctx, 0x7e);
	sp_tx_aux_rd(ctx, 0x01);
	c = anx7625_reg_read(ctx, RX_P0, AP_AUX_BUFF_START);
	DRM_DEV_DEBUG_DRIVER(dev, " EDID Block = %d\n", (int)(c + 1));

	if (c > 3)
		c = 3;

	return c;
}

static u8 edid_read(struct anx7625_data *ctx,
		u8 offset, u8 *pblock_buf)
{
	u8 c, cnt = 0;
	struct device *dev = &ctx->client->dev;

	c = 0;
	for (cnt = 0; cnt < 3; cnt++) {
		sp_tx_aux_wr(ctx, offset);
		/* set I2C read com 0x01 mot = 0 and read 16 bytes */
		c = sp_tx_aux_rd(ctx, 0xf1);

		if (c == 1) {
			sp_tx_rst_aux(ctx);
			DRM_DEV_DEBUG_DRIVER(dev, "edid read failed, reset!\n");
			cnt++;
		} else {
			anx7625_reg_block_read(ctx, RX_P0, AP_AUX_BUFF_START,
				MAX_BUF_CNT, pblock_buf);
			return 0;
		}
	}

	return 1;

}

static u8 segments_edid_read(struct anx7625_data *ctx,
		u8 segment, u8 *buf, u8 offset)
{
	u8 c, cnt = 0;
	struct device *dev = &ctx->client->dev;

	/* write address only */
	anx7625_reg_write(ctx, RX_P0, AP_AUX_ADDR_7_0, 0x30);
	anx7625_reg_write(ctx, RX_P0, AP_AUX_COMMAND, 0x04);
	anx7625_reg_write(ctx, RX_P0, AP_AUX_CTRL_STATUS,
		AP_AUX_CTRL_ADDRONLY | AP_AUX_CTRL_OP_EN);

	c = wait_aux_op_finish(ctx);
	/* write segment address */
	sp_tx_aux_wr(ctx, segment);
	/* data read */
	anx7625_reg_write(ctx, RX_P0, AP_AUX_ADDR_7_0, 0x50);

	for (cnt = 0; cnt < 3; cnt++) {
		sp_tx_aux_wr(ctx, offset);
		/* set I2C read com 0x01 mot = 0 and read 16 bytes */
		c = sp_tx_aux_rd(ctx, 0xf1);

		if (c == 1) {
			sp_tx_rst_aux(ctx);
			DRM_DEV_ERROR(dev, "segment read failed, reset!\n");
			cnt++;
		} else {
			anx7625_reg_block_read(ctx, RX_P0,
					AP_AUX_BUFF_START, MAX_BUF_CNT, buf);
			return 0;
		}
	}

	return 1;
}

static u8 sp_tx_edid_read(struct anx7625_data *ctx,
		u8 *pedid_blocks_buf)
{
	u8 offset, edid_pos;
	u8 count, blocks_num;
	u8 pblock_buf[MAX_BUF_CNT];
	u8 i, j;
	u8 g_edid_break = 0;
	struct device *dev = &ctx->client->dev;

	/* address initial */
	anx7625_reg_write(ctx, RX_P0, AP_AUX_ADDR_7_0, 0x50);
	anx7625_reg_write(ctx, RX_P0, AP_AUX_ADDR_15_8, 0);
	anx7625_write_and(ctx, RX_P0, AP_AUX_ADDR_19_16, 0xf0);

	blocks_num = sp_tx_get_edid_block(ctx);

	count = 0;

	do {
		switch (count) {
		case 0:
		case 1:
			for (i = 0; i < 8; i++) {
				offset = (i + count * 8) * MAX_BUF_CNT;
				g_edid_break = edid_read(ctx, offset,
						pblock_buf);

				if (g_edid_break == 1)
					break;

				memcpy(&pedid_blocks_buf[offset],
						pblock_buf, MAX_BUF_CNT);
			}

			break;
		case 2:
			offset = 0x00;

			for (j = 0; j < 8; j++) {
				edid_pos = (j + count * 8) * MAX_BUF_CNT;
				if (g_edid_break == 1)
					break;

				segments_edid_read(ctx, count / 2,
						pblock_buf, offset);
				memcpy(&pedid_blocks_buf[edid_pos],
						pblock_buf, MAX_BUF_CNT);
				offset = offset + 0x10;
			}

			break;
		case 3:
			offset = 0x80;

			for (j = 0; j < 8; j++) {
				edid_pos = (j + count * 8) * MAX_BUF_CNT;
				if (g_edid_break == 1)
					break;

				segments_edid_read(ctx, count / 2,
						pblock_buf, offset);
				memcpy(&pedid_blocks_buf[edid_pos],
						pblock_buf, MAX_BUF_CNT);
				offset = offset + 0x10;
			}

			break;
		default:
			break;
		}

		count++;

	} while (blocks_num >= count);

	/* check edid data */
	if (drm_edid_is_valid((struct edid *)pedid_blocks_buf) == false)
		DRM_DEV_ERROR(dev, "WARNING! edid check failed!\n");

	/* reset aux channel */
	sp_tx_rst_aux(ctx);

	return blocks_num;
}

static void anx7625_power_on(struct anx7625_data *ctx)
{
	struct device *dev = &ctx->client->dev;

	/* power on pin enable */
	gpio_set_value(ctx->pdata.gpio_p_on, 1);
	usleep_range(10000, 11000);
	/* power reset pin enable */
	gpio_set_value(ctx->pdata.gpio_reset, 1);
	usleep_range(10000, 11000);

	DRM_DEV_DEBUG_DRIVER(dev, "Anx7625 power on !\n");
}

static void anx7625_power_standby(struct anx7625_data *ctx)
{
	struct device *dev = &ctx->client->dev;

	gpio_set_value(ctx->pdata.gpio_reset, 0);
	usleep_range(1000, 1100);
	gpio_set_value(ctx->pdata.gpio_p_on, 0);
	usleep_range(1000, 1100);

	DRM_DEV_DEBUG_DRIVER(dev, "anx7625 power down\n");
}

/* basic configurations of ANX7625 */
static void anx7625_config(struct anx7625_data *ctx)
{
	anx7625_reg_write(ctx, RX_P0, XTAL_FRQ_SEL, XTAL_FRQ_27M);
}

#define FLASH_LOAD_STA 0x05
#define FLASH_LOAD_STA_CHK	(1<<7)

static void anx7625_power_on_init(struct anx7625_data *ctx)
{
	int retry_count, i;
	char r = 0;
	struct device *dev = &ctx->client->dev;

	for (retry_count = 0; retry_count < 3; retry_count++) {
		anx7625_power_on(ctx);
		anx7625_config(ctx);

		for (i = 0; i < OCM_LOADING_TIME; i++) {
			/* check interface workable */
			r = anx7625_reg_read(ctx, RX_P0,
					FLASH_LOAD_STA);
			if ((r & FLASH_LOAD_STA_CHK) == FLASH_LOAD_STA_CHK) {
				DRM_DEV_DEBUG_DRIVER(dev,
					"interface initialization\n");

				/* reset main ocm */
				anx7625_reg_write(ctx, RX_P0, 0x88,  0x40);
				/* Disable PD */
				anx7625_reg_write(ctx, RX_P0,
						AP_AV_STATUS,
						AP_DISABLE_PD);
				/* release main ocm */
				anx7625_reg_write(ctx, RX_P0, 0x88,  0x00);
				DRM_DEV_DEBUG_DRIVER(dev,
						"Firmware version %02x%02x,",
					anx7625_reg_read(ctx, RX_P0,
						OCM_FW_VERSION),
					anx7625_reg_read(ctx, RX_P0,
						OCM_FW_REVERSION));
				DRM_DEV_DEBUG_DRIVER(dev, "Driver version %s\n",
						ANX7625_DRV_VERSION);

				return;
			}
			usleep_range(1000, 1100);
		}
		anx7625_power_standby(ctx);
	}
}

static int anx7625_extcon_notifier(struct notifier_block *nb,
				  unsigned long event, void *ptr)
{
	struct anx7625_data *ctx =
		container_of(nb, struct anx7625_data, event_nb);

	schedule_work(&ctx->extcon_wq);
	return NOTIFY_DONE;
}

static void anx7625_extcon_work(struct work_struct *work)
{
	struct anx7625_data *ctx =
		container_of(work, struct anx7625_data, extcon_wq);

	int state = extcon_get_state(ctx->extcon, EXTCON_DISP_DP);

	if (ctx->pdata.low_power_mode) {
		if (state > 0) {
			if (atomic_read(&ctx->power_status) == 0) {
				anx7625_power_on_init(ctx);
				atomic_set(&ctx->power_status, 1);
			}
		} else {
			if (atomic_read(&ctx->power_status) == 1) {
				anx7625_power_standby(ctx);
				atomic_set(&ctx->power_status, 0);
			}
		}
	}
}

static int anx7625_extcon_notifier_init(struct anx7625_data *ctx)
{
	int ret;
	struct device *dev = &ctx->client->dev;

	ctx->event_nb.notifier_call = anx7625_extcon_notifier;
	INIT_WORK(&ctx->extcon_wq, anx7625_extcon_work);
	ret = devm_extcon_register_notifier(&ctx->client->dev, ctx->extcon,
					    EXTCON_DISP_DP, &ctx->event_nb);
	if (ret) {
		DRM_DEV_ERROR(dev, "failed to register notifier for DP");
		return ret;
	}
	return 0;
}

static void anx7625_free_gpio(struct anx7625_data *platform)
{
	if (platform->pdata.gpio_intr_hpd)
		gpio_free(platform->pdata.gpio_intr_hpd);

	gpio_free(platform->pdata.gpio_reset);
	gpio_free(platform->pdata.gpio_p_on);
}

static int anx7625_init_gpio(struct anx7625_data *platform)
{
	int ret = 0;
	struct device *dev = &platform->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "anx7625 init gpio\n");
	/* gpio for chip power down */
	ret = gpio_request(platform->pdata.gpio_p_on,
		"anx7625_p_on_ctl");
	if (ret) {
		DRM_DEV_ERROR(dev, "failed to request gpio %d\n",
			platform->pdata.gpio_p_on);
		goto err0;
	}
	/* gpio for chip reset */
	ret = gpio_request(platform->pdata.gpio_reset,
		"anx7625_reset_n");
	if (ret) {
		DRM_DEV_ERROR(dev, "failed to request gpio %d\n",
				platform->pdata.gpio_reset);
		goto err1;
	}

	if (platform->pdata.gpio_intr_hpd) {
		/* gpio for chip interface communaction */
		ret = gpio_request(platform->pdata.gpio_intr_hpd,
			"anx7625_hpd");
		if (ret) {
			DRM_DEV_ERROR(dev, "failed to request gpio %d\n",
					platform->pdata.gpio_intr_hpd);
			goto err2;
		}
	}

	goto out;


err2:
	if (platform->pdata.gpio_intr_hpd)
		gpio_free(platform->pdata.gpio_intr_hpd);
err1:
	gpio_free(platform->pdata.gpio_reset);
err0:
	gpio_free(platform->pdata.gpio_p_on);

	return 1;
out:

	return 0;
}

static void anx7625_stop_dp_work(struct anx7625_data *ctx)
{
	ctx->hpd_status = 0;
	ctx->hpd_high_cnt = 0;

	if (ctx->slimport_edid_p != NULL)
		kfree(ctx->slimport_edid_p);
	ctx->slimport_edid_p = NULL;
}

static void anx7625_start_dp_work(struct anx7625_data *ctx)
{
	u8 edid_blocks[FOUR_BLOCK_SIZE];
	u8  blocks_num, c;
	u8 buf[MAX_BUF_CNT];
	u8 hdcp_cap;
	struct device *dev = &ctx->client->dev;

	u8 sp_tx_bw;  /* linktraining banwidth */
	u8 sp_tx_lane_count; /* link training lane count */

	if (ctx->hpd_high_cnt >= 2) {
		DRM_DEV_DEBUG_DRIVER(dev, "anx7625 filter useless HPD\n");
		return;
	}

	ctx->hpd_high_cnt++;

	if (ctx->slimport_edid_p == NULL) {
		ctx->slimport_edid_p =
			kmalloc(sizeof(struct s_edid_data), GFP_KERNEL);
		memset(ctx->slimport_edid_p, 0, sizeof(struct s_edid_data));
	}

	blocks_num = sp_tx_edid_read(ctx, edid_blocks);

	/* read EDID */
	if (ctx->slimport_edid_p != NULL) {

		struct s_edid_data *p_edid =
			(struct s_edid_data *)ctx->slimport_edid_p;

		memcpy(p_edid->EDID_block_data,
			edid_blocks, (blocks_num + 1) * 128);

		p_edid->edid_block_num = blocks_num;

		sp_tx_get_rx_bw(ctx, &sp_tx_bw);

		sp_tx_aux_dpcdread_bytes(ctx,
			0x00, 0x00, DPCD_MAX_LANE_COUNT,
			1, &sp_tx_lane_count);

		sp_tx_lane_count = sp_tx_lane_count & 0x1f;
		sp_tx_aux_dpcdread_bytes(ctx,
			0x06, 0x80, 0x28,
			1, buf);  /* read Bcap */

		if ((buf[0] & 0x01) == 1)
			hdcp_cap = HDCP14_SUPPORT;
		else
			hdcp_cap = NO_HDCP_SUPPORT;

		/* not support HDCP */
		anx7625_write_and(ctx, RX_P1, 0xee, 0x9f);

		if (hdcp_cap == HDCP14_SUPPORT)
			DRM_DEV_DEBUG_DRIVER(dev, "HDCP1.4\n");
		else if (hdcp_cap == HDCP22_SUPPORT)
			DRM_DEV_DEBUG_DRIVER(dev, "HDCP2.2\n");

		/* try auth flag */
		anx7625_write_or(ctx, RX_P1, 0xec, 0x10);
		/* interrupt for DRM */
		anx7625_write_or(ctx, RX_P1, 0xff, 0x01);
		DRM_DEV_DEBUG_DRIVER(dev,
			"MAX BW=%02x, MAX Lane cnt=%02x, HDCP=%02x\n",
			(u32)sp_tx_bw,
			(u32)sp_tx_lane_count,
			(u32)hdcp_cap);

		c = anx7625_reg_read(ctx, RX_P1, 0x86);
		DRM_DEV_DEBUG_DRIVER(dev, "Secure OCM version=%02x\n",
				(u32)c);
	}
}

static void dp_hpd_change_handler(struct anx7625_data *ctx, bool on)
{
	struct device *dev = &ctx->client->dev;

	/* hpd changed */
	DRM_DEV_DEBUG_DRIVER(dev, "dp_hpd_change_default_func: %d\n",
			(u32)on);

	if (on == 0) {
		DRM_DEV_DEBUG_DRIVER(dev, " HPD low\n");
		anx7625_stop_dp_work(ctx);
	} else {
		DRM_DEV_DEBUG_DRIVER(dev, " HPD high\n");
		anx7625_start_dp_work(ctx);
	}

	ctx->hpd_status = on;

}

static void anx7625_main_process(struct anx7625_data *ctx)
{
	u8 intr_vector = 0, status = 0;
	struct device *dev = &ctx->client->dev;

	DRM_DEV_DEBUG_DRIVER(dev, "power_status=%d\n",
		(u32)atomic_read(&ctx->power_status));

	anx7625_reg_write(ctx, TCPC_INTERFACE, INTR_ALERT_1, 0xFF);
	intr_vector = anx7625_reg_read(ctx, RX_P0,
						INTERFACE_CHANGE_INT);
	anx7625_reg_write(ctx, RX_P0, INTERFACE_CHANGE_INT,
			intr_vector & (~intr_vector));

	if (intr_vector & HPD_STATUS_CHANGE) {
		status = anx7625_reg_read(ctx, RX_P0, SYSTEM_STSTUS);
		dp_hpd_change_handler(ctx, status & HPD_STATUS);
		drm_helper_hpd_irq_event(ctx->connector.dev);
	}
}

static void anx7625_work_func(struct work_struct *work)
{
	struct anx7625_data *ctx = container_of(work,
			struct anx7625_data, work);

	mutex_lock(&ctx->lock);
	anx7625_main_process(ctx);
	mutex_unlock(&ctx->lock);
}

static irqreturn_t anx7625_intr_hpd_isr(int irq, void *data)
{

	struct anx7625_data *ctx = (struct anx7625_data *)data;

	if (atomic_read(&ctx->power_status) != 1)
		return IRQ_NONE;

	queue_work(ctx->workqueue, &ctx->work);

	return IRQ_HANDLED;
}

#ifdef CONFIG_OF
static int anx7625_parse_dt(struct device *dev,
	struct anx7625_platform_data *pdata)
{
	int ret;
	struct device_node *np = dev->of_node;

	ret = of_property_read_u8(dev->of_node, "low_power_mode",
			&pdata->low_power_mode);
	if (ret)
		pdata->low_power_mode = 1; /* default low power mode */

	ret = of_property_read_u8(dev->of_node, "dsi_supported",
			&pdata->dsi_supported);
	if (ret)
		pdata->dsi_supported = 1; /* default dsi mode */

	pdata->gpio_p_on =
		of_get_named_gpio_flags(np, "analogix,p-on-gpio",
		0, NULL);

	pdata->gpio_reset =
		of_get_named_gpio_flags(np, "analogix,reset-gpio",
		0, NULL);

	pdata->gpio_intr_hpd =
		of_get_named_gpio_flags(np, "analogix,intr-hpd-gpio",
		0, NULL);

	DRM_DEV_DEBUG_DRIVER(dev, "gpio p_on : %d, reset : %d\n",
		pdata->gpio_p_on, pdata->gpio_reset);

	return 0;
}
#else
static int anx7625_parse_dt(struct device *dev,
	struct anx7625_platform_data *pdata)
{
	return -ENODEV;
}
#endif

ssize_t anx7625_dpcd_read(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)
{
	struct anx7625_data *ctx = dev_get_drvdata(dev);
	int addrh, addrm, addrl;
	int result;

	result = sscanf(buf, "%x %x %x", &addrh, &addrm, &addrl);
	if (result == 3) {
		u8 buff[2];

		sp_tx_aux_dpcdread_bytes(ctx, addrh, addrm, addrl, 1, buff);
		DRM_DEV_DEBUG_DRIVER(dev, "aux_value = 0x%02x\n",
				(uint)buff[0]);
	} else {
		DRM_DEV_DEBUG_DRIVER(dev, "input parameter error");
	}


	return count;
}

static inline struct anx7625_data *connector_to_anx7625(struct drm_connector *c)
{
	return container_of(c, struct anx7625_data, connector);
}

static inline struct anx7625_data *bridge_to_anx7625(struct drm_bridge *bridge)
{
	return container_of(bridge, struct anx7625_data, bridge);
}

static ssize_t anx7625_i2c_over_aux(struct anx7625_data *ctx,
			char length, char offset, char *buf)
{
	char cnt;
	u8 c;
	struct device *dev = &ctx->client->dev;

	for (cnt = 0; cnt < 3; cnt++) {
		anx7625_reg_write(ctx, RX_P0, AP_AUX_BUFF_START, offset);
		anx7625_reg_write(ctx, RX_P0, AP_AUX_COMMAND, 0x04);
		anx7625_write_or(ctx, RX_P0, AP_AUX_CTRL_STATUS,
				AP_AUX_CTRL_OP_EN);
		c = wait_aux_op_finish(ctx);

		anx7625_reg_write(ctx, RX_P0, AP_AUX_COMMAND, 0xf1);
		anx7625_write_or(ctx, RX_P0, AP_AUX_CTRL_STATUS,
				AP_AUX_CTRL_OP_EN);
		c = wait_aux_op_finish(ctx);

		if (c == 1) {
			anx7625_write_or(ctx, TX_P2, RST_CTRL2, AUX_RST);
			anx7625_write_and(ctx, TX_P2, RST_CTRL2, ~AUX_RST);
			DRM_DEV_ERROR(dev, "edid read failed, aux reset!\n");
			cnt++;
		}

		anx7625_reg_block_read(ctx, RX_P0,
				AP_AUX_BUFF_START, MAX_BUF_CNT, buf);

		if (cnt == 3) {
			DRM_DEV_ERROR(dev, "3 times edid read fail, reset!\n");
			return 0;
		}
		cnt++;
	}

	return c;
}

static ssize_t anx7625_dpcd_operation(struct anx7625_data *ctx, char cmd,
				u32 addr, size_t size, char *buf)
{
	u8 c, i, ret;
	u8 addrh, addrm, addrl;
	struct device *dev = &ctx->client->dev;

	addrh = (addr >> 16) & 0xff;
	addrm = (addr >> 8)  & 0xff;
	addrl = addr & 0xff;

	/* command and length */
	if (cmd == 1)
		c =  ((size - 1) << 4) | 0x08;
	else
		c = ((size - 1) << 4) | 0x09;
	anx7625_reg_write(ctx, RX_P0, AP_AUX_COMMAND, c);
	/* address */
	write_dpcd_addr(ctx, addrh, addrm, addrl);

	if (cmd == 1) {
		/* data */
		for (i = 0; i < size; i++) {
			c = *buf;
			buf++;
			anx7625_reg_write(ctx, RX_P0, AP_AUX_BUFF_START + i, c);

			if (i >= 15)
				break;
		}
	}

	/* aux en */
	anx7625_write_or(ctx, RX_P0,	AP_AUX_CTRL_STATUS, AP_AUX_CTRL_OP_EN);
	ret = wait_aux_op_finish(ctx);
	DRM_DEV_DEBUG_DRIVER(dev, "aux read/write done\n");

	if (cmd == 0) {
		if (ret == AUX_ERR) {
			DRM_DEV_ERROR(dev, "aux read failed\n");
			return 0;
		}

		c = min(size, (size_t)MAX_BUF_CNT);
		anx7625_reg_block_read(ctx, RX_P0, AP_AUX_BUFF_START, c, buf);
	}

	return size;

}

static ssize_t anx7625_aux_transfer(struct drm_dp_aux *aux,
				    struct drm_dp_aux_msg *msg)
{
	struct anx7625_data *ctx = container_of(aux, struct anx7625_data, aux);
	ssize_t ret;

	/* The DP AUX transmit and receive buffer has 16 bytes. */
	if (WARN_ON(msg->size > 16))
		return -E2BIG;

	if (msg->request & DP_AUX_I2C_READ)
		ret = anx7625_i2c_over_aux(ctx, (char)msg->size,
				(char)msg->address, (char *)msg->buffer);
	else if (msg->request & DP_AUX_NATIVE_WRITE)
		ret = anx7625_dpcd_operation(ctx, 1, msg->address,
				msg->size, (char *)msg->buffer);
	else if (msg->request & DP_AUX_NATIVE_READ)
		ret = anx7625_dpcd_operation(ctx, 0, msg->address,
				msg->size, (char *)msg->buffer);
	else
		ret = 0;

	return ret;
}


static int anx7625_get_sink_cnt(struct anx7625_data *ctx)
{
	u8 value;
	int err;

	err = drm_dp_dpcd_readb(&ctx->aux, DP_SINK_COUNT, &value);
	if (err < 0) {
		DRM_ERROR("Get sink count failed %d\n", err);
		return err;
	}

	if (!DP_GET_SINK_COUNT(value)) {
		DRM_ERROR("Downstream disconnected\n");
		return -EIO;
	}

	return 0;
}

static int anx7625_get_modes(struct drm_connector *connector)
{
	struct anx7625_data *ctx = connector_to_anx7625(connector);
	int err, num_modes = 0;
	struct s_edid_data *p_edid = (struct s_edid_data *)ctx->slimport_edid_p;

	if (WARN_ON(!atomic_read(&ctx->power_status)))
		return 0;

	if (ctx->slimport_edid_p)
		return drm_add_edid_modes(connector,
				(struct edid *)&p_edid->EDID_block_data);

	mutex_lock(&ctx->lock);

	err = anx7625_get_sink_cnt(ctx);
	if (err) {
		DRM_ERROR("Failed to get downstream info: %d\n", err);
		goto unlock;
	}

	ctx->slimport_edid_p = kzalloc(sizeof(struct s_edid_data), GFP_KERNEL);
	p_edid = ctx->slimport_edid_p;
	p_edid->edid_block_num = sp_tx_edid_read(ctx, p_edid->EDID_block_data);

	err = drm_connector_update_edid_property(connector,
			(struct edid *)&p_edid->EDID_block_data);

	if (err) {
		DRM_ERROR("Failed to update EDID property: %d\n", err);
		goto unlock;
	}

	num_modes = drm_add_edid_modes(connector,
			(struct edid *)&p_edid->EDID_block_data);

unlock:
	mutex_unlock(&ctx->lock);

	return num_modes;
}


static struct drm_connector_helper_funcs anx7625_connector_helper_funcs = {
	.get_modes = anx7625_get_modes,
};

static enum drm_connector_status anx7625_detect(struct drm_connector *connector,
						bool force)
{
	struct anx7625_data *ctx = connector_to_anx7625(connector);

	if (!(ctx->hpd_status))
		return connector_status_disconnected;

	return connector_status_connected;
}

static const struct drm_connector_funcs anx7625_connector_funcs = {
	.fill_modes = drm_helper_probe_single_connector_modes,
	.detect = anx7625_detect,
	.destroy = drm_connector_cleanup,
	.reset = drm_atomic_helper_connector_reset,
	.atomic_duplicate_state = drm_atomic_helper_connector_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_connector_destroy_state,
};


static int anx7625_bridge_attach(struct drm_bridge *bridge)
{
	struct anx7625_data *ctx = bridge_to_anx7625(bridge);
	int err;

	if (!bridge->encoder) {
		DRM_ERROR("Parent encoder object not found");
		return -ENODEV;
	}

	/* Register aux channel */
	ctx->aux.name = "DP-AUX";
	ctx->aux.dev = &ctx->client->dev;
	ctx->aux.transfer = anx7625_aux_transfer;

	err = drm_dp_aux_register(&ctx->aux);
	if (err < 0) {
		DRM_ERROR("Failed to register aux channel: %d\n", err);
		return err;
	}

	err = drm_connector_init(bridge->dev, &ctx->connector,
				 &anx7625_connector_funcs,
				 DRM_MODE_CONNECTOR_DisplayPort);
	if (err) {
		DRM_ERROR("Failed to initialize connector: %d\n", err);
		drm_dp_aux_unregister(&ctx->aux);
		return err;
	}

	drm_connector_helper_add(&ctx->connector,
				 &anx7625_connector_helper_funcs);

	err = drm_connector_register(&ctx->connector);
	if (err) {
		DRM_ERROR("Failed to register connector: %d\n", err);
		drm_dp_aux_unregister(&ctx->aux);
		return err;
	}

	ctx->connector.polled = DRM_CONNECTOR_POLL_HPD;

	err = drm_connector_attach_encoder(&ctx->connector,
					   bridge->encoder);
	if (err) {
		DRM_ERROR("Failed to link up connector to encoder: %d\n", err);
		drm_connector_unregister(&ctx->connector);
		drm_dp_aux_unregister(&ctx->aux);
		return err;
	}

	return 0;

}

static enum drm_mode_status
anx7625_bridge_mode_valid(struct drm_bridge *bridge,
		 const struct drm_display_mode *mode)
{
	if (mode->flags & DRM_MODE_FLAG_INTERLACE)
		return MODE_NO_INTERLACE;

	/* Max 1200p at 5.4 Ghz, one lane, pixel clock 300M */
	if (mode->clock > 300000)
		return MODE_CLOCK_HIGH;

	return MODE_OK;
}

static void anx7625_bridge_mode_set(struct drm_bridge *bridge,
		   struct drm_display_mode *mode,
		   struct drm_display_mode *adjusted_mode)
{
	struct anx7625_data *ctx = bridge_to_anx7625(bridge);

	if (WARN_ON(!atomic_read(&ctx->power_status)))
		return;

	mutex_lock(&ctx->lock);

	ctx->vtotal = adjusted_mode->crtc_vtotal;
	ctx->htotal = adjusted_mode->crtc_htotal;
	ctx->clock  = adjusted_mode->crtc_clock;

	mutex_unlock(&ctx->lock);

}

static void anx7625_bridge_enable(struct drm_bridge *bridge)
{
	struct anx7625_data *ctx = bridge_to_anx7625(bridge);

	if (WARN_ON(!atomic_read(&ctx->power_status)))
		return;

	mutex_lock(&ctx->lock);

	anx7625_dp_start(ctx);

	mutex_unlock(&ctx->lock);
}

static void anx7625_bridge_disable(struct drm_bridge *bridge)
{
	struct anx7625_data *ctx = bridge_to_anx7625(bridge);

	if (WARN_ON(!atomic_read(&ctx->power_status)))
		return;

	mutex_lock(&ctx->lock);

	anx7625_dp_stop(ctx);

	mutex_unlock(&ctx->lock);
}

static const struct drm_bridge_funcs anx7625_bridge_funcs = {
	.attach = anx7625_bridge_attach,
	.disable = anx7625_bridge_disable,
	.mode_valid = anx7625_bridge_mode_valid,
	.mode_set = anx7625_bridge_mode_set,
	.enable = anx7625_bridge_enable,
};

static void unregister_i2c_dummy_clients(struct anx7625_data *ctx)
{
	u8 i;

	for (i = 0; i < ARRAY_SIZE(ctx->i2c_dummy); i++)
		i2c_unregister_device(ctx->i2c_dummy[i]);
}

static int anx7625_i2c_probe(struct i2c_client *client,
			const struct i2c_device_id *id)
{

	struct anx7625_data *platform;
	struct anx7625_platform_data *pdata;
	int ret = 0;
	int i;
	struct device *dev = &client->dev;

	if (!i2c_check_functionality(client->adapter,
				I2C_FUNC_SMBUS_I2C_BLOCK)) {
		DRM_DEV_ERROR(dev, "anx7625's i2c bus doesn't support\n");
		ret = -ENODEV;
		goto exit;
	}

	platform = kzalloc(sizeof(struct anx7625_data), GFP_KERNEL);
	if (!platform) {
		DRM_DEV_ERROR(dev, "failed to allocate driver data\n");
		ret = -ENOMEM;
		goto exit;
	}

	pdata = &platform->pdata;

	/* device tree parsing function call */
	ret = anx7625_parse_dt(&client->dev, pdata);
	if (ret != 0)	/* if occurs error */
		goto err0;

	/* to access global platform data */
	platform->client = client;
	platform->last_slave_id = I2C_MAX_ADDR;
	i2c_set_clientdata(client, platform);

	/* get extcon device from DTS */
	platform->extcon = extcon_get_edev_by_phandle(&client->dev, 0);
	if (PTR_ERR(platform->extcon) == -EPROBE_DEFER)
		goto err0;
	if (IS_ERR(platform->extcon)) {
		DRM_DEV_ERROR(&client->dev, "can not get extcon device!");
		goto err0;
	}

	ret = anx7625_extcon_notifier_init(platform);
	if (ret < 0)
		goto err0;

	atomic_set(&platform->power_status, 0);

	mutex_init(&platform->lock);

	ret = anx7625_init_gpio(platform);
	if (ret) {
		DRM_DEV_ERROR(dev, "failed to initialize gpio\n");
		goto err0;
	}

	INIT_WORK(&platform->work, anx7625_work_func);

	platform->workqueue = create_workqueue("anx7625_work");
	if (platform->workqueue == NULL) {
		DRM_DEV_ERROR(dev, "failed to create work queue\n");
		ret = -ENOMEM;
		goto err1;
	}

	if (platform->pdata.gpio_intr_hpd) {
		platform->pdata.hpd_irq =
			gpio_to_irq(platform->pdata.gpio_intr_hpd);
		if (platform->pdata.hpd_irq < 0) {
			DRM_DEV_ERROR(dev, "failed to get gpio irq\n");
			goto err1;
		}

		ret = request_threaded_irq(platform->pdata.hpd_irq,
				NULL, anx7625_intr_hpd_isr,
				IRQF_TRIGGER_FALLING | IRQF_TRIGGER_RISING
				| IRQF_ONESHOT, "anx7625-hpd", platform);
		if (ret < 0) {
			DRM_DEV_ERROR(dev, "failed to request irq\n");
			goto err2;
		}

		ret = irq_set_irq_wake(platform->pdata.hpd_irq, 1);
		if (ret < 0) {
			DRM_DEV_ERROR(dev, "Request irq for hpd");
			DRM_DEV_ERROR(dev, "interrupt wake set fail\n");
			goto err2;
		}

		ret = enable_irq_wake(platform->pdata.hpd_irq);
		if (ret < 0) {
			DRM_DEV_ERROR(dev, "Enable irq for HPD");
			DRM_DEV_ERROR(dev, "interrupt wake enable fail\n");
			goto err2;
		}
	}

	for (i = 0; i < I2C_MAX_ADDR; i++) {
		platform->i2c_dummy[i] = i2c_new_dummy(client->adapter,
				anx7625_i2c_map[i] >> 1);

		if (!platform->i2c_dummy[i]) {
			ret = -ENOMEM;
			DRM_ERROR("Failed to reserve I2C bus %02x\n",
				anx7625_i2c_map[i]);
			goto err3;
		}
	}

	/* add work function */
	queue_work(platform->workqueue, &platform->work);

	anx7625_power_on_init(platform);
	atomic_set(&platform->power_status, 1);

	platform->bridge.funcs = &anx7625_bridge_funcs;
	drm_bridge_add(&platform->bridge);

	DRM_DEV_DEBUG_DRIVER(dev, "successfully end\n");
	goto exit;

err3:
	unregister_i2c_dummy_clients(platform);
err2:
	if (platform->pdata.gpio_intr_hpd)
		free_irq(platform->pdata.hpd_irq, platform);
err1:
	anx7625_free_gpio(platform);
	destroy_workqueue(platform->workqueue);
err0:
	kfree(platform);
exit:
	return ret;
}

static int anx7625_i2c_remove(struct i2c_client *client)
{
	struct anx7625_data *platform = i2c_get_clientdata(client);

	if (platform->pdata.gpio_intr_hpd)
		free_irq(platform->pdata.hpd_irq, platform);

	destroy_workqueue(platform->workqueue);
	devm_extcon_unregister_notifier(&platform->client->dev,
		platform->extcon,
		EXTCON_DISP_DP,
		&platform->event_nb);
	flush_work(&platform->extcon_wq);
	drm_connector_unregister(&platform->connector);
	drm_dp_aux_unregister(&platform->aux);

	unregister_i2c_dummy_clients(platform);

	anx7625_free_gpio(platform);

	kfree(platform);
	return 0;
}

static const struct i2c_device_id anx7625_id[] = {
	{"anx7625", 0},
	{}
};

MODULE_DEVICE_TABLE(i2c, anx7625_id);

#ifdef CONFIG_OF
static const struct of_device_id anx_match_table[] = {
	{.compatible = "analogix,anx7625", },
	{},
};
#endif

static struct i2c_driver anx7625_driver = {
	.driver = {
		.name = "anx7625",
		.owner = THIS_MODULE,
#ifdef CONFIG_OF
		.of_match_table = anx_match_table,
#endif
	},
	.probe = anx7625_i2c_probe,
	.remove = anx7625_i2c_remove,

	.id_table = anx7625_id,
};

module_i2c_driver(anx7625_driver);

MODULE_DESCRIPTION("MIPI2DP anx7625 driver");
MODULE_AUTHOR("Xin Ji <xji@analogixsemi.com>");
MODULE_LICENSE("GPL v2");
MODULE_VERSION(ANX7625_DRV_VERSION);
