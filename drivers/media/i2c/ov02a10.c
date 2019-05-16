// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2019 MediaTek Inc.

#include <linux/clk.h>
#include <linux/device.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>
#include <media/media-entity.h>
#include <media/v4l2-async.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-subdev.h>

#define CHIP_ID                                         0x2509
#define OV02A10_REG_CHIP_ID_H                           0x02
#define OV02A10_REG_CHIP_ID_L                           0x03
#define OV02A10_ID(_msb, _lsb)                          ((_msb) << 8 | (_lsb))

/* bit[1] vertical upside down */
/* bit[0] horizontal mirror */
#define OV02A10_REG_UPDOWN_MIRROR                       0x3f
#define OV02A10_REG_UPDOWN_MODE                         BIT(1)
#define OV02A10_REG_MIRROR_MODE                         BIT(0)

#define REG_PAGE_SWITCH                                 0xfd
#define REG_GLOBAL_EFFECTIVE                            0x01
#define REG_ENABLE                                      BIT(0)

#define REG_SC_CTRL_MODE                                0xac
#define SC_CTRL_MODE_STANDBY                            0x00
#define SC_CTRL_MODE_STREAMING                          0x01

#define OV02A10_REG_EXPOSURE_H                          0x03
#define OV02A10_REG_EXPOSURE_L                          0x04
#define	OV02A10_EXPOSURE_MIN                            4
#define	OV02A10_EXPOSURE_STEP                           1

#define OV02A10_REG_VTS_H                               0x05
#define OV02A10_REG_VTS_L                               0x06
#define OV02A10_VTS_MAX                                 0x209f
#define OV02A10_VTS_MIN                                 0x04cf

#define OV02A10_REG_GAIN                                0x24
#define OV02A10_GAIN_MIN                                0x10
#define OV02A10_GAIN_MAX                                0xf8
#define OV02A10_GAIN_STEP                               0x01
#define OV02A10_GAIN_DEFAULT                            0x40

#define OV02A10_REG_TEST_PATTERN                        0x0d

#define REG_NULL                                        0xFF

#define OV02A10_LANES                                   1
#define OV02A10_BITS_PER_SAMPLE                         10

static const char * const ov02a10_supply_names[] = {
	"dovdd",	/* Digital I/O power */
	"avdd",		/* Analog power */
	"dvdd",		/* Digital core power */
};

#define OV02A10_NUM_SUPPLIES ARRAY_SIZE(ov02a10_supply_names)

struct regval {
	u16 addr;
	u8 val;
};

struct ov02a10_mode {
	u32 width;
	u32 height;
	u32 exp_def;
	u32 hts_def;
	u32 vts_def;
	const struct regval *reg_list;
};

struct ov02a10 {
	struct clk		*xvclk;
	struct gpio_desc	*pwdn_gpio;
	struct gpio_desc	*reset_gpio;
	struct regulator_bulk_data supplies[OV02A10_NUM_SUPPLIES];

	bool			streaming;
	bool			upside_down;

	/*
	 * Serialize control access, get/set format, get selection
	 * and start streaming.
	 */
	struct mutex		mutex;
	struct v4l2_subdev	subdev;
	struct media_pad	pad;
	struct v4l2_ctrl	*anal_gain;
	struct v4l2_ctrl	*exposure;
	struct v4l2_ctrl	*hblank;
	struct v4l2_ctrl	*vblank;
	struct v4l2_ctrl	*hflip;
	struct v4l2_ctrl	*vflip;
	struct v4l2_ctrl	*test_pattern;
	struct v4l2_mbus_framefmt	fmt;
	struct v4l2_ctrl_handler ctrl_handler;

	const struct ov02a10_mode *cur_mode;
};

#define to_ov02a10(sd) container_of(sd, struct ov02a10, subdev)

static const int ov02a10_hv_flip_bayer_order[] = {
	MEDIA_BUS_FMT_SBGGR10_1X10,
	MEDIA_BUS_FMT_SGRBG10_1X10,
	MEDIA_BUS_FMT_SGBRG10_1X10,
	MEDIA_BUS_FMT_SRGGB10_1X10,
};

/* test pattern output */
static const struct regval ov02a10_test_pattern_regs[] = {
	{0xfd, 0x01},
	{0x0d, 0x00},
	{0xb6, 0x01},
	{0x01, 0x01},
	{0xfd, 0x01},
	{0xac, 0x01},
	{REG_NULL, 0x00}
};

/*
 * Xclk 24Mhz
 * Pclk 39Mhz
 * linelength 934(0x3a6)
 * framelength 1390(0x56E)
 * grabwindow_width 1600
 * grabwindow_height 1200
 * max_framerate 30fps
 * mipi_datarate per lane 780Mbps
 */
