/*
 * Copyright (c) 2015 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/backlight.h>
#include <drm/drmP.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_panel.h>

#include <linux/gpio/consumer.h>
#include <linux/regulator/consumer.h>

#include <video/mipi_display.h>
#include <video/of_videomode.h>
#include <video/videomode.h>

#include <linux/backlight.h>
#include <linux/module.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/regulator/consumer.h>

/* enable this to check panel self -bist pattern */
/* #define PANEL_BIST_PATTERN */

/* option function to read data from some panel address */
/* #define PANEL_SUPPORT_READBACK */

static const char * const regulator_names[] = {
	"vio18",
	"vio28"
};

struct tpv {
	struct device *dev;
	struct drm_panel panel;
	struct backlight_device *backlight;
	struct regulator_bulk_data supplies[ARRAY_SIZE(regulator_names)];
	struct gpio_desc *reset_gpio;

	bool prepared;
	bool enabled;

	int error;
};

#define tpv_dcs_write_seq(ctx, seq...) \
({\
	const u8 d[] = { seq };\
	BUILD_BUG_ON_MSG(ARRAY_SIZE(d) > 64, "DCS sequence too big for stack");\
	tpv_dcs_write(ctx, d, ARRAY_SIZE(d));\
})

#define tpv_dcs_write_seq_static(ctx, seq...) \
({\
	static const u8 d[] = { seq };\
	tpv_dcs_write(ctx, d, ARRAY_SIZE(d));\
})

static inline struct tpv *panel_to_tpv(struct drm_panel *panel)
{
	return container_of(panel, struct tpv, panel);
}

#ifdef PANEL_SUPPORT_READBACK
static int tpv_dcs_read(struct tpv *ctx, u8 cmd, void *data, size_t len)
{
	struct mipi_dsi_device *dsi = to_mipi_dsi_device(ctx->dev);
	ssize_t ret;

	if (ctx->error < 0)
		return 0;

	ret = mipi_dsi_dcs_read(dsi, cmd, data, len);
	if (ret < 0) {
		dev_err(ctx->dev, "error %d reading dcs seq:(%#x)\n", ret, cmd);
		ctx->error = ret;
	}

	return ret;
}

static void tpv_panel_get_data(struct tpv *ctx)
{
	u8 buffer[3] = {0};
	static int ret;

	if (ret == 0) {
		ret = tpv_dcs_read(ctx,  0x0A, buffer, 1);
		dev_info(ctx->dev, "return %d data(0x%08x) to dsi engine\n",
			 ret, buffer[0] | (buffer[1] << 8));
	}
}
#endif

static void tpv_dcs_write(struct tpv *ctx, const void *data, size_t len)
{
	struct mipi_dsi_device *dsi = to_mipi_dsi_device(ctx->dev);
	ssize_t ret;

//	return;
	pr_info("%s+\n", __func__);

	if (ctx->error < 0)
		return;

	ret = mipi_dsi_dcs_write_buffer(dsi, data, len);
	if (ret < 0) {
		dev_err(ctx->dev, "error %zd writing dcs seq: %ph\n",
		ret, data);
		//ctx->error = ret;
	}
	pr_info("%s-\n", __func__);
}

