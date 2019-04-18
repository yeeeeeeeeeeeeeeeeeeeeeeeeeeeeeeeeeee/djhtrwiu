// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Jitao Shi <jitao.shi@mediatek.com>
 */

#include <linux/backlight.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/regulator/consumer.h>

#include <drm/drmP.h>
#include <drm/drm_crtc.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_panel.h>

#include <video/mipi_display.h>

struct boe_ft_panel {
	struct drm_panel base;
	struct mipi_dsi_device *dsi;

	struct backlight_device *backlight;
	struct regulator *pp1800;
	struct regulator *avee;
	struct regulator *avdd;
	struct gpio_desc *enable_gpio;

	bool prepared;
	bool enabled;

	const struct drm_display_mode *mode;
};

enum dsi_cmd_type {
	INIT_GENENIC_CMD,
	INIT_DCS_CMD,
	DELAY_CMD,
};

struct panel_init_cmd {
	enum dsi_cmd_type type;
	size_t len;
	const char *data;
};

#define _INIT_CMD(...) { \
	.type = INIT_GENENIC_CMD,\
	.len = sizeof((char[]){__VA_ARGS__}), \
	.data = (char[]){__VA_ARGS__} }

#define _INIT_DCS_CMD(...) { \
	.type = INIT_DCS_CMD, \
	.len = sizeof((char[]){__VA_ARGS__}), \
	.data = (char[]){__VA_ARGS__} }

#define _INIT_DELAY_CMD(...) { \
	.type = DELAY_CMD,\
	.len = sizeof((char[]){__VA_ARGS__}), \
	.data = (char[]){__VA_ARGS__} }