static const struct regval ov02a10_1600x1200_regs[] = {
	{0xfd, 0x01},
	{0xac, 0x00},
	{0xfd, 0x00},
	{0x2f, 0x29},
	{0x34, 0x00},
	{0x35, 0x21},
	{0x30, 0x15},
	{0x33, 0x01},
	{0xfd, 0x01},
	{0x44, 0x00},
	{0x2a, 0x4c},
	{0x2b, 0x1e},
	{0x2c, 0x60},
	{0x25, 0x11},
	{0x03, 0x01},
	{0x04, 0xae},
	{0x09, 0x00},
	{0x0a, 0x02},
	{0x06, 0xa6},
	{0x31, 0x00},
	{0x24, 0x40},
	{0x01, 0x01},
	{0xfb, 0x73},
	{0xfd, 0x01},
	{0x16, 0x04},
	{0x1c, 0x09},
	{0x21, 0x42},
	{0x12, 0x04},
	{0x13, 0x10},
	{0x11, 0x40},
	{0x33, 0x81},
	{0xd0, 0x00},
	{0xd1, 0x01},
	{0xd2, 0x00},
	{0x50, 0x10},
	{0x51, 0x23},
	{0x52, 0x20},
	{0x53, 0x10},
	{0x54, 0x02},
	{0x55, 0x20},
	{0x56, 0x02},
	{0x58, 0x48},
	{0x5d, 0x15},
	{0x5e, 0x05},
	{0x66, 0x66},
	{0x68, 0x68},
	{0x6b, 0x00},
	{0x6c, 0x00},
	{0x6f, 0x40},
	{0x70, 0x40},
	{0x71, 0x0a},
	{0x72, 0xf0},
	{0x73, 0x10},
	{0x75, 0x80},
	{0x76, 0x10},
	{0x84, 0x00},
	{0x85, 0x10},
	{0x86, 0x10},
	{0x87, 0x00},
	{0x8a, 0x22},
	{0x8b, 0x22},
	{0x19, 0xf1},
	{0x29, 0x01},
	{0xfd, 0x01},
	{0x9d, 0x96},
	{0xa0, 0x29},
	{0xa1, 0x05},
	{0xad, 0x62},
	{0xae, 0x00},
	{0xaf, 0x85},
	{0xb1, 0x01},
	{0x8e, 0x06},
	{0x8f, 0x40},
	{0x90, 0x04},
	{0x91, 0xb0},
	{0x45, 0x01},
	{0x46, 0x00},
	{0x47, 0x6c},
	{0x48, 0x03},
	{0x49, 0x8b},
	{0x4a, 0x00},
	{0x4b, 0x07},
	{0x4c, 0x04},
	{0x4d, 0xb7},
	{0xf0, 0x40},
	{0xf1, 0x40},
	{0xf2, 0x40},
	{0xf3, 0x40},
	{0x3f, 0x00},
	{0xfd, 0x01},
	{0x05, 0x00},
	{0x06, 0xa6},
	{0xfd, 0x01},
	{REG_NULL, 0x00}
};

#define OV02A10_LINK_FREQ_390MHZ		390000000
static const s64 link_freq_menu_items[] = {
	OV02A10_LINK_FREQ_390MHZ
};

static const char * const ov02a10_test_pattern_menu[] = {
	"Disabled",
	"Color Bar",
};

static const struct ov02a10_mode supported_modes[] = {
	{
		.width = 1600,
		.height = 1200,
		.exp_def = 0x01ae,
		.hts_def = 0x03a6,
		.vts_def = 0x056e,
		.reg_list = ov02a10_1600x1200_regs,
	},
};

/* write a register */
static int ov02a10_write_reg(struct ov02a10 *ov02a10, u8 addr, u8 val)
{
	struct i2c_client *client = v4l2_get_subdevdata(&ov02a10->subdev);
	u8 buf[2] = {addr, val};
	int ret;

	ret = i2c_master_send(client, buf, 2);

	if (ret != 2) {
		dev_err(&client->dev, "%s: error: reg=%x, val=%x\n",
			__func__, addr, val);
		return -EIO;
	}

	return 0;
}

static int ov02a10_write_array(struct ov02a10 *ov02a10,
			       const struct regval *regs)
{
	struct i2c_client *client = v4l2_get_subdevdata(&ov02a10->subdev);
	u32 i;
	int ret;

	for (i = 0; regs[i].addr != REG_NULL; i++) {
		ret = ov02a10_write_reg(ov02a10, regs[i].addr, regs[i].val);
		if (ret < 0) {
			dev_err_ratelimited(&client->dev, "failed to write reg 0x%02x. error = %d", regs[i].addr, ret);
			return ret;
		}
	}

	return 0;
}

