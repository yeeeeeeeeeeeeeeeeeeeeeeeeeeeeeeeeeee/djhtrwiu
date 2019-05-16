// SPDX-License-Identifier: GPL-2.0
// Copyright (c) 2019 Intel Corporation.

#include <linux/clk.h>
#include <linux/device.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>
#include <linux/sysfs.h>
#include <media/media-entity.h>
#include <media/v4l2-async.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-subdev.h>

#ifndef V4L2_CID_DIGITAL_GAIN
#define V4L2_CID_DIGITAL_GAIN		V4L2_CID_GAIN
#endif

#define OV8856_PIXEL_RATE			(289 * 1000 * 1000)
#define OV8856_XVCLK_FREQ			24000000

#define CHIP_ID						0x00885a
#define OV8856_REG_CHIP_ID			0x300a

#define OV8856_REG_CTRL_MODE		0x0100
#define OV8856_MODE_SW_STANDBY		0x00
#define OV8856_MODE_STREAMING		BIT(0)

#define OV8856_REG_EXPOSURE			0x3500
#define	OV8856_EXPOSURE_MIN			6
#define OV8856_EXPOSURE_MAX_MARGIN	6
#define	OV8856_EXPOSURE_STEP		1
#define OV8856_VTS_MAX				0x7fff  //verify

/* Analog gain controls from sensor */
#define OV8856_REG_ANALOG_GAIN		0x3508
#define	OV8856_ANAL_GAIN_MIN		128
#define	OV8856_ANAL_GAIN_MAX		2047
#define	OV8856_ANAL_GAIN_STEP		1
#define	ANALOG_GAIN_DEFAULT			0x0080

/* Digital gain controls from sensor */
#define OV8856_REG_MWB_R_GAIN		0x5019
#define OV8856_REG_MWB_G_GAIN		0x501b
#define OV8856_REG_MWB_B_GAIN		0x501d
#define OV8856_DGTL_GAIN_MIN		0
#define OV8856_DGTL_GAIN_MAX		4095
#define OV8856_DGTL_GAIN_STEP		1
#define OV8856_DGTL_GAIN_DEFAULT	1024

#define OV8856_REG_TEST_PATTERN		0x5e00
#define	OV8856_TEST_PATTERN_ENABLE	0x80
#define	OV8856_TEST_PATTERN_DISABLE	0x00

#define OV8856_REG_VTS				0x380e

#define REG_NULL					0xFFFF

#define OV8856_REG_VALUE_08BIT		1
#define OV8856_REG_VALUE_16BIT		2
#define OV8856_REG_VALUE_24BIT		3

#define OV8856_LANES				4
#define OV8856_BITS_PER_SAMPLE		10


static const char * const ov8856_supply_names[] = {
	"avdd",		/* Analog power */
	"dovdd",	/* Digital I/O power */
	"dvdd",		/* Digital core power */
};

#define OV8856_NUM_SUPPLIES ARRAY_SIZE(ov8856_supply_names)

struct regval {
	u16 addr;
	u8 val;
};

struct ov8856_mode {
	u32 width;
	u32 height;
	u32 max_fps;
	u32 hts_def;
	u32 vts_def;
	u32 exp_def;
	const struct regval *reg_list;
};

struct ov8856 {
	struct i2c_client	*client;
	struct clk		*xvclk;
	struct gpio_desc	*reset_gpio;
	struct regulator_bulk_data supplies[OV8856_NUM_SUPPLIES];

	struct v4l2_subdev	subdev;
	struct media_pad	pad;
	struct v4l2_ctrl_handler ctrl_handler;
	struct v4l2_ctrl	*exposure;
	struct v4l2_ctrl	*anal_gain;
	struct v4l2_ctrl	*digi_gain;
	struct v4l2_ctrl	*hblank;
	struct v4l2_ctrl	*vblank;
	struct v4l2_ctrl	*test_pattern;
	struct mutex		mutex;
	bool			streaming;
	const struct ov8856_mode *cur_mode;
};

#define to_ov8856(sd) container_of(sd, struct ov8856, subdev)

/*
 * Xclk 24Mhz
 * Pclk 144Mhz
 * linelength 1932(0x078c)
 * framelength 2482(0x09b2)
 * grabwindow_width 1632(0x0660)
 * grabwindow_height 1224(0x04c8)
 * max_framerate 30fps
 * mipi_datarate per lane 722.5Mbps
 */