static void tpv_panel_init(struct tpv *ctx)
{
	pr_info("%s+\n", __func__);

	tpv_dcs_write_seq_static(ctx, 0x00, 0x00);
	tpv_dcs_write_seq_static(ctx, 0xFF, 0x19, 0x01, 0x01, 0x00);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x80);
	tpv_dcs_write_seq_static(ctx, 0xFF, 0x19, 0x01);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x00);
	tpv_dcs_write_seq_static(ctx, 0x1C, 0x33);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xA0);
	tpv_dcs_write_seq_static(ctx, 0xC1, 0xE8);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xA7);
	tpv_dcs_write_seq_static(ctx, 0xC1, 0x00);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x90);
	tpv_dcs_write_seq_static(ctx, 0xC0, 0x00, 0x2F, 0x00, 0x00, 0x00, 0x01);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xC0);
	tpv_dcs_write_seq_static(ctx, 0xC0, 0x00, 0x2F, 0x00, 0x00, 0x00, 0x01);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x9A);
	tpv_dcs_write_seq_static(ctx, 0xC0, 0x1E);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xAC);
	tpv_dcs_write_seq_static(ctx, 0xC0, 0x06);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xDC);
	tpv_dcs_write_seq_static(ctx, 0xC0, 0x06);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x81);
	tpv_dcs_write_seq_static(ctx, 0xA5, 0x06);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x82);
	tpv_dcs_write_seq_static(ctx, 0xC4, 0xF0);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x92);
	tpv_dcs_write_seq_static(ctx, 0xE9, 0x00);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x90);
	tpv_dcs_write_seq_static(ctx, 0xF3, 0x01);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x82);
	tpv_dcs_write_seq_static(ctx, 0xA5, 0x1F);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x93);
	tpv_dcs_write_seq_static(ctx, 0xC5, 0x19);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x95);
	tpv_dcs_write_seq_static(ctx, 0xC5, 0x28);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x97);
	tpv_dcs_write_seq_static(ctx, 0xC5, 0x18);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x99);
	tpv_dcs_write_seq_static(ctx, 0xC5, 0x23);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x9B);
	tpv_dcs_write_seq_static(ctx, 0xC5, 0x44, 0x40);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x00);
	tpv_dcs_write_seq_static(ctx, 0xD9, 0x00, 0xBA);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x00);
	tpv_dcs_write_seq_static(ctx, 0xD8, 0x1B, 0x1B);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xB3);
	tpv_dcs_write_seq_static(ctx, 0xC0, 0xCC);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xBC);
	tpv_dcs_write_seq_static(ctx, 0xC0, 0x00);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x84);
	tpv_dcs_write_seq_static(ctx, 0xC4, 0x22);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x94);
	tpv_dcs_write_seq_static(ctx, 0xC1, 0x84);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x98);
	tpv_dcs_write_seq_static(ctx, 0xC1, 0x74);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x80);
	tpv_dcs_write_seq_static(ctx, 0xC4, 0x38);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xCD);
	tpv_dcs_write_seq_static(ctx, 0xF5, 0x19);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xDB);
	tpv_dcs_write_seq_static(ctx, 0xF5, 0x19);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xF5);
	tpv_dcs_write_seq_static(ctx, 0xC1, 0x40);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xB9);
	tpv_dcs_write_seq_static(ctx, 0xC0, 0x11);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x8D);
	tpv_dcs_write_seq_static(ctx, 0xF5, 0x20);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x80);
	tpv_dcs_write_seq_static(ctx, 0xC0, 0x00, 0x86, 0x00, 0x0A, 0x0A, 0x00, 0x86, 0x0A, 0x0A, 0x00, 0x86, 0x00, 0x0A, 0x0A);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xF0);
	tpv_dcs_write_seq_static(ctx, 0xC3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xA0);
	tpv_dcs_write_seq_static(ctx, 0xC0, 0x00, 0x00, 0x03, 0x00, 0x00, 0x1E, 0x06);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xD0);
	tpv_dcs_write_seq_static(ctx, 0xC0, 0x00, 0x00, 0x03, 0x00, 0x00, 0x1E, 0x06);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x90);
	tpv_dcs_write_seq_static(ctx, 0xC2, 0x84, 0x01, 0x3B, 0x40);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xB0);
	tpv_dcs_write_seq_static(ctx, 0xC2, 0x02, 0x01, 0x45, 0x43, 0x02, 0x01, 0x45, 0x43);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x80);
	tpv_dcs_write_seq_static(ctx, 0xC3, 0x84, 0x08, 0x03, 0x00, 0x02, 0x89, 0x82, 0x08, 0x03, 0x00, 0x02, 0x89);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x90);
	tpv_dcs_write_seq_static(ctx, 0xC3, 0x83, 0x08, 0x03, 0x00, 0x02, 0x89, 0x81, 0x08, 0x03, 0x00, 0x02, 0x89);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x80);
	tpv_dcs_write_seq_static(ctx, 0xCC, 0x09, 0x0D, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x0E, 0x28, 0x28, 0x28, 0x28);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x90);
	tpv_dcs_write_seq_static(ctx, 0xCC, 0x0D, 0x09, 0x14, 0x13, 0x12, 0x11, 0x15, 0x16, 0x17, 0x18, 0x0E, 0x28, 0x28, 0x28, 0x28);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xA0);
	tpv_dcs_write_seq_static(ctx, 0xCC, 0x1D, 0x1E, 0x1F, 0x19, 0x1A, 0x1B, 0x1C, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xB0);
	tpv_dcs_write_seq_static(ctx, 0xCC, 0x01, 0x02, 0x03, 0x05, 0x06, 0x07, 0x04, 0x08);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xC0);
	tpv_dcs_write_seq_static(ctx, 0xCC, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x77);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xD0);
	tpv_dcs_write_seq_static(ctx, 0xCC, 0xFF, 0x0F, 0x30, 0xC0, 0x0F, 0x30, 0x00, 0x00, 0x33, 0x03, 0x00, 0x77);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xDE);
	tpv_dcs_write_seq_static(ctx, 0xCC, 0x00);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x80);
	tpv_dcs_write_seq_static(ctx, 0xCB, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x30, 0x00, 0x00, 0x00, 0x00);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x90);
	tpv_dcs_write_seq_static(ctx, 0xCB, 0x30, 0x00, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xA0);
	tpv_dcs_write_seq_static(ctx, 0xCB, 0x15, 0x15, 0x05, 0xF5, 0x05, 0xF5, 0x00, 0x00, 0x00, 0x00, 0x15, 0x00, 0x00, 0x00, 0x00);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xB0);
	tpv_dcs_write_seq_static(ctx, 0xCB, 0x00, 0x01, 0xFD, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xC0);
	tpv_dcs_write_seq_static(ctx, 0xCB, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x77, 0x77);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xD0);
	tpv_dcs_write_seq_static(ctx, 0xCB, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x77, 0x77);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xE0);
	tpv_dcs_write_seq_static(ctx, 0xCB, 0x00, 0x00, 0x00, 0x01, 0x01, 0x01, 0x77, 0x77);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xF0);
	tpv_dcs_write_seq_static(ctx, 0xCB, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x77, 0x77);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x80);
	tpv_dcs_write_seq_static(ctx, 0xCD, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x01, 0x12, 0x11, 0x03, 0x04, 0x0B, 0x17);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x90);
	tpv_dcs_write_seq_static(ctx, 0xCD, 0x3D, 0x02, 0x3D, 0x25, 0x25, 0x25, 0x1F, 0x20, 0x21, 0x25, 0x25);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xA0);
	tpv_dcs_write_seq_static(ctx, 0xCD, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x3F, 0x01, 0x12, 0x11, 0x05, 0x06, 0x0B, 0x17);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xB0);
	tpv_dcs_write_seq_static(ctx, 0xCD, 0x17, 0x02, 0x3D, 0x25, 0x25, 0x25, 0x1F, 0x20, 0x21, 0x25, 0x25);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x00);
	tpv_dcs_write_seq_static(ctx, 0xE1, 0x56, 0x56, 0x59, 0x60, 0x64, 0x67, 0x6d, 0x79, 0x7e, 0x8c, 0x93, 0x99,
				0x62, 0x5e, 0x5e, 0x4f, 0x3e, 0x2f, 0x24, 0x1d, 0x16, 0x0c, 0x08, 0x04);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x00);
	tpv_dcs_write_seq_static(ctx, 0xE2, 0x56, 0x56, 0x59, 0x60, 0x64, 0x67, 0x6d, 0x79, 0x7e, 0x8c, 0x93, 0x99,
				0x62, 0x5e, 0x5a, 0x4b, 0x3e, 0x2f, 0x24, 0x1d, 0x16, 0x0c, 0x08, 0x04);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x00);
	tpv_dcs_write_seq_static(ctx, 0xE3, 0x53, 0x56, 0x58, 0x5c, 0x61, 0x65, 0x6c, 0x77, 0x7c, 0x8b, 0x93, 0x99,
				0x62, 0x5e, 0x5d, 0x4f, 0x3e, 0x2e, 0x24, 0x1d, 0x16, 0x0c, 0x07, 0x04);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x00);
	tpv_dcs_write_seq_static(ctx, 0xE4, 0x53, 0x56, 0x58, 0x5c, 0x61, 0x65, 0x6c, 0x77, 0x7c, 0x8b, 0x93, 0x99,
				0x62, 0x5e, 0x59, 0x4b, 0x3e, 0x2e, 0x24, 0x1d, 0x16, 0x0c, 0x07, 0x04);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x00);
	tpv_dcs_write_seq_static(ctx, 0xE5, 0x20, 0x22, 0x29, 0x35, 0x3f, 0x45, 0x51, 0x63, 0x6e, 0x81, 0x8c, 0x95,
				0x64, 0x5f, 0x5e, 0x4e, 0x3e, 0x2e, 0x24, 0x1d, 0x16, 0x0c, 0x07, 0x04);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x00);
	tpv_dcs_write_seq_static(ctx, 0xE6, 0x20, 0x22, 0x29, 0x35, 0x3f, 0x45, 0x51, 0x63, 0x6e, 0x81, 0x8c, 0x95,
				0x64, 0x5f, 0x5a, 0x4a, 0x3e, 0x2e, 0x24, 0x1d, 0x16, 0x0c, 0x07, 0x04);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xD4);
	tpv_dcs_write_seq_static(ctx, 0xC3, 0x01, 0x01, 0x01, 0x01);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xF7);
	tpv_dcs_write_seq_static(ctx, 0xC3, 0x03, 0x1B, 0x00, 0x00);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xF2);
	tpv_dcs_write_seq_static(ctx, 0xC1, 0x80, 0x0F, 0x0F);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xC2);
	tpv_dcs_write_seq_static(ctx, 0xC5, 0x12);
	tpv_dcs_write_seq_static(ctx, 0x00, 0xA8);
	tpv_dcs_write_seq_static(ctx, 0xC4, 0x11);
	tpv_dcs_write_seq_static(ctx, 0x00, 0x00);
	tpv_dcs_write_seq_static(ctx, 0xFF, 0xFF, 0xFF, 0xFF);

	tpv_dcs_write_seq_static(ctx, 0x11);
	msleep(120);

	tpv_dcs_write_seq_static(ctx, 0x29);
	msleep(150);
	
