// SPDX-License-Identifier: GPL-2.0
// Copyright (c) 2020 Bitland Inc.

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

#define GC5035_PIXEL_RATE				175200000
#define GC5035_XVCLK_FREQ				24000000
#define GC5035_LINK_FREQ_438MHZ				438000000ULL

#define GC5035_REG_CTRL_MODE				0x3e
#define GC5035_MODE_SW_STANDBY				0x01
#define GC5035_MODE_STREAMING				0x91

/* Chip ID */
#define CHIP_ID						0x5035
#define GC5035_REG_CHIP_ID_H				0xf0
#define GC5035_REG_CHIP_ID_L				0xf1
#define GC5035_ID(_msb, _lsb)				((_msb) << 8 | (_lsb))

/* Page mode control */
#define GC5035_PAGE_REG					0xfe
#define GC5035_PAGE_MODE_0				0x00
#define GC5035_PAGE_MODE_1				0x01
#define GC5035_PAGE_MODE_2				0x02
#define GC5035_PAGE_MODE_3				0x03

/* Exposure control */
#define GC5035_REG_EXPOSURE_H				0x03
#define GC5035_REG_EXPOSURE_L				0x04
#define GC5035_EXPOSURE_MIN				4
#define GC5035_EXPOSURE_STEP				1

/* Analog gain control */
#define GC5035_REG_ANALOG_GAIN				0xb6
#define ANALOG_GAIN_MIN					0x0
#define ANALOG_GAIN_MAX					0x1f
#define ANALOG_GAIN_STEP				1
#define ANALOG_GAIN_DEFAULT				0

/* Digital gain control */
#define GC5035_REG_DIGI_GAIN_H				0xb1
#define GC5035_REG_DIGI_GAIN_L				0xb2
#define GC5035_DIGI_GAIN_MIN				0
#define GC5035_DIGI_GAIN_MAX				0x3ff
#define GC5035_DIGI_GAIN_STEP				1
#define GC5035_DIGI_GAIN_DEFAULT			1023

/* Test pattern control */
#define GC5035_REG_TEST_PATTERN				0x8c
#define GC5035_TEST_PATTERN_ENABLE			0x11
#define GC5035_TEST_PATTERN_DISABLE			0x10

/* Vblank control*/
#define GC5035_REG_VTS_H				0x41
#define GC5035_REG_VTS_L				0x42
#define GC5035_VTS_MAX					0x3fff
#define MARGIN						16
#define REG_NULL					0xff

/* OTP FLAG TYPE */
#define GC5035_OTP_FLAG_EMPTY				0x00
#define GC5035_OTP_FLAG_VALID				0x01
#define GC5035_OTP_FLAG_INVALID				0x02
#define GC5035_CHECK_FLAG(flag, bit)			((flag >> bit) & 0x01)
#define GC5035_GET_2BIT_FLAG(flag, bit)			((flag >> bit) & 0x03)

#define GC5035_OTP_ID_SIZE				9
#define GC5035_OTP_ID_DATA_OFFSET			0x0020
#define GC5035_OTP_DATA_LENGTH				1024

/* OTP DPC PARAMETERS */
#define GC5035_OTP_DPC_FLAG_OFFSET			0x0068
#define GC5035_OTP_DPC_TOTAL_NUMBER_OFFSET		0x0070
#define GC5035_OTP_DPC_ERROR_NUMBER_OFFSET		0x0078

/* OTP REGISTER UPDATE PARAMETERS */
#define GC5035_OTP_REG_FLAG_OFFSET			0x0880
#define GC5035_OTP_REG_DATA_OFFSET			0x0888
#define GC5035_OTP_REG_MAX_GROUP			5
#define GC5035_OTP_REG_BYTE_PER_GROUP			5
#define GC5035_OTP_REG_REG_PER_GROUP			2
#define GC5035_OTP_REG_BYTE_PER_REG			2
#define GC5035_OTP_REG_DATA_SIZE			25
#define GC5035_OTP_REG_REG_SIZE				10

static const char * const gc5035_supply_names[] = {
	"iovdd",	/* Power supply for I/O circuits */
	"dvdd",		/* Digital core power */
	"avdd",		/* Analog power */
};

#define gc5035_NUM_SUPPLIES ARRAY_SIZE(gc5035_supply_names)

struct regval {
	u8 addr;
	u8 val;
};

struct gc5035_dpc {
	u8 flag;
	u16 total_num;
};

struct gc5035_reg {
	u8 page;
	u8 addr;
	u8 value;
};

struct gc5035_reg_update_t {
	u8 flag;
	u8 cnt;
	struct gc5035_reg reg[GC5035_OTP_REG_REG_SIZE];
};

struct gc5035_otp_t {
	u8 otp_id[GC5035_OTP_ID_SIZE];
	struct gc5035_dpc dpc;
	struct gc5035_reg_update_t regs;
} gc5035_otp_data;

struct gc5035_mode {
	u32 width;
	u32 height;
	u32 max_fps;
	u32 hts_def;
	u32 vts_def;
	u32 exp_def;
	const struct regval *reg_list;
};

struct gc5035 {
	struct i2c_client	*client;
	struct clk		*xvclk;
	struct gpio_desc	*reset_gpio;
	struct regulator_bulk_data supplies[gc5035_NUM_SUPPLIES];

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
	const struct gc5035_mode *cur_mode;
};

#define to_gc5035(sd) container_of(sd, struct gc5035, subdev)

/*
 * Xclk 24Mhz
 * Pclk 87.6Mhz
 * grabwindow_width 2592
 * grabwindow_height 1944
 * max_framerate 30fps
 * mipi_datarate per lane 876Mbps
 */