static const struct regval ov8856_global_regs[] = {
	{0x0103, 0x01},
	{0x0302, 0x3c},
	{0x0303, 0x01},
	{0x031e, 0x0c},
	{0x3000, 0x00},
	{0x300e, 0x00},
	{0x3010, 0x00},
	{0x3015, 0x84},
	{0x3018, 0x72},
	{0x3021, 0x23},
	{0x3033, 0x24},
	{0x3500, 0x00},
	{0x3501, 0x4c},
	{0x3502, 0xe0},
	{0x3503, 0x08},
	{0x3505, 0x83},
	{0x3508, 0x01},
	{0x3509, 0x80},
	{0x350c, 0x00},
	{0x350d, 0x80},
	{0x350e, 0x04},
	{0x350f, 0x00},
	{0x3510, 0x00},
	{0x3511, 0x02},
	{0x3512, 0x00},
	{0x3600, 0x72},
	{0x3601, 0x40},
	{0x3602, 0x30},
	{0x3610, 0xc5},
	{0x3611, 0x58},
	{0x3612, 0x5c},
	{0x3613, 0xca},
	{0x3614, 0x60},
	{0x3628, 0xff},
	{0x3629, 0xff},
	{0x362a, 0xff},
	{0x3633, 0x10},
	{0x3634, 0x10},
	{0x3635, 0x10},
	{0x3636, 0x10},
	{0x3663, 0x08},
	{0x3669, 0x34},
	{0x366e, 0x08},
	{0x3706, 0x86},
	{0x370b, 0x7e},
	{0x3714, 0x27},
	{0x3730, 0x12},
	{0x3733, 0x10},
	{0x3764, 0x00},
	{0x3765, 0x00},
	{0x3769, 0x62},
	{0x376a, 0x2a},
	{0x376b, 0x30},
	{0x3780, 0x00},
	{0x3781, 0x24},
	{0x3782, 0x00},
	{0x3783, 0x23},
	{0x3798, 0x2f},
	{0x37a1, 0x60},
	{0x37a8, 0x6a},
	{0x37ab, 0x3f},
	{0x37c2, 0x14},
	{0x37c3, 0xf1},
	{0x37c9, 0x80},
	{0x37cb, 0x16},
	{0x37cc, 0x16},
	{0x37cd, 0x16},
	{0x37ce, 0x16},
	{0x3800, 0x00},
	{0x3801, 0x00},
	{0x3802, 0x00},
	{0x3803, 0x0c},
	{0x3804, 0x0c},
	{0x3805, 0xdf},
	{0x3806, 0x09},
	{0x3807, 0xa3},
	{0x3808, 0x06},
	{0x3809, 0x60},
	{0x380a, 0x04},
	{0x380b, 0xc8},
	{0x380c, 0x07},
	{0x380d, 0x8c},
	{0x380e, 0x09},
	{0x380f, 0xb2},
	{0x3810, 0x00},
	{0x3811, 0x08},
	{0x3812, 0x00},
	{0x3813, 0x02},
	{0x3814, 0x03},
	{0x3815, 0x01},
	{0x3816, 0x00},
	{0x3817, 0x00},
	{0x3818, 0x00},
	{0x3819, 0x00},
	{0x3820, 0x90},
	{0x3821, 0x67},
	{0x382a, 0x03},
	{0x382b, 0x01},
	{0x3830, 0x06},
	{0x3836, 0x02},
	{0x3862, 0x04},
	{0x3863, 0x08},
	{0x3cc0, 0x33},
	{0x3d85, 0x17},
	{0x3d8c, 0x73},
	{0x3d8d, 0xde},
	{0x4001, 0xe0},
	{0x4003, 0x40},
	{0x4008, 0x00},
	{0x4009, 0x05},
	{0x400a, 0x00},
	{0x400b, 0x84},
	{0x400f, 0x80},
	{0x4010, 0xf0},
	{0x4011, 0xff},
	{0x4012, 0x02},
	{0x4013, 0x01},
	{0x4014, 0x01},
	{0x4015, 0x01},
	{0x4042, 0x00},
	{0x4043, 0x80},
	{0x4044, 0x00},
	{0x4045, 0x80},
	{0x4046, 0x00},
	{0x4047, 0x80},
	{0x4048, 0x00},
	{0x4049, 0x80},
	{0x4041, 0x03},
	{0x404c, 0x20},
	{0x404d, 0x00},
	{0x404e, 0x20},
	{0x4203, 0x80},
	{0x4307, 0x30},
	{0x4317, 0x00},
	{0x4503, 0x08},
	{0x4601, 0x80},
	{0x4800, 0x44},
	{0x4816, 0x53},
	{0x481b, 0x58},
	{0x481f, 0x27},
	{0x4837, 0x16},
	{0x483c, 0x0f},
	{0x484b, 0x05},
	{0x5000, 0x77},
	{0x5001, 0x0a},
	{0x5004, 0x04},
	{0x502e, 0x03},
	{0x5030, 0x41},
	{0x5795, 0x00},
	{0x5796, 0x10},
	{0x5797, 0x10},
	{0x5798, 0x73},
	{0x5799, 0x73},
	{0x579a, 0x00},
	{0x579b, 0x28},
	{0x579c, 0x00},
	{0x579d, 0x16},
	{0x579e, 0x06},
	{0x579f, 0x20},
	{0x57a0, 0x04},
	{0x57a1, 0xa0},
	{0x5780, 0x14},
	{0x5781, 0x0f},
	{0x5782, 0x44},
	{0x5783, 0x02},
	{0x5784, 0x01},
	{0x5785, 0x01},
	{0x5786, 0x00},
	{0x5787, 0x04},
	{0x5788, 0x02},
	{0x5789, 0x0f},
	{0x578a, 0xfd},
	{0x578b, 0xf5},
	{0x578c, 0xf5},
	{0x578d, 0x03},
	{0x578e, 0x08},
	{0x578f, 0x0c},
	{0x5790, 0x08},
	{0x5791, 0x04},
	{0x5792, 0x00},
	{0x5793, 0x52},
	{0x5794, 0xa3},
	{0x59f8, 0x3d},
	{0x5a08, 0x02},
	{0x5b00, 0x02},
	{0x5b01, 0x10},
	{0x5b02, 0x03},
	{0x5b03, 0xcf},
	{0x5b05, 0x6c},
	{0x5e00, 0x00},
	{REG_NULL, 0x00},
};

/*
 * Xclk 24Mhz
 * Pclk 144Mhz
 * linelength 1932(0x078c)
 * framelength 2482(0x09b2)
 * grabwindow_width 1632(0x0660)
 * grabwindow_height 1224(0x04c8)
 * max_framerate 30fps
 * mipi_datarate per lane 722.5Mbps
 */