/* read a register */
static int ov02a10_read_reg(struct ov02a10 *ov02a10, u8 reg, u8 *val)
{
	struct i2c_client *client = v4l2_get_subdevdata(&ov02a10->subdev);
	u8 data = reg;
	struct i2c_msg msg = {
		.addr	= client->addr,
		.flags	= 0,
		.len	= 1,
		.buf	= &data,
	};
	int ret;

	ret = i2c_transfer(client->adapter, &msg, 1);
	if (ret < 0) {
		dev_err(&client->dev, "i2c_transfer failed, ret %d\n", ret);
		goto err;
	}

	msg.flags = I2C_M_RD;
	ret = i2c_transfer(client->adapter, &msg, 1);
	if (ret < 0) {
		dev_err(&client->dev, "i2c_transfer --I2C_M_RD failed, \
			ret %d\n", ret);
		goto err;
	}

	*val = data;
	return 0;

err:
	dev_err(&client->dev, "Failed reading register 0x%02x!\n", reg);
	return ret;
}

static int ov02a10_mod_reg(struct ov02a10 *ov02a10, u16 reg,
			   u8 mask, u8 val)
{
	struct i2c_client *client = v4l2_get_subdevdata(&ov02a10->subdev);
	u8 read_val;
	int ret;

	ret = ov02a10_read_reg(ov02a10, reg, &read_val);
	if (ret)
		return ret;

	dev_info(&client->dev, "reading register 0x%02x, val: 0x%02x!\n", reg, read_val);

	read_val &= ~mask;
	val &= mask;
	val |= read_val;

	dev_info(&client->dev, "writing register 0x%02x, val: 0x%02x!\n", reg, val);

	ret = ov02a10_write_reg(ov02a10, reg, val);
	if (ret)
		return ret;

	dev_info(&client->dev, "%s hv_flip %d--%d/%d\n", __func__, val,
		(val & OV02A10_REG_UPDOWN_MODE), (val & OV02A10_REG_MIRROR_MODE));

	ov02a10->fmt.code = ov02a10_hv_flip_bayer_order[val];

	return 0;
}

static void ov02a10_fill_fmt(const struct ov02a10_mode *mode,
			     struct v4l2_mbus_framefmt *fmt)
{
	pr_info("ov02a10_fill_fmt\n");

	fmt->width = mode->width;
	fmt->height = mode->height;
	fmt->field = V4L2_FIELD_NONE;
}

static int ov02a10_set_fmt(struct v4l2_subdev *sd,
			   struct v4l2_subdev_pad_config *cfg,
			   struct v4l2_subdev_format *fmt)
{
	struct ov02a10 *ov02a10 = to_ov02a10(sd);
	struct v4l2_mbus_framefmt *mbus_fmt = &fmt->format;

	pr_info("ov02a10_set_fmt\n");

	/* only one mode supported for now */
	mutex_lock(&ov02a10->mutex);
	mbus_fmt->code = ov02a10->fmt.code;
	ov02a10_fill_fmt(ov02a10->cur_mode, mbus_fmt);
	ov02a10->fmt = fmt->format;
	mutex_unlock(&ov02a10->mutex);

	return 0;
}

static int ov02a10_get_fmt(struct v4l2_subdev *sd,
			   struct v4l2_subdev_pad_config *cfg,
			   struct v4l2_subdev_format *fmt)
{
	struct ov02a10 *ov02a10 = to_ov02a10(sd);
	struct v4l2_mbus_framefmt *mbus_fmt = &fmt->format;

	pr_info("ov02a10_get_fmt\n");
	mutex_lock(&ov02a10->mutex);
	fmt->format = ov02a10->fmt;
	mbus_fmt->code = ov02a10->fmt.code;
	ov02a10_fill_fmt(ov02a10->cur_mode, mbus_fmt);
	mutex_unlock(&ov02a10->mutex);

	return 0;
}

static int ov02a10_enum_mbus_code(struct v4l2_subdev *sd,
				  struct v4l2_subdev_pad_config *cfg,
				  struct v4l2_subdev_mbus_code_enum *code)
{
	struct ov02a10 *ov02a10 = to_ov02a10(sd);

	pr_info("ov02a10_enum_mbus_code\n");

	if (code->index >= ARRAY_SIZE(supported_modes) || !(code->index))
		return -EINVAL;

	code->code = ov02a10->fmt.code;

	return 0;
}