static const struct panel_init_cmd boe_ft_init_cmd[] = {
	_INIT_DCS_CMD(0x10),
	_INIT_DELAY_CMD(34),
	_INIT_CMD(0xB0, 0x05),
	_INIT_CMD(0xB1, 0xE5),
	_INIT_CMD(0xB3, 0x52),

	_INIT_CMD(0xB0, 0x00),
	_INIT_CMD(0xB3, 0x88),
	_INIT_CMD(0xB0, 0x04),
	_INIT_CMD(0xB8, 0x00),

	_INIT_CMD(0xB0, 0x00),
	_INIT_CMD(0xB6, 0x03),
	_INIT_CMD(0xBA, 0x8B),
	_INIT_CMD(0xBF, 0x1A),
	_INIT_CMD(0xC0, 0x0F),
	_INIT_CMD(0xC2, 0x0C),
	_INIT_CMD(0xC3, 0x02),
	_INIT_CMD(0xC4, 0x0C),
	_INIT_CMD(0xC5, 0x02),

	_INIT_CMD(0xB0, 0x01),
	_INIT_CMD(0xE0, 0x26),
	_INIT_CMD(0xE1, 0x26),
	_INIT_CMD(0xDC, 0x00),
	_INIT_CMD(0xDD, 0x00),
	_INIT_CMD(0xCC, 0x26),
	_INIT_CMD(0xCD, 0x26),
	_INIT_CMD(0xC8, 0x00),
	_INIT_CMD(0xC9, 0x00),
	_INIT_CMD(0xD2, 0x03),
	_INIT_CMD(0xD3, 0x03),
	_INIT_CMD(0xE6, 0x04),
	_INIT_CMD(0xE7, 0x04),
	_INIT_CMD(0xC4, 0x09),
	_INIT_CMD(0xC5, 0x09),
	_INIT_CMD(0xD8, 0x0A),
	_INIT_CMD(0xD9, 0x0A),
	_INIT_CMD(0xC2, 0x0B),
	_INIT_CMD(0xC3, 0x0B),
	_INIT_CMD(0xD6, 0x0C),
	_INIT_CMD(0xD7, 0x0C),
	_INIT_CMD(0xC0, 0x05),
	_INIT_CMD(0xC1, 0x05),
	_INIT_CMD(0xD4, 0x06),
	_INIT_CMD(0xD5, 0x06),
	_INIT_CMD(0xCA, 0x07),
	_INIT_CMD(0xCB, 0x07),
	_INIT_CMD(0xDE, 0x08),
	_INIT_CMD(0xDF, 0x08),

	_INIT_CMD(0xB0, 0x02),
	_INIT_CMD(0xC0, 0x00),
	_INIT_CMD(0xC1, 0x0D),
	_INIT_CMD(0xC2, 0x17),
	_INIT_CMD(0xC3, 0x26),
	_INIT_CMD(0xC4, 0x31),
	_INIT_CMD(0xC5, 0x1C),
	_INIT_CMD(0xC6, 0x2C),
	_INIT_CMD(0xC7, 0x33),
	_INIT_CMD(0xC8, 0x31),
	_INIT_CMD(0xC9, 0x37),
	_INIT_CMD(0xCA, 0x37),
	_INIT_CMD(0xCB, 0x37),
	_INIT_CMD(0xCC, 0x39),
	_INIT_CMD(0xCD, 0x2E),
	_INIT_CMD(0xCE, 0x2F),
	_INIT_CMD(0xCF, 0x2F),
	_INIT_CMD(0xD0, 0x07),
	_INIT_CMD(0xD2, 0x00),
	_INIT_CMD(0xD3, 0x0D),
	_INIT_CMD(0xD4, 0x17),
	_INIT_CMD(0xD5, 0x26),
	_INIT_CMD(0xD6, 0x31),
	_INIT_CMD(0xD7, 0x3F),
	_INIT_CMD(0xD8, 0x3F),
	_INIT_CMD(0xD9, 0x3F),
	_INIT_CMD(0xDA, 0x3F),
	_INIT_CMD(0xDB, 0x37),
	_INIT_CMD(0xDC, 0x37),
	_INIT_CMD(0xDD, 0x37),
	_INIT_CMD(0xDE, 0x39),
	_INIT_CMD(0xDF, 0x2E),
	_INIT_CMD(0xE0, 0x2F),
	_INIT_CMD(0xE1, 0x2F),
	_INIT_CMD(0xE2, 0x07),

	_INIT_CMD(0xB0, 0x03),
	_INIT_CMD(0xC8, 0x0B),
	_INIT_CMD(0xC9, 0x07),
	_INIT_CMD(0xC3, 0x00),
	_INIT_CMD(0xE7, 0x00),
	_INIT_CMD(0xC5, 0x2A),
	_INIT_CMD(0xDE, 0x2A),
	_INIT_CMD(0xCA, 0x43),
	_INIT_CMD(0xC9, 0x07),
	_INIT_CMD(0xE4, 0xC0),
	_INIT_CMD(0xE5, 0x0D),
	_INIT_CMD(0xCB, 0x00),

	_INIT_CMD(0xB0, 0x06),
	_INIT_CMD(0xB8, 0xA5),
	_INIT_CMD(0xC0, 0xA5),
	_INIT_CMD(0xC7, 0x0F),
	_INIT_CMD(0xD5, 0x32),
	_INIT_CMD(0xB8, 0x00),
	_INIT_CMD(0xC0, 0x00),
	_INIT_CMD(0xBC, 0x00),

	_INIT_CMD(0xB0, 0x07),
	_INIT_CMD(0xB1, 0x00),
	_INIT_CMD(0xB2, 0x02),
	_INIT_CMD(0xB3, 0x0F),
	_INIT_CMD(0xB4, 0x25),
	_INIT_CMD(0xB5, 0x39),
	_INIT_CMD(0xB6, 0x4E),
	_INIT_CMD(0xB7, 0x72),
	_INIT_CMD(0xB8, 0x97),
	_INIT_CMD(0xB9, 0xDC),
	_INIT_CMD(0xBA, 0x22),
	_INIT_CMD(0xBB, 0xA4),
	_INIT_CMD(0xBC, 0x2B),
	_INIT_CMD(0xBD, 0x2F),
	_INIT_CMD(0xBE, 0xA9),
	_INIT_CMD(0xBF, 0x25),
	_INIT_CMD(0xC0, 0x61),
	_INIT_CMD(0xC1, 0x97),
	_INIT_CMD(0xC2, 0xB2),
	_INIT_CMD(0xC3, 0xCD),
	_INIT_CMD(0xC4, 0xD9),
	_INIT_CMD(0xC5, 0xE7),
	_INIT_CMD(0xC6, 0xF4),
	_INIT_CMD(0xC7, 0xFA),
	_INIT_CMD(0xC8, 0xFC),
	_INIT_CMD(0xC9, 0x00),
	_INIT_CMD(0xCA, 0x00),
	_INIT_CMD(0xCB, 0x16),
	_INIT_CMD(0xCC, 0xAF),
	_INIT_CMD(0xCD, 0xFF),
	_INIT_CMD(0xCE, 0xFF),

	_INIT_CMD(0xB0, 0x08),
	_INIT_CMD(0xB1, 0x04),
	_INIT_CMD(0xB2, 0x05),
	_INIT_CMD(0xB3, 0x11),
	_INIT_CMD(0xB4, 0x24),
	_INIT_CMD(0xB5, 0x39),
	_INIT_CMD(0xB6, 0x4F),
	_INIT_CMD(0xB7, 0x72),
	_INIT_CMD(0xB8, 0x98),
	_INIT_CMD(0xB9, 0xDC),
	_INIT_CMD(0xBA, 0x23),
	_INIT_CMD(0xBB, 0xA6),
	_INIT_CMD(0xBC, 0x2C),
	_INIT_CMD(0xBD, 0x30),
	_INIT_CMD(0xBE, 0xAA),
	_INIT_CMD(0xBF, 0x26),
	_INIT_CMD(0xC0, 0x62),
	_INIT_CMD(0xC1, 0x9B),
	_INIT_CMD(0xC2, 0xB5),
	_INIT_CMD(0xC3, 0xCF),
	_INIT_CMD(0xC4, 0xDB),
	_INIT_CMD(0xC5, 0xE8),
	_INIT_CMD(0xC6, 0xF5),
	_INIT_CMD(0xC7, 0xFA),
	_INIT_CMD(0xC8, 0xFC),
	_INIT_CMD(0xC9, 0x00),
	_INIT_CMD(0xCA, 0x00),
	_INIT_CMD(0xCB, 0x16),
	_INIT_CMD(0xCC, 0xAF),
	_INIT_CMD(0xCD, 0xFF),
	_INIT_CMD(0xCE, 0xFF),

	_INIT_CMD(0xB0, 0x09),
	_INIT_CMD(0xB1, 0x04),
	_INIT_CMD(0xB2, 0x02),
	_INIT_CMD(0xB3, 0x16),
	_INIT_CMD(0xB4, 0x24),
	_INIT_CMD(0xB5, 0x3B),
	_INIT_CMD(0xB6, 0x4F),
	_INIT_CMD(0xB7, 0x73),
	_INIT_CMD(0xB8, 0x99),
	_INIT_CMD(0xB9, 0xE0),
	_INIT_CMD(0xBA, 0x26),
	_INIT_CMD(0xBB, 0xAD),
	_INIT_CMD(0xBC, 0x36),
	_INIT_CMD(0xBD, 0x3A),
	_INIT_CMD(0xBE, 0xAE),
	_INIT_CMD(0xBF, 0x2A),
	_INIT_CMD(0xC0, 0x66),
	_INIT_CMD(0xC1, 0x9E),
	_INIT_CMD(0xC2, 0xB8),
	_INIT_CMD(0xC3, 0xD1),
	_INIT_CMD(0xC4, 0xDD),
	_INIT_CMD(0xC5, 0xE9),
	_INIT_CMD(0xC6, 0xF6),
	_INIT_CMD(0xC7, 0xFA),
	_INIT_CMD(0xC8, 0xFC),
	_INIT_CMD(0xC9, 0x00),
	_INIT_CMD(0xCA, 0x00),
	_INIT_CMD(0xCB, 0x16),
	_INIT_CMD(0xCC, 0xAF),
	_INIT_CMD(0xCD, 0xFF),
	_INIT_CMD(0xCE, 0xFF),

	_INIT_CMD(0xB0, 0x0A),
	_INIT_CMD(0xB1, 0x00),
	_INIT_CMD(0xB2, 0x02),
	_INIT_CMD(0xB3, 0x0F),
	_INIT_CMD(0xB4, 0x25),
	_INIT_CMD(0xB5, 0x39),
	_INIT_CMD(0xB6, 0x4E),
	_INIT_CMD(0xB7, 0x72),
	_INIT_CMD(0xB8, 0x97),
	_INIT_CMD(0xB9, 0xDC),
	_INIT_CMD(0xBA, 0x22),
	_INIT_CMD(0xBB, 0xA4),
	_INIT_CMD(0xBC, 0x2B),
	_INIT_CMD(0xBD, 0x2F),
	_INIT_CMD(0xBE, 0xA9),
	_INIT_CMD(0xBF, 0x25),
	_INIT_CMD(0xC0, 0x61),
	_INIT_CMD(0xC1, 0x97),
	_INIT_CMD(0xC2, 0xB2),
	_INIT_CMD(0xC3, 0xCD),
	_INIT_CMD(0xC4, 0xD9),
	_INIT_CMD(0xC5, 0xE7),
	_INIT_CMD(0xC6, 0xF4),
	_INIT_CMD(0xC7, 0xFA),
	_INIT_CMD(0xC8, 0xFC),
	_INIT_CMD(0xC9, 0x00),
	_INIT_CMD(0xCA, 0x00),
	_INIT_CMD(0xCB, 0x16),
	_INIT_CMD(0xCC, 0xAF),
	_INIT_CMD(0xCD, 0xFF),
	_INIT_CMD(0xCE, 0xFF),

	_INIT_CMD(0xB0, 0x0B),
	_INIT_CMD(0xB1, 0x04),
	_INIT_CMD(0xB2, 0x05),
	_INIT_CMD(0xB3, 0x11),
	_INIT_CMD(0xB4, 0x24),
	_INIT_CMD(0xB5, 0x39),
	_INIT_CMD(0xB6, 0x4F),
	_INIT_CMD(0xB7, 0x72),
	_INIT_CMD(0xB8, 0x98),
	_INIT_CMD(0xB9, 0xDC),
	_INIT_CMD(0xBA, 0x23),
	_INIT_CMD(0xBB, 0xA6),
	_INIT_CMD(0xBC, 0x2C),
	_INIT_CMD(0xBD, 0x30),
	_INIT_CMD(0xBE, 0xAA),
	_INIT_CMD(0xBF, 0x26),
	_INIT_CMD(0xC0, 0x62),
	_INIT_CMD(0xC1, 0x9B),
	_INIT_CMD(0xC2, 0xB5),
	_INIT_CMD(0xC3, 0xCF),
	_INIT_CMD(0xC4, 0xDB),
	_INIT_CMD(0xC5, 0xE8),
	_INIT_CMD(0xC6, 0xF5),
	_INIT_CMD(0xC7, 0xFA),
	_INIT_CMD(0xC8, 0xFC),
	_INIT_CMD(0xC9, 0x00),
	_INIT_CMD(0xCA, 0x00),
	_INIT_CMD(0xCB, 0x16),
	_INIT_CMD(0xCC, 0xAF),
	_INIT_CMD(0xCD, 0xFF),
	_INIT_CMD(0xCE, 0xFF),

	_INIT_CMD(0xB0, 0x0C),
	_INIT_CMD(0xB1, 0x04),
	_INIT_CMD(0xB2, 0x02),
	_INIT_CMD(0xB3, 0x16),
	_INIT_CMD(0xB4, 0x24),
	_INIT_CMD(0xB5, 0x3B),
	_INIT_CMD(0xB6, 0x4F),
	_INIT_CMD(0xB7, 0x73),
	_INIT_CMD(0xB8, 0x99),
	_INIT_CMD(0xB9, 0xE0),
	_INIT_CMD(0xBA, 0x26),
	_INIT_CMD(0xBB, 0xAD),
	_INIT_CMD(0xBC, 0x36),
	_INIT_CMD(0xBD, 0x3A),
	_INIT_CMD(0xBE, 0xAE),
	_INIT_CMD(0xBF, 0x2A),
	_INIT_CMD(0xC0, 0x66),
	_INIT_CMD(0xC1, 0x9E),
	_INIT_CMD(0xC2, 0xB8),
	_INIT_CMD(0xC3, 0xD1),
	_INIT_CMD(0xC4, 0xDD),
	_INIT_CMD(0xC5, 0xE9),
	_INIT_CMD(0xC6, 0xF6),
	_INIT_CMD(0xC7, 0xFA),
	_INIT_CMD(0xC8, 0xFC),
	_INIT_CMD(0xC9, 0x00),
	_INIT_CMD(0xCA, 0x00),
	_INIT_CMD(0xCB, 0x16),
	_INIT_CMD(0xCC, 0xAF),
	_INIT_CMD(0xCD, 0xFF),
	_INIT_CMD(0xCE, 0xFF),

	_INIT_CMD(0xB0, 0x00),
	_INIT_CMD(0xB3, 0x08),
	_INIT_CMD(0xB0, 0x04),
	_INIT_CMD(0xB8, 0x68),
	_INIT_DELAY_CMD(10),
	_INIT_DCS_CMD(0x11),
	_INIT_DELAY_CMD(120),
	_INIT_DCS_CMD(0x29),
	_INIT_DELAY_CMD(20),
	{},
};