static const struct regval ov8856_1632x1224_regs[] = {
	{0x3501, 0x4c},
	{0x3502, 0xe0},
	{0x366e, 0x08},
	{0x3714, 0x27},
	{0x37c2, 0x14},
	{0x3800, 0x00},
	{0x3801, 0x00},
	{0x3802, 0x00},
	{0x3803, 0x0c},
	{0x3804, 0x0c},
	{0x3805, 0xdf},
	{0x3806, 0x09},
	{0x3807, 0xa3},
	{0x3808, 0x06},
	{0x3809, 0x60},
	{0x380a, 0x04},
	{0x380b, 0xc8},
	{0x380c, 0x07},
	{0x380d, 0x8c},
	{0x380e, 0x09},
	{0x380f, 0xb2},
	{0x3810, 0x00},
	{0x3811, 0x02},
	{0x3812, 0x00},
	{0x3813, 0x02},
	{0x3814, 0x03},
	{0x3820, 0x80},
	{0x3821, 0x47},
	{0x4502, 0x50},
	{0x382a, 0x03},
	{0x4009, 0x05},
	{0x4601, 0x80},
	{0x5795, 0x00},
	{0x5796, 0x10},
	{0x5797, 0x10},
	{0x5798, 0x73},
	{0x5799, 0x73},
	{0x579a, 0x00},
	{0x579b, 0x28},
	{0x579c, 0x00},
	{0x579d, 0x16},
	{0x579e, 0x06},
	{0x579f, 0x20},
	{0x57a0, 0x04},
	{0x57a1, 0xa0},
	{0x366d, 0x00},
	{0x5003, 0xc8},
	{0x5006, 0x00},
	{0x5007, 0x00},
	{0x5e10, 0xfc},
	{REG_NULL, 0x00},
};

/*
 * Xclk 24Mhz
 * Pclk 144Mhz
 * linelength 1932(0x078c)
 * framelength 2482(0x09b2)
 * grabwindow_width 3264(0x0cc0)
 * grabwindow_height 2448(0x0990)
 * max_framerate 30fps
 * mipi_datarate per lane 722.5Mbps
 */
static const struct regval ov8856_3264x2448_regs[] = {
	{0x3501, 0x9a},
	{0x3502, 0x20},
	{0x366e, 0x10},
	{0x3714, 0x23},
	{0x37c2, 0x04},
	{0x3800, 0x00},
	{0x3801, 0x00},
	{0x3802, 0x00},
	{0x3803, 0x0c},
	{0x3804, 0x0c},
	{0x3805, 0xdf},
	{0x3806, 0x09},
	{0x3807, 0xa3},
	{0x3808, 0x0c},
	{0x3809, 0xc0},
	{0x380a, 0x09},
	{0x380b, 0x90},
	{0x380c, 0x07},
	{0x380d, 0x8c},
	{0x380e, 0x09},
	{0x380f, 0xb2},
	{0x3810, 0x00},
	{0x3811, 0x04},
	{0x3812, 0x00},
	{0x3813, 0x02},
	{0x3814, 0x01},
	{0x3820, 0x80},
	{0x3821, 0x46},
	{0x4502, 0x50},
	{0x382a, 0x01},
	{0x4009, 0x0b},
	{0x4601, 0x80},
	{0x5795, 0x02},
	{0x5796, 0x20},
	{0x5797, 0x20},
	{0x5798, 0xd5},
	{0x5799, 0xd5},
	{0x579a, 0x00},
	{0x579b, 0x50},
	{0x579c, 0x00},
	{0x579d, 0x2c},
	{0x579e, 0x0c},
	{0x579f, 0x40},
	{0x57a0, 0x09},
	{0x57a1, 0x40},
	{0x366d, 0x00},
	{0x5003, 0xc8},
	{0x5006, 0x00},
	{0x5007, 0x00},
	{0x5e10, 0xfc},
	{REG_NULL, 0x00}
};

/*
 * Xclk 24Mhz
 * Pclk 144Mhz
 * linelength 1932(0x078c)
 * framelength 4964(0x1364)
 * grabwindow_width 3264(0x0cc0)
 * grabwindow_height 2448(0x0990)
 * max_framerate 15fps
 * mipi_datarate per lane 722.5Mbps
 */
static const struct regval ov8856_3264x2448_15fps_regs[] = {
	{0x3501, 0x9a},
	{0x3502, 0x20},
	{0x366e, 0x10},
	{0x3714, 0x23},
	{0x37c2, 0x04},
	{0x3800, 0x00},
	{0x3801, 0x00},
	{0x3802, 0x00},
	{0x3803, 0x0c},
	{0x3804, 0x0c},
	{0x3805, 0xdf},
	{0x3806, 0x09},
	{0x3807, 0xa3},
	{0x3808, 0x0c},
	{0x3809, 0xc0},
	{0x380a, 0x09},
	{0x380b, 0x90},
	{0x380c, 0x07},
	{0x380d, 0x8c},
	{0x380e, 0x13},
	{0x380f, 0x64},
	{0x3810, 0x00},
	{0x3811, 0x04},
	{0x3812, 0x00},
	{0x3813, 0x02},
	{0x3814, 0x01},
	{0x3820, 0x80},
	{0x3821, 0x46},
	{0x4502, 0x50},
	{0x382a, 0x01},
	{0x4009, 0x0b},
	{0x4601, 0x80},
	{0x5795, 0x02},
	{0x5796, 0x20},
	{0x5797, 0x20},
	{0x5798, 0xd5},
	{0x5799, 0xd5},
	{0x579a, 0x00},
	{0x579b, 0x50},
	{0x579c, 0x00},
	{0x579d, 0x2c},
	{0x579e, 0x0c},
	{0x579f, 0x40},
	{0x57a0, 0x09},
	{0x57a1, 0x40},
	{0x366d, 0x00},
	{0x5003, 0xc8},
	{0x5006, 0x00},
	{0x5007, 0x00},
	{0x5e10, 0xfc},
	{REG_NULL, 0x00}
};