static const struct regval gc5035_global_regs[] = {
	/*init*/
	{0xfc, 0x01},
	{0xf4, 0x40},
	{0xf5, 0xe9},
	{0xf6, 0x14},
	{0xf8, 0x49},
	{0xf9, 0x82},
	{0xfa, 0x00},
	{0xfc, 0x81},
	{0xfe, 0x00},
	{0x36, 0x01},
	{0xd3, 0x87},
	{0x36, 0x00},
	{0x33, 0x00},
	{0xfe, 0x03},
	{0x01, 0xe7},
	{0xf7, 0x01},
	{0xfc, 0x8f},
	{0xfc, 0x8f},
	{0xfc, 0x8e},
	{0xfe, 0x00},
	{0xee, 0x30},
	{0x87, 0x18},
	{0xfe, 0x01},
	{0x8c, 0x90},
	{0xfe, 0x00},

	/* Analog & CISCTL */
	{0xfe, 0x00},
	{0x05, 0x02},
	{0x06, 0xda},
	{0x9d, 0x0c},
	{0x09, 0x00},
	{0x0a, 0x04},
	{0x0b, 0x00},
	{0x0c, 0x03},
	{0x0d, 0x07},
	{0x0e, 0xa8},
	{0x0f, 0x0a},
	{0x10, 0x30},
	{0x11, 0x02},
	{0x17, 0x80},
	{0x19, 0x05},
	{0xfe, 0x02},
	{0x30, 0x03},
	{0x31, 0x03},
	{0xfe, 0x00},
	{0xd9, 0xc0},
	{0x1b, 0x20},
	{0x21, 0x48},
	{0x28, 0x22},
	{0x29, 0x58},
	{0x44, 0x20},
	{0x4b, 0x10},
	{0x4e, 0x1a},
	{0x50, 0x11},
	{0x52, 0x33},
	{0x53, 0x44},
	{0x55, 0x10},
	{0x5b, 0x11},
	{0xc5, 0x02},
	{0x8c, 0x1a},
	{0xfe, 0x02},
	{0x33, 0x05},
	{0x32, 0x38},
	{0xfe, 0x00},
	{0x91, 0x80},
	{0x92, 0x28},
	{0x93, 0x20},
	{0x95, 0xa0},
	{0x96, 0xe0},
	{0xd5, 0xfc},
	{0x97, 0x28},
	{0x16, 0x0c},
	{0x1a, 0x1a},
	{0x1f, 0x11},
	{0x20, 0x10},
	{0x46, 0x83},
	{0x4a, 0x04},
	{0x54, 0x02},
	{0x62, 0x00},
	{0x72, 0x8f},
	{0x73, 0x89},
	{0x7a, 0x05},
	{0x7d, 0xcc},
	{0x90, 0x00},
	{0xce, 0x18},
	{0xd0, 0xb2},
	{0xd2, 0x40},
	{0xe6, 0xe0},
	{0xfe, 0x02},
	{0x12, 0x01},
	{0x13, 0x01},
	{0x14, 0x01},
	{0x15, 0x02},
	{0x22, 0x7c},
	{0x91, 0x00},
	{0x92, 0x00},
	{0x93, 0x00},
	{0x94, 0x00},
	{0xfe, 0x00},
	{0xfc, 0x88},
	{0xfe, 0x10},
	{0xfe, 0x00},
	{0xfc, 0x8e},
	{0xfe, 0x00},
	{0xfe, 0x00},
	{0xfe, 0x00},
	{0xfc, 0x88},
	{0xfe, 0x10},
	{0xfe, 0x00},
	{0xfc, 0x8e},

	/* Gain */
	{0xfe, 0x00},
	{0xb0, 0x6e},
	{0xb1, 0x01},
	{0xb2, 0x00},
	{0xb3, 0x00},
	{0xb4, 0x00},
	{0xb6, 0x00},

	/* ISP */
	{0xfe, 0x01},
	{0x53, 0x00},
	{0x89, 0x03},
	{0x60, 0x40},

	/* BLK */
	{0xfe, 0x01},
	{0x42, 0x21},
	{0x49, 0x03},
	{0x4a, 0xff},
	{0x4b, 0xc0},
	{0x55, 0x00},

	/* Anti_blooming */
	{0xfe, 0x01},
	{0x41, 0x28},
	{0x4c, 0x00},
	{0x4d, 0x00},
	{0x4e, 0x3c},
	{0x44, 0x08},
	{0x48, 0x02},

	/* Crop */
	{0xfe, 0x01},
	{0x91, 0x00},
	{0x92, 0x08},
	{0x93, 0x00},
	{0x94, 0x07},
	{0x95, 0x07},
	{0x96, 0x98},
	{0x97, 0x0a},
	{0x98, 0x20},
	{0x99, 0x00},

	/* MIPI */
	{0xfe, 0x03},
	{0x02, 0x57},
	{0x03, 0xb7},
	{0x15, 0x14},
	{0x18, 0x0f},
	{0x21, 0x22},
	{0x22, 0x06},
	{0x23, 0x48},
	{0x24, 0x12},
	{0x25, 0x28},
	{0x26, 0x08},
	{0x29, 0x06},
	{0x2a, 0x58},
	{0x2b, 0x08},
	{0xfe, 0x01},
	{0x8c, 0x10},

	{0xfe, 0x00},
	{0x3e, 0x01},
	{REG_NULL, 0x00},
};

/*
 * Xclk 24Mhz
 * Pclk 87.6Mhz
 * grabwindow_width 2592
 * grabwindow_height 1944
 * max_framerate 30fps
 * mipi_datarate per lane 876Mbps
 */
static const struct regval gc5035_2592x1944_regs[] = {
	/* System */
	{0xfe, 0x00},
	{0x3e, 0x01},
	{0xfc, 0x01},
	{0xf4, 0x40},
	{0xf5, 0xe9},
	{0xf6, 0x14},
	{0xf8, 0x49},
	{0xf9, 0x82},
	{0xfa, 0x00},
	{0xfc, 0x81},
	{0xfe, 0x00},
	{0x36, 0x01},
	{0xd3, 0x87},
	{0x36, 0x00},
	{0x33, 0x00},
	{0xfe, 0x03},
	{0x01, 0xe7},
	{0xf7, 0x01},
	{0xfc, 0x8f},
	{0xfc, 0x8f},
	{0xfc, 0x8e},
	{0xfe, 0x00},
	{0xee, 0x30},
	{0x87, 0x18},
	{0xfe, 0x01},
	{0x8c, 0x90},
	{0xfe, 0x00},

	/* Analog & CISCTL */
	{0xfe, 0x00},
	{0x05, 0x02},
	{0x06, 0xda},
	{0x9d, 0x0c},
	{0x09, 0x00},
	{0x0a, 0x04},
	{0x0b, 0x00},
	{0x0c, 0x03},
	{0x0d, 0x07},
	{0x0e, 0xa8},
	{0x0f, 0x0a},
	{0x10, 0x30},
	{0x21, 0x48},
	{0x29, 0x58},
	{0x44, 0x20},
	{0x4e, 0x1a},
	{0x8c, 0x1a},
	{0x91, 0x80},
	{0x92, 0x28},
	{0x93, 0x20},
	{0x95, 0xa0},
	{0x96, 0xe0},
	{0xd5, 0xfc},
	{0x97, 0x28},
	{0x1f, 0x11},
	{0xce, 0x18},
	{0xd0, 0xb2},
	{0xfe, 0x02},
	{0x14, 0x01},
	{0x15, 0x02},
	{0xfe, 0x00},
	{0xfc, 0x88},
	{0xfe, 0x10},
	{0xfe, 0x00},
	{0xfc, 0x8e},
	{0xfe, 0x00},
	{0xfe, 0x00},
	{0xfe, 0x00},
	{0xfc, 0x88},
	{0xfe, 0x10},
	{0xfe, 0x00},
	{0xfc, 0x8e},

	/* BLK */
	{0xfe, 0x01},
	{0x49, 0x03},
	{0x4a, 0xff},
	{0x4b, 0xc0},

	/* Anti_blooming */
	{0xfe, 0x01},
	{0x4e, 0x3c},
	{0x44, 0x08},

	/* Crop */
	{0xfe, 0x01},
	{0x91, 0x00},
	{0x92, 0x08},
	{0x93, 0x00},
	{0x94, 0x07},
	{0x95, 0x07},
	{0x96, 0x98},
	{0x97, 0x0a},
	{0x98, 0x20},
	{0x99, 0x00},

	/* MIPI */
	{0xfe, 0x03},
	{0x02, 0x57},
	{0x22, 0x06},
	{0x26, 0x08},
	{0x29, 0x06},
	{0x2b, 0x08},
	{0xfe, 0x01},
	{0x8c, 0x10},

	{0xfe, 0x00},
	{0x3e, 0x91},
	{REG_NULL, 0x00},
};


/*
 * Xclk 24Mhz
 * Pclk 87.6Mhz
 * grabwindow_width 1296
 * grabwindow_height 972
 * mipi_datarate per lane 876Mbps
 */