static inline struct boe_ft_panel *to_boe_ft_panel(struct drm_panel *panel)
{
	return container_of(panel, struct boe_ft_panel, base);
}

static int boe_ft_panel_init(struct boe_ft_panel *boe_hx)
{
	struct mipi_dsi_device *dsi = boe_hx->dsi;
	struct drm_panel *panel = &boe_hx->base;
	int err, i;

	for (i = 0; boe_ft_init_cmd[i].len != 0; i++) {
		const struct panel_init_cmd *cmd = &boe_ft_init_cmd[i];

		switch (cmd->type) {
		case INIT_DCS_CMD:
			err = mipi_dsi_dcs_write(dsi, cmd->data[0],
						 &cmd->data[1], cmd->len - 1);
			break;

		case DELAY_CMD:
			msleep(cmd->data[0]);
			err = 0;
			break;

		case INIT_GENENIC_CMD:
		default:
			err = mipi_dsi_generic_write(dsi, cmd->data, cmd->len);
			break;
		}

		if (err < 0) {
			dev_err(panel->dev,
				"failed to write command %u\n", i);
			return err;
		}

		err = mipi_dsi_dcs_nop(dsi);
		if (err < 0) {
			dev_err(panel->dev,
				"failed to send DCS nop: %d\n", err);
			return err;
		}
	}

	return 0;
}