/*
 * Xclk 24Mhz
 * Pclk 144Mhz
 * linelength 1932(0x078c)
 * framelength 620(0x026c)
 * grabwindow_width 640(0x0280)
 * grabwindow_height 480(0x01e0)
 * max_framerate 120fps
 * mipi_datarate per lane 725Mbps
 */
static const struct regval ov8856_640x480_regs[] = {
	{0x3501, 0x25},
	{0x3502, 0xc0},
	{0x366e, 0x08},
	{0x3714, 0x29},
	{0x37c2, 0x34},
	{0x3800, 0x01},
	{0x3801, 0x50},
	{0x3802, 0x01},
	{0x3803, 0x10},
	{0x3804, 0x0b},
	{0x3805, 0x8f},
	{0x3806, 0x08},
	{0x3807, 0x9f},
	{0x3808, 0x02},
	{0x3809, 0x80},
	{0x380a, 0x01},
	{0x380b, 0xe0},
	{0x380c, 0x07},
	{0x380d, 0x8c},
	{0x380e, 0x02},
	{0x380f, 0x6c},
	{0x3810, 0x00},
	{0x3811, 0x07},
	{0x3812, 0x00},
	{0x3813, 0x02},
	{0x3814, 0x03},
	{0x3820, 0x90},
	{0x3821, 0x67},
	{0x382a, 0x07},
	{0x4009, 0x05},
	{0x4601, 0x40},
	{0x5795, 0x00},
	{0x5796, 0x10},
	{0x5797, 0x10},
	{0x5798, 0x73},
	{0x5799, 0x73},
	{0x579a, 0x00},
	{0x579b, 0x00},
	{0x579c, 0x00},
	{0x579d, 0x00},
	{0x579e, 0x05},
	{0x579f, 0xa0},
	{0x57a0, 0x03},
	{0x57a1, 0x20},
	{0x366d, 0x11},
	{0x5003, 0xc0},
	{0x5006, 0x02},
	{0x5007, 0x90},
	{0x5e10, 0x7c},
	{REG_NULL, 0x00}
};

static const struct ov8856_mode supported_modes[] = {
	{
		.width = 3264,
		.height = 2448,
		.max_fps = 30,
		.exp_def = 0x09a2,     //verify
		.hts_def = 0x078c,
		.vts_def = 0x09b2,
		.reg_list = ov8856_3264x2448_regs,
	},
	{
		.width = 1632,
		.height = 1224,
		.max_fps = 30,
		.exp_def = 0x04ce,	   //verify
		.hts_def = 0x078c,	  //verify
		.vts_def = 0x09b2,	   //verify
		.reg_list = ov8856_1632x1224_regs,
	},
	{
		.width = 3264,
		.height = 2448,
		.max_fps = 15,
		.exp_def = 0x09a2,     //verify
		.hts_def = 0x078c,
		.vts_def = 0x1364,
		.reg_list = ov8856_3264x2448_15fps_regs,
	},
	{
		.width = 640,
		.height = 480,
		.max_fps = 120,
		.exp_def = 0x025c,     //verify
		.hts_def = 0x078c,
		.vts_def = 0x026c,
		.reg_list = ov8856_640x480_regs,
	},
};

#define OV8856_LINK_FREQ_360MHZ		3600000000
static const s64 link_freq_menu_items[] = {
	OV8856_LINK_FREQ_360MHZ
};

static const char * const ov8856_test_pattern_menu[] = {
	"Disabled",
	"Vertical Color Bar Type 1",
	"Vertical Color Bar Type 2",
	"Vertical Color Bar Type 3",
	"Vertical Color Bar Type 4"
};

/* Write registers up to 4 at a time */
static int ov8856_write_reg(struct i2c_client *client, u16 reg,
			    u32 len, u32 val)
{
	u32 buf_i, val_i;
	u8 buf[6];
	u8 *val_p;
	__be32 val_be;
	u32 ret;
	u8 retry_cnt = 5;

	if (len > 4)
		return -EINVAL;

	buf[0] = reg >> 8;
	buf[1] = reg & 0xff;

	val_be = cpu_to_be32(val);
	val_p = (u8 *)&val_be;
	buf_i = 2;
	val_i = 4 - len;

	while (val_i < 4)
		buf[buf_i++] = val_p[val_i++];

	do {
		ret = i2c_master_send(client, buf, len + 2);
		if (ret != len + 2)
			pr_err("i2c_master_send fail:%d retry:%d\n", ret, retry_cnt);
		else
			break;
		retry_cnt--;
	} while(retry_cnt != 0);

	if (retry_cnt == 0)
	{
		pr_err("i2c write fail(%d) len(%d)\n", ret, len + 2);
		return -EIO;
	}

	return 0;
}

static int ov8856_write_array(struct i2c_client *client,
			      const struct regval *regs)
{
	u32 i;
	int ret = 0;

	for (i = 0; ret == 0 && regs[i].addr != REG_NULL; i++)
		ret = ov8856_write_reg(client, regs[i].addr,
				       OV8856_REG_VALUE_08BIT, regs[i].val);

	return ret;
}