static const struct regval gc5035_1296x972_regs[] = {
	/*NULL*/
	{0xfe, 0x00},
	{0x3e, 0x01},
	{0xfc, 0x01},
	{0xf4, 0x40},
	{0xf5, 0xe4},
	{0xf6, 0x14},
	{0xf8, 0x49},
	{0xf9, 0x12},
	{0xfa, 0x01},
	{0xfc, 0x81},
	{0xfe, 0x00},
	{0x36, 0x01},
	{0xd3, 0x87},
	{0x36, 0x00},
	{0x33, 0x20},
	{0xfe, 0x03},
	{0x01, 0x87},
	{0xf7, 0x11},
	{0xfc, 0x8f},
	{0xfc, 0x8f},
	{0xfc, 0x8e},
	{0xfe, 0x00},
	{0xee, 0x30},
	{0x87, 0x18},
	{0xfe, 0x01},
	{0x8c, 0x90},
	{0xfe, 0x00},

	/* Analog & CISCTL */
	{0xfe, 0x00},
	{0x05, 0x02},
	{0x06, 0xda},
	{0x9d, 0x0c},
	{0x09, 0x00},
	{0x0a, 0x04},
	{0x0b, 0x00},
	{0x0c, 0x03},
	{0x0d, 0x07},
	{0x0e, 0xa8},
	{0x0f, 0x0a},
	{0x10, 0x30},
	{0x21, 0x60},
	{0x29, 0x30},
	{0x44, 0x18},
	{0x4e, 0x20},
	{0x8c, 0x20},
	{0x91, 0x15},
	{0x92, 0x3a},
	{0x93, 0x20},
	{0x95, 0x45},
	{0x96, 0x35},
	{0xd5, 0xf0},
	{0x97, 0x20},
	{0x1f, 0x19},
	{0xce, 0x18},
	{0xd0, 0xb3},
	{0xfe, 0x02},
	{0x14, 0x02},
	{0x15, 0x00},
	{0xfe, 0x00},
	{0xfc, 0x88},
	{0xfe, 0x10},
	{0xfe, 0x00},
	{0xfc, 0x8e},
	{0xfe, 0x00},
	{0xfe, 0x00},
	{0xfe, 0x00},
	{0xfc, 0x88},
	{0xfe, 0x10},
	{0xfe, 0x00},
	{0xfc, 0x8e},

	/* BLK */
	{0xfe, 0x01},
	{0x49, 0x00},
	{0x4a, 0x01},
	{0x4b, 0xf8},

	/* Anti_blooming */
	{0xfe, 0x01},
	{0x4e, 0x06},
	{0x44, 0x02},

	/* Crop */
	{0xfe, 0x01},
	{0x91, 0x00},
	{0x92, 0x04},
	{0x93, 0x00},
	{0x94, 0x03},
	{0x95, 0x03},
	{0x96, 0xcc},
	{0x97, 0x05},
	{0x98, 0x10},
	{0x99, 0x00},

	/* MIPI */
	{0xfe, 0x03},
	{0x02, 0x58},
	{0x22, 0x03},
	{0x26, 0x06},
	{0x29, 0x03},
	{0x2b, 0x06},
	{0xfe, 0x01},
	{0x8c, 0x10},
	{REG_NULL, 0x00},
};

/*
 * Xclk 24Mhz
 * Pclk 87.6Mhz
 * linelength 672{0x2a0)
 * framelength 2232{0x8b8)
 * grabwindow_width 1280
 * grabwindow_height 720
 * max_framerate 30fps
 * mipi_datarate per lane 876Mbps
 */
static const struct regval gc5035_1280x720_regs[] = {
	/* System */
	{0xfe, 0x00},
	{0x3e, 0x01},
	{0xfc, 0x01},
	{0xf4, 0x40},
	{0xf5, 0xe4},
	{0xf6, 0x14},
	{0xf8, 0x49},
	{0xf9, 0x12},
	{0xfa, 0x01},
	{0xfc, 0x81},
	{0xfe, 0x00},
	{0x36, 0x01},
	{0xd3, 0x87},
	{0x36, 0x00},
	{0x33, 0x20},
	{0xfe, 0x03},
	{0x01, 0x87},
	{0xf7, 0x11},
	{0xfc, 0x8f},
	{0xfc, 0x8f},
	{0xfc, 0x8e},
	{0xfe, 0x00},
	{0xee, 0x30},
	{0x87, 0x18},
	{0xfe, 0x01},
	{0x8c, 0x90},
	{0xfe, 0x00},

	/* Analog & CISCTL */
	{0xfe, 0x00},
	{0x05, 0x02},
	{0x06, 0xda},
	{0x9d, 0x0c},
	{0x09, 0x00},
	{0x0a, 0x04},
	{0x0b, 0x00},
	{0x0c, 0x03},
	{0x0d, 0x07},
	{0x0e, 0xa8},
	{0x0f, 0x0a},
	{0x10, 0x30},
	{0x21, 0x60},
	{0x29, 0x30},
	{0x44, 0x18},
	{0x4e, 0x20},
	{0x8c, 0x20},
	{0x91, 0x15},
	{0x92, 0x3a},
	{0x93, 0x20},
	{0x95, 0x45},
	{0x96, 0x35},
	{0xd5, 0xf0},
	{0x97, 0x20},
	{0x1f, 0x19},
	{0xce, 0x18},
	{0xd0, 0xb3},
	{0xfe, 0x02},
	{0x14, 0x02},
	{0x15, 0x00},
	{0xfe, 0x00},
	{0xfc, 0x88},
	{0xfe, 0x10},
	{0xfe, 0x00},
	{0xfc, 0x8e},
	{0xfe, 0x00},
	{0xfe, 0x00},
	{0xfe, 0x00},
	{0xfc, 0x88},
	{0xfe, 0x10},
	{0xfe, 0x00},
	{0xfc, 0x8e},

	/* BLK */
	{0xfe, 0x01},
	{0x49, 0x00},
	{0x4a, 0x01},
	{0x4b, 0xf8},

	/* Anti_blooming */
	{0xfe, 0x01},
	{0x4e, 0x06},
	{0x44, 0x02},

	/* Crop */
	{0xfe, 0x01},
	{0x91, 0x00},
	{0x92, 0x0a},
	{0x93, 0x00},
	{0x94, 0x0b},
	{0x95, 0x02},
	{0x96, 0xd0},
	{0x97, 0x05},
	{0x98, 0x00},
	{0x99, 0x00},

	/* MIPI */
	{0xfe, 0x03},
	{0x02, 0x58},
	{0x22, 0x03},
	{0x26, 0x06},
	{0x29, 0x03},
	{0x2b, 0x06},
	{0xfe, 0x01},
	{0x8c, 0x10},
	{0xfe, 0x00},
	{0x3e, 0x91},
	{REG_NULL, 0x00},
};

static const struct gc5035_mode supported_modes[] = {
	{
		.width = 2592,
		.height = 1944,
		.max_fps = 30,
		.exp_def = 0x258,
		.hts_def = 2920,
		.vts_def = 2008,
		.reg_list = gc5035_2592x1944_regs,
	},
	{
		.width = 1296,
		.height = 972,
		.max_fps = 30,
		.exp_def = 0x258,
		.hts_def = 1460,
		.vts_def = 2008,
		.reg_list = gc5035_1296x972_regs,
	},
	{
		.width = 1280,
		.height = 720,
		.max_fps = 60,
		.exp_def = 0x258,
		.hts_def = 1896,
		.vts_def = 1536,
		.reg_list = gc5035_1280x720_regs,
	},
};

static const s64 link_freq_menu_items[] = {
	GC5035_LINK_FREQ_438MHZ
};

static const char * const gc5035_test_pattern_menu[] = {
	"Disabled",
	"Color Bar",
};

static int gc5035_write_reg(struct gc5035 *gc5035, u8 reg, u8 val)
{
	int ret;

	ret = i2c_smbus_write_byte_data(gc5035->client, reg, val);
	if (ret < 0)
		return ret;

	return 0;
}

static int gc5035_write_array(struct gc5035 *gc5035,
			      const struct regval *regs)
{
	int i;
	int ret = 0;

	for (i = 0; ret == 0 && regs[i].addr != REG_NULL; i++) {
		ret = gc5035_write_reg(gc5035, regs[i].addr, regs[i].val);
		if (ret < 0)
			return ret;
	}

	return 0;
}

static int gc5035_read_reg(struct gc5035 *gc5035, u8 reg, u8 *val)
{
	int ret;

	ret = i2c_smbus_read_byte_data(gc5035->client, reg);
	if (ret >= 0) {
		*val = (unsigned char)ret;
		ret = 0;
	}

	return 0;
}

