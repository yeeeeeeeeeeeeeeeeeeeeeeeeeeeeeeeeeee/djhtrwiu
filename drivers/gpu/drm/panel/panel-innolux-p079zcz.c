/*
 * Copyright (c) 2017, Fuzhou Rockchip Electronics Co., Ltd
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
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

static u8 init_code[][2] = {
	/* Page 0 */
	{ 0xE0, 0x00 },

	/* password */
	{ 0xE1, 0x93 },
	{ 0xE2, 0x65 },
	{ 0xE3, 0xF8 },
	{ 0x80, 0x03 },

	/* Page 0 */
	{ 0xE0, 0x00 },

	/* Sequence Ctrl */
	{ 0x70, 0x10 },
	{ 0x71, 0x13 },
	{ 0x72, 0x06 },

	/* Page 1 */
	{ 0xE0, 0x01 },

	/* Set VCOM */
	{ 0x00, 0x00 },
	{ 0x01, 0x6F },

	/* Set VCOM_Reverse */
	{ 0x03, 0x00 },
	{ 0x04, 0x77 },

	/* Set Gamma Power, VGMP, VGMN, VGSP, VGSN */
	{ 0x17, 0x00 },
	{ 0x18, 0xD7 },
	{ 0x19, 0x01 },
	{ 0x1A, 0x00 },
	{ 0x1B, 0xD7 },
	{ 0x1C, 0x01 },

	/* Set Gate Power */
	{ 0x1F, 0x7A },
	{ 0x20, 0x24 },
	{ 0x21, 0x24 },
	{ 0x22, 0x0E },

	/* SET PANEL */
	{ 0x37, 0x09 },

	/* SET RGBCYC */
	{ 0x38, 0x04 },
	{ 0x39, 0x0C },
	{ 0x3A, 0x18 },
	{ 0x3C, 0x7E },
	{ 0x3D, 0xFF },
	{ 0x3E, 0xFF },
	{ 0x3F, 0x7F },

	/* Set TCON */
	{ 0x40, 0x05 },
	{ 0x41, 0x80 },

	/* power voltage */
	{ 0x55, 0x01 },
	{ 0x56, 0x01 },
	{ 0x57, 0x84 },
	{ 0x58, 0x0A },
	{ 0x59, 0x0A },
	{ 0x5A, 0x38 },
	{ 0x5B, 0x10 },

	/* Gamma */
	{ 0x5D, 0x79 },
	{ 0x5E, 0x41 },
	{ 0x5F, 0x39 },
	{ 0x60, 0x2D },
	{ 0x61, 0x2B },
	{ 0x62, 0x1D },
	{ 0x63, 0x24 },
	{ 0x64, 0x10 },
	{ 0x65, 0x2C },
	{ 0x66, 0x2E },
	{ 0x67, 0x30 },
	{ 0x68, 0x4F },
	{ 0x69, 0x3D },
	{ 0x6A, 0x45 },
	{ 0x6B, 0x36 },
	{ 0x6C, 0x30 },
	{ 0x6D, 0x23 },
	{ 0x6E, 0x11 },
	{ 0x6F, 0x02 },
	{ 0x70, 0x67 },
	{ 0x71, 0x41 },
	{ 0x72, 0x39 },
	{ 0x73, 0x2D },
	{ 0x74, 0x2B },
	{ 0x75, 0x1D },
	{ 0x76, 0x24 },
	{ 0x77, 0x10 },
	{ 0x78, 0x2C },
	{ 0x79, 0x2E },
	{ 0x7A, 0x30 },
	{ 0x7B, 0x4F },
	{ 0x7C, 0x3D },
	{ 0x7D, 0x45 },
	{ 0x7E, 0x36 },
	{ 0x7F, 0x30 },
	{ 0x80, 0x23 },
	{ 0x81, 0x11 },
	{ 0x82, 0x02 },

	/* Page 2, for GIP */
	{ 0xE0, 0x02 },

	/* GIP LPin mapping */
	{ 0x00, 0x1F },
	{ 0x01, 0x1F },
	{ 0x02, 0x1F },
	{ 0x03, 0x1F },
	{ 0x04, 0x13 },
	{ 0x05, 0x11 },
	{ 0x06, 0x37 },
	{ 0x07, 0x17 },
	{ 0x08, 0x1F },
	{ 0x09, 0x1F },
	{ 0x0A, 0x1F },
	{ 0x0B, 0x1F },
	{ 0x0C, 0x1F },
	{ 0x0D, 0x1F },
	{ 0x0E, 0x1F },
	{ 0x0F, 0x0F },
	{ 0x10, 0x0D },
	{ 0x11, 0x0B },
	{ 0x12, 0x09 },
	{ 0x13, 0x07 },
	{ 0x14, 0x05 },
	{ 0x15, 0x01 },

	/* GIP_R Pin mapping */
	{ 0x16, 0x1F },
	{ 0x17, 0x1F },
	{ 0x18, 0x1F },
	{ 0x19, 0x1F },
	{ 0x1A, 0x12 },
	{ 0x1B, 0x10 },
	{ 0x1C, 0x37 },
	{ 0x1D, 0x17 },
	{ 0x1E, 0x1F },
	{ 0x1F, 0x1F },
	{ 0x20, 0x1F },
	{ 0x21, 0x1F },
	{ 0x22, 0x1F },
	{ 0x23, 0x1F },
	{ 0x24, 0x1F },
	{ 0x25, 0x0E },
	{ 0x26, 0x0C },
	{ 0x27, 0x0A },
	{ 0x28, 0x08 },
	{ 0x29, 0x06 },
	{ 0x2A, 0x04 },
	{ 0x2B, 0x00 },

	/* GIP_L_GS Pin mapping */
	{ 0x2C, 0x1F },
	{ 0x2D, 0x1F },
	{ 0x2E, 0x1F },
	{ 0x2F, 0x1F },
	{ 0x30, 0x12 },
	{ 0x31, 0x00 },
	{ 0x32, 0x37 },
	{ 0x33, 0x17 },
	{ 0x34, 0x1F },
	{ 0x35, 0x1F },
	{ 0x36, 0x1F },
	{ 0x37, 0x1F },
	{ 0x38, 0x1F },
	{ 0x39, 0x1F },
	{ 0x3A, 0x1F },
	{ 0x3B, 0x0C },
	{ 0x3C, 0x0E },
	{ 0x3D, 0x04 },
	{ 0x3E, 0x06 },
	{ 0x3F, 0x08 },
	{ 0x40, 0x0A },
	{ 0x41, 0x10 },

	/* GIP_R_GS Pin mapping */
	{ 0x42, 0x1F },
	{ 0x43, 0x1F },
	{ 0x44, 0x1F },
	{ 0x45, 0x1F },
	{ 0x46, 0x13 },
	{ 0x47, 0x01 },
	{ 0x48, 0x37 },
	{ 0x49, 0x17 },
	{ 0x4A, 0x1F },
	{ 0x4B, 0x1F },
	{ 0x4C, 0x1F },
	{ 0x4D, 0x1F },
	{ 0x4E, 0x1F },
	{ 0x4F, 0x1F },
	{ 0x50, 0x1F },
	{ 0x51, 0x0D },
	{ 0x52, 0x0F },
	{ 0x53, 0x05 },
	{ 0x54, 0x07 },
	{ 0x55, 0x09 },
	{ 0x56, 0x0B },
	{ 0x57, 0x11 },

	/* GIP Timing */
	{ 0x58, 0x40 },
	{ 0x59, 0x00 },
	{ 0x5A, 0x00 },
	{ 0x5B, 0x10 },
	{ 0x5C, 0x10 },
	{ 0x5D, 0x40 },
	{ 0x5E, 0x00 },
	{ 0x5F, 0x00 },
	{ 0x60, 0x40 },
	{ 0x61, 0x03 },
	{ 0x62, 0x04 },
	{ 0x63, 0x60 },
	{ 0x64, 0x60 },
	{ 0x65, 0x74 },
	{ 0x66, 0x16 },
	{ 0x67, 0xB4 },
	{ 0x68, 0x12 },
	{ 0x69, 0x60 },
	{ 0x6A, 0x60 },
	{ 0x6B, 0x10 },
	{ 0x6C, 0x00 },
	{ 0x6D, 0x04 },
	{ 0x6E, 0x04 },
	{ 0x6F, 0x88 },
	{ 0x70, 0x00 },
	{ 0x71, 0x00 },
	{ 0x72, 0x06 },
	{ 0x73, 0x7B },
	{ 0x74, 0x00 },
	{ 0x75, 0xBC },
	{ 0x76, 0x00 },
	{ 0x77, 0x0C },
	{ 0x78, 0x2C },
	{ 0x79, 0x00 },
	{ 0x7A, 0x00 },
	{ 0x7B, 0x00 },
	{ 0x7C, 0x00 },
	{ 0x7D, 0x03 },
	{ 0x7E, 0x7B },

	/* Page 4 */
	{ 0xE0, 0x04 },
	{ 0x0E, 0x48 },
	{ 0x2B, 0x6B },

	/* Page 0 */
	{ 0xE0, 0x00 },
};