/* Read registers up to 4 at a time */
static int ov8856_read_reg(struct i2c_client *client, u16 reg, unsigned int len,
			   u32 *val)
{
	struct i2c_msg msgs[2];
	u8 *data_be_p;
	__be32 data_be = 0;
	__be16 reg_addr_be = cpu_to_be16(reg);
	int ret;

	if (len > 4)
		return -EINVAL;

	data_be_p = (u8 *)&data_be;
	/* Write register address */
	msgs[0].addr = client->addr;
	msgs[0].flags = 0;
	msgs[0].len = 2;
	msgs[0].buf = (u8 *)&reg_addr_be;

	/* Read data from register */
	msgs[1].addr = client->addr;
	msgs[1].flags = I2C_M_RD;
	msgs[1].len = len;
	msgs[1].buf = &data_be_p[4 - len];

	ret = i2c_transfer(client->adapter, msgs, ARRAY_SIZE(msgs));
	printk("i2c_transfer returns %d\n", ret);
	if (ret != ARRAY_SIZE(msgs))
		return -EIO;

	*val = be32_to_cpu(data_be);

	return 0;
}

static int ov8856_get_reso_dist(const struct ov8856_mode *mode,
				struct v4l2_mbus_framefmt *framefmt)
{
	return abs(mode->width - framefmt->width) +
	       abs(mode->height - framefmt->height);
}

static const struct ov8856_mode *
ov8856_find_best_fit(struct v4l2_subdev_format *fmt)
{
	struct v4l2_mbus_framefmt *framefmt = &fmt->format;
	int dist;
	int cur_best_fit = 0;
	int cur_best_fit_dist = -1;
	int i;

	for (i = 0; i < ARRAY_SIZE(supported_modes); i++) {
		dist = ov8856_get_reso_dist(&supported_modes[i], framefmt);
		if (cur_best_fit_dist == -1 || dist < cur_best_fit_dist) {
			cur_best_fit_dist = dist;
			cur_best_fit = i;
		}
	}

	printk("__func__ cur_best_fit = %d\n", cur_best_fit);

	return &supported_modes[cur_best_fit];
}

static int ov8856_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
{
	struct ov8856 *ov8856 = to_ov8856(sd);
	const struct ov8856_mode *mode;
	s64 h_blank, vblank_def;

	pr_err("enter %s\n", __func__);
	mutex_lock(&ov8856->mutex);

	mode = ov8856_find_best_fit(fmt);
	fmt->format.code = MEDIA_BUS_FMT_SBGGR10_1X10;
	fmt->format.width = mode->width;
	fmt->format.height = mode->height;
	fmt->format.field = V4L2_FIELD_NONE;
	pr_err("width=%d, height=%d\n", fmt->format.width, fmt->format.height);

	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
		*v4l2_subdev_get_try_format(sd, cfg, fmt->pad) = fmt->format;
#else
		mutex_unlock(&ov8856->mutex);
		return -ENOTTY;
#endif
	} else {
		pr_err("test --\n");
		ov8856->cur_mode = mode;
		h_blank = mode->hts_def - mode->width;
		__v4l2_ctrl_modify_range(ov8856->hblank, h_blank,
					 h_blank, 1, h_blank);
		vblank_def = mode->vts_def - mode->height;
		__v4l2_ctrl_modify_range(ov8856->vblank, vblank_def,
					 OV8856_VTS_MAX - mode->height,
					 1, vblank_def);
	}

	mutex_unlock(&ov8856->mutex);

	return 0;
}

static int ov8856_get_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
{
	struct ov8856 *ov8856 = to_ov8856(sd);
	const struct ov8856_mode *mode = ov8856->cur_mode;

	pr_err("enter %s\n", __func__);
	mutex_lock(&ov8856->mutex);
	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
		fmt->format = *v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
#else
		mutex_unlock(&ov8856->mutex);
		return -ENOTTY;
#endif
	} else {
		pr_err("Enter ---%s---\n", __func__);
		fmt->format.width = mode->width;
		fmt->format.height = mode->height;
		fmt->format.code = MEDIA_BUS_FMT_SBGGR10_1X10;
		fmt->format.field = V4L2_FIELD_NONE;
		pr_err("width=%d, height=%d\n", fmt->format.width, fmt->format.height);
	}
	mutex_unlock(&ov8856->mutex);

	return 0;
}

static int ov8856_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_pad_config *cfg,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index != 0)
		return -EINVAL;
	code->code = MEDIA_BUS_FMT_SBGGR10_1X10;

	return 0;
}

static int ov8856_enum_frame_sizes(struct v4l2_subdev *sd,
				   struct v4l2_subdev_pad_config *cfg,
				   struct v4l2_subdev_frame_size_enum *fse)
{
	if (fse->index >= ARRAY_SIZE(supported_modes))
		return -EINVAL;

	if (fse->code != MEDIA_BUS_FMT_SBGGR10_1X10)
		return -EINVAL;

	fse->min_width  = supported_modes[fse->index].width;
	fse->max_width  = supported_modes[fse->index].width;
	fse->max_height = supported_modes[fse->index].height;
	fse->min_height = supported_modes[fse->index].height;

	return 0;
}

static int ov8856_update_digital_gain(struct ov8856 *ov8856, u32 d_gain)
{
	int ret;

	ret = ov8856_write_reg(ov8856->client, OV8856_REG_MWB_R_GAIN,
			       OV8856_REG_VALUE_16BIT, d_gain);
	if (ret)
		return ret;

	ret = ov8856_write_reg(ov8856->client, OV8856_REG_MWB_G_GAIN,
			       OV8856_REG_VALUE_16BIT, d_gain);
	if (ret)
		return ret;

	return ov8856_write_reg(ov8856->client, OV8856_REG_MWB_B_GAIN,
				OV8856_REG_VALUE_16BIT, d_gain);
}

static int ov8856_enable_test_pattern(struct ov8856 *ov8856, u32 pattern)
{
	u32 val;

	if (pattern)
		val = (pattern - 1) | OV8856_TEST_PATTERN_ENABLE;
	else
		val = OV8856_TEST_PATTERN_DISABLE;

	return ov8856_write_reg(ov8856->client, OV8856_REG_TEST_PATTERN,
				OV8856_REG_VALUE_08BIT, val);
}