static int boe_ft_panel_on(struct boe_ft_panel *boe_hx)
{
	struct mipi_dsi_device *dsi = boe_hx->dsi;
	int ret;

	dsi->mode_flags |= MIPI_DSI_MODE_LPM;

	ret = mipi_dsi_dcs_set_display_on(dsi);
	if (ret < 0)
		return ret;

	return 0;
}

static int boe_ft_panel_off(struct boe_ft_panel *boe_hx)
{
	struct mipi_dsi_device *dsi = boe_hx->dsi;
	int ret;

	dsi->mode_flags &= ~MIPI_DSI_MODE_LPM;

	ret = mipi_dsi_dcs_set_display_off(dsi);
	if (ret < 0)
		return ret;

	ret = mipi_dsi_dcs_enter_sleep_mode(dsi);
	if (ret < 0)
		return ret;

	return 0;
}

static int boe_ft_panel_disable(struct drm_panel *panel)
{
	struct boe_ft_panel *boe_hx = to_boe_ft_panel(panel);

	if (!boe_hx->enabled)
		return 0;

	backlight_disable(boe_hx->backlight);

	boe_hx->enabled = false;

	return 0;
}

static int boe_ft_panel_unprepare(struct drm_panel *panel)
{
	struct boe_ft_panel *boe_hx = to_boe_ft_panel(panel);
	int ret;

	if (!boe_hx->prepared)
		return 0;

	ret = boe_ft_panel_off(boe_hx);
	if (ret < 0) {
		dev_err(panel->dev, "failed to set panel off: %d\n", ret);
		return ret;
	}

	msleep(150);
	regulator_disable(boe_hx->avee);
	regulator_disable(boe_hx->avdd);
	usleep_range(5000, 7000);
	regulator_disable(boe_hx->pp1800);
	if (boe_hx->enable_gpio)
		gpiod_set_value(boe_hx->enable_gpio, 0);

	boe_hx->prepared = false;

	return 0;
}