//	tpv_dcs_write_seq_static(ctx, 0x2a, 0, 0, 4, 0x37);
//	tpv_dcs_write_seq_static(ctx, 0x2b, 0, 0, 7, 0x7f);
//	tpv_dcs_write_seq_static(ctx, 0x2c, 00);

//	msleep(150);

	pr_info("%s-\n", __func__);
}

static int tpv_disable(struct drm_panel *panel)
{
	struct tpv *ctx = panel_to_tpv(panel);

	if (!ctx->enabled)
		return 0;

	if (ctx->backlight) {
		ctx->backlight->props.power = FB_BLANK_POWERDOWN;
		backlight_update_status(ctx->backlight);
	}

	ctx->enabled = false;

	return 0;
}

static int tpv_unprepare(struct drm_panel *panel)
{
	struct tpv *ctx = panel_to_tpv(panel);
	//int ret;

	if (!ctx->prepared)
		return 0;

	tpv_dcs_write_seq_static(ctx, MIPI_DCS_SET_DISPLAY_OFF);
	tpv_dcs_write_seq_static(ctx, MIPI_DCS_ENTER_SLEEP_MODE);
	msleep(120);

	gpiod_set_value(ctx->reset_gpio, 0);

	//ret = regulator_bulk_disable(ARRAY_SIZE(ctx->supplies), ctx->supplies);
	//if (ret < 0)
	//	dev_err(ctx->dev, "regulator disable failed, %d\n", ret);

	ctx->error = 0;
	ctx->prepared = false;

	return 0;
}