static int ov02a10_enum_frame_sizes(struct v4l2_subdev *sd,
				    struct v4l2_subdev_pad_config *cfg,
				    struct v4l2_subdev_frame_size_enum *fse)
{
	pr_err("ov02a10_enum_frame_sizes\n");

	if (fse->index >= ARRAY_SIZE(supported_modes) || !(fse->index))
		return -EINVAL;

	fse->code = MEDIA_BUS_FMT_SBGGR10_1X10;

	fse->min_width  = supported_modes[fse->index].width;
	fse->max_width  = supported_modes[fse->index].width;
	fse->max_height = supported_modes[fse->index].height;
	fse->min_height = supported_modes[fse->index].height;

	return 0;
}

static int __ov02a10_power_on(struct ov02a10 *ov02a10)
{
	struct i2c_client *client = v4l2_get_subdevdata(&ov02a10->subdev);
	int ret;
	struct device *dev = &client->dev;

	ret = clk_prepare_enable(ov02a10->xvclk);
	if (ret < 0) {
		dev_err(dev, "Failed to enable xvclk\n");
		return ret;
	}

	/* note: set 0 is high, set 1 is low */
	gpiod_set_value_cansleep(ov02a10->reset_gpio, 1);
	gpiod_set_value_cansleep(ov02a10->pwdn_gpio, 0);

	ret = regulator_bulk_enable(OV02A10_NUM_SUPPLIES, ov02a10->supplies);
	if (ret < 0) {
		dev_err(dev, "Failed to enable regulators\n");
		goto disable_clk;
	}
	msleep(7);

	gpiod_set_value_cansleep(ov02a10->pwdn_gpio, 1);
	msleep(10);

	gpiod_set_value_cansleep(ov02a10->reset_gpio, 0);
	msleep(10);

	return 0;

disable_clk:
	clk_disable_unprepare(ov02a10->xvclk);

	return ret;
}

static void __ov02a10_power_off(struct ov02a10 *ov02a10)
{
	clk_disable_unprepare(ov02a10->xvclk);
	gpiod_set_value_cansleep(ov02a10->reset_gpio, 1);
	gpiod_set_value_cansleep(ov02a10->pwdn_gpio, 1);
	regulator_bulk_disable(OV02A10_NUM_SUPPLIES, ov02a10->supplies);
}

static int __ov02a10_start_stream(struct ov02a10 *ov02a10)
{
	struct i2c_client *client = v4l2_get_subdevdata(&ov02a10->subdev);
	int ret;

	ret = ov02a10_write_array(ov02a10, ov02a10->cur_mode->reg_list);
	if (ret)
		return ret;

	ret = __v4l2_ctrl_handler_setup(ov02a10->subdev.ctrl_handler);
	if (ret) {
		dev_err(&client->dev, "__v4l2_ctrl_handler_setup fail %d\n", ret);
		return ret;
	}

	return ov02a10_write_reg(ov02a10,
				 REG_SC_CTRL_MODE, SC_CTRL_MODE_STREAMING);
}

static int __ov02a10_stop_stream(struct ov02a10 *ov02a10)
{
	return ov02a10_write_reg(ov02a10,
				 REG_SC_CTRL_MODE, SC_CTRL_MODE_STANDBY);
}

static int ov02a10_s_stream(struct v4l2_subdev *sd, int on)
{
	struct ov02a10 *ov02a10 = to_ov02a10(sd);
	struct i2c_client *client = v4l2_get_subdevdata(&ov02a10->subdev);
	int ret;

	dev_dbg(&client->dev, "ov02a10 s_stream-(%d)\n", on);
	mutex_lock(&ov02a10->mutex);

	if (ov02a10->streaming == on)
		goto unlock_and_return;

	if (on) {
		ret = pm_runtime_get_sync(&client->dev);
		if (ret < 0) {
			pm_runtime_put_noidle(&client->dev);
			goto unlock_and_return;
		}

		ret = __ov02a10_start_stream(ov02a10);
		if (ret) {
			v4l2_err(sd, "start stream failed while write regs\n");
			pm_runtime_put(&client->dev);
			goto unlock_and_return;
		}
	} else {
		__ov02a10_stop_stream(ov02a10);
		pm_runtime_put(&client->dev);
	}

	ov02a10->streaming = on;

unlock_and_return:
	mutex_unlock(&ov02a10->mutex);

	return ret;
}