struct innolux_panel {
	struct drm_panel base;
	struct mipi_dsi_device *link;

	struct backlight_device *backlight;
	struct regulator *supply;
	struct gpio_desc *enable_gpio;

	bool prepared;
	bool enabled;
};

static inline struct innolux_panel *to_innolux_panel(struct drm_panel *panel)
{
	return container_of(panel, struct innolux_panel, base);
}

static int innolux_panel_disable(struct drm_panel *panel)
{
	struct innolux_panel *innolux = to_innolux_panel(panel);
	int err;

	if (!innolux->enabled)
		return 0;

	if (innolux->backlight) {
		innolux->backlight->props.power = FB_BLANK_POWERDOWN;
		backlight_update_status(innolux->backlight);
	}

	innolux->link->mode_flags &= ~MIPI_DSI_MODE_LPM;

	err = mipi_dsi_dcs_set_display_off(innolux->link);
	if (err < 0)
		dev_err(panel->dev, "failed to set display off: %d\n", err);

	innolux->enabled = false;

	return 0;
}

static int innolux_panel_unprepare(struct drm_panel *panel)
{
	struct innolux_panel *innolux = to_innolux_panel(panel);
	int err;

	if (!innolux->prepared)
		return 0;

	innolux->link->mode_flags |= MIPI_DSI_MODE_LPM;

	err = mipi_dsi_dcs_enter_sleep_mode(innolux->link);
	if (err < 0)
		dev_err(panel->dev, "failed to enter sleep mode: %d\n", err);

	gpiod_set_value_cansleep(innolux->enable_gpio, 0);
	msleep(120);

	regulator_disable(innolux->supply);

	innolux->prepared = false;

	return 0;
}