static int gc5035_otp_read_byte(struct gc5035 *gc5035, u16 addr, u8 *val)
{
	struct device *dev = &gc5035->client->dev;
	int ret = 0;

	ret |= gc5035_write_reg(gc5035, 0xfe, 0x02);
	ret |= gc5035_write_reg(gc5035, 0x69, (addr >> 8) & 0x1f);
	ret |= gc5035_write_reg(gc5035, 0x6a, addr & 0xff);
	ret |= gc5035_write_reg(gc5035, 0xf3, 0x20);
	if (ret < 0) {
		dev_err(dev, "failed to write reg\n");
		return ret;
	}

	return gc5035_read_reg(gc5035, 0x6c, val);
}

static int gc5035_otp_read_group(struct gc5035 *gc5035, u16 addr, u8 *data,
				int length)
{
	struct device *dev = &gc5035->client->dev;
	int i;
	int ret = 0;

	if ((((addr & 0x1fff) >> 3) + length) > GC5035_OTP_DATA_LENGTH) {
		dev_err(dev, "out of range, start addr: 0x%.4x, length = %d\n",
			addr & 0x1fff, length);
		return -EINVAL;
	}

	ret |= gc5035_write_reg(gc5035, 0xfe, 0x02);
	ret |= gc5035_write_reg(gc5035, 0x69, (addr >> 8) & 0x1f);
	ret |= gc5035_write_reg(gc5035, 0x6a, addr & 0xff);
	ret |= gc5035_write_reg(gc5035, 0xf3, 0x20);
	ret |= gc5035_write_reg(gc5035, 0xf3, 0x12);
	if (ret < 0) {
		dev_err(dev, "failed to write reg\n");
		return ret;
	}

	for (i = 0; i < length; i++) {
		ret = gc5035_read_reg(gc5035, 0x6c, &data[i]);
		if (ret < 0)
			return ret;
	}

	return gc5035_write_reg(gc5035, 0xf3, 0x00);
}

static void gc5035_update_otp_reg(struct gc5035 *gc5035,
				struct gc5035_reg_update_t *pRegs, u8 *reg)
{
	struct device *dev = &gc5035->client->dev;
	int i, j;
	int base_group;

	for (i = 0; i < GC5035_OTP_REG_MAX_GROUP; i++) {
		base_group = i * GC5035_OTP_REG_BYTE_PER_GROUP;
		for (j = 0; j < GC5035_OTP_REG_REG_PER_GROUP; j++) {
			if (GC5035_CHECK_FLAG(reg[base_group], (4 * j + 3))) {
				pRegs->reg[pRegs->cnt].page =
					(reg[base_group] >> (4 * j)) & 0x07;
				pRegs->reg[pRegs->cnt].addr = reg[base_group +
					j * GC5035_OTP_REG_BYTE_PER_REG + 1];
				pRegs->reg[pRegs->cnt].value = reg[base_group +
					j * GC5035_OTP_REG_BYTE_PER_REG + 2];
				dev_dbg(dev, "register[%d] P%d:0x%x->0x%x\n",
					pRegs->cnt, pRegs->reg[pRegs->cnt].page,
					pRegs->reg[pRegs->cnt].addr,
					pRegs->reg[pRegs->cnt].value);
				pRegs->cnt++;
			}
		}
	}

}

static int gc5035_gcore_read_reg(struct gc5035 *gc5035)
{
	struct device *dev = &gc5035->client->dev;
	struct gc5035_reg_update_t *pRegs = &gc5035_otp_data.regs;
	u8 reg[GC5035_OTP_REG_DATA_SIZE];
	int ret;

	memset(&reg, 0, GC5035_OTP_REG_DATA_SIZE);
	ret = gc5035_otp_read_byte(gc5035, GC5035_OTP_REG_FLAG_OFFSET,
				   &pRegs->flag);
	if (ret)
		return ret;

	dev_dbg(dev, "register update flag = 0x%x\n", pRegs->flag);
	if (pRegs->flag == GC5035_OTP_FLAG_VALID) {
		ret = gc5035_otp_read_group(gc5035, GC5035_OTP_REG_DATA_OFFSET,
					    &reg[0], GC5035_OTP_REG_DATA_SIZE);
		if (ret < 0)
			dev_err(dev, "failed to read otp group\n");

		gc5035_update_otp_reg(gc5035, pRegs, reg);
	}

	return ret;
}

static int gc5035_gcore_read_dpc(struct gc5035 *gc5035)
{
	struct device *dev = &gc5035->client->dev;
	struct gc5035_dpc *pDPC = &gc5035_otp_data.dpc;
	u8 dpcFlag = 0;
	u8 error_number = 0;
	u8 total_number = 0;
	int ret;

	ret = gc5035_otp_read_byte(gc5035, GC5035_OTP_DPC_FLAG_OFFSET,
				   &dpcFlag);
	if (ret)
		return ret;

	dev_dbg(dev, "dpc flag = 0x%x\n", dpcFlag);
	switch (GC5035_GET_2BIT_FLAG(dpcFlag, 0)) {
	case GC5035_OTP_FLAG_EMPTY: {
		dev_dbg(dev, "dpc info is empty!!\n");
		pDPC->flag = GC5035_OTP_FLAG_EMPTY;
		break;
	}
	case GC5035_OTP_FLAG_VALID: {
		dev_dbg(dev, "dpc info is valid!\n");
		ret = gc5035_otp_read_byte(gc5035,
					   GC5035_OTP_DPC_TOTAL_NUMBER_OFFSET,
					   &total_number);
		if (ret)
			return ret;

		ret = gc5035_otp_read_byte(gc5035,
					   GC5035_OTP_DPC_ERROR_NUMBER_OFFSET,
					   &error_number);
		if (ret)
			return ret;

		pDPC->total_num = total_number + error_number;
		pDPC->flag = GC5035_OTP_FLAG_VALID;
		dev_dbg(dev, "total_num = %d\n", pDPC->total_num);
		break;
	}
	default:
		pDPC->flag = GC5035_OTP_FLAG_INVALID;
		break;
	}

	return ret;
}

static int gc5035_otp_read_sensor_info(struct gc5035 *gc5035)
{
	struct device *dev = &gc5035->client->dev;
	int ret;

	ret = gc5035_gcore_read_dpc(gc5035);
	if (ret < 0) {
		dev_err(dev, "failed to read gcore dpc\n");
		return ret;
	}

	ret = gc5035_gcore_read_reg(gc5035);
	if (ret < 0) {
		dev_err(dev, "failed to read gcore reg\n");
		return ret;
	}

	return ret;
}

static int gc5035_otp_update_dd(struct gc5035 *gc5035)
{
	struct device *dev = &gc5035->client->dev;
	struct gc5035_dpc *pDPC = &gc5035_otp_data.dpc;
	int try_cnt = 0;
	int ret = 0;
	u8 state = 0;

	if (pDPC->flag == GC5035_OTP_FLAG_VALID) {
		dev_dbg(dev, "DD auto load start!\n");
		ret |= gc5035_write_reg(gc5035, 0xfe, 0x02);
		ret |= gc5035_write_reg(gc5035, 0xbe, 0x00);
		ret |= gc5035_write_reg(gc5035, 0xa9, 0x01);
		ret |= gc5035_write_reg(gc5035, 0x09, 0x33);
		ret |= gc5035_write_reg(gc5035, 0x01,
					(pDPC->total_num >> 8) & 0x07);
		ret |= gc5035_write_reg(gc5035, 0x02,
					pDPC->total_num & 0xff);
		ret |= gc5035_write_reg(gc5035, 0x03, 0x00);
		ret |= gc5035_write_reg(gc5035, 0x04, 0x80);
		ret |= gc5035_write_reg(gc5035, 0x95, 0x0a);
		ret |= gc5035_write_reg(gc5035, 0x96, 0x30);
		ret |= gc5035_write_reg(gc5035, 0x97, 0x0a);
		ret |= gc5035_write_reg(gc5035, 0x98, 0x32);
		ret |= gc5035_write_reg(gc5035, 0x99, 0x07);
		ret |= gc5035_write_reg(gc5035, 0x9a, 0xa9);
		ret |= gc5035_write_reg(gc5035, 0xf3, 0x80);
		while (try_cnt < 3) {
			ret |= gc5035_read_reg(gc5035, 0x06, &state);
			if ((state | 0xfe) == 0xff)
				mdelay(10);
			else
				break;
			try_cnt++;
		}
		ret |= gc5035_write_reg(gc5035, 0xbe, 0x01);
		ret |= gc5035_write_reg(gc5035, 0x09, 0x00);
		ret |= gc5035_write_reg(gc5035, 0xfe, 0x01);
		ret |= gc5035_write_reg(gc5035, 0x80, 0x02);
		ret |= gc5035_write_reg(gc5035, 0xfe, 0x00);
		if (ret < 0) {
			dev_err(dev, "failed to write reg\n");
			return ret;
		}
	}

	return 0;
}