static int tpv_prepare(struct drm_panel *panel)
{
	struct tpv *ctx = panel_to_tpv(panel);
	int ret;

	pr_info("%s+\n", __func__);

	if (ctx->prepared)
		return 0;

	//ret = regulator_bulk_enable(ARRAY_SIZE(ctx->supplies), ctx->supplies);
	//if (ret < 0) {
	//	dev_err(ctx->dev, "regulator enable failed, %d\n", ret);
	//	return ret;
	//}

	gpiod_set_value(ctx->reset_gpio, 1);

	gpiod_set_value(ctx->reset_gpio, 0);
	msleep(100);
	gpiod_set_value(ctx->reset_gpio, 1);
	msleep(100);

	tpv_panel_init(ctx);

	ret = ctx->error;
	if (ret < 0)
		tpv_unprepare(panel);

	ctx->prepared = true;

#ifdef PANEL_SUPPORT_READBACK
	tpv_panel_get_data(ctx);
#endif
	pr_info("%s-\n", __func__);

	return ret;
}

static int tpv_enable(struct drm_panel *panel)
{
	struct tpv *ctx = panel_to_tpv(panel);

	pr_info("%s+\n", __func__);

	if (ctx->enabled)
		return 0;

	if (ctx->backlight) {
		ctx->backlight->props.power = FB_BLANK_UNBLANK;
		backlight_update_status(ctx->backlight);
	}

	ctx->enabled = true;

	pr_info("%s-\n", __func__);

	return 0;
}

static const struct drm_display_mode default_mode = {
	.clock = 135930,
	.hdisplay = 1080,
	.hsync_start = 1080 + 40,
	.hsync_end = 1080 + 40 + 10,
	.htotal = 1080 + 40 + 10 + 20,
	.vdisplay = 1920,
	.vsync_start = 1920 + 620,
	.vsync_end = 1920 + 620 + 2,
	.vtotal = 1920 + 620 + 2 + 8,
	.vrefresh = 60,
};