#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
static int ov02a10_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct ov02a10 *ov02a10 = to_ov02a10(sd);
	struct v4l2_mbus_framefmt *try_fmt;

	pr_err("ov02a10_open\n");
	mutex_lock(&ov02a10->mutex);

	try_fmt = v4l2_subdev_get_try_format(sd, fh->pad, 0);
	/* Initialize try_fmt */
	ov02a10->fmt.code = MEDIA_BUS_FMT_SBGGR10_1X10;
	ov02a10_fill_fmt(&supported_modes[0], try_fmt);

	mutex_unlock(&ov02a10->mutex);

	return 0;
}
#endif

static int __maybe_unused ov02a10_runtime_resume(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov02a10 *ov02a10 = to_ov02a10(sd);

	return __ov02a10_power_on(ov02a10);
}

static int __maybe_unused ov02a10_runtime_suspend(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov02a10 *ov02a10 = to_ov02a10(sd);

	if (ov02a10->streaming) {
		__ov02a10_stop_stream(ov02a10);
		ov02a10->streaming = 0;
	}
	__ov02a10_power_off(ov02a10);

	return 0;
}

static const struct dev_pm_ops ov02a10_pm_ops = {
	SET_RUNTIME_PM_OPS(ov02a10_runtime_suspend,
			   ov02a10_runtime_resume, NULL)
};

static int ov02a10_set_ctrl_hflip(struct ov02a10 *ov02a10, int value)
{
	int ret;

	pr_info("enter ov02a10_set_ctrl_hflip, upside_down %d, value %d\n", ov02a10->upside_down, value);

	ret = ov02a10_mod_reg(ov02a10, OV02A10_REG_UPDOWN_MIRROR,
			      BIT(0),
			      (!(value ^ ov02a10->upside_down)) ?
			      BIT(0) : 0);

	if (ret < 0)
		return ret;

	msleep(10);

	return 0;
}

static int ov02a10_set_ctrl_vflip(struct ov02a10 *ov02a10, int value)
{
	int ret;

	pr_info("enter ov02a10_set_ctrl_vflip, upside_down %d, value %d\n", ov02a10->upside_down, value);

	ret = ov02a10_mod_reg(ov02a10, OV02A10_REG_UPDOWN_MIRROR,
			      BIT(1),
			      (!(value ^ ov02a10->upside_down)) ?
			      BIT(1) : 0);

	if (ret < 0)
		return ret;

	return 0;
}

static int ov02a10_set_test_pattern(struct ov02a10 *ov02a10, s32 value)
{
	if (value)
		return ov02a10_write_array(ov02a10,
					   ov02a10_test_pattern_regs);

	return 0;
}