static int boe_ft_panel_prepare(struct drm_panel *panel)
{
	struct boe_ft_panel *boe_hx = to_boe_ft_panel(panel);
	int ret;

	if (boe_hx->prepared)
		return 0;

	if (boe_hx->enable_gpio) {
		gpiod_set_value(boe_hx->enable_gpio, 0);
		usleep_range(1000, 1500);
	}

	ret = regulator_enable(boe_hx->pp1800);
	if (ret < 0)
		return ret;

	usleep_range(3000, 5000);

	ret = regulator_enable(boe_hx->avdd);
	if (ret < 0)
		goto poweroff1v8;
	ret = regulator_enable(boe_hx->avee);
	if (ret < 0)
		goto poweroffavdd;

	msleep(100);

	if (boe_hx->enable_gpio) {
		gpiod_set_value(boe_hx->enable_gpio, 1);
		usleep_range(10000, 12000);
	}

	ret = boe_ft_panel_init(boe_hx);
	if (ret < 0) {
		dev_err(panel->dev, "failed to init panel: %d\n", ret);
		goto poweroff;
	}

	ret = boe_ft_panel_on(boe_hx);
	if (ret < 0) {
		dev_err(panel->dev, "failed to set panel on: %d\n", ret);
		goto poweroff;
	}

	mipi_dsi_dcs_set_display_brightness(boe_hx->dsi, 0x00ff);

	boe_hx->prepared = true;

	return 0;

poweroff:
	regulator_disable(boe_hx->avee);
poweroffavdd:
	regulator_disable(boe_hx->avdd);
poweroff1v8:
	usleep_range(5000, 7000);
	regulator_disable(boe_hx->pp1800);
	if (boe_hx->enable_gpio)
		gpiod_set_value(boe_hx->enable_gpio, 0);
	return ret;
}