static int __ov8856_start_stream(struct ov8856 *ov8856)
{
	int ret;

	ret = ov8856_write_array(ov8856->client, ov8856_global_regs);
	if (ret)
		return ret;
	ret = ov8856_write_array(ov8856->client, ov8856->cur_mode->reg_list);
	if (ret)
		return ret;

	/* In case these controls are set before streaming */
	ret = __v4l2_ctrl_handler_setup(&ov8856->ctrl_handler);
	if (ret)
	{
		pr_err("__v4l2_ctrl_handler_setup fail %d\n", ret);
		return ret;
	}
	return ov8856_write_reg(ov8856->client, OV8856_REG_CTRL_MODE,
				OV8856_REG_VALUE_08BIT, OV8856_MODE_STREAMING);
}

static int __ov8856_stop_stream(struct ov8856 *ov8856)
{
	return ov8856_write_reg(ov8856->client, OV8856_REG_CTRL_MODE,
				OV8856_REG_VALUE_08BIT, OV8856_MODE_SW_STANDBY);
}

static int ov8856_s_stream(struct v4l2_subdev *sd, int on)
{
	struct ov8856 *ov8856 = to_ov8856(sd);
	struct i2c_client *client = ov8856->client;
	int ret = 0;

	pr_err("ov8856 s_stream-(%d)\n", on);
	mutex_lock(&ov8856->mutex);

	on = !!on;
	if (on == ov8856->streaming)
		goto unlock_and_return;

	if (on) {
		ret = pm_runtime_get_sync(&client->dev);
		if (ret < 0) {
			pm_runtime_put_noidle(&client->dev);
			goto unlock_and_return;
		}

		ret = __ov8856_start_stream(ov8856);
		if (ret) {
			v4l2_err(sd, "start stream failed while write regs\n");
			pm_runtime_put(&client->dev);
			goto unlock_and_return;
		}
	} else {
		__ov8856_stop_stream(ov8856);
		pm_runtime_put(&client->dev);
	}

	ov8856->streaming = on;

unlock_and_return:
	mutex_unlock(&ov8856->mutex);

	return ret;
}

/* Calculate the delay in us by clock rate and clock cycles */
static inline u32 ov8856_cal_delay(u32 cycles)
{
	return DIV_ROUND_UP(cycles, OV8856_XVCLK_FREQ / 1000 / 1000);
}

static int __ov8856_power_on(struct ov8856 *ov8856)
{
	int ret;
	u32 delay_us;
	struct device *dev = &ov8856->client->dev;

	ret = clk_prepare_enable(ov8856->xvclk);
	if (ret < 0) {
		dev_err(dev, "Failed to enable xvclk\n");
		return ret;
	}

	gpiod_set_value_cansleep(ov8856->reset_gpio, 1);

	ret = regulator_bulk_enable(OV8856_NUM_SUPPLIES, ov8856->supplies);
	if (ret < 0) {
		dev_err(dev, "Failed to enable regulators\n");
		goto disable_clk;
	}

	gpiod_set_value_cansleep(ov8856->reset_gpio, 0);

	/* 8192 cycles prior to first SCCB transaction */
	delay_us = ov8856_cal_delay(8192);
	usleep_range(delay_us  * 2, delay_us * 4);

	return 0;

disable_clk:
	clk_disable_unprepare(ov8856->xvclk);

	return ret;
}

static void __ov8856_power_off(struct ov8856 *ov8856)
{
	clk_disable_unprepare(ov8856->xvclk);
	gpiod_set_value_cansleep(ov8856->reset_gpio, 1);

	regulator_bulk_disable(OV8856_NUM_SUPPLIES, ov8856->supplies);
}

static int __maybe_unused ov8856_runtime_resume(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov8856 *ov8856 = to_ov8856(sd);

	return __ov8856_power_on(ov8856);
}

static int __maybe_unused ov8856_runtime_suspend(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov8856 *ov8856 = to_ov8856(sd);

	if(ov8856->streaming == 1)
	{
		__ov8856_stop_stream(ov8856);
		ov8856->streaming = 0;
	}
	__ov8856_power_off(ov8856);

	return 0;
}

#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
static int ov8856_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct ov8856 *ov8856 = to_ov8856(sd);
	struct v4l2_mbus_framefmt *try_fmt =
				v4l2_subdev_get_try_format(sd, fh->pad, 0);
	const struct ov8856_mode *def_mode = &supported_modes[0];

	mutex_lock(&ov8856->mutex);
	/* Initialize try_fmt */
	try_fmt->width = def_mode->width;
	try_fmt->height = def_mode->height;
	try_fmt->code = MEDIA_BUS_FMT_SBGGR10_1X10;
	try_fmt->field = V4L2_FIELD_NONE;

	mutex_unlock(&ov8856->mutex);
	/* No crop or compose */

	return 0;
}
#endif

static const struct dev_pm_ops ov8856_pm_ops = {
	SET_RUNTIME_PM_OPS(ov8856_runtime_suspend,
			   ov8856_runtime_resume, NULL)
};

#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
static const struct v4l2_subdev_internal_ops ov8856_internal_ops = {
	.open = ov8856_open,
};
#endif

static const struct v4l2_subdev_video_ops ov8856_video_ops = {
	.s_stream = ov8856_s_stream,
};

static const struct v4l2_subdev_pad_ops ov8856_pad_ops = {
	.enum_mbus_code = ov8856_enum_mbus_code,
	.enum_frame_size = ov8856_enum_frame_sizes,
	.get_fmt = ov8856_get_fmt,
	.set_fmt = ov8856_set_fmt,
};