static int gc5035_otp_update_reg(struct gc5035 *gc5035)
{
	struct device *dev = &gc5035->client->dev;
	struct gc5035_reg_update_t *pRegs = &gc5035_otp_data.regs;
	int i, ret = 0;

	dev_dbg(dev, "reg count = %d\n", pRegs->cnt);

	if (GC5035_CHECK_FLAG(pRegs->flag, 0)) {
		for (i = 0; i < pRegs->cnt; i++) {
			ret = gc5035_write_reg(gc5035, GC5035_PAGE_REG,
					       pRegs->reg[i].page);
			if (ret < 0)
				return ret;

			ret = gc5035_write_reg(gc5035, pRegs->reg[i].addr,
					       pRegs->reg[i].value);
			if (ret < 0)
				return ret;

			dev_dbg(dev, "reg[%d] P%d:0x%x -> 0x%x\n", i,
				pRegs->reg[i].page, pRegs->reg[i].addr,
				pRegs->reg[i].value);
		}
	}

	return ret;
}

static int gc5035_otp_update(struct gc5035 *gc5035)
{
	struct device *dev = &gc5035->client->dev;
	int ret;

	ret = gc5035_otp_update_dd(gc5035);
	if (ret < 0) {
		dev_err(dev, "failed to update otp dd\n");
		return ret;
	}

	ret = gc5035_otp_update_reg(gc5035);
	if (ret < 0) {
		dev_err(dev, "failed to update otp reg\n");
		return ret;
	}

	return ret;
}

static int gc5035_otp_identify(struct gc5035 *gc5035)
{
	struct device *dev = &gc5035->client->dev;
	int ret = 0;

	memset(&gc5035_otp_data, 0, sizeof(gc5035_otp_data));

	ret |= gc5035_write_reg(gc5035, 0xfc, 0x01);
	ret |= gc5035_write_reg(gc5035, 0xf4, 0x40);
	ret |= gc5035_write_reg(gc5035, 0xf5, 0xe9);
	ret |= gc5035_write_reg(gc5035, 0xf6, 0x14);
	ret |= gc5035_write_reg(gc5035, 0xf8, 0x49);
	ret |= gc5035_write_reg(gc5035, 0xf9, 0x82);
	ret |= gc5035_write_reg(gc5035, 0xfa, 0x00);
	ret |= gc5035_write_reg(gc5035, 0xfc, 0x81);
	ret |= gc5035_write_reg(gc5035, 0xfe, 0x00);
	ret |= gc5035_write_reg(gc5035, 0x36, 0x01);
	ret |= gc5035_write_reg(gc5035, 0xd3, 0x87);
	ret |= gc5035_write_reg(gc5035, 0x36, 0x00);
	ret |= gc5035_write_reg(gc5035, 0x33, 0x00);
	ret |= gc5035_write_reg(gc5035, 0xf7, 0x01);
	ret |= gc5035_write_reg(gc5035, 0xfc, 0x8e);
	ret |= gc5035_write_reg(gc5035, 0xfe, 0x00);
	ret |= gc5035_write_reg(gc5035, 0xee, 0x30);
	ret |= gc5035_write_reg(gc5035, 0xfa, 0x10);
	ret |= gc5035_write_reg(gc5035, 0xf5, 0xe9);
	ret |= gc5035_write_reg(gc5035, 0xfe, 0x02);
	ret |= gc5035_write_reg(gc5035, 0x67, 0xc0);
	ret |= gc5035_write_reg(gc5035, 0x59, 0x3f);
	ret |= gc5035_write_reg(gc5035, 0x55, 0x80);
	ret |= gc5035_write_reg(gc5035, 0x65, 0x80);
	ret |= gc5035_write_reg(gc5035, 0x66, 0x03);
	ret |= gc5035_write_reg(gc5035, 0xfe, 0x00);
	if (ret < 0) {
		dev_err(dev, "failed to write reg\n");
		return ret;
	}

	ret = gc5035_otp_read_group(gc5035, GC5035_OTP_ID_DATA_OFFSET,
				    &gc5035_otp_data.otp_id[0],
				    GC5035_OTP_ID_SIZE);
	if (ret < 0)
		dev_err(dev, "failed to read otp group\n");

	ret = gc5035_otp_read_sensor_info(gc5035);
	if (ret < 0) {
		dev_err(dev, "failed to read otp sensor info\n");
		return ret;
	}

	ret |= gc5035_write_reg(gc5035, 0xfe, 0x02);
	ret |= gc5035_write_reg(gc5035, 0x67, 0x00);
	ret |= gc5035_write_reg(gc5035, 0xfe, 0x00);
	ret |= gc5035_write_reg(gc5035, 0xfa, 0x00);
	if (ret < 0) {
		dev_err(dev, "failed to write reg\n");
		return ret;
	}

	return ret;
}

static int gc5035_otp_function(struct gc5035 *gc5035)
{
	struct device *dev = &gc5035->client->dev;
	u8 otp_id[GC5035_OTP_ID_SIZE];
	int i;
	int ret = 0;

	memset(&otp_id, 0, GC5035_OTP_ID_SIZE);

	ret |= gc5035_write_reg(gc5035, 0xfa, 0x10);
	ret |= gc5035_write_reg(gc5035, 0xf5, 0xe9);
	ret |= gc5035_write_reg(gc5035, 0xfe, 0x02);
	ret |= gc5035_write_reg(gc5035, 0x67, 0xc0);
	ret |= gc5035_write_reg(gc5035, 0x59, 0x3f);
	ret |= gc5035_write_reg(gc5035, 0x55, 0x80);
	ret |= gc5035_write_reg(gc5035, 0x65, 0x80);
	ret |= gc5035_write_reg(gc5035, 0x66, 0x03);
	ret |= gc5035_write_reg(gc5035, 0xfe, 0x00);
	if (ret < 0) {
		dev_err(dev, "failed to write reg\n");
		return ret;
	}

	ret = gc5035_otp_read_group(gc5035, GC5035_OTP_ID_DATA_OFFSET,
				    &otp_id[0], GC5035_OTP_ID_SIZE);
	if (ret < 0) {
		dev_err(dev, "failed to read otp group\n");
		return ret;
	}

	for (i = 0; i < GC5035_OTP_ID_SIZE; i++) {
		if (otp_id[i] != gc5035_otp_data.otp_id[i]) {
			dev_dbg(dev, "otp id mismatch, read again.\n");
			memset(&gc5035_otp_data, 0, sizeof(gc5035_otp_data));
			for (i = 0; i < GC5035_OTP_ID_SIZE; i++)
				gc5035_otp_data.otp_id[i] = otp_id[i];

			ret = gc5035_otp_read_sensor_info(gc5035);
			if (ret < 0) {
				dev_err(dev, "failed to read otp info\n");
				return ret;
			}

			break;
		}
	}

	ret = gc5035_otp_update(gc5035);
	if (ret < 0) {
		dev_err(dev, "failed to update otp\n");
		return ret;
	}

	ret |= gc5035_write_reg(gc5035, 0xfe, 0x02);
	ret |= gc5035_write_reg(gc5035, 0x67, 0x00);
	ret |= gc5035_write_reg(gc5035, 0xfe, 0x00);
	ret |= gc5035_write_reg(gc5035, 0xfa, 0x00);
	if (ret < 0) {
		dev_err(dev, "failed to write reg\n");
		return ret;
	}

	return 0;
}