struct panel_desc {
	const struct drm_display_mode *modes;
	unsigned int num_modes;

	unsigned int bpc;

	struct {
		unsigned int width;
		unsigned int height;
	} size;

	/**
	 * @prepare: the time (in milliseconds) that it takes for the panel to
	 *           become ready and start receiving video data
	 * @enable: the time (in milliseconds) that it takes for the panel to
	 *          display the first valid frame after starting to receive
	 *          video data
	 * @disable: the time (in milliseconds) that it takes for the panel to
	 *           turn the display off (no content is visible)
	 * @unprepare: the time (in milliseconds) that it takes for the panel
	 *             to power itself down completely
	 */
	struct {
		unsigned int prepare;
		unsigned int enable;
		unsigned int disable;
		unsigned int unprepare;
	} delay;
};

static int tpv_get_modes(struct drm_panel *panel)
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
	mode->type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED;
	drm_mode_probed_add(panel->connector, mode);

	panel->connector->display_info.width_mm = 75;
	panel->connector->display_info.height_mm = 133;

	return 1;
}

static const struct drm_panel_funcs tpv_drm_funcs = {
	.disable = tpv_disable,
	.unprepare = tpv_unprepare,
	.prepare = tpv_prepare,
	.enable = tpv_enable,
	.get_modes = tpv_get_modes,
};

static int tpv_probe(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	struct tpv *ctx;
	struct device_node *backlight;
	int ret;//, i;

	pr_info("%s+\n", __func__);
	ctx = devm_kzalloc(dev, sizeof(struct tpv), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;

	mipi_dsi_set_drvdata(dsi, ctx);

	ctx->dev = dev;
	dsi->lanes = 4;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_SYNC_PULSE
			  | MIPI_DSI_MODE_LPM | MIPI_DSI_CLOCK_NON_CONTINUOUS;

	//for (i = 0; i < ARRAY_SIZE(ctx->supplies); i++)
	//	ctx->supplies[i].supply = regulator_names[i];

	//ret = devm_regulator_bulk_get(dev, ARRAY_SIZE(ctx->supplies),
	//			      ctx->supplies);
	//if (ret < 0) {
	//	dev_err(dev, "failed to init regulator, ret=%d\n", ret);
	//	return ret;
	//}

	ctx->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(ctx->reset_gpio)) {
		ret = PTR_ERR(ctx->reset_gpio);
		dev_err(dev, "cannot get reset-gpios %d\n", ret);
		return ret;
	}

	backlight = of_parse_phandle(dev->of_node, "backlight", 0);
	if (backlight) {
		ctx->backlight = of_find_backlight_by_node(backlight);
		of_node_put(backlight);

		if (!ctx->backlight)
			return -EPROBE_DEFER;
	}

	ctx->prepared = false;

	drm_panel_init(&ctx->panel);
	ctx->panel.dev = dev;
	ctx->panel.funcs = &tpv_drm_funcs;

	ret = drm_panel_add(&ctx->panel);
	if (ret < 0)
		return ret;

	ret = mipi_dsi_attach(dsi);
	if (ret < 0) {
		dev_err(dev, "cannot mipi_dsi_attach %d\n", ret);
		drm_panel_remove(&ctx->panel);
	}
	pr_info("%s-\n", __func__);

	return ret;
}

static int tpv_remove(struct mipi_dsi_device *dsi)
{
	struct tpv *ctx = mipi_dsi_get_drvdata(dsi);

	mipi_dsi_detach(dsi);
	drm_panel_remove(&ctx->panel);

	return 0;
}

static const struct of_device_id tpv_of_match[] = {
	{ .compatible = "tpv,ph060pb16a", },
	{ }
};

MODULE_DEVICE_TABLE(of, tpv_of_match);

static struct mipi_dsi_driver tpv_driver = {
	.probe = tpv_probe,
	.remove = tpv_remove,
	.driver = {
		.name = "panel-tpv-ph060pb16a",
		.owner = THIS_MODULE,
		.of_match_table = tpv_of_match,
	},
};

module_mipi_dsi_driver(tpv_driver);

MODULE_AUTHOR("Jitao Shi <jitao.shi@mediatek.com>");
MODULE_DESCRIPTION("TPV PH060PB16A Panel Driver");
MODULE_LICENSE("GPL v2");