static int boe_ft_panel_enable(struct drm_panel *panel)
{
	struct boe_ft_panel *boe_hx = to_boe_ft_panel(panel);

	if (boe_hx->enabled)
		return 0;

	backlight_enable(boe_hx->backlight);

	boe_hx->enabled = true;

	return 0;
}

static const struct drm_display_mode default_mode = {
	.clock = 156800,
	.hdisplay = 1200,
	.hsync_start = 1200 + 110,
	.hsync_end = 1200 + 110 + 1,
	.htotal = 1200 + 110 + 1 + 32,
	.vdisplay = 1920,
	.vsync_start = 1920 + 11,
	.vsync_end = 1920 + 11 + 1,
	.vtotal = 1920 + 11 + 1 + 14,
	.vrefresh = 60,
};

static int boe_ft_panel_get_modes(struct drm_panel *panel)
{
	struct drm_display_mode *mode;

	mode = drm_mode_duplicate(panel->drm, &default_mode);
	if (!mode) {
		dev_err(panel->drm->dev, "failed to add mode %ux%ux@%u\n",
			default_mode.hdisplay, default_mode.vdisplay,
			default_mode.vrefresh);
		return -ENOMEM;
	}

	drm_mode_set_name(mode);

	drm_mode_probed_add(panel->connector, mode);

	panel->connector->display_info.width_mm = 135;
	panel->connector->display_info.height_mm = 216;
	panel->connector->display_info.bpc = 8;

	return 1;
}

static const struct drm_panel_funcs boe_ft_panel_funcs = {
	.disable = boe_ft_panel_disable,
	.unprepare = boe_ft_panel_unprepare,
	.prepare = boe_ft_panel_prepare,
	.enable = boe_ft_panel_enable,
	.get_modes = boe_ft_panel_get_modes,
};

static int dsi_dcs_bl_get_brightness(struct backlight_device *bl)
{
	struct mipi_dsi_device *dsi = bl_get_data(bl);
	int ret;
	u16 brightness = bl->props.brightness;

	dsi->mode_flags &= ~MIPI_DSI_MODE_LPM;

	ret = mipi_dsi_dcs_get_display_brightness(dsi, &brightness);
	if (ret < 0)
		return ret;

	dsi->mode_flags |= MIPI_DSI_MODE_LPM;

	return brightness & 0xff;
}

static int dsi_dcs_bl_update_status(struct backlight_device *bl)
{
	struct mipi_dsi_device *dsi = bl_get_data(bl);
	int ret;

	dsi->mode_flags &= ~MIPI_DSI_MODE_LPM;

	ret = mipi_dsi_dcs_set_display_brightness(dsi, bl->props.brightness);
	if (ret < 0)
		return ret;

	dsi->mode_flags |= MIPI_DSI_MODE_LPM;

	return 0;
}

static const struct backlight_ops dsi_bl_ops = {
	.update_status = dsi_dcs_bl_update_status,
	.get_brightness = dsi_dcs_bl_get_brightness,
};

static struct backlight_device *
drm_panel_create_dsi_backlight(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	struct backlight_properties props;

	memset(&props, 0, sizeof(props));
	props.type = BACKLIGHT_RAW;
	props.brightness = 255;
	props.max_brightness = 255;

	return devm_backlight_device_register(dev, dev_name(dev), dev, dsi,
					      &dsi_bl_ops, &props);
}