static int gc5035_get_reso_dist(const struct gc5035_mode *mode,
				struct v4l2_mbus_framefmt *framefmt)
{
	return abs(mode->width - framefmt->width) +
	       abs(mode->height - framefmt->height);
}

static const struct gc5035_mode *
gc5035_find_best_fit(struct v4l2_subdev_format *fmt)
{
	struct v4l2_mbus_framefmt *framefmt = &fmt->format;
	int dist;
	int cur_best_fit = 0;
	int cur_best_fit_dist = -1;
	int i;

	for (i = 0; i < ARRAY_SIZE(supported_modes); i++) {
		dist = gc5035_get_reso_dist(&supported_modes[i], framefmt);
		if (cur_best_fit_dist == -1 || dist < cur_best_fit_dist) {
			cur_best_fit_dist = dist;
			cur_best_fit = i;
		}
	}

	return &supported_modes[cur_best_fit];
}

static int gc5035_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
{
	struct gc5035 *gc5035 = to_gc5035(sd);
	const struct gc5035_mode *mode;
	s64 h_blank, vblank_def;

	mutex_lock(&gc5035->mutex);

	mode = gc5035_find_best_fit(fmt);
	fmt->format.code = MEDIA_BUS_FMT_SRGGB10_1X10;
	fmt->format.width = mode->width;
	fmt->format.height = mode->height;
	fmt->format.field = V4L2_FIELD_NONE;
	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
		*v4l2_subdev_get_try_format(sd, cfg, fmt->pad) = fmt->format;
#else
		mutex_unlock(&gc5035->mutex);
		return -ENOTTY;
#endif
	} else {
		gc5035->cur_mode = mode;
		h_blank = mode->hts_def - mode->width;
		__v4l2_ctrl_modify_range(gc5035->hblank, h_blank,
					 h_blank, 1, h_blank);
		vblank_def = mode->vts_def - mode->height;
		__v4l2_ctrl_modify_range(gc5035->vblank, vblank_def,
					 GC5035_VTS_MAX - mode->height,
					 1, vblank_def);
	}

	mutex_unlock(&gc5035->mutex);

	return 0;
}

static int gc5035_get_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
{
	struct gc5035 *gc5035 = to_gc5035(sd);
	const struct gc5035_mode *mode = gc5035->cur_mode;

	mutex_lock(&gc5035->mutex);
	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
		fmt->format = *v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
#else
		mutex_unlock(&gc5035->mutex);
		return -ENOTTY;
#endif
	} else {
		fmt->format.width = mode->width;
		fmt->format.height = mode->height;
		fmt->format.code = MEDIA_BUS_FMT_SRGGB10_1X10;
		fmt->format.field = V4L2_FIELD_NONE;
	}
	mutex_unlock(&gc5035->mutex);

	return 0;
}

static int gc5035_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_pad_config *cfg,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index != 0)
		return -EINVAL;
	code->code = MEDIA_BUS_FMT_SRGGB10_1X10;

	return 0;
}

static int gc5035_enum_frame_sizes(struct v4l2_subdev *sd,
				   struct v4l2_subdev_pad_config *cfg,
				   struct v4l2_subdev_frame_size_enum *fse)
{
	if (fse->index >= ARRAY_SIZE(supported_modes))
		return -EINVAL;

	if (fse->code != MEDIA_BUS_FMT_SRGGB10_1X10)
		return -EINVAL;

	fse->min_width  = supported_modes[fse->index].width;
	fse->max_width  = supported_modes[fse->index].width;
	fse->max_height = supported_modes[fse->index].height;
	fse->min_height = supported_modes[fse->index].height;

	return 0;
}

static int gc5035_enable_test_pattern(struct gc5035 *gc5035, int pattern)
{
	struct device *dev = &gc5035->client->dev;
	int ret;

	if (pattern)
		pattern = GC5035_TEST_PATTERN_ENABLE;
	else
		pattern = GC5035_TEST_PATTERN_DISABLE;

	ret = gc5035_write_reg(gc5035, GC5035_PAGE_REG, GC5035_PAGE_MODE_1);
	if (ret < 0) {
		dev_err(dev, "failed to enable test pattern\n");
		return ret;
	}

	ret = gc5035_write_reg(gc5035, GC5035_REG_TEST_PATTERN, pattern);
	if (ret < 0) {
		dev_err(dev, "failed to enable test pattern\n");
		return ret;
	}

	return gc5035_write_reg(gc5035, GC5035_PAGE_REG, GC5035_PAGE_MODE_0);
}

static int __gc5035_start_stream(struct gc5035 *gc5035)
{
	int ret;

	ret = gc5035_write_array(gc5035, gc5035_global_regs);
	if (ret)
		return ret;

	ret = gc5035_otp_function(gc5035);
	if (ret)
		return ret;

	ret = gc5035_write_array(gc5035, gc5035->cur_mode->reg_list);
	if (ret)
		return ret;

	/* In case these controls are set before streaming */
	ret = __v4l2_ctrl_handler_setup(&gc5035->ctrl_handler);
	if (ret)
		return ret;

	gc5035_write_reg(gc5035, GC5035_PAGE_REG, GC5035_PAGE_MODE_0);
	if (ret)
		return ret;

	return gc5035_write_reg(gc5035, GC5035_REG_CTRL_MODE,
				GC5035_MODE_STREAMING);
}

static int __gc5035_stop_stream(struct gc5035 *gc5035)
{
	int ret;

	ret = gc5035_write_reg(gc5035, GC5035_PAGE_REG, GC5035_PAGE_MODE_0);
	if (ret)
		return ret;

	return gc5035_write_reg(gc5035, GC5035_REG_CTRL_MODE,
				GC5035_MODE_SW_STANDBY);
}

static int gc5035_s_stream(struct v4l2_subdev *sd, int on)
{
	struct gc5035 *gc5035 = to_gc5035(sd);
	struct i2c_client *client = gc5035->client;
	int ret = 0;

	mutex_lock(&gc5035->mutex);
	on = !!on;
	if (on == gc5035->streaming)
		goto unlock_and_return;

	if (on) {
		ret = pm_runtime_get_sync(&client->dev);
		if (ret < 0) {
			pm_runtime_put_noidle(&client->dev);
			goto unlock_and_return;
		}

		ret = __gc5035_start_stream(gc5035);
		if (ret) {
			v4l2_err(sd, "start stream failed while write regs\n");
			pm_runtime_put(&client->dev);
			goto unlock_and_return;
		}
	} else {
		__gc5035_stop_stream(gc5035);
		pm_runtime_put(&client->dev);
	}

	gc5035->streaming = on;

unlock_and_return:
	mutex_unlock(&gc5035->mutex);

	return ret;
}

static int __gc5035_power_on(struct gc5035 *gc5035)
{
	int i, ret;
	struct device *dev = &gc5035->client->dev;

	ret = clk_prepare_enable(gc5035->xvclk);
	if (ret < 0) {
		dev_err(dev, "Failed to enable xvclk\n");
		return ret;
	}

	gpiod_set_value_cansleep(gc5035->reset_gpio, 1);

	for (i = 0; i < gc5035_NUM_SUPPLIES; i++) {
		ret = regulator_enable(gc5035->supplies[i].consumer);
		if (ret) {
			dev_err(dev, "Failed to enable %s: %d\n",
				gc5035->supplies[i].supply, ret);
			goto disable_reg_clk;
		}
	}

	gpiod_set_value_cansleep(gc5035->reset_gpio, 0);

	usleep_range(1000, 1200);

	return 0;

disable_reg_clk:
	for (--i; i >= 0; i--)
		regulator_disable(gc5035->supplies[i].consumer);
	clk_disable_unprepare(gc5035->xvclk);

	return ret;
}