static int ov02a10_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct ov02a10 *ov02a10 = container_of(ctrl->handler,
					     struct ov02a10, ctrl_handler);
	struct i2c_client *client = v4l2_get_subdevdata(&ov02a10->subdev);
	s64 max_expo;
	int ret;

	/* Propagate change of current control to all related controls */
	if (ctrl->id == V4L2_CID_VBLANK) {
		/* Update max exposure while meeting expected vblanking */
		max_expo = ov02a10->cur_mode->height + ctrl->val - 4;
		__v4l2_ctrl_modify_range(ov02a10->exposure,
					 ov02a10->exposure->minimum, max_expo,
					 ov02a10->exposure->step,
					 ov02a10->exposure->default_value);
	}

	if (pm_runtime_get_if_in_use(&client->dev) <= 0)
		return 0;

	switch (ctrl->id) {
	case V4L2_CID_EXPOSURE:
		ret = ov02a10_write_reg(ov02a10, REG_PAGE_SWITCH, REG_ENABLE);
		if (ret < 0)
			return ret;
		ret = ov02a10_write_reg(ov02a10, OV02A10_REG_EXPOSURE_H,
					((ctrl->val >> 8) & 0xFF));
		if (!ret) {
			ret = ov02a10_write_reg(ov02a10, OV02A10_REG_EXPOSURE_L,
						(ctrl->val & 0xFF));
			if (ret < 0)
				return ret;
		}
		ret = ov02a10_write_reg(ov02a10, REG_GLOBAL_EFFECTIVE, REG_ENABLE);
		if (ret < 0)
			return ret;
		break;
	case V4L2_CID_ANALOGUE_GAIN:
		ret = ov02a10_write_reg(ov02a10, REG_PAGE_SWITCH, REG_ENABLE);
		if (ret < 0)
			return ret;
		ret = ov02a10_write_reg(ov02a10, OV02A10_REG_GAIN,
					(ctrl->val & 0xFF));
		if (ret < 0)
			return ret;
		ret = ov02a10_write_reg(ov02a10, REG_GLOBAL_EFFECTIVE, REG_ENABLE);
		if (ret < 0)
			return ret;
		break;
	case V4L2_CID_VBLANK:
		ret = ov02a10_write_reg(ov02a10, REG_PAGE_SWITCH, REG_ENABLE);
		if (ret < 0)
			return ret;
		ret = ov02a10_write_reg(ov02a10, OV02A10_REG_VTS_H,
					(((ctrl->val +
					ov02a10->cur_mode->height - 1224) >> 8)
					& 0xFF));
		if (!ret) {
			ret = ov02a10_write_reg(ov02a10, OV02A10_REG_VTS_L,
						((ctrl->val +
						ov02a10->cur_mode->height -
						1224) & 0xFF));
			if (ret < 0)
				return ret;
		}
		ret = ov02a10_write_reg(ov02a10, REG_GLOBAL_EFFECTIVE, REG_ENABLE);
		if (ret < 0)
			return ret;
		break;
	case V4L2_CID_TEST_PATTERN:
		ret = ov02a10_set_test_pattern(ov02a10, ctrl->val);
		break;
	case V4L2_CID_HFLIP:
		if (ov02a10->streaming)
			return -EBUSY;
		ret = ov02a10_write_reg(ov02a10, REG_PAGE_SWITCH, REG_ENABLE);
		if (ret < 0)
			return ret;

		ret = ov02a10_set_ctrl_hflip(ov02a10, ctrl->val);
		if (ret < 0)
			return ret;
		ret = ov02a10_write_reg(ov02a10, REG_GLOBAL_EFFECTIVE, REG_ENABLE);
		if (ret < 0)
			return ret;
		msleep(5);
		break;
	case V4L2_CID_VFLIP:
		if (ov02a10->streaming)
			return -EBUSY;
		ret = ov02a10_write_reg(ov02a10, REG_PAGE_SWITCH, REG_ENABLE);
		if (ret < 0)
			return ret;

		ret = ov02a10_set_ctrl_vflip(ov02a10, ctrl->val);
		if (ret < 0)
			return ret;
		ret = ov02a10_write_reg(ov02a10, REG_GLOBAL_EFFECTIVE, REG_ENABLE);
		if (ret < 0)
			return ret;
		msleep(5);
		break;
	default:
		dev_warn(&client->dev, "%s Unhandled id:0x%x, val:0x%x\n",
			 __func__, ctrl->id, ctrl->val);
		ret = -EINVAL;
		break;
	};

	pm_runtime_put(&client->dev);

	return ret;
}

static const struct v4l2_subdev_video_ops ov02a10_video_ops = {
	.s_stream = ov02a10_s_stream,
};

static const struct v4l2_subdev_pad_ops ov02a10_pad_ops = {
	.enum_mbus_code = ov02a10_enum_mbus_code,
	.enum_frame_size = ov02a10_enum_frame_sizes,
	.get_fmt = ov02a10_get_fmt,
	.set_fmt = ov02a10_set_fmt,
};

static const struct v4l2_subdev_ops ov02a10_subdev_ops = {
	.video	= &ov02a10_video_ops,
	.pad	= &ov02a10_pad_ops,
};

#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
static const struct v4l2_subdev_internal_ops ov02a10_internal_ops = {
	.open = ov02a10_open,
};
#endif

static const struct v4l2_ctrl_ops ov02a10_ctrl_ops = {
	.s_ctrl = ov02a10_set_ctrl,
};