static const struct v4l2_subdev_ops ov8856_subdev_ops = {
	.video	= &ov8856_video_ops,
	.pad	= &ov8856_pad_ops,
};

static int ov8856_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct ov8856 *ov8856 = container_of(ctrl->handler,
					     struct ov8856, ctrl_handler);
	struct i2c_client *client = ov8856->client;
	s64 max;
	int ret = 0;

	/* Propagate change of current control to all related controls */
	switch (ctrl->id) {
	case V4L2_CID_VBLANK:
		/* Update max exposure while meeting expected vblanking */
		max = ov8856->cur_mode->height + ctrl->val - 4;
		__v4l2_ctrl_modify_range(ov8856->exposure,
					 ov8856->exposure->minimum, max,
					 ov8856->exposure->step,
					 ov8856->exposure->default_value);
		break;
	}

	if (pm_runtime_get_if_in_use(&client->dev) <= 0)
		return 0;

	switch (ctrl->id) {
	case V4L2_CID_EXPOSURE:
		/* 4 least significant bits of expsoure are fractional part */
		ret = ov8856_write_reg(ov8856->client, OV8856_REG_EXPOSURE,
				       OV8856_REG_VALUE_24BIT, ctrl->val << 4);
		break;
	case V4L2_CID_ANALOGUE_GAIN:
		ret = ov8856_write_reg(ov8856->client, OV8856_REG_ANALOG_GAIN,
				       OV8856_REG_VALUE_16BIT, ctrl->val);
		break;
	case V4L2_CID_DIGITAL_GAIN:
		ret = ov8856_update_digital_gain(ov8856, ctrl->val);
		break;
	case V4L2_CID_VBLANK:
		ret = ov8856_write_reg(ov8856->client, OV8856_REG_VTS,
				       OV8856_REG_VALUE_16BIT,
				       ctrl->val + ov8856->cur_mode->height);
		break;
	case V4L2_CID_TEST_PATTERN:
		ret = ov8856_enable_test_pattern(ov8856, ctrl->val);
		break;
	default:
		dev_warn(&client->dev, "%s Unhandled id:0x%x, val:0x%x\n",
			 __func__, ctrl->id, ctrl->val);
		break;
	};

	pm_runtime_put(&client->dev);

	return ret;
}

static const struct v4l2_ctrl_ops ov8856_ctrl_ops = {
	.s_ctrl = ov8856_set_ctrl,
};

static int ov8856_initialize_controls(struct ov8856 *ov8856)
{
	const struct ov8856_mode *mode;
	struct v4l2_ctrl_handler *handler;
	struct v4l2_ctrl *ctrl;
	s64 exposure_max, vblank_def;
	u32 h_blank;
	int ret;

	handler = &ov8856->ctrl_handler;
	mode = ov8856->cur_mode;
	ret = v4l2_ctrl_handler_init(handler, 8);
	if (ret)
		return ret;
	handler->lock = &ov8856->mutex;

	ctrl = v4l2_ctrl_new_int_menu(handler, NULL, V4L2_CID_LINK_FREQ,
				      0, 0, link_freq_menu_items);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	v4l2_ctrl_new_std(handler, NULL, V4L2_CID_PIXEL_RATE,
			  0, OV8856_PIXEL_RATE, 1, OV8856_PIXEL_RATE);

	h_blank = mode->hts_def - mode->width;
	ov8856->hblank = v4l2_ctrl_new_std(handler, NULL, V4L2_CID_HBLANK,
				h_blank, h_blank, 1, h_blank);
	if (ov8856->hblank)
		ov8856->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	vblank_def = mode->vts_def - mode->height;
	ov8856->vblank = v4l2_ctrl_new_std(handler, &ov8856_ctrl_ops,
				V4L2_CID_VBLANK, vblank_def,
				OV8856_VTS_MAX - mode->height,
				1, vblank_def);

	exposure_max = mode->vts_def - OV8856_EXPOSURE_MAX_MARGIN;
	ov8856->exposure = v4l2_ctrl_new_std(handler, &ov8856_ctrl_ops,
				V4L2_CID_EXPOSURE, OV8856_EXPOSURE_MIN,
				exposure_max, OV8856_EXPOSURE_STEP,
				mode->exp_def);

	ov8856->anal_gain = v4l2_ctrl_new_std(handler, &ov8856_ctrl_ops,
				V4L2_CID_ANALOGUE_GAIN, OV8856_ANAL_GAIN_MIN,
				OV8856_ANAL_GAIN_MAX, OV8856_ANAL_GAIN_STEP,
				OV8856_ANAL_GAIN_MIN);

	/* Digital gain */
	ov8856->digi_gain = v4l2_ctrl_new_std(handler, &ov8856_ctrl_ops,
				V4L2_CID_DIGITAL_GAIN, OV8856_DGTL_GAIN_MIN,
				OV8856_DGTL_GAIN_MAX, OV8856_DGTL_GAIN_STEP,
				OV8856_DGTL_GAIN_DEFAULT);

	ov8856->test_pattern = v4l2_ctrl_new_std_menu_items(handler,
				&ov8856_ctrl_ops, V4L2_CID_TEST_PATTERN,
				ARRAY_SIZE(ov8856_test_pattern_menu) - 1,
				0, 0, ov8856_test_pattern_menu);

	if (handler->error) {
		ret = handler->error;
		dev_err(&ov8856->client->dev,
			"Failed to init controls(%d)\n", ret);
		goto err_free_handler;
	}

	ov8856->subdev.ctrl_handler = handler;

	return 0;

err_free_handler:
	v4l2_ctrl_handler_free(handler);

	return ret;
}