static int innolux_panel_prepare(struct drm_panel *panel)
{
	struct innolux_panel *innolux = to_innolux_panel(panel);
	u8 te[] = { 0x35, 0};
	int err, i;

	if (innolux->prepared)
		return 0;

	gpiod_set_value_cansleep(innolux->enable_gpio, 0);

	err = regulator_enable(innolux->supply);
	if (err < 0)
		return err;

	usleep_range(11000, 15000);
	gpiod_set_value_cansleep(innolux->enable_gpio, 1);
	usleep_range(5000, 6000);

	innolux->link->mode_flags |= MIPI_DSI_MODE_LPM;

	for (i = 0; i < ARRAY_SIZE(init_code); i++) {
		err = mipi_dsi_dcs_write_buffer(innolux->link, init_code[i],
						ARRAY_SIZE(init_code[i]));
		if (err < 0) {
			dev_err(panel->dev, "send init code err: %d\n", err);
			goto poweroff;
		}
	}

	err = mipi_dsi_dcs_exit_sleep_mode(innolux->link);
	if (err < 0) {
		dev_err(panel->dev, "failed to exit sleep mode: %d\n", err);
		goto poweroff;
	}

	msleep(120);

	err = mipi_dsi_dcs_set_display_on(innolux->link);
	if (err < 0) {
		dev_err(panel->dev, "failed to set display on: %d\n", err);
		goto poweroff;
	}

	usleep_range(5000, 6000);

	err = mipi_dsi_dcs_write_buffer(innolux->link, te, ARRAY_SIZE(te));
	if (err < 0) {
		dev_err(panel->dev, "send te code err: %d\n", err);
		goto poweroff;
	}

	innolux->prepared = true;

	return 0;

poweroff:
	regulator_disable(innolux->supply);
	return err;
}

static int innolux_panel_enable(struct drm_panel *panel)
{
	struct innolux_panel *innolux = to_innolux_panel(panel);

	if (innolux->enabled)
		return 0;

	msleep(87);

	if (innolux->backlight) {
		innolux->backlight->props.power = FB_BLANK_UNBLANK;
		backlight_update_status(innolux->backlight);
	}

	innolux->enabled = true;

	return 0;
}

static const struct drm_display_mode default_mode = {
	.clock = 54596,
	.hdisplay = 768,
	.hsync_start = 768 + 40,
	.hsync_end = 768 + 40 + 4,
	.htotal = 768 + 40 + 4 + 40,
	.vdisplay = 1024,
	.vsync_start = 1024 + 20,
	.vsync_end = 1024 + 20 + 4,
	.vtotal = 1024 + 20 + 4 + 20,
	.vrefresh = 60,
};