static int ov02a10_initialize_controls(struct ov02a10 *ov02a10)
{
	struct i2c_client *client = v4l2_get_subdevdata(&ov02a10->subdev);
	const struct ov02a10_mode *mode;
	struct v4l2_ctrl_handler *handler;
	struct v4l2_ctrl *ctrl;
	u64 exposure_max;
	u32 pixel_rate, h_blank;
	int ret;

	handler = &ov02a10->ctrl_handler;
	mode = ov02a10->cur_mode;
	ret = v4l2_ctrl_handler_init(handler, 8);
	if (ret)
		return ret;
	handler->lock = &ov02a10->mutex;

	ctrl = v4l2_ctrl_new_int_menu(handler, NULL, V4L2_CID_LINK_FREQ,
				      0, 0, link_freq_menu_items);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	pixel_rate = (link_freq_menu_items[0] * 2 * OV02A10_LANES) /
		     OV02A10_BITS_PER_SAMPLE;
	v4l2_ctrl_new_std(handler, NULL, V4L2_CID_PIXEL_RATE,
			  0, pixel_rate, 1, pixel_rate);

	h_blank = mode->hts_def - mode->width;
	ov02a10->hblank = v4l2_ctrl_new_std(handler, NULL, V4L2_CID_HBLANK,
					    h_blank, h_blank, 1, h_blank);
	if (ov02a10->hblank)
		ov02a10->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	ov02a10->vblank = v4l2_ctrl_new_std(handler, &ov02a10_ctrl_ops,
					    V4L2_CID_VBLANK, mode->vts_def -
					    mode->height,
					    OV02A10_VTS_MAX - mode->height, 1,
					    mode->vts_def - mode->height);

	exposure_max = mode->vts_def - 4;
	ov02a10->exposure = v4l2_ctrl_new_std(handler, &ov02a10_ctrl_ops,
					      V4L2_CID_EXPOSURE,
					      OV02A10_EXPOSURE_MIN,
					      exposure_max,
					      OV02A10_EXPOSURE_STEP,
					      mode->exp_def);

	ov02a10->anal_gain = v4l2_ctrl_new_std(handler, &ov02a10_ctrl_ops,
					       V4L2_CID_ANALOGUE_GAIN,
					       OV02A10_GAIN_MIN,
					       OV02A10_GAIN_MAX,
					       OV02A10_GAIN_STEP,
					       OV02A10_GAIN_DEFAULT);

	ov02a10->test_pattern =
	   v4l2_ctrl_new_std_menu_items(handler,
					&ov02a10_ctrl_ops,
					V4L2_CID_TEST_PATTERN,
					ARRAY_SIZE(ov02a10_test_pattern_menu) -
					1, 0, 0, ov02a10_test_pattern_menu);

	ov02a10->hflip = v4l2_ctrl_new_std(handler, &ov02a10_ctrl_ops,
		V4L2_CID_HFLIP, 0, 1, 1, 0);

	ov02a10->vflip = v4l2_ctrl_new_std(handler, &ov02a10_ctrl_ops,
		V4L2_CID_VFLIP, 0, 1, 1, 0);

	if (handler->error) {
		ret = handler->error;
		dev_err(&client->dev,
			"Failed to init controls(%d)\n", ret);
		goto err_free_handler;
	}

	ov02a10->subdev.ctrl_handler = handler;

	return 0;

err_free_handler:
	v4l2_ctrl_handler_free(handler);

	return ret;
}

static int ov02a10_check_sensor_id(struct ov02a10 *ov02a10)
{
	struct i2c_client *client = v4l2_get_subdevdata(&ov02a10->subdev);
	u16 id;
	u8 pid = 0;
	u8 ver = 0;
	int ret;

	/* Check sensor revision */
	ret = ov02a10_read_reg(ov02a10, OV02A10_REG_CHIP_ID_H, &pid);
	if (ret)
		return ret;

	ret = ov02a10_read_reg(ov02a10, OV02A10_REG_CHIP_ID_L, &ver);
	if (ret)
		return ret;

	id = OV02A10_ID(pid, ver);
	if (id != CHIP_ID) {
		dev_err(&client->dev, "Unexpected sensor id(%04x)\n", id);
		return ret;
	}
	dev_info(&client->dev, "Detected OV%04X sensor\n", id);

	return 0;
}

static int ov02a10_configure_regulators(struct ov02a10 *ov02a10)
{
	struct i2c_client *client = v4l2_get_subdevdata(&ov02a10->subdev);
	unsigned int i;

	for (i = 0; i < OV02A10_NUM_SUPPLIES; i++)
		ov02a10->supplies[i].supply = ov02a10_supply_names[i];

	return devm_regulator_bulk_get(&client->dev,
				       OV02A10_NUM_SUPPLIES,
				       ov02a10->supplies);
}