static int OV8856_check_sensor_id(struct ov8856 *ov8856,
				  struct i2c_client *client)
{
	struct device *dev = &ov8856->client->dev;
	u32 id = 0;
	int ret;                                                                                                                                                                                                                                                                                                                                                                                                                                          

	printk("zdccc2---enter %s ...\n", __func__);
	ret = ov8856_read_reg(client, OV8856_REG_CHIP_ID,
			      OV8856_REG_VALUE_24BIT, &id);
	if (id != CHIP_ID) {
		dev_err(dev, "Unexpected sensor id(%06x), ret(%d)\n", id, ret);
		return ret;
	}

	dev_info(dev, "Detected OV%06x sensor\n", CHIP_ID);

	return 0;
}

static int ov8856_configure_regulators(struct ov8856 *ov8856)
{
	int i;

	for (i = 0; i < OV8856_NUM_SUPPLIES; i++)
		ov8856->supplies[i].supply = ov8856_supply_names[i];

	return devm_regulator_bulk_get(&ov8856->client->dev,
				       OV8856_NUM_SUPPLIES,
				       ov8856->supplies);
}

static int ov8856_probe(struct i2c_client *client,
			const struct i2c_device_id *id)
{
	struct device *dev = &client->dev;
	struct ov8856 *ov8856;
	struct v4l2_subdev *sd;
	int ret;

	printk("ov8856 probe ++ #9\n");


	ov8856 = devm_kzalloc(dev, sizeof(*ov8856), GFP_KERNEL);
	if (!ov8856)
		return -ENOMEM;

	ov8856->streaming = 0;
	ov8856->client = client;
	ov8856->cur_mode = &supported_modes[0];

	ov8856->xvclk = devm_clk_get(dev, "xvclk");
	if (IS_ERR(ov8856->xvclk)) {
		dev_err(dev, "Failed to get xvclk\n");
		return -EINVAL;
	}

	ret = clk_set_rate(ov8856->xvclk, OV8856_XVCLK_FREQ);
	if (ret < 0) {
		dev_err(dev, "Failed to set xvclk rate (24MHz)\n");
		return ret;
	}
	if (clk_get_rate(ov8856->xvclk) != OV8856_XVCLK_FREQ)
		dev_warn(dev, "xvclk mismatched, modes are based on 24MHz\n");

	ov8856->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(ov8856->reset_gpio)) {
		dev_err(dev, "Failed to get reset-gpios\n");
		return -EINVAL;
	}

	ret = ov8856_configure_regulators(ov8856);
	if (ret) {
		dev_err(dev, "Failed to get power regulators\n");
		return ret;
	}

	mutex_init(&ov8856->mutex);

	sd = &ov8856->subdev;
	v4l2_i2c_subdev_init(sd, client, &ov8856_subdev_ops);
	ret = ov8856_initialize_controls(ov8856);
	if (ret)
		goto err_destroy_mutex;

	ret = __ov8856_power_on(ov8856);
	if (ret)
		goto err_free_handler;

	ret = OV8856_check_sensor_id(ov8856, client);
	if (ret)
		goto err_power_off;

#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
	sd->internal_ops = &ov8856_internal_ops;
	sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
#endif
#if defined(CONFIG_MEDIA_CONTROLLER)
	ov8856->pad.flags = MEDIA_PAD_FL_SOURCE;
	sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;
	ret = media_entity_pads_init(&sd->entity, 1, &ov8856->pad);
	if (ret < 0)
		goto err_power_off;
#endif

	ret = v4l2_async_register_subdev(sd);
	if (ret) {
		dev_err(dev, "v4l2 async register subdev failed\n");
		goto err_clean_entity;
	}

	pm_runtime_set_active(dev);
	pm_runtime_enable(dev);
	pm_runtime_idle(dev);
	printk("ov8856 probe --\n");
	return 0;

err_clean_entity:
#if defined(CONFIG_MEDIA_CONTROLLER)
	media_entity_cleanup(&sd->entity);
#endif
err_power_off:
	__ov8856_power_off(ov8856);
err_free_handler:
	v4l2_ctrl_handler_free(&ov8856->ctrl_handler);
err_destroy_mutex:
	mutex_destroy(&ov8856->mutex);

	return ret;
}

static int ov8856_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov8856 *ov8856 = to_ov8856(sd);

	v4l2_async_unregister_subdev(sd);
#if defined(CONFIG_MEDIA_CONTROLLER)
	media_entity_cleanup(&sd->entity);
#endif
	v4l2_ctrl_handler_free(&ov8856->ctrl_handler);
	mutex_destroy(&ov8856->mutex);

	pm_runtime_disable(&client->dev);
	if (!pm_runtime_status_suspended(&client->dev))
		__ov8856_power_off(ov8856);
	pm_runtime_set_suspended(&client->dev);

	return 0;
}

#if IS_ENABLED(CONFIG_OF)
static const struct of_device_id ov8856_of_match[] = {
	{ .compatible = "ovti,ov8856" },
	{},
};
MODULE_DEVICE_TABLE(of, ov8856_of_match);
#endif

static struct i2c_driver ov8856_i2c_driver = {
	.driver = {
		.name = "ov8856",
		.pm = &ov8856_pm_ops,
		.of_match_table = of_match_ptr(ov8856_of_match),
	},
	.probe		= &ov8856_probe,
	.remove		= &ov8856_remove,
};

module_i2c_driver(ov8856_i2c_driver);

MODULE_DESCRIPTION("OmniVision OV8856 sensor driver");
MODULE_LICENSE("GPL v2");