static int boe_ft_panel_add(struct boe_ft_panel *boe_hx)
{
	struct device *dev = &boe_hx->dsi->dev;
	int ret;

	boe_hx->avdd = devm_regulator_get(dev, "avdd");
	if (IS_ERR(boe_hx->avdd))
		return PTR_ERR(boe_hx->avdd);

	boe_hx->avee = devm_regulator_get(dev, "avee");
	if (IS_ERR(boe_hx->avee))
		return PTR_ERR(boe_hx->avee);

	boe_hx->pp1800 = devm_regulator_get(dev, "pp1800");
	if (IS_ERR(boe_hx->pp1800))
		return PTR_ERR(boe_hx->pp1800);

	boe_hx->enable_gpio = devm_gpiod_get(dev, "enable", GPIOD_OUT_LOW);
	if (IS_ERR(boe_hx->enable_gpio)) {
		dev_err(dev, "cannot get reset-gpios %ld\n",
			PTR_ERR(boe_hx->enable_gpio));
		boe_hx->enable_gpio = NULL;
	} else {
		gpiod_set_value(boe_hx->enable_gpio, 0);
	}

	boe_hx->backlight = drm_panel_create_dsi_backlight(boe_hx->dsi);
	if (IS_ERR(boe_hx->backlight)) {
		ret = PTR_ERR(boe_hx->backlight);
		dev_err(dev, "failed to register backlight %d\n", ret);
		return ret;
	}

	if (IS_ERR(boe_hx->backlight))
		return PTR_ERR(boe_hx->backlight);

	drm_panel_init(&boe_hx->base);
	boe_hx->base.funcs = &boe_ft_panel_funcs;
	boe_hx->base.dev = &boe_hx->dsi->dev;

	return drm_panel_add(&boe_hx->base);
}

static void boe_ft_panel_del(struct boe_ft_panel *boe_hx)
{
	if (boe_hx->base.dev)
		drm_panel_remove(&boe_hx->base);
}

static int boe_ft_panel_probe(struct mipi_dsi_device *dsi)
{
	struct boe_ft_panel *boe_hx;
	int ret;

	dsi->lanes = 4;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_SYNC_PULSE |
		 MIPI_DSI_MODE_LPM;

	boe_hx = devm_kzalloc(&dsi->dev, sizeof(*boe_hx), GFP_KERNEL);
	if (!boe_hx)
		return -ENOMEM;

	mipi_dsi_set_drvdata(dsi, boe_hx);

	boe_hx->dsi = dsi;

	ret = boe_ft_panel_add(boe_hx);
	if (ret < 0)
		return ret;

	return mipi_dsi_attach(dsi);
}

static int boe_ft_panel_remove(struct mipi_dsi_device *dsi)
{
	struct boe_ft_panel *boe_hx = mipi_dsi_get_drvdata(dsi);
	int ret;

	ret = boe_ft_panel_disable(&boe_hx->base);
	if (ret < 0)
		dev_err(&dsi->dev, "failed to disable panel: %d\n", ret);

	ret = mipi_dsi_detach(dsi);
	if (ret < 0)
		dev_err(&dsi->dev, "failed to detach from DSI host: %d\n", ret);

	boe_ft_panel_del(boe_hx);

	return 0;
}

static void boe_ft_panel_shutdown(struct mipi_dsi_device *dsi)
{
	struct boe_ft_panel *boe_hx = mipi_dsi_get_drvdata(dsi);

	boe_ft_panel_disable(&boe_hx->base);
}

static const struct of_device_id boe_ft_of_match[] = {
	{ .compatible = "boe,tv101wum", },
	{ }
};
MODULE_DEVICE_TABLE(of, boe_ft_of_match);

static struct mipi_dsi_driver boe_ft_panel_driver = {
	.driver = {
		.name = "panel-boe-tv101wum",
		.of_match_table = boe_ft_of_match,
	},
	.probe = boe_ft_panel_probe,
	.remove = boe_ft_panel_remove,
	.shutdown = boe_ft_panel_shutdown,
};
module_mipi_dsi_driver(boe_ft_panel_driver);

MODULE_AUTHOR("Jitao Shi <jitao.shi@mediatek.com>");
MODULE_DESCRIPTION("BOE tv101wum FT8201-based wuxga (1200x1920) video mode panel driver");
MODULE_LICENSE("GPL v2");