static int ov02a10_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct ov02a10 *ov02a10;
	u32 rotation;
	u32 xclk_freq;
	int ret;

	dev_info(dev, "ov02a10 probe ++\n");
	ov02a10 = devm_kzalloc(dev, sizeof(*ov02a10), GFP_KERNEL);
	if (!ov02a10)
		return -ENOMEM;

	v4l2_i2c_subdev_init(&ov02a10->subdev, client, &ov02a10_subdev_ops);

	/* optional indication of physical rotation of sensor */
	ret = fwnode_property_read_u32(dev_fwnode(dev), "rotation",
				       &rotation);
	if (!ret) {
		switch (rotation) {
		case 180:
			ov02a10->upside_down = true;
			break;
		case 0:
			break;
		default:
			dev_warn(dev, "%u degrees rotation is not supported, ignoring...\n",
				 rotation);
		}
	}

	/* get system clock (xvclk) */
	ov02a10->xvclk = devm_clk_get(dev, "xvclk");
	if (IS_ERR(ov02a10->xvclk)) {
		dev_err(dev, "Failed to get xvclk\n");
		return -EINVAL;
	}

	ret = of_property_read_u32(dev->of_node, "clock-frequency", &xclk_freq);
	if (ret) {
		dev_err(dev, "Failed to get xclk frequency\n");
		return ret;
	}

	/* external clock must be 24MHz, allow 1% tolerance */
	if (xclk_freq < 23760000 || xclk_freq > 24240000) {
		dev_err(dev, "external clock frequency %u is not supported\n",
			xclk_freq);
		return -EINVAL;
	}
	dev_info(dev, "external clock frequency %u\n", xclk_freq);

	ret = clk_set_rate(ov02a10->xvclk, xclk_freq);
	if (ret) {
		dev_err(dev, "Failed to set xvclk frequency (24MHz)\n");
		return ret;
	}

	ov02a10->pwdn_gpio = devm_gpiod_get(dev, "pwdn", GPIOD_OUT_LOW);
	if (IS_ERR(ov02a10->pwdn_gpio)) {
		dev_err(dev, "Failed to get powerdown-gpios\n");
		return -EINVAL;
	}

	ov02a10->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(ov02a10->reset_gpio)) {
		dev_err(dev, "Failed to get reset-gpios\n");
		return -EINVAL;
	}

	ret = ov02a10_configure_regulators(ov02a10);
	if (ret) {
		dev_err(dev, "Failed to get power regulators\n");
		return ret;
	}

	mutex_init(&ov02a10->mutex);
	ov02a10->cur_mode = &supported_modes[0];
	ret = ov02a10_initialize_controls(ov02a10);
	if (ret) {
		dev_err(dev, "Failed to initialize controls\n");
		goto err_destroy_mutex;
	}

	ret = __ov02a10_power_on(ov02a10);
	if (ret)
		goto err_free_handler;

	ret = ov02a10_check_sensor_id(ov02a10);
	if (ret)
		goto err_power_off;

#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
	ov02a10->subdev.internal_ops = &ov02a10_internal_ops;
	ov02a10->subdev.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
#endif
#if defined(CONFIG_MEDIA_CONTROLLER)
	ov02a10->pad.flags = MEDIA_PAD_FL_SOURCE;
	ov02a10->subdev.entity.function = MEDIA_ENT_F_CAM_SENSOR;
	ret = media_entity_pads_init(&ov02a10->subdev.entity, 1, &ov02a10->pad);
	if (ret < 0) {
		dev_err(dev, "Failed init pads\n");
		goto err_power_off;
	}
#endif

	ret = v4l2_async_register_subdev(&ov02a10->subdev);
	if (ret) {
		dev_err(dev, "v4l2 async register subdev failed\n");
		goto err_clean_entity;
	}

	pm_runtime_set_active(dev);
	pm_runtime_enable(dev);
	pm_runtime_idle(dev);
	dev_info(dev, "ov02a10 probe --\n");

	return 0;

err_clean_entity:
#if defined(CONFIG_MEDIA_CONTROLLER)
	media_entity_cleanup(&ov02a10->subdev.entity);
#endif
err_power_off:
	__ov02a10_power_off(ov02a10);
err_free_handler:
	v4l2_ctrl_handler_free(ov02a10->subdev.ctrl_handler);
err_destroy_mutex:
	mutex_destroy(&ov02a10->mutex);

	return ret;
}

static int ov02a10_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov02a10 *ov02a10 = to_ov02a10(sd);

	v4l2_async_unregister_subdev(sd);
#if defined(CONFIG_MEDIA_CONTROLLER)
	media_entity_cleanup(&sd->entity);
#endif
	v4l2_ctrl_handler_free(sd->ctrl_handler);

	pm_runtime_disable(&client->dev);
	if (!pm_runtime_status_suspended(&client->dev))
		__ov02a10_power_off(ov02a10);
	pm_runtime_set_suspended(&client->dev);
	mutex_destroy(&ov02a10->mutex);

	return 0;
}

#if IS_ENABLED(CONFIG_OF)
static const struct of_device_id ov02a10_of_match[] = {
	{ .compatible = "ovti,ov02a10" },
	{},
};
MODULE_DEVICE_TABLE(of, ov02a10_of_match);
#endif

static struct i2c_driver ov02a10_i2c_driver = {
	.driver = {
		.name = "ov02a10",
		.pm = &ov02a10_pm_ops,
		.of_match_table = ov02a10_of_match,
	},
	.probe_new	= &ov02a10_probe,
	.remove		= &ov02a10_remove,
};

module_i2c_driver(ov02a10_i2c_driver);

MODULE_AUTHOR("Dongchun Zhu <dongchun.zhu@mediatek.com>");
MODULE_DESCRIPTION("OmniVision OV02A10 sensor driver");
MODULE_LICENSE("GPL v2");