static int innolux_panel_get_modes(struct drm_panel *panel)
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

	panel->connector->display_info.width_mm = 120;
	panel->connector->display_info.height_mm = 160;

	return 1;
}

static const struct drm_panel_funcs innolux_panel_funcs = {
	.disable = innolux_panel_disable,
	.unprepare = innolux_panel_unprepare,
	.prepare = innolux_panel_prepare,
	.enable = innolux_panel_enable,
	.get_modes = innolux_panel_get_modes,
};

static const struct of_device_id innolux_of_match[] = {
	{ .compatible = "innolux,p079zcz", },
	{ }
};
MODULE_DEVICE_TABLE(of, innolux_of_match);

static int innolux_panel_add(struct innolux_panel *innolux)
{
	struct device *dev = &innolux->link->dev;
	struct device_node *np;
	int err;

	innolux->supply = devm_regulator_get(dev, "power");
	if (IS_ERR(innolux->supply))
		return PTR_ERR(innolux->supply);

	innolux->enable_gpio = devm_gpiod_get_optional(dev, "enable",
						       GPIOD_OUT_HIGH);
	if (IS_ERR(innolux->enable_gpio)) {
		err = PTR_ERR(innolux->enable_gpio);
		dev_err(dev, "failed to request GPIO: %d\n", err);
		return err;
	}

	np = of_parse_phandle(dev->of_node, "backlight", 0);
	if (np) {
		innolux->backlight = of_find_backlight_by_node(np);
		of_node_put(np);

		if (!innolux->backlight)
			return -EPROBE_DEFER;
	}

	drm_panel_init(&innolux->base);
	innolux->base.funcs = &innolux_panel_funcs;
	innolux->base.dev = &innolux->link->dev;

	err = drm_panel_add(&innolux->base);
	if (err < 0)
		goto put_backlight;

	return 0;

put_backlight:
	if (innolux->backlight)
		put_device(&innolux->backlight->dev);

	return err;
}

static void innolux_panel_del(struct innolux_panel *innolux)
{
	if (innolux->base.dev)
		drm_panel_remove(&innolux->base);

	if (innolux->backlight)
		put_device(&innolux->backlight->dev);
}

static int innolux_panel_probe(struct mipi_dsi_device *dsi)
{
	struct innolux_panel *innolux;
	int err;

	dsi->lanes = 4;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_SYNC_PULSE |
			  MIPI_DSI_MODE_LPM;

	innolux = devm_kzalloc(&dsi->dev, sizeof(*innolux), GFP_KERNEL);
	if (!innolux)
		return -ENOMEM;

	mipi_dsi_set_drvdata(dsi, innolux);

	innolux->link = dsi;

	err = innolux_panel_add(innolux);
	if (err < 0)
		return err;

	err = mipi_dsi_attach(dsi);
	return err;
}

static int innolux_panel_remove(struct mipi_dsi_device *dsi)
{
	struct innolux_panel *innolux = mipi_dsi_get_drvdata(dsi);
	int err;

	err = innolux_panel_unprepare(&innolux->base);
	if (err < 0)
		dev_err(&dsi->dev, "failed to unprepare panel: %d\n", err);

	err = innolux_panel_disable(&innolux->base);
	if (err < 0)
		dev_err(&dsi->dev, "failed to disable panel: %d\n", err);

	err = mipi_dsi_detach(dsi);
	if (err < 0)
		dev_err(&dsi->dev, "failed to detach from DSI host: %d\n", err);

	drm_panel_detach(&innolux->base);
	innolux_panel_del(innolux);

	return 0;
}

static void innolux_panel_shutdown(struct mipi_dsi_device *dsi)
{
	struct innolux_panel *innolux = mipi_dsi_get_drvdata(dsi);

	innolux_panel_unprepare(&innolux->base);
	innolux_panel_disable(&innolux->base);
}

static struct mipi_dsi_driver innolux_panel_driver = {
	.driver = {
		.name = "panel-innolux-p079zcz",
		.of_match_table = innolux_of_match,
	},
	.probe = innolux_panel_probe,
	.remove = innolux_panel_remove,
	.shutdown = innolux_panel_shutdown,
};
module_mipi_dsi_driver(innolux_panel_driver);

MODULE_AUTHOR("Chris Zhong <zyw@rock-chips.com>");
MODULE_DESCRIPTION("Innolux P079ZCZ panel driver");
MODULE_LICENSE("GPL v2");