static void __gc5035_power_off(struct gc5035 *gc5035)
{
	struct device *dev = &gc5035->client->dev;
	int i, ret;

	clk_disable_unprepare(gc5035->xvclk);
	gpiod_set_value_cansleep(gc5035->reset_gpio, 1);

	for (i = gc5035_NUM_SUPPLIES - 1; i >= 0; i--) {
		ret = regulator_disable(gc5035->supplies[i].consumer);
		if (ret)
			dev_err(dev, "Failed to disable %s: %d\n",
				gc5035->supplies[i].supply, ret);
	}
}

static int __maybe_unused gc5035_runtime_resume(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct gc5035 *gc5035 = to_gc5035(sd);

	return __gc5035_power_on(gc5035);
}

static int __maybe_unused gc5035_runtime_suspend(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct gc5035 *gc5035 = to_gc5035(sd);

	__gc5035_power_off(gc5035);

	return 0;
}

#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
static int gc5035_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct gc5035 *gc5035 = to_gc5035(sd);
	struct v4l2_mbus_framefmt *try_fmt =
				v4l2_subdev_get_try_format(sd, fh->pad, 0);
	const struct gc5035_mode *def_mode = &supported_modes[0];

	mutex_lock(&gc5035->mutex);
	/* Initialize try_fmt */
	try_fmt->width = def_mode->width;
	try_fmt->height = def_mode->height;
	try_fmt->code = MEDIA_BUS_FMT_SRGGB10_1X10;
	try_fmt->field = V4L2_FIELD_NONE;

	mutex_unlock(&gc5035->mutex);
	/* No crop or compose */

	return 0;
}
#endif

static const struct dev_pm_ops gc5035_pm_ops = {
	SET_RUNTIME_PM_OPS(gc5035_runtime_suspend,
			   gc5035_runtime_resume, NULL)
};

#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
static const struct v4l2_subdev_internal_ops gc5035_internal_ops = {
	.open = gc5035_open,
};
#endif

static const struct v4l2_subdev_video_ops gc5035_video_ops = {
	.s_stream = gc5035_s_stream,
};

static const struct v4l2_subdev_pad_ops gc5035_pad_ops = {
	.enum_mbus_code = gc5035_enum_mbus_code,
	.enum_frame_size = gc5035_enum_frame_sizes,
	.get_fmt = gc5035_get_fmt,
	.set_fmt = gc5035_set_fmt,
};

static const struct v4l2_subdev_ops gc5035_subdev_ops = {
	.video	= &gc5035_video_ops,
	.pad	= &gc5035_pad_ops,
};

static int gc5035_set_exposure(struct gc5035 *gc5035, int val)
{
	int ret;

	ret = gc5035_write_reg(gc5035, GC5035_PAGE_REG, GC5035_PAGE_MODE_0);
	if (ret < 0)
		return ret;

	ret = gc5035_write_reg(gc5035, GC5035_REG_EXPOSURE_H,
			       (val >> 8) & 0x3f);
	if (ret < 0)
		return ret;

	ret = gc5035_write_reg(gc5035, GC5035_REG_EXPOSURE_L,
			       val & 0xff);
	if (ret < 0)
		return ret;

	return 0;
}

static int gc5035_set_analogue_gain(struct gc5035 *gc5035, int val)
{
	int ret;

	ret = gc5035_write_reg(gc5035, GC5035_PAGE_REG, GC5035_PAGE_MODE_0);
	if (ret < 0)
		return ret;

	ret = gc5035_write_reg(gc5035, GC5035_REG_ANALOG_GAIN, val);
	if (ret < 0)
		return ret;

	return 0;
}

static int gc5035_set_digital_gain(struct gc5035 *gc5035, int val)
{
	int ret;

	ret = gc5035_write_reg(gc5035, GC5035_PAGE_REG, GC5035_PAGE_MODE_0);
	if (ret < 0)
		return ret;

	ret = gc5035_write_reg(gc5035, GC5035_REG_DIGI_GAIN_H,
			       (val >> 8) & 0x0f);
	if (ret < 0)
		return ret;

	ret = gc5035_write_reg(gc5035, GC5035_REG_DIGI_GAIN_L, val & 0xfc);
	if (ret < 0)
		return ret;

	return 0;
}

static int gc5035_set_vblank(struct gc5035 *gc5035, int val)
{
	int frame_length = 0;
	int ret;

	frame_length = val + gc5035->cur_mode->height;
	frame_length = frame_length >> 2;
	frame_length = frame_length << 2;

	ret = gc5035_write_reg(gc5035, GC5035_PAGE_REG, GC5035_PAGE_MODE_0);
	if (ret < 0)
		return ret;

	ret = gc5035_write_reg(gc5035, GC5035_REG_VTS_H,
			       (frame_length >> 8) & 0x3f);
	if (ret < 0)
		return ret;

	ret = gc5035_write_reg(gc5035, GC5035_REG_VTS_L,
			       frame_length & 0xff);
	if (ret < 0)
		return ret;

	return 0;
}

static int gc5035_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct gc5035 *gc5035 = container_of(ctrl->handler,
					     struct gc5035, ctrl_handler);
	struct i2c_client *client = gc5035->client;
	s64 max;
	int ret = 0;
	/* Propagate change of current control to all related controls */
	switch (ctrl->id) {
	case V4L2_CID_VBLANK:
		/* Update max exposure while meeting expected vblanking */
		max = gc5035->cur_mode->height + ctrl->val - MARGIN;//margin
		__v4l2_ctrl_modify_range(gc5035->exposure,
					 gc5035->exposure->minimum, max,
					 gc5035->exposure->step,
					 gc5035->exposure->default_value);
		break;
	}

	if (!pm_runtime_get_if_in_use(&client->dev))
		return 0;

	switch (ctrl->id) {
	case V4L2_CID_EXPOSURE:
		ret = gc5035_set_exposure(gc5035, ctrl->val);
		break;
	case V4L2_CID_ANALOGUE_GAIN:
		ret = gc5035_set_analogue_gain(gc5035, ctrl->val);
		break;
	case V4L2_CID_DIGITAL_GAIN:
		ret = gc5035_set_digital_gain(gc5035, ctrl->val);
		break;
	case V4L2_CID_VBLANK:
		ret = gc5035_set_vblank(gc5035, ctrl->val);
		break;
	case V4L2_CID_TEST_PATTERN:
		ret = gc5035_enable_test_pattern(gc5035, ctrl->val);
		break;
	default:
		dev_warn(&client->dev, "%s Unhandled id:0x%x, val:0x%x\n",
			 __func__, ctrl->id, ctrl->val);
		break;
	};

	pm_runtime_put(&client->dev);

	return ret;
}

static const struct v4l2_ctrl_ops gc5035_ctrl_ops = {
	.s_ctrl = gc5035_set_ctrl,
};

static int gc5035_initialize_controls(struct gc5035 *gc5035)
{
	const struct gc5035_mode *mode;
	struct v4l2_ctrl_handler *handler;
	struct v4l2_ctrl *ctrl;
	s64 exposure_max, vblank_def;
	u32 h_blank;
	int ret;

	handler = &gc5035->ctrl_handler;
	mode = gc5035->cur_mode;
	ret = v4l2_ctrl_handler_init(handler, 8);
	if (ret)
		return ret;
	handler->lock = &gc5035->mutex;

	ctrl = v4l2_ctrl_new_int_menu(handler, NULL, V4L2_CID_LINK_FREQ,
				      0, 0, link_freq_menu_items);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	v4l2_ctrl_new_std(handler, NULL, V4L2_CID_PIXEL_RATE,
			  0, GC5035_PIXEL_RATE, 1, GC5035_PIXEL_RATE);

	h_blank = mode->hts_def - mode->width;
	gc5035->hblank = v4l2_ctrl_new_std(handler, NULL, V4L2_CID_HBLANK,
					   h_blank, h_blank, 1, h_blank);
	if (gc5035->hblank)
		gc5035->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	vblank_def = mode->vts_def - mode->height;
	gc5035->vblank = v4l2_ctrl_new_std(handler, &gc5035_ctrl_ops,
					   V4L2_CID_VBLANK, vblank_def,
					   GC5035_VTS_MAX - mode->height,
					   1, vblank_def);

	exposure_max = mode->vts_def - MARGIN;
	gc5035->exposure = v4l2_ctrl_new_std(handler, &gc5035_ctrl_ops,
					     V4L2_CID_EXPOSURE,
					     GC5035_EXPOSURE_MIN, exposure_max,
					     GC5035_EXPOSURE_STEP,
					     mode->exp_def);

	gc5035->anal_gain = v4l2_ctrl_new_std(handler, &gc5035_ctrl_ops,
					      V4L2_CID_ANALOGUE_GAIN,
					      ANALOG_GAIN_MIN, ANALOG_GAIN_MAX,
					      ANALOG_GAIN_STEP,
					      ANALOG_GAIN_DEFAULT);

	gc5035->digi_gain = v4l2_ctrl_new_std(handler, &gc5035_ctrl_ops,
					      V4L2_CID_DIGITAL_GAIN,
					      GC5035_DIGI_GAIN_MIN,
					      GC5035_DIGI_GAIN_MAX,
					      GC5035_DIGI_GAIN_STEP,
					      GC5035_DIGI_GAIN_DEFAULT);

	gc5035->test_pattern = v4l2_ctrl_new_std_menu_items(handler,
				&gc5035_ctrl_ops, V4L2_CID_TEST_PATTERN,
				ARRAY_SIZE(gc5035_test_pattern_menu) - 1,
				0, 0, gc5035_test_pattern_menu);

	if (handler->error) {
		ret = handler->error;
		dev_err(&gc5035->client->dev,
			"Failed to init controls(%d)\n", ret);
		goto err_free_handler;
	}

	gc5035->subdev.ctrl_handler = handler;

	return 0;

err_free_handler:
	v4l2_ctrl_handler_free(handler);

	return ret;
}

static int gc5035_check_sensor_id(struct gc5035 *gc5035,
				  struct i2c_client *client)
{
	struct device *dev = &gc5035->client->dev;
	u16 id;
	u8 pid = 0;
	u8 ver = 0;
	int ret;

	ret = gc5035_read_reg(gc5035, GC5035_REG_CHIP_ID_H, &pid);
	if (ret)
		return ret;

	ret = gc5035_read_reg(gc5035, GC5035_REG_CHIP_ID_L, &ver);
	if (ret)
		return ret;

	id = GC5035_ID(pid, ver);
	if (id != CHIP_ID) {
		dev_err(dev, "Unexpected sensor id(%04x)\n", id);
		return -EINVAL;
	}

	dev_info(dev, "Detected GC%04x sensor\n", id);

	return 0;
}

static int gc5035_configure_regulators(struct gc5035 *gc5035)
{
	int i;

	for (i = 0; i < gc5035_NUM_SUPPLIES; i++)
		gc5035->supplies[i].supply = gc5035_supply_names[i];

	return devm_regulator_bulk_get(&gc5035->client->dev,
				       gc5035_NUM_SUPPLIES,
				       gc5035->supplies);
}

static int gc5035_probe(struct i2c_client *client,
			const struct i2c_device_id *id)
{
	struct device *dev = &client->dev;
	struct gc5035 *gc5035;
	struct v4l2_subdev *sd;
	int ret;

	gc5035 = devm_kzalloc(dev, sizeof(*gc5035), GFP_KERNEL);
	if (!gc5035)
		return -ENOMEM;

	gc5035->client = client;
	gc5035->cur_mode = &supported_modes[0];

	gc5035->xvclk = devm_clk_get(dev, "xvclk");
	if (IS_ERR(gc5035->xvclk)) {
		dev_err(dev, "Failed to get xvclk\n");
		return -EINVAL;
	}

	ret = clk_set_rate(gc5035->xvclk, GC5035_XVCLK_FREQ);
	if (ret < 0) {
		dev_err(dev, "Failed to set xvclk rate (24MHz)\n");
		return ret;
	}
	if (clk_get_rate(gc5035->xvclk) != GC5035_XVCLK_FREQ)
		dev_warn(dev, "xvclk mismatched, modes are based on 24MHz\n");

	gc5035->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(gc5035->reset_gpio)) {
		dev_err(dev, "Failed to get reset-gpios\n");
		return -EINVAL;
	}

	ret = gc5035_configure_regulators(gc5035);
	if (ret) {
		dev_err(dev, "Failed to get power regulators\n");
		return ret;
	}

	mutex_init(&gc5035->mutex);

	sd = &gc5035->subdev;
	v4l2_i2c_subdev_init(sd, client, &gc5035_subdev_ops);
	ret = gc5035_initialize_controls(gc5035);
	if (ret)
		goto err_destroy_mutex;

	ret = __gc5035_power_on(gc5035);
	if (ret)
		goto err_free_handler;

	ret = gc5035_check_sensor_id(gc5035, client);
	if (ret)
		goto err_power_off;

	ret = gc5035_otp_identify(gc5035);
	if (ret)
		goto err_power_off;

#ifdef CONFIG_VIDEO_V4L2_SUBDEV_API
	sd->internal_ops = &gc5035_internal_ops;
	sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
#endif
	gc5035->pad.flags = MEDIA_PAD_FL_SOURCE;
	sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;
	ret = media_entity_pads_init(&sd->entity, 1, &gc5035->pad);
	if (ret < 0)
		goto err_power_off;

	ret = v4l2_async_register_subdev_sensor_common(sd);
	if (ret) {
		dev_err(dev, "v4l2 async register subdev failed\n");
		goto err_clean_entity;
	}

	pm_runtime_set_active(dev);
	pm_runtime_enable(dev);
	pm_runtime_idle(dev);

	return 0;

err_clean_entity:
	media_entity_cleanup(&sd->entity);
err_power_off:
	__gc5035_power_off(gc5035);
err_free_handler:
	v4l2_ctrl_handler_free(&gc5035->ctrl_handler);
err_destroy_mutex:
	mutex_destroy(&gc5035->mutex);

	return ret;
}

static int gc5035_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct gc5035 *gc5035 = to_gc5035(sd);

	v4l2_async_unregister_subdev(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(&gc5035->ctrl_handler);
	mutex_destroy(&gc5035->mutex);
	pm_runtime_disable(&client->dev);
	if (!pm_runtime_status_suspended(&client->dev))
		__gc5035_power_off(gc5035);
	pm_runtime_set_suspended(&client->dev);

	return 0;
}

static const struct of_device_id gc5035_of_match[] = {
	{ .compatible = "galaxycore,gc5035" },
	{},
};
MODULE_DEVICE_TABLE(of, gc5035_of_match);

static struct i2c_driver gc5035_i2c_driver = {
	.driver = {
		.name = "gc5035",
		.pm = &gc5035_pm_ops,
		.of_match_table = of_match_ptr(gc5035_of_match),
	},
	.probe		= &gc5035_probe,
	.remove		= &gc5035_remove,
};

module_i2c_driver(gc5035_i2c_driver);

MODULE_AUTHOR("Hao He <hao.he@bitland.com.cn>");
MODULE_DESCRIPTION("GalaxyCore gc5035 sensor driver");
MODULE_LICENSE("GPL v2");
