// SPDX-License-Identifier: GPL-2.0
// Copyright (c) 2020 MediaTek Inc.

/*****************************************************************************
 *
 * Filename:
 * ---------
 *     os04a10mipi_Sensor.c
 *
 * Project:
 * --------
 *     ALPS
 *
 * Description:
 * ------------
 *     Source code of Sensor driver
 *
 *
 *------------------------------------------------------------------------------
 * Upper this line, this part is controlled by CC/CQ. DO NOT MODIFY!!
 *============================================================================
 ****************************************************************************/

#include <linux/videodev2.h>
#include <linux/i2c.h>
#include <linux/platform_device.h>
#include <linux/delay.h>
#include <linux/cdev.h>
#include <linux/uaccess.h>
#include <linux/fs.h>
#include <linux/atomic.h>
#include <linux/types.h>

#include "kd_camera_typedef.h"
#include "kd_imgsensor.h"
#include "kd_imgsensor_define_v4l2.h"
#include "kd_imgsensor_errcode.h"

#include "os04a10mipiraw_Sensor.h"

#include "adaptor-subdrv.h"
#include "adaptor-i2c.h"

#define read_cmos_sensor(...) subdrv_i2c_rd_u8(__VA_ARGS__)
#define write_cmos_sensor(...) subdrv_i2c_wr_u8(__VA_ARGS__)
#define os04a10_table_write_cmos_sensor(...) subdrv_i2c_wr_regs_u8(__VA_ARGS__)
#define OS04A10_N_ROUND_UP(n, d) ((((n) + (d) - 1) / (d)) * (d))
#define OS04A10_N_ROUND_DOWN(n, d) (((n) / (d)) * (d))

/************************Modify Following Strings for Debug********************/
#define PFX "os04a10_camera_sensor"
#define LOG_1 LOG_INF("os04a10,MIPI 4LANE\n")
/************************   Modify end    *************************************/

#define LOG_INF(format, args...) pr_err(PFX "[%s] " format, __func__, ##args)
//#define _DOL_MODE_
//#define _UPDATE_WITH_GAIN_

static struct imgsensor_info_struct imgsensor_info = {
	.sensor_id = OS04A10_SENSOR_ID,
	.checksum_value = 0xD1EFF68B,
	.pre = {
		.pclk = 108000000,
		.linelength = 1624,
		.framelength = 2196,
		.startx = 0,
		.starty = 0,
		.grabwindow_width = 2688,
		.grabwindow_height = 1520,
		.mipi_data_lp2hs_settle_dc = 85,
		.mipi_pixel_rate = 435000000,
		.max_framerate = 300,
	},
	.cap = {
		.pclk = 107000000,
		.linelength = 1624,
		.framelength = 2196,
		.startx = 0,
		.starty = 0,
		.grabwindow_width = 2688,
		.grabwindow_height = 1520,
		.mipi_data_lp2hs_settle_dc = 85,
		.mipi_pixel_rate = 124000000,
		.max_framerate = 300,
	},
	.normal_video = {
		.pclk = 107000000,
		.linelength = 1624,
		.framelength = 2196,
		.startx = 0,
		.starty = 0,
		.grabwindow_width = 2688,
		.grabwindow_height = 1520,
		.mipi_data_lp2hs_settle_dc = 85,
		.mipi_pixel_rate = 125000000,
		.max_framerate = 300,
	},
	.hs_video = {
		.pclk = 107000000,
		.linelength = 1624,
		.framelength = 2196,
		.startx = 0,
		.starty = 0,
		.grabwindow_width = 2688,
		.grabwindow_height = 1520,
		.mipi_data_lp2hs_settle_dc = 85,
		.mipi_pixel_rate = 126000000,
		.max_framerate = 300,
	},
	.slim_video = {
		.pclk = 107000000,
		.linelength = 1624,
		.framelength = 2196,
		.startx = 0,
		.starty = 0,
		.grabwindow_width = 2688,
		.grabwindow_height = 1520,
		.mipi_data_lp2hs_settle_dc = 85,
		.mipi_pixel_rate = 127000000,
		.max_framerate = 300,
	},
	.custom1 = {
		.pclk = 216000000,
		.linelength = 1476,
		.framelength = 1624,
		.startx = 0,
		.starty = 0,
		.grabwindow_width = 2688,
		.grabwindow_height = 1520,
		.mipi_data_lp2hs_settle_dc = 85,
		.mipi_pixel_rate = 368000000,
		.max_framerate = 300,
	},
	.custom2 = {
		.pclk = 107000000,
		.linelength = 2196,
		.framelength = 1624,
		.startx = 0,
		.starty = 0,
		.grabwindow_width = 2688,
		.grabwindow_height = 1520,
		.mipi_data_lp2hs_settle_dc = 85,
		.mipi_pixel_rate = 128000000,
		.max_framerate = 300,
	},
	.custom3 = {
		.pclk = 107000000,
		.linelength = 2196,
		.framelength = 1624,
		.startx = 0,
		.starty = 0,
		.grabwindow_width = 2688,
		.grabwindow_height = 1520,
		.mipi_data_lp2hs_settle_dc = 85,
		.mipi_pixel_rate = 128000000,
		.max_framerate = 300,
	},
	.margin = 50,
	.min_shutter = 3,
	.min_gain = 64,
	.max_gain = 254788,
	.min_gain_iso = 100,
	.exp_step = 4,
	.gain_step = 1,
	.gain_type = 3,
	.max_frame_length = 0xffff,
	.ae_shut_delay_frame = 0,
	.ae_sensor_gain_delay_frame = 0,
	.ae_ispGain_delay_frame = 2,
	.ihdr_support = 0,	/* 1, support; 0,not support */
	.ihdr_le_firstline = 0,	/* 1,le first ; 0, se first */
	.sensor_mode_num = 8,	/* support sensor mode num */
	.frame_time_delay_frame = 3,
	.cap_delay_frame = 2,	/* enter capture delay frame num */
	.pre_delay_frame = 2,	/* enter preview delay frame num */
	.video_delay_frame = 2,	/* enter video delay frame num */
	.hs_video_delay_frame = 2, /* enter high speed video  delay frame num */
	.custom1_delay_frame = 2,
	.custom2_delay_frame = 2,
	.custom3_delay_frame = 2,
	.isp_driving_current = ISP_DRIVING_8MA,	/* mclk driving current */

	/* sensor_interface_type */
	.sensor_interface_type = SENSOR_INTERFACE_TYPE_MIPI,

	/* 0,MIPI_OPHY_NCSI2;  1,MIPI_OPHY_CSI2 */
	.mipi_sensor_type = MIPI_OPHY_NCSI2,
	.mipi_settle_delay_mode = MIPI_SETTLEDELAY_AUTO,
	/* 0,MIPI_SETTLEDELAY_AUTO; 1,MIPI_SETTLEDELAY_MANNUAL */

	/* sensor output first pixel color */
	.sensor_output_dataformat = SENSOR_OUTPUT_FORMAT_RAW_B,
	.mclk = 24,	/* mclk value, suggest 24 or 26 for 24Mhz or 26Mhz */
	.mipi_lane_num = SENSOR_MIPI_4_LANE,	/* mipi lane num */
	.i2c_addr_table = {0x6c, 0xff},
/* record sensor support all write id addr, only supprt 4must end with 0xff */
	.i2c_speed = 400,	/* i2c read/write speed */
};


/* Sensor output window information */
static struct SENSOR_WINSIZE_INFO_STRUCT imgsensor_winsize_info[10] = {
	{2688, 1520, 0, 0, 2688, 1520, 2688, 1520,
	 0000, 0000, 2688, 1520, 0, 0, 2688, 1520},
	{2688, 1520, 0, 0, 2688, 1520, 2688, 1520,
	 0000, 0000, 2688, 1520, 0, 0, 2688, 1520},
	{2688, 1520, 0, 0, 2688, 1520, 2688, 1520,
	 0000, 0000, 2688, 1520, 0, 0, 2688, 1520},
	{2688, 1520, 0, 0, 2688, 1520, 2688, 1520,
	 0000, 0000, 2688, 1520, 0, 0, 2688, 1520},
	{2688, 1520, 0, 0, 2688, 1520, 2688, 1520,
	 0000, 0000, 2688, 1520, 0, 0, 2688, 1520},
	{2688, 1520, 0, 0, 2688, 1520, 2688, 1520,
	 0000, 0000, 2688, 1520, 0, 0, 2688, 1520},
	{2688, 1520, 0, 0, 2688, 1520, 2688, 1520,
	 0000, 0000, 2688, 1520, 0, 0, 2688, 1520},
	{2688, 1520, 0, 0, 2688, 1520, 2688, 1520,
	 0000, 0000, 2688, 1520, 0, 0, 2688, 1520},
};

#ifdef IMGSENSOR_VC_ROUTING
static struct v4l2_mbus_frame_desc_entry frame_desc_prev[] = {
	{
		.bus.csi2 = {
			.channel = 0,
			.data_type = 0x2b,
			.hsize = 0xA80,
			.vsize = 0x5F0,
			.user_data_desc = V4L2_MBUS_CSI2_USER_DEFINED_DATA_DESC_HDR_LE,
		},
	}
};

static struct v4l2_mbus_frame_desc_entry frame_desc_cap[] = {
	{
		.bus.csi2 = {
			.channel = 0,
			.data_type = 0x2b,
			.hsize = 0xA80,
			.vsize = 0x5F0,
			.user_data_desc = V4L2_MBUS_CSI2_USER_DEFINED_DATA_DESC_HDR_LE,
		},
	},
};

static struct v4l2_mbus_frame_desc_entry frame_desc_vid[] = {
	{
		.bus.csi2 = {
			.channel = 0,
			.data_type = 0x2b,
			.hsize = 0xA80,
			.vsize = 0x5F0,
			.user_data_desc = V4L2_MBUS_CSI2_USER_DEFINED_DATA_DESC_HDR_LE,
		},
	},
};


static struct v4l2_mbus_frame_desc_entry frame_desc_cus1[] = {
	{
		.bus.csi2 = {
			.channel = 0,
			.data_type = 0x2b,
			.hsize = 0xA80,
			.vsize = 0x5F0,
			.user_data_desc = V4L2_MBUS_CSI2_USER_DEFINED_DATA_DESC_HDR_LE,
		},
	},
	{
		.bus.csi2 = {
			.channel = 1,
			.data_type = 0x2b,
			.hsize = 0xA80,
			.vsize = 0x5F0,
			.user_data_desc = V4L2_MBUS_CSI2_USER_DEFINED_DATA_DESC_HDR_ME,
		},
	},
	{
		.bus.csi2 = {
			.channel = 2,
			.data_type = 0x2b,
			.hsize = 0xA80,
			.vsize = 0x5F0,
			.user_data_desc = V4L2_MBUS_CSI2_USER_DEFINED_DATA_DESC_HDR_SE,
		},
	},
};

static struct v4l2_mbus_frame_desc_entry frame_desc_cus2[] = {
	{
		.bus.csi2 = {
			.channel = 0,
			.data_type = 0x2b,
			.hsize = 0xA80,
			.vsize = 0x5F0,
			.user_data_desc = V4L2_MBUS_CSI2_USER_DEFINED_DATA_DESC_HDR_LE,
		},
	},
	{
		.bus.csi2 = {
			.channel = 1,
			.data_type = 0x2b,
			.hsize = 0xA80,
			.vsize = 0x5F0,
			.user_data_desc = V4L2_MBUS_CSI2_USER_DEFINED_DATA_DESC_HDR_ME,
		},
	},
	{
		.bus.csi2 = {
			.channel = 2,
			.data_type = 0x2b,
			.hsize = 0xA80,
			.vsize = 0x5F0,
			.user_data_desc = V4L2_MBUS_CSI2_USER_DEFINED_DATA_DESC_HDR_SE,
		},
	},
};

static struct v4l2_mbus_frame_desc_entry frame_desc_cus3[] = {
	{
		.bus.csi2 = {
			.channel = 0,
			.data_type = 0x2b,
			.hsize = 0xA80,
			.vsize = 0x5F0,
			.user_data_desc = V4L2_MBUS_CSI2_USER_DEFINED_DATA_DESC_HDR_LE,
		},
	}
};

static int get_frame_desc(struct subdrv_ctx *ctx,
		int scenario_id, struct v4l2_mbus_frame_desc *fd)
{
	switch (scenario_id) {
	case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		fd->type = V4L2_MBUS_FRAME_DESC_TYPE_CSI2;
		fd->num_entries = ARRAY_SIZE(frame_desc_prev);
		memcpy(fd->entry, frame_desc_prev, sizeof(frame_desc_prev));
		break;
	case SENSOR_SCENARIO_ID_NORMAL_CAPTURE:
		fd->type = V4L2_MBUS_FRAME_DESC_TYPE_CSI2;
		fd->num_entries = ARRAY_SIZE(frame_desc_cap);
		memcpy(fd->entry, frame_desc_cap, sizeof(frame_desc_cap));
		break;
	case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
		fd->type = V4L2_MBUS_FRAME_DESC_TYPE_CSI2;
		fd->num_entries = ARRAY_SIZE(frame_desc_vid);
		memcpy(fd->entry, frame_desc_vid, sizeof(frame_desc_vid));
		break;
	case SENSOR_SCENARIO_ID_CUSTOM1:
		fd->type = V4L2_MBUS_FRAME_DESC_TYPE_CSI2;
		fd->num_entries = ARRAY_SIZE(frame_desc_cus1);
		memcpy(fd->entry, frame_desc_cus1, sizeof(frame_desc_cus1));
		break;
	case SENSOR_SCENARIO_ID_CUSTOM2:
		fd->type = V4L2_MBUS_FRAME_DESC_TYPE_CSI2;
		fd->num_entries = ARRAY_SIZE(frame_desc_cus2);
		memcpy(fd->entry, frame_desc_cus2, sizeof(frame_desc_cus2));
		break;
	case SENSOR_SCENARIO_ID_CUSTOM3:
		fd->type = V4L2_MBUS_FRAME_DESC_TYPE_CSI2;
		fd->num_entries = ARRAY_SIZE(frame_desc_cus3);
		memcpy(fd->entry, frame_desc_cus3, sizeof(frame_desc_cus3));
		break;
	default:
		return -1;
	}

	return 0;
}
#endif

static void set_dummy(struct subdrv_ctx *ctx)
{
	LOG_INF("frame_length = %d, line_length = %d\n",
				ctx->frame_length,
				ctx->line_length);

	write_cmos_sensor(ctx, 0x380E, ctx->frame_length >> 8);
	write_cmos_sensor(ctx, 0x380F, ctx->frame_length & 0xFF);


}				/*    set_dummy  */

static kal_uint32 return_sensor_id(struct subdrv_ctx *ctx)
{
	kal_uint32 ret = 0x00;

	ret = ((read_cmos_sensor(ctx, 0x300A) << 16) | read_cmos_sensor(ctx, 0x300B) << 8 | read_cmos_sensor(ctx, 0x300C));
	LOG_INF("sensor id: [0x%x]\n", ret);

	return ret;
}

static void set_max_framerate(struct subdrv_ctx *ctx, UINT16 framerate, kal_bool min_framelength_en)
{
	kal_uint32 frame_length = ctx->frame_length;
	/* unsigned long flags; */

	LOG_INF("framerate = %d, min framelength should enable %d\n",
			framerate,
			min_framelength_en);

	frame_length = ctx->pclk / framerate * 10 / ctx->line_length;
	ctx->frame_length =
	    (frame_length > ctx->min_frame_length)
	    ? frame_length : ctx->min_frame_length;

	ctx->dummy_line =
		ctx->frame_length - ctx->min_frame_length;
	/* dummy_line = frame_length - ctx->min_frame_length; */
	/* if (dummy_line < 0) */
	/* ctx->dummy_line = 0; */
	/* else */
	/* ctx->dummy_line = dummy_line; */
	/* ctx->frame_length = frame_length + ctx->dummy_line; */
	if (ctx->frame_length > imgsensor_info.max_frame_length) {
		ctx->frame_length = imgsensor_info.max_frame_length;
		ctx->dummy_line =
			ctx->frame_length - ctx->min_frame_length;
	}
	if (min_framelength_en)
		ctx->min_frame_length = ctx->frame_length;
	set_dummy(ctx);
}				/*    set_max_framerate  */

static void write_shutter(struct subdrv_ctx *ctx, kal_uint32 shutter)
{
#if 0
	kal_uint16 realtime_fps = 0;
	kal_uint32 SHR0 = 0;

	if (shutter > ctx->min_frame_length - imgsensor_info.margin)
		ctx->frame_length = shutter + imgsensor_info.margin;
	else
		ctx->frame_length = ctx->min_frame_length;
	if (ctx->frame_length > imgsensor_info.max_frame_length)
		ctx->frame_length = imgsensor_info.max_frame_length;
	if (shutter < imgsensor_info.min_shutter)
		shutter = imgsensor_info.min_shutter;

	if (ctx->autoflicker_en) {
		realtime_fps = ctx->pclk /
			ctx->line_length * 10 / ctx->frame_length;
		if (realtime_fps >= 297 && realtime_fps <= 305)
			set_max_framerate(ctx, 296, 0);
		else if (realtime_fps >= 147 && realtime_fps <= 150)
			set_max_framerate(ctx, 146, 0);
		else {
			// Extend frame length
			//write_cmos_sensor_8(ctx, 0x3001, 1);
			write_cmos_sensor(ctx, 0x380E,
				ctx->frame_length >> 8);
			write_cmos_sensor(ctx, 0x380F,
				ctx->frame_length & 0xFF);
			//write_cmos_sensor_8(ctx, 0x3001, 0);
		}
	} else {
		// Extend frame length
		//write_cmos_sensor_8(ctx, 0x3001, 1);
		write_cmos_sensor(ctx, 0x380E, ctx->frame_length >> 8);
		write_cmos_sensor(ctx, 0x380F, ctx->frame_length & 0xFF);
		//write_cmos_sensor_8(ctx, 0x3001, 0);
	}

	// Update Shutter
	//write_cmos_sensor_8(ctx, 0x3001, 1);
	SHR0 = ctx->frame_length - shutter;
	write_cmos_sensor(ctx, 0x3059, (SHR0 >> 8) & 0xFF);
	write_cmos_sensor(ctx, 0x3058, SHR0  & 0xFF);

	LOG_INF("shutter =%d, SHR0 = %d, framelength =%d\n",
		shutter, SHR0, ctx->frame_length);
#endif
}	/*	write_shutter  */


/*************************************************************************
 * FUNCTION
 *    set_shutter
 *
 * DESCRIPTION
 *    This function set e-shutter of sensor to change exposure time.
 *
 * PARAMETERS
 *    iShutter : exposured lines
 *
 * RETURNS
 *    None
 *
 * GLOBALS AFFECTED
 *
 *************************************************************************/
static void set_shutter(struct subdrv_ctx *ctx, kal_uint32 shutter)
{
	ctx->shutter = shutter;

	write_shutter(ctx, shutter);
} /*    set_shutter */

static kal_uint32 gain2reg(struct subdrv_ctx *ctx, const kal_uint32 gain)
{
	kal_uint32 iReg = 0x0000;
	iReg = gain*128/BASEGAIN;

	return iReg;
}

/*************************************************************************
 * FUNCTION
 *    set_gain
 *
 * DESCRIPTION
 *    This function is to set global gain to sensor.
 *
 * PARAMETERS
 *    iGain : sensor global gain(base: 0x40)
 *
 * RETURNS
 *    the actually gain set to sensor.
 *
 * GLOBALS AFFECTED
 *
 *************************************************************************/
static kal_uint16 set_gain(struct subdrv_ctx *ctx, kal_uint32 gain)
{
#if 0
	kal_uint32 reg_gain;
	/* 0x350A[0:1], 0x350B[0:7] AGC real gain */
	/* [0:3] = N meams N /16 X    */
	/* [4:9] = M meams M X         */
	/* Total gain = M + N /16 X   */

	/*  */
	if (gain < imgsensor_info.min_gain || gain > imgsensor_info.max_gain) {
		LOG_INF("Error gain setting");

		if (gain < imgsensor_info.min_gain)
			gain = imgsensor_info.min_gain;
		else
			gain = imgsensor_info.max_gain;
	}

	reg_gain = gain2reg(ctx, gain);
	ctx->gain = reg_gain;
	LOG_INF("gain = %d, reg_gain = 0x%x\n ", gain, reg_gain);
	/* Global analog Gain for Long expo */
	write_cmos_sensor(ctx, 0x30E9, (reg_gain >> 8) & 0xFF);
	write_cmos_sensor(ctx, 0x30E8, reg_gain & 0xFF);

#endif
	return gain;
}				/*    set_gain  */

static void hdr_write_shutter(struct subdrv_ctx *ctx, kal_uint32 LE, kal_uint32 SE)
{
}

static void hdr_write_gain(struct subdrv_ctx *ctx, kal_uint32 lgain, kal_uint32 sgain)
{
}

static void hdr_write_tri_shutter(struct subdrv_ctx *ctx,
			kal_uint32 LE, kal_uint32 ME, kal_uint32 SE)
{
	kal_uint32 TE;
	kal_uint32 FSC;
	kal_uint32 SHR0;
	kal_uint32 SHR1;
	kal_uint32 RHS1;
	kal_uint32 SHR2;
	kal_uint32 RHS2;
	//kal_uint32 realtime_fps;

	LOG_INF("E! le:%d[0x%x], me:%d[0x%x], se:%d[0x%x]\n",
			LE, LE, ME, ME, SE, SE);

	TE = LE + ME + SE + 109 + imgsensor_info.margin;
	FSC = ctx->frame_length * 4;
	if (FSC < TE) {
		ctx->frame_length = TE/4 + 4;
		FSC = ctx->frame_length * 4;
	} else
		ctx->frame_length = ctx->min_frame_length;

	if (imgsensor_info.max_frame_length < FSC) {
		FSC = imgsensor_info.max_frame_length;
		ctx->frame_length = TE/4;
	}

	/*	sony spec: SHR1 restrictions
	 *	1. need to meet 3n+1
	 *	2. 13 <= SHR1 <= RHS1-3
	 */
	SHR1 = 13;

	/*	sony spec: RHS1 restrictions
	 *	1. need to meet 6n+1
	 *	2. SHR1+3 <= RHS1 <= SHR2-13
	 *	3. RHS1 < BRL*3
	 */

	RHS1 = OS04A10_N_ROUND_UP((SHR1 + ME), 6) + 1;

	/* sony spec: SHR2 restrictions
	 * 1. need to meet 3n+2
	 * 2. RHS+13 <= SHR2 <= RHS2-3
	 */

	SHR2 = OS04A10_N_ROUND_UP((RHS1 + SHR1), 3) + 2;

	/* sony spec: RHS2 restrictions
	 * 1. need to meet 6n+2
	 * 2. SHR2+3 <= RHS2 <= SHR0-13
	 * 3. RHS2 < (RHS1+(BRL*3))
	 */

	RHS2 = OS04A10_N_ROUND_UP((SHR2 + SE), 6) + 2;
	if (SE <= 3)
		RHS2 = RHS2 + 3;

	/* sony spec: SHR0 restrictions
	 *	1. need to meet 3n
	 *	2. RHS2+13 <= SHR0 <= FSC-3
	 */

	SHR0 = OS04A10_N_ROUND_UP((FSC - LE), 3);
	if (LE <= 3)
		SHR0 = OS04A10_N_ROUND_UP((SHR0 - 3), 3);

	LOG_INF("SHR0=%d, SHR1=%d, RHS1=%d, SHR2=%d, RHS2=%d\n",
		SHR0, SHR1, RHS1, SHR2, RHS2);
/*
	if (ctx->autoflicker_en) {
		realtime_fps = ctx->pclk / 4 /
			ctx->line_length * 10 / ctx->frame_length;
		if (realtime_fps >= 297 && realtime_fps <= 305)
			set_3exp_max_framerate(ctx, 296, 0);
		else if (realtime_fps >= 147 && realtime_fps <= 150)
			set_3exp_max_framerate(ctx, 146, 0);
		else {
			// Extend frame length
			write_cmos_sensor(ctx, 0x380E,
				ctx->frame_length >> 8);
			write_cmos_sensor(ctx, 0x380F,
				ctx->frame_length & 0xFF);
		}
	} else {
		// Extend frame length
		write_cmos_sensor(ctx, 0x380E, ctx->frame_length >> 8);
		write_cmos_sensor(ctx, 0x380F, ctx->frame_length & 0xFF);
	}
*/
	write_cmos_sensor(ctx, 0x3001, 0x01);

	/* LE */
	write_cmos_sensor(ctx, 0x3058, SHR0 & 0xFF);
	write_cmos_sensor(ctx, 0x3059, SHR0 >> 8 & 0xFF);
	write_cmos_sensor(ctx, 0x305A, SHR0 >> 16 & 0xF);
	/* ME */
	write_cmos_sensor(ctx, 0x305C, SHR1 & 0xFF);
	write_cmos_sensor(ctx, 0x305D, SHR1 >> 8 & 0xFF);
	write_cmos_sensor(ctx, 0x305E, SHR1 >> 16 & 0xF);
	write_cmos_sensor(ctx, 0x3068, RHS1 & 0xFF);
	write_cmos_sensor(ctx, 0x3069, RHS1 >> 8 & 0xFF);
	write_cmos_sensor(ctx, 0x306A, RHS1 >> 16 & 0xF);
	/* SE */
	write_cmos_sensor(ctx, 0x3060, SHR2 & 0xFF);
	write_cmos_sensor(ctx, 0x3061, SHR2 >> 8 & 0xFF);
	write_cmos_sensor(ctx, 0x3062, SHR2 >> 16 & 0xF);
	write_cmos_sensor(ctx, 0x306C, RHS2 & 0xFF);
	write_cmos_sensor(ctx, 0x306D, RHS2 >> 8 & 0xFF);
	write_cmos_sensor(ctx, 0x306E, RHS2 >> 16 & 0xF);

	write_cmos_sensor(ctx, 0x3001, 0x00);

	LOG_INF("X! FINAL:le:%d[0x%x], me:%d[0x%x], se:%d[0x%x]\n",
			FSC-SHR0, FSC-SHR0, RHS1-SHR1, RHS1-SHR1, RHS2-SHR2, RHS2-SHR2);
	LOG_INF("X! FINAL:framelength:%d, FSC:%d\n",
			ctx->frame_length, FSC);
}


static void hdr_write_tri_gain(struct subdrv_ctx *ctx,
			kal_uint32 lgain, kal_uint32 mgain, kal_uint32 sgain)
{
	kal_uint32 reg_lgain;
	kal_uint32 reg_mgain;
	kal_uint32 reg_sgain;

	if (lgain < imgsensor_info.min_gain || lgain > imgsensor_info.max_gain) {
		LOG_INF("Error lgain setting");

		if (lgain < imgsensor_info.min_gain)
			lgain = imgsensor_info.min_gain;
		else
			lgain = imgsensor_info.max_gain;
	}
	if (mgain < imgsensor_info.min_gain || mgain > imgsensor_info.max_gain) {
		LOG_INF("Error mgain setting");

		if (mgain < imgsensor_info.min_gain)
			mgain = imgsensor_info.min_gain;
		else
			mgain = imgsensor_info.max_gain;
	}
	if (sgain < imgsensor_info.min_gain || sgain > imgsensor_info.max_gain) {
		LOG_INF("Error sgain setting");

		if (sgain < imgsensor_info.min_gain)
			sgain = imgsensor_info.min_gain;
		else
			sgain = imgsensor_info.max_gain;
	}

	reg_lgain = gain2reg(ctx, lgain);
	reg_mgain = gain2reg(ctx, mgain);
	reg_sgain = gain2reg(ctx, sgain);

	write_cmos_sensor(ctx, 0x30E8, reg_lgain & 0xFF);
	write_cmos_sensor(ctx, 0x30E9, reg_lgain >> 8 & 0x07);
	write_cmos_sensor(ctx, 0x30EA, reg_mgain & 0xFF);
	write_cmos_sensor(ctx, 0x30EB, reg_mgain >> 8 & 0x07);
	write_cmos_sensor(ctx, 0x30EC, reg_sgain & 0xFF);
	write_cmos_sensor(ctx, 0x30ED, reg_sgain >> 8 & 0x07);

	LOG_INF("X! lgain:%d[0x%x], mgain:%d[0x%x], sgain:%d[0x%x]\n",
		reg_lgain, reg_lgain, reg_mgain, reg_mgain, reg_sgain, reg_sgain);

}

#define MULTI_WRITE 1

#if MULTI_WRITE
#define I2C_BUFFER_LEN 765	/* trans# max is 255, each 3 bytes */
#else
#define I2C_BUFFER_LEN 3
#endif

static void sensor_init(struct subdrv_ctx *ctx)
{
//@@ OS04A10 4lane 2688x1520 LinearLCG 30fps
//Delay 50ms
	write_cmos_sensor(ctx, 0x0103, 0x01);
	write_cmos_sensor(ctx, 0x0109, 0x01);
	write_cmos_sensor(ctx, 0x0104, 0x02);
	write_cmos_sensor(ctx, 0x0102, 0x00);
	write_cmos_sensor(ctx, 0x0305, 0x5c);
	write_cmos_sensor(ctx, 0x0306, 0x00);
	write_cmos_sensor(ctx, 0x0307, 0x00);
	write_cmos_sensor(ctx, 0x0308, 0x04);
	write_cmos_sensor(ctx, 0x030a, 0x01);
	write_cmos_sensor(ctx, 0x0317, 0x09);
	write_cmos_sensor(ctx, 0x0322, 0x01);
	write_cmos_sensor(ctx, 0x0323, 0x02);
	write_cmos_sensor(ctx, 0x0324, 0x00);
	write_cmos_sensor(ctx, 0x0325, 0xd8);
	write_cmos_sensor(ctx, 0x0327, 0x05);
	write_cmos_sensor(ctx, 0x0329, 0x02);
	write_cmos_sensor(ctx, 0x032c, 0x02);
	write_cmos_sensor(ctx, 0x032d, 0x02);
	write_cmos_sensor(ctx, 0x032e, 0x02);
	write_cmos_sensor(ctx, 0x300f, 0x11);
	write_cmos_sensor(ctx, 0x3012, 0x41);
	write_cmos_sensor(ctx, 0x3026, 0x10);
	write_cmos_sensor(ctx, 0x3027, 0x08);
	write_cmos_sensor(ctx, 0x302d, 0x24);
	write_cmos_sensor(ctx, 0x3104, 0x01);
	write_cmos_sensor(ctx, 0x3106, 0x11);
	write_cmos_sensor(ctx, 0x3400, 0x00);
	write_cmos_sensor(ctx, 0x3408, 0x05);
	write_cmos_sensor(ctx, 0x340c, 0x0c);
	write_cmos_sensor(ctx, 0x340d, 0xb0);
	write_cmos_sensor(ctx, 0x3425, 0x51);
	write_cmos_sensor(ctx, 0x3426, 0x10);
	write_cmos_sensor(ctx, 0x3427, 0x14);
	write_cmos_sensor(ctx, 0x3428, 0x10);
	write_cmos_sensor(ctx, 0x3429, 0x10);
	write_cmos_sensor(ctx, 0x342a, 0x10);
	write_cmos_sensor(ctx, 0x342b, 0x04);
	write_cmos_sensor(ctx, 0x3501, 0x02);
	write_cmos_sensor(ctx, 0x3504, 0x08);
	write_cmos_sensor(ctx, 0x3508, 0x01);
	write_cmos_sensor(ctx, 0x3509, 0x00);
	write_cmos_sensor(ctx, 0x350a, 0x01);
	write_cmos_sensor(ctx, 0x3544, 0x08);
	write_cmos_sensor(ctx, 0x3548, 0x01);
	write_cmos_sensor(ctx, 0x3549, 0x00);
	write_cmos_sensor(ctx, 0x3584, 0x08);
	write_cmos_sensor(ctx, 0x3588, 0x01);
	write_cmos_sensor(ctx, 0x3589, 0x00);
	write_cmos_sensor(ctx, 0x3601, 0x70);
	write_cmos_sensor(ctx, 0x3604, 0xe3);
	write_cmos_sensor(ctx, 0x3605, 0x7f);
	write_cmos_sensor(ctx, 0x3606, 0x80);
	write_cmos_sensor(ctx, 0x3608, 0xa8);
	write_cmos_sensor(ctx, 0x360a, 0xd0);
	write_cmos_sensor(ctx, 0x360b, 0x08);
	write_cmos_sensor(ctx, 0x360e, 0xc8);
	write_cmos_sensor(ctx, 0x360f, 0x66);
	write_cmos_sensor(ctx, 0x3610, 0x89);
	write_cmos_sensor(ctx, 0x3611, 0x8a);
	write_cmos_sensor(ctx, 0x3612, 0x4e);
	write_cmos_sensor(ctx, 0x3613, 0xbd);
	write_cmos_sensor(ctx, 0x3614, 0x9b);
	write_cmos_sensor(ctx, 0x362a, 0x0e);
	write_cmos_sensor(ctx, 0x362b, 0x0e);
	write_cmos_sensor(ctx, 0x362c, 0x0e);
	write_cmos_sensor(ctx, 0x362d, 0x0e);
	write_cmos_sensor(ctx, 0x362e, 0x1a);
	write_cmos_sensor(ctx, 0x362f, 0x34);
	write_cmos_sensor(ctx, 0x3630, 0x67);
	write_cmos_sensor(ctx, 0x3631, 0x7f);
	write_cmos_sensor(ctx, 0x3638, 0x00);
	write_cmos_sensor(ctx, 0x3643, 0x00);
	write_cmos_sensor(ctx, 0x3644, 0x00);
	write_cmos_sensor(ctx, 0x3645, 0x00);
	write_cmos_sensor(ctx, 0x3646, 0x00);
	write_cmos_sensor(ctx, 0x3647, 0x00);
	write_cmos_sensor(ctx, 0x3648, 0x00);
	write_cmos_sensor(ctx, 0x3649, 0x00);
	write_cmos_sensor(ctx, 0x364a, 0x04);
	write_cmos_sensor(ctx, 0x364c, 0x0e);
	write_cmos_sensor(ctx, 0x364d, 0x0e);
	write_cmos_sensor(ctx, 0x364e, 0x0e);
	write_cmos_sensor(ctx, 0x364f, 0x0e);
	write_cmos_sensor(ctx, 0x3650, 0xff);
	write_cmos_sensor(ctx, 0x3651, 0xff);
	write_cmos_sensor(ctx, 0x365a, 0x00);
	write_cmos_sensor(ctx, 0x365b, 0x00);
	write_cmos_sensor(ctx, 0x365c, 0x00);
	write_cmos_sensor(ctx, 0x365d, 0x00);
	write_cmos_sensor(ctx, 0x3661, 0x07);
	write_cmos_sensor(ctx, 0x3662, 0x02);
	write_cmos_sensor(ctx, 0x3663, 0x20);
	write_cmos_sensor(ctx, 0x3665, 0x12);
	write_cmos_sensor(ctx, 0x3667, 0xd4);
	write_cmos_sensor(ctx, 0x3668, 0x80);
	write_cmos_sensor(ctx, 0x366c, 0x00);
	write_cmos_sensor(ctx, 0x366d, 0x00);
	write_cmos_sensor(ctx, 0x366e, 0x00);
	write_cmos_sensor(ctx, 0x366f, 0x00);
	write_cmos_sensor(ctx, 0x3671, 0x08);
	write_cmos_sensor(ctx, 0x3673, 0x2a);
	write_cmos_sensor(ctx, 0x3681, 0x80);
	write_cmos_sensor(ctx, 0x3700, 0x2d);
	write_cmos_sensor(ctx, 0x3701, 0x22);
	write_cmos_sensor(ctx, 0x3702, 0x25);
	write_cmos_sensor(ctx, 0x3703, 0x20);
	write_cmos_sensor(ctx, 0x3705, 0x00);
	write_cmos_sensor(ctx, 0x3706, 0x72);
	write_cmos_sensor(ctx, 0x3707, 0x0a);
	write_cmos_sensor(ctx, 0x3708, 0x36);
	write_cmos_sensor(ctx, 0x3709, 0x57);
	write_cmos_sensor(ctx, 0x370a, 0x01);
	write_cmos_sensor(ctx, 0x370b, 0x14);
	write_cmos_sensor(ctx, 0x3714, 0x01);
	write_cmos_sensor(ctx, 0x3719, 0x1f);
	write_cmos_sensor(ctx, 0x371b, 0x16);
	write_cmos_sensor(ctx, 0x371c, 0x00);
	write_cmos_sensor(ctx, 0x371d, 0x08);
	write_cmos_sensor(ctx, 0x373f, 0x63);
	write_cmos_sensor(ctx, 0x3740, 0x63);
	write_cmos_sensor(ctx, 0x3741, 0x63);
	write_cmos_sensor(ctx, 0x3742, 0x63);
	write_cmos_sensor(ctx, 0x3743, 0x01);
	write_cmos_sensor(ctx, 0x3756, 0x9d);
	write_cmos_sensor(ctx, 0x3757, 0x9d);
	write_cmos_sensor(ctx, 0x3762, 0x1c);
	write_cmos_sensor(ctx, 0x376c, 0x14);
	write_cmos_sensor(ctx, 0x3776, 0x05);
	write_cmos_sensor(ctx, 0x3777, 0x22);
	write_cmos_sensor(ctx, 0x3779, 0x60);
	write_cmos_sensor(ctx, 0x377c, 0x48);
	write_cmos_sensor(ctx, 0x3784, 0x06);
	write_cmos_sensor(ctx, 0x3785, 0x0a);
	write_cmos_sensor(ctx, 0x3790, 0x10);
	write_cmos_sensor(ctx, 0x3793, 0x04);
	write_cmos_sensor(ctx, 0x3794, 0x07);
	write_cmos_sensor(ctx, 0x3796, 0x00);
	write_cmos_sensor(ctx, 0x3797, 0x02);
	write_cmos_sensor(ctx, 0x379c, 0x4d);
	write_cmos_sensor(ctx, 0x37a1, 0x80);
	write_cmos_sensor(ctx, 0x37bb, 0x88);
	write_cmos_sensor(ctx, 0x37be, 0x48);
	write_cmos_sensor(ctx, 0x37bf, 0x01);
	write_cmos_sensor(ctx, 0x37c0, 0x01);
	write_cmos_sensor(ctx, 0x37c4, 0x72);
	write_cmos_sensor(ctx, 0x37c5, 0x72);
	write_cmos_sensor(ctx, 0x37c6, 0x72);
	write_cmos_sensor(ctx, 0x37ca, 0x21);
	write_cmos_sensor(ctx, 0x37cc, 0x13);
	write_cmos_sensor(ctx, 0x37cd, 0x90);
	write_cmos_sensor(ctx, 0x37cf, 0x02);
	write_cmos_sensor(ctx, 0x37d0, 0x00);
	write_cmos_sensor(ctx, 0x37d1, 0x72);
	write_cmos_sensor(ctx, 0x37d2, 0x01);
	write_cmos_sensor(ctx, 0x37d3, 0x14);
	write_cmos_sensor(ctx, 0x37d4, 0x00);
	write_cmos_sensor(ctx, 0x37d5, 0x6c);
	write_cmos_sensor(ctx, 0x37d6, 0x00);
	write_cmos_sensor(ctx, 0x37d7, 0xf7);
	write_cmos_sensor(ctx, 0x37d8, 0x01);
	write_cmos_sensor(ctx, 0x37dc, 0x00);
	write_cmos_sensor(ctx, 0x37dd, 0x00);
	write_cmos_sensor(ctx, 0x37da, 0x00);
	write_cmos_sensor(ctx, 0x37db, 0x00);
	write_cmos_sensor(ctx, 0x3800, 0x00);
	write_cmos_sensor(ctx, 0x3801, 0x00);
	write_cmos_sensor(ctx, 0x3802, 0x00);
	write_cmos_sensor(ctx, 0x3803, 0x00);
	write_cmos_sensor(ctx, 0x3804, 0x0a);
	write_cmos_sensor(ctx, 0x3805, 0x8f);
	write_cmos_sensor(ctx, 0x3806, 0x05);
	write_cmos_sensor(ctx, 0x3807, 0xff);
	write_cmos_sensor(ctx, 0x3808, 0x0a);
	write_cmos_sensor(ctx, 0x3809, 0x80);
	write_cmos_sensor(ctx, 0x380a, 0x05);
	write_cmos_sensor(ctx, 0x380b, 0xf0);
	write_cmos_sensor(ctx, 0x380c, 0x08);
	write_cmos_sensor(ctx, 0x380d, 0x94);
	write_cmos_sensor(ctx, 0x380e, 0x06);
	write_cmos_sensor(ctx, 0x380f, 0x58);
	write_cmos_sensor(ctx, 0x3811, 0x08);
	write_cmos_sensor(ctx, 0x3813, 0x08);
	write_cmos_sensor(ctx, 0x3814, 0x01);
	write_cmos_sensor(ctx, 0x3815, 0x01);
	write_cmos_sensor(ctx, 0x3816, 0x01);
	write_cmos_sensor(ctx, 0x3817, 0x01);
	write_cmos_sensor(ctx, 0x381c, 0x00);
	write_cmos_sensor(ctx, 0x3820, 0x02);
	write_cmos_sensor(ctx, 0x3821, 0x00);
	write_cmos_sensor(ctx, 0x3822, 0x14);
	write_cmos_sensor(ctx, 0x3823, 0x18);
	write_cmos_sensor(ctx, 0x3826, 0x00);
	write_cmos_sensor(ctx, 0x3827, 0x00);
	write_cmos_sensor(ctx, 0x3833, 0x40);
	write_cmos_sensor(ctx, 0x384c, 0x02);
	write_cmos_sensor(ctx, 0x384d, 0xdc);
	write_cmos_sensor(ctx, 0x3858, 0x3c);
	write_cmos_sensor(ctx, 0x3865, 0x02);
	write_cmos_sensor(ctx, 0x3866, 0x00);
	write_cmos_sensor(ctx, 0x3867, 0x00);
	write_cmos_sensor(ctx, 0x3868, 0x02);
	write_cmos_sensor(ctx, 0x3900, 0x13);
	write_cmos_sensor(ctx, 0x3940, 0x13);
	write_cmos_sensor(ctx, 0x3980, 0x13);
	write_cmos_sensor(ctx, 0x3c01, 0x11);
	write_cmos_sensor(ctx, 0x3c05, 0x00);
	write_cmos_sensor(ctx, 0x3c0f, 0x1c);
	write_cmos_sensor(ctx, 0x3c12, 0x0d);
	write_cmos_sensor(ctx, 0x3c19, 0x00);
	write_cmos_sensor(ctx, 0x3c21, 0x00);
	write_cmos_sensor(ctx, 0x3c3a, 0x10);
	write_cmos_sensor(ctx, 0x3c3b, 0x18);
	write_cmos_sensor(ctx, 0x3c3d, 0xc6);
	write_cmos_sensor(ctx, 0x3c55, 0x08);
	write_cmos_sensor(ctx, 0x3c5a, 0x55);
	write_cmos_sensor(ctx, 0x3c5d, 0xcf);
	write_cmos_sensor(ctx, 0x3c5e, 0xcf);
	write_cmos_sensor(ctx, 0x3d8c, 0x70);
	write_cmos_sensor(ctx, 0x3d8d, 0x10);
	write_cmos_sensor(ctx, 0x4000, 0xf9);
	write_cmos_sensor(ctx, 0x4001, 0x2f);
	write_cmos_sensor(ctx, 0x4004, 0x00);
	write_cmos_sensor(ctx, 0x4005, 0x40);
	write_cmos_sensor(ctx, 0x4008, 0x02);
	write_cmos_sensor(ctx, 0x4009, 0x11);
	write_cmos_sensor(ctx, 0x400a, 0x06);
	write_cmos_sensor(ctx, 0x400b, 0x40);
	write_cmos_sensor(ctx, 0x400e, 0x40);
	write_cmos_sensor(ctx, 0x402e, 0x00);
	write_cmos_sensor(ctx, 0x402f, 0x40);
	write_cmos_sensor(ctx, 0x4030, 0x00);
	write_cmos_sensor(ctx, 0x4031, 0x40);
	write_cmos_sensor(ctx, 0x4032, 0x0f);
	write_cmos_sensor(ctx, 0x4033, 0x80);
	write_cmos_sensor(ctx, 0x4050, 0x00);
	write_cmos_sensor(ctx, 0x4051, 0x07);
	write_cmos_sensor(ctx, 0x4011, 0xbb);
	write_cmos_sensor(ctx, 0x410f, 0x01);
	write_cmos_sensor(ctx, 0x4288, 0xcf);
	write_cmos_sensor(ctx, 0x4289, 0x00);
	write_cmos_sensor(ctx, 0x428a, 0x46);
	write_cmos_sensor(ctx, 0x430b, 0x0f);
	write_cmos_sensor(ctx, 0x430c, 0xfc);
	write_cmos_sensor(ctx, 0x430d, 0x00);
	write_cmos_sensor(ctx, 0x430e, 0x00);
	write_cmos_sensor(ctx, 0x4314, 0x04);
	write_cmos_sensor(ctx, 0x4500, 0x18);
	write_cmos_sensor(ctx, 0x4501, 0x18);
	write_cmos_sensor(ctx, 0x4503, 0x10);
	write_cmos_sensor(ctx, 0x4504, 0x00);
	write_cmos_sensor(ctx, 0x4506, 0x32);
	write_cmos_sensor(ctx, 0x4507, 0x02);
	write_cmos_sensor(ctx, 0x4601, 0x30);
	write_cmos_sensor(ctx, 0x4603, 0x00);
	write_cmos_sensor(ctx, 0x460a, 0x50);
	write_cmos_sensor(ctx, 0x460c, 0x60);
	write_cmos_sensor(ctx, 0x4640, 0x62);
	write_cmos_sensor(ctx, 0x4646, 0xaa);
	write_cmos_sensor(ctx, 0x4647, 0x55);
	write_cmos_sensor(ctx, 0x4648, 0x99);
	write_cmos_sensor(ctx, 0x4649, 0x66);
	write_cmos_sensor(ctx, 0x464d, 0x00);
	write_cmos_sensor(ctx, 0x4654, 0x11);
	write_cmos_sensor(ctx, 0x4655, 0x22);
	write_cmos_sensor(ctx, 0x4800, 0x44);
	write_cmos_sensor(ctx, 0x480e, 0x00);
	write_cmos_sensor(ctx, 0x4810, 0xff);
	write_cmos_sensor(ctx, 0x4811, 0xff);
	write_cmos_sensor(ctx, 0x4813, 0x00);
	write_cmos_sensor(ctx, 0x481f, 0x30);
	write_cmos_sensor(ctx, 0x4837, 0x0e);
	write_cmos_sensor(ctx, 0x484b, 0x27);
	write_cmos_sensor(ctx, 0x4d00, 0x4d);
	write_cmos_sensor(ctx, 0x4d01, 0x9d);
	write_cmos_sensor(ctx, 0x4d02, 0xb9);
	write_cmos_sensor(ctx, 0x4d03, 0x2e);
	write_cmos_sensor(ctx, 0x4d04, 0x4a);
	write_cmos_sensor(ctx, 0x4d05, 0x3d);
	write_cmos_sensor(ctx, 0x4d09, 0x4f);
	write_cmos_sensor(ctx, 0x5000, 0x1f);
	write_cmos_sensor(ctx, 0x5001, 0x0d);
	write_cmos_sensor(ctx, 0x5080, 0x00);
	write_cmos_sensor(ctx, 0x50c0, 0x00);
	write_cmos_sensor(ctx, 0x5100, 0x00);
	write_cmos_sensor(ctx, 0x5200, 0x00);
	write_cmos_sensor(ctx, 0x5201, 0x00);
	write_cmos_sensor(ctx, 0x5202, 0x03);
	write_cmos_sensor(ctx, 0x5203, 0xff);
	write_cmos_sensor(ctx, 0x5780, 0x53);
	write_cmos_sensor(ctx, 0x5782, 0x18);
	write_cmos_sensor(ctx, 0x5783, 0x3c);
	write_cmos_sensor(ctx, 0x5786, 0x01);
	write_cmos_sensor(ctx, 0x5788, 0x18);
	write_cmos_sensor(ctx, 0x5789, 0x3c);
	write_cmos_sensor(ctx, 0x5792, 0x11);
	write_cmos_sensor(ctx, 0x5793, 0x33);
	write_cmos_sensor(ctx, 0x5857, 0xff);
	write_cmos_sensor(ctx, 0x5858, 0xff);
	write_cmos_sensor(ctx, 0x5859, 0xff);
	write_cmos_sensor(ctx, 0x58d7, 0xff);
	write_cmos_sensor(ctx, 0x58d8, 0xff);
	write_cmos_sensor(ctx, 0x58d9, 0xff);

#if 0
//@@ LinearHCG
	write_cmos_sensor(ctx, 0x376c, 0x04);
	write_cmos_sensor(ctx, 0x3c55, 0xcb);
#endif
//@@ LinearLCG
	write_cmos_sensor(ctx, 0x376c, 0x14);
	write_cmos_sensor(ctx, 0x3c55, 0x08);


	LOG_INF("E\n");
}    /*    sensor_init  */

static void capture_write_register(struct subdrv_ctx *ctx)
{
	LOG_INF("E\n");
	sensor_init(ctx);
}

static void custom1_write_register(struct subdrv_ctx *ctx)
{
//@@ OS04A10 4lane 2688x1520 DCG+VS HDR 30fps
//100 99 2688 1520

	write_cmos_sensor(ctx, 0x0103, 0x01);
	write_cmos_sensor(ctx, 0x0109, 0x01);
	write_cmos_sensor(ctx, 0x0104, 0x02);
	write_cmos_sensor(ctx, 0x0102, 0x00);
	write_cmos_sensor(ctx, 0x0305, 0x5c);
	write_cmos_sensor(ctx, 0x0306, 0x00);
	write_cmos_sensor(ctx, 0x0307, 0x00);
	write_cmos_sensor(ctx, 0x0308, 0x04);
	write_cmos_sensor(ctx, 0x030a, 0x01);
	write_cmos_sensor(ctx, 0x0317, 0x09);
	write_cmos_sensor(ctx, 0x0322, 0x01);
	write_cmos_sensor(ctx, 0x0323, 0x02);
	write_cmos_sensor(ctx, 0x0324, 0x00);
	write_cmos_sensor(ctx, 0x0325, 0xd8);
	write_cmos_sensor(ctx, 0x0327, 0x05);
	write_cmos_sensor(ctx, 0x0329, 0x02);
	write_cmos_sensor(ctx, 0x032c, 0x02);
	write_cmos_sensor(ctx, 0x032d, 0x02);
	write_cmos_sensor(ctx, 0x032e, 0x02);
	write_cmos_sensor(ctx, 0x300f, 0x11);
	write_cmos_sensor(ctx, 0x3012, 0x41);
	write_cmos_sensor(ctx, 0x3026, 0x10);
	write_cmos_sensor(ctx, 0x3027, 0x08);
	write_cmos_sensor(ctx, 0x302d, 0x24);
	write_cmos_sensor(ctx, 0x3104, 0x01);
	write_cmos_sensor(ctx, 0x3106, 0x11);
	write_cmos_sensor(ctx, 0x3400, 0x00);
	write_cmos_sensor(ctx, 0x3408, 0x05);
	write_cmos_sensor(ctx, 0x340c, 0x0c);
	write_cmos_sensor(ctx, 0x340d, 0xb0);
	write_cmos_sensor(ctx, 0x3425, 0x51);
	write_cmos_sensor(ctx, 0x3426, 0x10);
	write_cmos_sensor(ctx, 0x3427, 0x14);
	write_cmos_sensor(ctx, 0x3428, 0x10);
	write_cmos_sensor(ctx, 0x3429, 0x10);
	write_cmos_sensor(ctx, 0x342a, 0x10);
	write_cmos_sensor(ctx, 0x342b, 0x04);
	write_cmos_sensor(ctx, 0x3501, 0x02);
	write_cmos_sensor(ctx, 0x3504, 0x08);
	write_cmos_sensor(ctx, 0x3508, 0x01);
	write_cmos_sensor(ctx, 0x3509, 0x00);
	write_cmos_sensor(ctx, 0x350a, 0x01);
	write_cmos_sensor(ctx, 0x3544, 0x08);
	write_cmos_sensor(ctx, 0x3548, 0x01);
	write_cmos_sensor(ctx, 0x3549, 0x00);
	write_cmos_sensor(ctx, 0x3584, 0x08);
	write_cmos_sensor(ctx, 0x3588, 0x01);
	write_cmos_sensor(ctx, 0x3589, 0x00);
	write_cmos_sensor(ctx, 0x3601, 0x70);
	write_cmos_sensor(ctx, 0x3604, 0xe3);
	write_cmos_sensor(ctx, 0x3605, 0x7f);
	write_cmos_sensor(ctx, 0x3606, 0x00);
	write_cmos_sensor(ctx, 0x3608, 0xa8);
	write_cmos_sensor(ctx, 0x360a, 0xd0);
	write_cmos_sensor(ctx, 0x360b, 0x08);
	write_cmos_sensor(ctx, 0x360e, 0xc8);
	write_cmos_sensor(ctx, 0x360f, 0x66);
	write_cmos_sensor(ctx, 0x3610, 0x89);
	write_cmos_sensor(ctx, 0x3611, 0x8a);
	write_cmos_sensor(ctx, 0x3612, 0x4e);
	write_cmos_sensor(ctx, 0x3613, 0xbd);
	write_cmos_sensor(ctx, 0x3614, 0x9b);
	write_cmos_sensor(ctx, 0x362a, 0x0e);
	write_cmos_sensor(ctx, 0x362b, 0x0e);
	write_cmos_sensor(ctx, 0x362c, 0x0e);
	write_cmos_sensor(ctx, 0x362d, 0x0e);
	write_cmos_sensor(ctx, 0x362e, 0x1a);
	write_cmos_sensor(ctx, 0x362f, 0x34);
	write_cmos_sensor(ctx, 0x3630, 0x67);
	write_cmos_sensor(ctx, 0x3631, 0x7f);
	write_cmos_sensor(ctx, 0x3638, 0x00);
	write_cmos_sensor(ctx, 0x3643, 0x00);
	write_cmos_sensor(ctx, 0x3644, 0x00);
	write_cmos_sensor(ctx, 0x3645, 0x00);
	write_cmos_sensor(ctx, 0x3646, 0x00);
	write_cmos_sensor(ctx, 0x3647, 0x00);
	write_cmos_sensor(ctx, 0x3648, 0x00);
	write_cmos_sensor(ctx, 0x3649, 0x00);
	write_cmos_sensor(ctx, 0x364a, 0x04);
	write_cmos_sensor(ctx, 0x364c, 0x0e);
	write_cmos_sensor(ctx, 0x364d, 0x0e);
	write_cmos_sensor(ctx, 0x364e, 0x0e);
	write_cmos_sensor(ctx, 0x364f, 0x0e);
	write_cmos_sensor(ctx, 0x3650, 0xff);
	write_cmos_sensor(ctx, 0x3651, 0xff);
	write_cmos_sensor(ctx, 0x365a, 0x7f);
	write_cmos_sensor(ctx, 0x365b, 0x67);
	write_cmos_sensor(ctx, 0x365c, 0x34);
	write_cmos_sensor(ctx, 0x365d, 0x1a);
	write_cmos_sensor(ctx, 0x3661, 0x07);
	write_cmos_sensor(ctx, 0x3662, 0x02);
	write_cmos_sensor(ctx, 0x3663, 0x20);
	write_cmos_sensor(ctx, 0x3665, 0x12);
	write_cmos_sensor(ctx, 0x3667, 0x54);
	write_cmos_sensor(ctx, 0x3668, 0x80);
	write_cmos_sensor(ctx, 0x366c, 0x00);
	write_cmos_sensor(ctx, 0x366d, 0x00);
	write_cmos_sensor(ctx, 0x366e, 0x00);
	write_cmos_sensor(ctx, 0x366f, 0x00);
	write_cmos_sensor(ctx, 0x3671, 0x0b);
	write_cmos_sensor(ctx, 0x3673, 0x2a);
	write_cmos_sensor(ctx, 0x3681, 0x80);
	write_cmos_sensor(ctx, 0x3700, 0x25);
	write_cmos_sensor(ctx, 0x3701, 0x1c);
	write_cmos_sensor(ctx, 0x3702, 0x25);
	write_cmos_sensor(ctx, 0x3703, 0x23);
	write_cmos_sensor(ctx, 0x3705, 0x00);
	write_cmos_sensor(ctx, 0x3706, 0x72);
	write_cmos_sensor(ctx, 0x3707, 0x0a);
	write_cmos_sensor(ctx, 0x3708, 0x36);
	write_cmos_sensor(ctx, 0x3709, 0x57);
	write_cmos_sensor(ctx, 0x370a, 0x01);
	write_cmos_sensor(ctx, 0x370b, 0x14);
	write_cmos_sensor(ctx, 0x3714, 0x01);
	write_cmos_sensor(ctx, 0x3719, 0x1f);
	write_cmos_sensor(ctx, 0x371b, 0x16);
	write_cmos_sensor(ctx, 0x371c, 0x00);
	write_cmos_sensor(ctx, 0x371d, 0x08);
	write_cmos_sensor(ctx, 0x373f, 0x63);
	write_cmos_sensor(ctx, 0x3740, 0x63);
	write_cmos_sensor(ctx, 0x3741, 0x63);
	write_cmos_sensor(ctx, 0x3742, 0x4f);
	write_cmos_sensor(ctx, 0x3743, 0x61);
	write_cmos_sensor(ctx, 0x3756, 0x9d);
	write_cmos_sensor(ctx, 0x3757, 0x9d);
	write_cmos_sensor(ctx, 0x3762, 0x1c);
	write_cmos_sensor(ctx, 0x376c, 0x03);
	write_cmos_sensor(ctx, 0x3776, 0x05);
	write_cmos_sensor(ctx, 0x3777, 0x22);
	write_cmos_sensor(ctx, 0x3779, 0x60);
	write_cmos_sensor(ctx, 0x377c, 0x48);
	write_cmos_sensor(ctx, 0x3784, 0x06);
	write_cmos_sensor(ctx, 0x3785, 0x0a);
	write_cmos_sensor(ctx, 0x3790, 0x10);
	write_cmos_sensor(ctx, 0x3793, 0x04);
	write_cmos_sensor(ctx, 0x3794, 0x07);
	write_cmos_sensor(ctx, 0x3796, 0x00);
	write_cmos_sensor(ctx, 0x3797, 0x02);
	write_cmos_sensor(ctx, 0x379c, 0x4d);
	write_cmos_sensor(ctx, 0x37a1, 0x80);
	write_cmos_sensor(ctx, 0x37bb, 0x88);
	write_cmos_sensor(ctx, 0x37be, 0x40);
	write_cmos_sensor(ctx, 0x37bf, 0x01);
	write_cmos_sensor(ctx, 0x37c0, 0xe0);
	write_cmos_sensor(ctx, 0x37c4, 0x64);
	write_cmos_sensor(ctx, 0x37c5, 0x63);
	write_cmos_sensor(ctx, 0x37c6, 0x63);
	write_cmos_sensor(ctx, 0x37ca, 0x21);
	write_cmos_sensor(ctx, 0x37cc, 0x13);
	write_cmos_sensor(ctx, 0x37cd, 0x90);
	write_cmos_sensor(ctx, 0x37cf, 0x02);
	write_cmos_sensor(ctx, 0x37d0, 0x00);
	write_cmos_sensor(ctx, 0x37d1, 0x72);
	write_cmos_sensor(ctx, 0x37d2, 0x01);
	write_cmos_sensor(ctx, 0x37d3, 0x14);
	write_cmos_sensor(ctx, 0x37d4, 0x00);
	write_cmos_sensor(ctx, 0x37d5, 0x72);
	write_cmos_sensor(ctx, 0x37d6, 0x01);
	write_cmos_sensor(ctx, 0x37d7, 0x14);
	write_cmos_sensor(ctx, 0x37d8, 0x01);
	write_cmos_sensor(ctx, 0x37dc, 0x45);
	write_cmos_sensor(ctx, 0x37dd, 0x47);
	write_cmos_sensor(ctx, 0x37da, 0x02);
	write_cmos_sensor(ctx, 0x37db, 0x08);
	write_cmos_sensor(ctx, 0x3800, 0x00);
	write_cmos_sensor(ctx, 0x3801, 0x00);
	write_cmos_sensor(ctx, 0x3802, 0x00);
	write_cmos_sensor(ctx, 0x3803, 0x00);
	write_cmos_sensor(ctx, 0x3804, 0x0a);
	write_cmos_sensor(ctx, 0x3805, 0x8f);
	write_cmos_sensor(ctx, 0x3806, 0x05);
	write_cmos_sensor(ctx, 0x3807, 0xff);
	write_cmos_sensor(ctx, 0x3808, 0x0a);
	write_cmos_sensor(ctx, 0x3809, 0x80);
	write_cmos_sensor(ctx, 0x380a, 0x05);
	write_cmos_sensor(ctx, 0x380b, 0xf0);
	write_cmos_sensor(ctx, 0x380c, 0x05);
	write_cmos_sensor(ctx, 0x380d, 0xc4);
	write_cmos_sensor(ctx, 0x380e, 0x06);
	write_cmos_sensor(ctx, 0x380f, 0x58);
	write_cmos_sensor(ctx, 0x3811, 0x08);
	write_cmos_sensor(ctx, 0x3813, 0x08);
	write_cmos_sensor(ctx, 0x3814, 0x01);
	write_cmos_sensor(ctx, 0x3815, 0x01);
	write_cmos_sensor(ctx, 0x3816, 0x01);
	write_cmos_sensor(ctx, 0x3817, 0x01);
	write_cmos_sensor(ctx, 0x381c, 0x08);
	write_cmos_sensor(ctx, 0x3820, 0x03);
	write_cmos_sensor(ctx, 0x3821, 0x00);
	write_cmos_sensor(ctx, 0x3822, 0x14);
	write_cmos_sensor(ctx, 0x3823, 0x18);
	write_cmos_sensor(ctx, 0x3826, 0x00);
	write_cmos_sensor(ctx, 0x3827, 0x00);
	write_cmos_sensor(ctx, 0x3833, 0x41);
	write_cmos_sensor(ctx, 0x384c, 0x02);
	write_cmos_sensor(ctx, 0x384d, 0xe8);
	write_cmos_sensor(ctx, 0x3858, 0x3c);
	write_cmos_sensor(ctx, 0x3865, 0x01);
	write_cmos_sensor(ctx, 0x3866, 0xa0);
	write_cmos_sensor(ctx, 0x3867, 0x00);
	write_cmos_sensor(ctx, 0x3868, 0x20);
	write_cmos_sensor(ctx, 0x3900, 0x13);
	write_cmos_sensor(ctx, 0x3940, 0x13);
	write_cmos_sensor(ctx, 0x3980, 0x13);
	write_cmos_sensor(ctx, 0x3c01, 0x11);
	write_cmos_sensor(ctx, 0x3c05, 0x00);
	write_cmos_sensor(ctx, 0x3c0f, 0x1c);
	write_cmos_sensor(ctx, 0x3c12, 0x0d);
	write_cmos_sensor(ctx, 0x3c19, 0x00);
	write_cmos_sensor(ctx, 0x3c21, 0x00);
	write_cmos_sensor(ctx, 0x3c3a, 0x11);
	write_cmos_sensor(ctx, 0x3c3b, 0x18);
	write_cmos_sensor(ctx, 0x3c3d, 0xc1);
	write_cmos_sensor(ctx, 0x3c55, 0xcb);
	write_cmos_sensor(ctx, 0x3c5a, 0x55);
	write_cmos_sensor(ctx, 0x3c5d, 0xcf);
	write_cmos_sensor(ctx, 0x3c5e, 0xcf);
	write_cmos_sensor(ctx, 0x3d8c, 0x70);
	write_cmos_sensor(ctx, 0x3d8d, 0x10);
	write_cmos_sensor(ctx, 0x4000, 0xf9);
	write_cmos_sensor(ctx, 0x4001, 0xef);
	write_cmos_sensor(ctx, 0x4004, 0x00);
	write_cmos_sensor(ctx, 0x4005, 0x40);
	write_cmos_sensor(ctx, 0x4008, 0x02);
	write_cmos_sensor(ctx, 0x4009, 0x11);
	write_cmos_sensor(ctx, 0x400a, 0x06);
	write_cmos_sensor(ctx, 0x400b, 0x40);
	write_cmos_sensor(ctx, 0x400e, 0x40);
	write_cmos_sensor(ctx, 0x402e, 0x00);
	write_cmos_sensor(ctx, 0x402f, 0x40);
	write_cmos_sensor(ctx, 0x4030, 0x00);
	write_cmos_sensor(ctx, 0x4031, 0x40);
	write_cmos_sensor(ctx, 0x4032, 0x0f);
	write_cmos_sensor(ctx, 0x4033, 0x80);
	write_cmos_sensor(ctx, 0x4050, 0x00);
	write_cmos_sensor(ctx, 0x4051, 0x07);
	write_cmos_sensor(ctx, 0x4011, 0xbb);
	write_cmos_sensor(ctx, 0x410f, 0x01);
	write_cmos_sensor(ctx, 0x4288, 0xce);
	write_cmos_sensor(ctx, 0x4289, 0x00);
	write_cmos_sensor(ctx, 0x428a, 0x46);
	write_cmos_sensor(ctx, 0x430b, 0x0f);
	write_cmos_sensor(ctx, 0x430c, 0xfc);
	write_cmos_sensor(ctx, 0x430d, 0x00);
	write_cmos_sensor(ctx, 0x430e, 0x00);
	write_cmos_sensor(ctx, 0x4314, 0x04);
	write_cmos_sensor(ctx, 0x4500, 0x18);
	write_cmos_sensor(ctx, 0x4501, 0x18);
	write_cmos_sensor(ctx, 0x4503, 0x10);
	write_cmos_sensor(ctx, 0x4504, 0x00);
	write_cmos_sensor(ctx, 0x4506, 0x32);
	write_cmos_sensor(ctx, 0x4507, 0x03);
	write_cmos_sensor(ctx, 0x4601, 0x30);
	write_cmos_sensor(ctx, 0x4603, 0x00);
	write_cmos_sensor(ctx, 0x460a, 0x50);
	write_cmos_sensor(ctx, 0x460c, 0x60);
	write_cmos_sensor(ctx, 0x4640, 0x62);
	write_cmos_sensor(ctx, 0x4646, 0xaa);
	write_cmos_sensor(ctx, 0x4647, 0x55);
	write_cmos_sensor(ctx, 0x4648, 0x99);
	write_cmos_sensor(ctx, 0x4649, 0x66);
	write_cmos_sensor(ctx, 0x464d, 0x00);
	write_cmos_sensor(ctx, 0x4654, 0x11);
	write_cmos_sensor(ctx, 0x4655, 0x22);
	write_cmos_sensor(ctx, 0x4800, 0x44);
	write_cmos_sensor(ctx, 0x480e, 0x04);
	write_cmos_sensor(ctx, 0x4810, 0xff);
	write_cmos_sensor(ctx, 0x4811, 0xff);
	write_cmos_sensor(ctx, 0x4813, 0xe4);
	write_cmos_sensor(ctx, 0x481f, 0x30);
	write_cmos_sensor(ctx, 0x4837, 0x0e);
	write_cmos_sensor(ctx, 0x484b, 0x67);
	write_cmos_sensor(ctx, 0x4d00, 0x4d);
	write_cmos_sensor(ctx, 0x4d01, 0x9d);
	write_cmos_sensor(ctx, 0x4d02, 0xb9);
	write_cmos_sensor(ctx, 0x4d03, 0x2e);
	write_cmos_sensor(ctx, 0x4d04, 0x4a);
	write_cmos_sensor(ctx, 0x4d05, 0x3d);
	write_cmos_sensor(ctx, 0x4d09, 0x4f);
	write_cmos_sensor(ctx, 0x5000, 0x1f);
	write_cmos_sensor(ctx, 0x5001, 0x0c);
	write_cmos_sensor(ctx, 0x5080, 0x00);
	write_cmos_sensor(ctx, 0x50c0, 0x00);
	write_cmos_sensor(ctx, 0x5100, 0x00);
	write_cmos_sensor(ctx, 0x5200, 0x00);
	write_cmos_sensor(ctx, 0x5201, 0x00);
	write_cmos_sensor(ctx, 0x5202, 0x03);
	write_cmos_sensor(ctx, 0x5203, 0xff);
	write_cmos_sensor(ctx, 0x5780, 0x53);
	write_cmos_sensor(ctx, 0x5782, 0x18);
	write_cmos_sensor(ctx, 0x5783, 0x3c);
	write_cmos_sensor(ctx, 0x5786, 0x01);
	write_cmos_sensor(ctx, 0x5788, 0x18);
	write_cmos_sensor(ctx, 0x5789, 0x3c);
	write_cmos_sensor(ctx, 0x5792, 0x11);
	write_cmos_sensor(ctx, 0x5793, 0x33);
	write_cmos_sensor(ctx, 0x5857, 0xff);
	write_cmos_sensor(ctx, 0x5858, 0xff);
	write_cmos_sensor(ctx, 0x5859, 0xff);
	write_cmos_sensor(ctx, 0x58d7, 0xff);
	write_cmos_sensor(ctx, 0x58d8, 0xff);
	write_cmos_sensor(ctx, 0x58d9, 0xff);
	/* use custom1 init setting */
}

static void custom2_write_register(struct subdrv_ctx *ctx)
{
	LOG_INF("E\n");
	LOG_INF("X\n");
}

static void seamless_linear_setting(struct subdrv_ctx *ctx)
{
}

static void seamless_2exp_setting(struct subdrv_ctx *ctx)
{
}


static void preview_setting(struct subdrv_ctx *ctx)
{
	LOG_INF("E\n");
	sensor_init(ctx);
	/* zvhdr_setting(ctx); */
}				/*    preview_setting  */

static void custom3_write_register(struct subdrv_ctx *ctx)
{
};

static kal_uint32 streaming_control(struct subdrv_ctx *ctx, kal_bool enable)
{
	LOG_INF("streaming_enable(0=Sw Standby,1=streaming): %d\n", enable);

	if (enable) {
		write_cmos_sensor(ctx, 0x0100, 0x01);
	} else {
		write_cmos_sensor(ctx, 0x0100, 0x00);
	}
	return ERROR_NONE;
}

static void capture_setting(struct subdrv_ctx *ctx, kal_uint16 currefps)
{
	LOG_INF("E! currefps:%d hdr:%d\n",
		currefps, ctx->hdr_mode);
	capture_write_register(ctx);
}

static void normal_video_setting(struct subdrv_ctx *ctx, kal_uint16 currefps)
{
	LOG_INF("E! %s:%d\n", __func__, currefps);
	capture_write_register(ctx);
}

static void hs_video_setting(struct subdrv_ctx *ctx)
{
	capture_write_register(ctx);
}

static void custom1_setting(struct subdrv_ctx *ctx)
{
	LOG_INF("%s to call custom1_write_register\n", __func__);
	custom1_write_register(ctx);
}


static void custom2_setting(struct subdrv_ctx *ctx)
{
	custom2_write_register(ctx);
}

static void custom3_setting(struct subdrv_ctx *ctx)
{
	custom3_write_register(ctx);
}

static kal_uint32 set_test_pattern_mode(struct subdrv_ctx *ctx, kal_bool enable)
{
	LOG_INF("enable: %d\n", enable);

	if (enable) {
	} else {
	}
	ctx->test_pattern = enable;
	return ERROR_NONE;
}

/*************************************************************************
 * FUNCTION
 *    get_imgsensor_id
 *
 * DESCRIPTION
 *    This function get the sensor ID
 *
 * PARAMETERS
 *    *sensorID : return the sensor ID
 *
 * RETURNS
 *    None
 *
 * GLOBALS AFFECTED
 *
 *************************************************************************/
static int get_imgsensor_id(struct subdrv_ctx *ctx, UINT32 *sensor_id)
{
	kal_uint8 i = 0;
	kal_uint8 retry = 2;
	/* sensor have two i2c address 0x6c 0x6d & 0x21 0x20,
	 * we should detect the module used i2c address
	 */

	while (imgsensor_info.i2c_addr_table[i] != 0xff) {
		ctx->i2c_write_id = imgsensor_info.i2c_addr_table[i];
		do {
			*sensor_id = return_sensor_id(ctx);
			/* return_sensor_id(); */
			if (*sensor_id == imgsensor_info.sensor_id) {
				//os04a10_read_SPC(ctx, os04a10_SPC_data);
				LOG_INF("i2c write id: 0x%x, sensor id: 0x%x\n",
					ctx->i2c_write_id, *sensor_id);
				return ERROR_NONE;
			}
			LOG_INF(
				"Read sensor id fail, write id: 0x%x, id: 0x%x\n",
				ctx->i2c_write_id, *sensor_id);
			retry--;
		} while (retry > 0);
		i++;
		retry = 2;
	}

	if (*sensor_id != imgsensor_info.sensor_id) {
	/* if Sensor ID is not correct, Must set *sensor_id to 0xFFFFFFFF */
		*sensor_id = 0xFFFFFFFF;
		return ERROR_SENSOR_CONNECT_FAIL;
	}

	return ERROR_NONE;
}


/*************************************************************************
 * FUNCTION
 *    open
 *
 * DESCRIPTION
 *    This function initialize the registers of CMOS sensor
 *
 * PARAMETERS
 *    None
 *
 * RETURNS
 *    None
 *
 * GLOBALS AFFECTED
 *
 *************************************************************************/
static int open(struct subdrv_ctx *ctx)
{
	kal_uint8 i = 0;
	kal_uint8 retry = 2;
	kal_uint32 sensor_id = 0;

	LOG_1;

	/* sensor have two i2c address 0x6c 0x6d & 0x21 0x20,
	 * we should detect the module used i2c address
	 */
	while (imgsensor_info.i2c_addr_table[i] != 0xff) {
		ctx->i2c_write_id = imgsensor_info.i2c_addr_table[i];
		do {
			sensor_id = return_sensor_id(ctx);
			if (sensor_id == imgsensor_info.sensor_id) {
				LOG_INF(
					"i2c write id: 0x%x, sensor id: 0x%x\n",
					ctx->i2c_write_id, sensor_id);
				break;
			}
			LOG_INF(
				"Read sensor id fail, write id: 0x%x, id: 0x%x\n",
				ctx->i2c_write_id, sensor_id);
			retry--;
		} while (retry > 0);
		i++;
		if (sensor_id == imgsensor_info.sensor_id)
			break;
		retry = 2;
	}
	if (imgsensor_info.sensor_id != sensor_id)
		return ERROR_SENSOR_CONNECT_FAIL;

	/* initail sequence write in  */
	sensor_init(ctx);

	ctx->autoflicker_en = KAL_FALSE;
	ctx->sensor_mode = IMGSENSOR_MODE_INIT;
	ctx->pclk = imgsensor_info.pre.pclk;
	ctx->frame_length = imgsensor_info.pre.framelength;
	ctx->line_length = imgsensor_info.pre.linelength;
	ctx->min_frame_length = imgsensor_info.pre.framelength;
	ctx->dummy_pixel = 0;
	ctx->dummy_line = 0;
	ctx->hdr_mode = 0;
	ctx->test_pattern = KAL_FALSE;
	ctx->current_fps = imgsensor_info.pre.max_framerate;


	return ERROR_NONE;
} /* open */

/*************************************************************************
 * FUNCTION
 *    close
 *
 * DESCRIPTION
 *
 *
 * PARAMETERS
 *    None
 *
 * RETURNS
 *    None
 *
 * GLOBALS AFFECTED
 *
 *************************************************************************/
static int close(struct subdrv_ctx *ctx)
{
	return ERROR_NONE;
}				/*    close  */


/*************************************************************************
 * FUNCTION
 * preview
 *
 * DESCRIPTION
 *    This function start the sensor preview.
 *
 * PARAMETERS
 *    *image_window : address pointer of pixel numbers in one period of HSYNC
 *  *sensor_config_data : address pointer of line numbers in one period of VSYNC
 *
 * RETURNS
 *    None
 *
 * GLOBALS AFFECTED
 *
 *************************************************************************/
static kal_uint32 preview(struct subdrv_ctx *ctx, MSDK_SENSOR_EXPOSURE_WINDOW_STRUCT *image_window,
			  MSDK_SENSOR_CONFIG_STRUCT *sensor_config_data)
{
	ctx->sensor_mode = IMGSENSOR_MODE_PREVIEW;
	ctx->pclk = imgsensor_info.pre.pclk;
	/* ctx->video_mode = KAL_FALSE; */
	ctx->line_length = imgsensor_info.pre.linelength;
	ctx->frame_length = imgsensor_info.pre.framelength;
	ctx->min_frame_length = imgsensor_info.pre.framelength;
	ctx->autoflicker_en = KAL_FALSE;

	preview_setting(ctx);

	return ERROR_NONE;
}				/*    preview   */

/*************************************************************************
 * FUNCTION
 *    capture
 *
 * DESCRIPTION
 *    This function setup the CMOS sensor in capture MY_OUTPUT mode
 *
 * PARAMETERS
 *
 * RETURNS
 *    None
 *
 * GLOBALS AFFECTED
 *
 *************************************************************************/
static kal_uint32 capture(struct subdrv_ctx *ctx, MSDK_SENSOR_EXPOSURE_WINDOW_STRUCT *image_window,
			  MSDK_SENSOR_CONFIG_STRUCT *sensor_config_data)
{

	ctx->sensor_mode = IMGSENSOR_MODE_CAPTURE;
	ctx->pclk = imgsensor_info.cap.pclk;
	ctx->line_length = imgsensor_info.cap.linelength;
	ctx->frame_length = imgsensor_info.cap.framelength;
	ctx->min_frame_length = imgsensor_info.cap.framelength;
	ctx->autoflicker_en = KAL_FALSE;

	capture_setting(ctx, ctx->current_fps);	/*Full mode */


	return ERROR_NONE;
}				/* capture(ctx) */

static kal_uint32 normal_video(struct subdrv_ctx *ctx,
	MSDK_SENSOR_EXPOSURE_WINDOW_STRUCT *image_window,
	MSDK_SENSOR_CONFIG_STRUCT *sensor_config_data)
{


	ctx->sensor_mode = IMGSENSOR_MODE_VIDEO;
	ctx->pclk = imgsensor_info.normal_video.pclk;
	ctx->line_length = imgsensor_info.normal_video.linelength;
	ctx->frame_length = imgsensor_info.normal_video.framelength;
	ctx->min_frame_length = imgsensor_info.normal_video.framelength;
	/* ctx->current_fps = 300; */
	ctx->autoflicker_en = KAL_FALSE;

	normal_video_setting(ctx, ctx->current_fps);


	/* set_mirror_flip(sensor_config_data->SensorImageMirror); */

	return ERROR_NONE;
}				/*    normal_video   */

static kal_uint32 hs_video(struct subdrv_ctx *ctx, MSDK_SENSOR_EXPOSURE_WINDOW_STRUCT *image_window,
			   MSDK_SENSOR_CONFIG_STRUCT *sensor_config_data)
{

	ctx->sensor_mode = IMGSENSOR_MODE_HIGH_SPEED_VIDEO;
	ctx->pclk = imgsensor_info.hs_video.pclk;
	/* ctx->video_mode = KAL_TRUE; */
	ctx->line_length = imgsensor_info.hs_video.linelength;
	ctx->frame_length = imgsensor_info.hs_video.framelength;
	ctx->min_frame_length = imgsensor_info.hs_video.framelength;
	ctx->dummy_line = 0;
	ctx->dummy_pixel = 0;
	ctx->autoflicker_en = KAL_FALSE;

	hs_video_setting(ctx);
	/* set_mirror_flip(sensor_config_data->SensorImageMirror); */
	return ERROR_NONE;
}				/*    hs_video   */

static kal_uint32 custom1(struct subdrv_ctx *ctx, MSDK_SENSOR_EXPOSURE_WINDOW_STRUCT *image_window,
			     MSDK_SENSOR_CONFIG_STRUCT *sensor_config_data)
{
	LOG_INF("E\n");

	ctx->sensor_mode = IMGSENSOR_MODE_CUSTOM1;
	ctx->pclk = imgsensor_info.custom1.pclk;
	ctx->line_length = imgsensor_info.custom1.linelength;
	ctx->frame_length = imgsensor_info.custom1.framelength;
	ctx->min_frame_length = imgsensor_info.custom1.framelength;
	ctx->dummy_line = 0;
	ctx->dummy_pixel = 0;
	ctx->autoflicker_en = KAL_FALSE;
	custom1_setting(ctx);

	return ERROR_NONE;
}				/*    Custom1  staggered HDR    */

static kal_uint32 custom2(struct subdrv_ctx *ctx, MSDK_SENSOR_EXPOSURE_WINDOW_STRUCT *image_window,
			     MSDK_SENSOR_CONFIG_STRUCT *sensor_config_data)
{
	LOG_INF("E\n");

	ctx->sensor_mode = IMGSENSOR_MODE_CUSTOM2;
	ctx->pclk = imgsensor_info.custom2.pclk;
	ctx->line_length = imgsensor_info.custom2.linelength;
	ctx->frame_length = imgsensor_info.custom2.framelength;
	ctx->min_frame_length = imgsensor_info.custom2.framelength;
	ctx->dummy_line = 0;
	ctx->dummy_pixel = 0;
	ctx->autoflicker_en = KAL_FALSE;

	custom2_setting(ctx);

	return ERROR_NONE;
}				/*    Custom2  staggered HDR    */
static kal_uint32 custom3(struct subdrv_ctx *ctx, MSDK_SENSOR_EXPOSURE_WINDOW_STRUCT *image_window,
			     MSDK_SENSOR_CONFIG_STRUCT *sensor_config_data)
{
	LOG_INF("E\n");

	ctx->sensor_mode = IMGSENSOR_MODE_CUSTOM3;
	ctx->pclk = imgsensor_info.custom3.pclk;
	ctx->line_length = imgsensor_info.custom3.linelength;
	ctx->frame_length = imgsensor_info.custom3.framelength;
	ctx->min_frame_length = imgsensor_info.custom3.framelength;
	ctx->dummy_line = 0;
	ctx->dummy_pixel = 0;
	ctx->autoflicker_en = KAL_FALSE;
	custom3_setting(ctx);

	return ERROR_NONE;
}

static int get_resolution(
		struct subdrv_ctx *ctx,
		MSDK_SENSOR_RESOLUTION_INFO_STRUCT *sensor_resolution)
{
	int i = 0;

	for (i = SENSOR_SCENARIO_ID_MIN; i < SENSOR_SCENARIO_ID_MAX; i++) {
		if (i < imgsensor_info.sensor_mode_num) {
			sensor_resolution->SensorWidth[i] = imgsensor_winsize_info[i].w2_tg_size;
			sensor_resolution->SensorHeight[i] = imgsensor_winsize_info[i].h2_tg_size;
		} else {
			sensor_resolution->SensorWidth[i] = 0;
			sensor_resolution->SensorHeight[i] = 0;
		}
	}

	return ERROR_NONE;
}				/*    get_resolution    */

static int get_info(struct subdrv_ctx *ctx, enum MSDK_SCENARIO_ID_ENUM scenario_id,
			   MSDK_SENSOR_INFO_STRUCT *sensor_info,
			   MSDK_SENSOR_CONFIG_STRUCT *sensor_config_data)
{
	/*LOG_INF("scenario_id = %d\n", scenario_id); */

	sensor_info->SensorClockPolarity = SENSOR_CLOCK_POLARITY_LOW;
	/* not use */
	sensor_info->SensorClockFallingPolarity = SENSOR_CLOCK_POLARITY_LOW;

	/* inverse with datasheet */
	sensor_info->SensorHsyncPolarity = SENSOR_CLOCK_POLARITY_LOW;
	sensor_info->SensorVsyncPolarity = SENSOR_CLOCK_POLARITY_LOW;
	sensor_info->SensorInterruptDelayLines = 4;	/* not use */
	sensor_info->SensorResetActiveHigh = FALSE;	/* not use */
	sensor_info->SensorResetDelayCount = 5;	/* not use */

	sensor_info->SensroInterfaceType = imgsensor_info.sensor_interface_type;
	sensor_info->MIPIsensorType = imgsensor_info.mipi_sensor_type;

	sensor_info->SensorOutputDataFormat =
		imgsensor_info.sensor_output_dataformat;

	sensor_info->DelayFrame[SENSOR_SCENARIO_ID_NORMAL_PREVIEW] =
		imgsensor_info.pre_delay_frame;
	sensor_info->DelayFrame[SENSOR_SCENARIO_ID_NORMAL_CAPTURE] =
		imgsensor_info.cap_delay_frame;
	sensor_info->DelayFrame[SENSOR_SCENARIO_ID_NORMAL_VIDEO] =
		imgsensor_info.video_delay_frame;
	sensor_info->DelayFrame[SENSOR_SCENARIO_ID_HIGHSPEED_VIDEO] =
		imgsensor_info.hs_video_delay_frame;

	sensor_info->SensorMasterClockSwitch = 0;	/* not use */
	sensor_info->SensorDrivingCurrent = imgsensor_info.isp_driving_current;

	sensor_info->AEShutDelayFrame = imgsensor_info.ae_shut_delay_frame;

	sensor_info->AESensorGainDelayFrame =
		imgsensor_info.ae_sensor_gain_delay_frame;
	sensor_info->AEISPGainDelayFrame =
		imgsensor_info.ae_ispGain_delay_frame;

	sensor_info->IHDR_Support = imgsensor_info.ihdr_support;
	sensor_info->IHDR_LE_FirstLine = imgsensor_info.ihdr_le_firstline;
	sensor_info->TEMPERATURE_SUPPORT = imgsensor_info.temperature_support;
	sensor_info->SensorModeNum = imgsensor_info.sensor_mode_num;

/* PDAF_SUPPORT_CAMSV; */
/*0: NO PDAF, 1: PDAF Raw Data mode, 2:PDAF VC mode */
	sensor_info->PDAF_Support = 0;

	/* 0: No HDR, 5:STAGGER_DOL, 6: STAGGER_FDOL = 6, 7:STAGGER_NDOL */
	sensor_info->HDR_Support = HDR_SUPPORT_DCG_DOL;

	sensor_info->SensorMIPILaneNumber = imgsensor_info.mipi_lane_num;
	sensor_info->SensorClockFreq = imgsensor_info.mclk;
	sensor_info->SensorClockDividCount = 3;	/* not use */
	sensor_info->SensorClockRisingCount = 0;
	sensor_info->SensorClockFallingCount = 2;	/* not use */
	sensor_info->SensorPixelClockCount = 3;	/* not use */
	sensor_info->SensorDataLatchCount = 2;	/* not use */

	sensor_info->SensorWidthSampling = 0;	/* 0 is default 1x */
	sensor_info->SensorHightSampling = 0;	/* 0 is default 1x */
	sensor_info->SensorPacketECCOrder = 1;

	return ERROR_NONE;
}				/*    get_info  */

static int control(struct subdrv_ctx *ctx, enum MSDK_SCENARIO_ID_ENUM scenario_id,
			  MSDK_SENSOR_EXPOSURE_WINDOW_STRUCT *image_window,
			  MSDK_SENSOR_CONFIG_STRUCT *sensor_config_data)
{
	LOG_INF("scenario_id = %d\n", scenario_id);
	ctx->current_scenario_id = scenario_id;
	switch (scenario_id) {
	case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		preview(ctx, image_window, sensor_config_data);
		break;
	case SENSOR_SCENARIO_ID_NORMAL_CAPTURE:
		capture(ctx, image_window, sensor_config_data);
		break;
	case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
		normal_video(ctx, image_window, sensor_config_data);
		break;
	case SENSOR_SCENARIO_ID_HIGHSPEED_VIDEO:
		hs_video(ctx, image_window, sensor_config_data);
		break;
	case SENSOR_SCENARIO_ID_CUSTOM1:
		custom1(ctx, image_window, sensor_config_data);
		break;
	case SENSOR_SCENARIO_ID_CUSTOM2:
		custom2(ctx, image_window, sensor_config_data);
		break;
	case SENSOR_SCENARIO_ID_CUSTOM3:
		custom3(ctx, image_window, sensor_config_data);
		break;
	default:
		LOG_INF("Error ScenarioId setting");
		preview(ctx, image_window, sensor_config_data);
		return ERROR_INVALID_SCENARIO_ID;
	}
	return ERROR_NONE;
}				/* control(ctx) */

static kal_uint32 set_video_mode(struct subdrv_ctx *ctx, UINT16 framerate)
{				/* This Function not used after ROME */
	LOG_INF("framerate = %d\n ", framerate);
	/* SetVideoMode Function should fix framerate */
	if (framerate == 0)
		/* Dynamic frame rate */
		return ERROR_NONE;

	ctx->current_fps = framerate;
	set_max_framerate(ctx, ctx->current_fps, 1);

	return ERROR_NONE;
}

static kal_uint32 set_auto_flicker_mode(struct subdrv_ctx *ctx,
	kal_bool enable, UINT16 framerate)
{
	LOG_INF("enable = %d, framerate = %d\n", enable, framerate);
	if (enable)		/* enable auto flicker */
		ctx->autoflicker_en = KAL_TRUE;
	else			/* Cancel Auto flick */
		ctx->autoflicker_en = KAL_FALSE;
	return ERROR_NONE;
}

static kal_uint32 set_max_framerate_by_scenario(struct subdrv_ctx *ctx,
		enum MSDK_SCENARIO_ID_ENUM scenario_id, MUINT32 framerate)
{
	kal_uint32 frame_length;

	LOG_INF("scenario_id = %d, framerate = %d\n", scenario_id, framerate);

	switch (scenario_id) {
	case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		frame_length =
		    imgsensor_info.pre.pclk /
		    framerate * 10 / imgsensor_info.pre.linelength;
		ctx->dummy_line =
		    (frame_length > imgsensor_info.pre.framelength)
		    ? (frame_length - imgsensor_info.pre.framelength) : 0;
		ctx->frame_length =
			imgsensor_info.pre.framelength + ctx->dummy_line;
		ctx->min_frame_length = ctx->frame_length;
		set_dummy(ctx);
		break;
	case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
		if (framerate == 0)
			return ERROR_NONE;
		frame_length =
		    imgsensor_info.normal_video.pclk /
		    framerate * 10 / imgsensor_info.normal_video.linelength;

		ctx->dummy_line =
		(frame_length > imgsensor_info.normal_video.framelength)
		? (frame_length - imgsensor_info.normal_video.framelength) : 0;

		ctx->frame_length =
		 imgsensor_info.normal_video.framelength + ctx->dummy_line;

		ctx->min_frame_length = ctx->frame_length;
		set_dummy(ctx);
		break;
	case SENSOR_SCENARIO_ID_NORMAL_CAPTURE:
		if (ctx->current_fps != imgsensor_info.cap.max_framerate)
			LOG_INF(
			"Warning: current_fps %d fps is not support, so use cap's setting: %d fps!\n",
			     framerate, imgsensor_info.cap.max_framerate / 10);

		frame_length = imgsensor_info.cap.pclk /
			framerate * 10 / imgsensor_info.cap.linelength;
		ctx->dummy_line =
		    (frame_length > imgsensor_info.cap.framelength)
		    ? (frame_length - imgsensor_info.cap.framelength) : 0;
		ctx->frame_length =
		    imgsensor_info.cap.framelength + ctx->dummy_line;
		ctx->min_frame_length = ctx->frame_length;
		set_dummy(ctx);
		break;
	case SENSOR_SCENARIO_ID_HIGHSPEED_VIDEO:
		frame_length = imgsensor_info.hs_video.pclk /
		    framerate * 10 / imgsensor_info.hs_video.linelength;
		ctx->dummy_line =
		    (frame_length > imgsensor_info.hs_video.framelength)
		    ? (frame_length - imgsensor_info.hs_video.framelength) : 0;
		ctx->frame_length =
		    imgsensor_info.hs_video.framelength + ctx->dummy_line;
		ctx->min_frame_length = ctx->frame_length;
		set_dummy(ctx);
		break;
	case SENSOR_SCENARIO_ID_CUSTOM1:
		frame_length = imgsensor_info.custom1.pclk / 2 /
			framerate * 10 / imgsensor_info.custom1.linelength;
		ctx->dummy_line =
			(frame_length > imgsensor_info.custom1.framelength)
			? (frame_length - imgsensor_info.custom1.framelength) : 0;
		ctx->frame_length =
			imgsensor_info.custom1.framelength + ctx->dummy_line;
		ctx->min_frame_length = ctx->frame_length;
		//set_dummy(ctx);
		break;
	case SENSOR_SCENARIO_ID_CUSTOM2:
		frame_length = imgsensor_info.custom2.pclk / 4 /
			framerate * 10 / imgsensor_info.custom2.linelength;
		ctx->dummy_line =
			(frame_length > imgsensor_info.custom2.framelength)
			? (frame_length - imgsensor_info.custom2.framelength) : 0;
		ctx->frame_length =
			imgsensor_info.custom2.framelength + ctx->dummy_line;
		ctx->min_frame_length = ctx->frame_length;
		//set_dummy(ctx);
		break;
	case SENSOR_SCENARIO_ID_CUSTOM3:
		frame_length = imgsensor_info.custom3.pclk /
			framerate * 10 / imgsensor_info.custom3.linelength;
		ctx->dummy_line =
			(frame_length > imgsensor_info.custom3.framelength)
			? (frame_length - imgsensor_info.custom3.framelength) : 0;
		ctx->frame_length =
			imgsensor_info.custom3.framelength + ctx->dummy_line;
		ctx->min_frame_length = ctx->frame_length;
		set_dummy(ctx);
		break;
	default:		/* coding with  preview scenario by default */
		frame_length = imgsensor_info.pre.pclk /
		    framerate * 10 / imgsensor_info.pre.linelength;
		ctx->dummy_line =
		    (frame_length > imgsensor_info.pre.framelength)
		    ? (frame_length - imgsensor_info.pre.framelength) : 0;
		ctx->frame_length =
			imgsensor_info.pre.framelength + ctx->dummy_line;
		ctx->min_frame_length = ctx->frame_length;
		set_dummy(ctx);
		LOG_INF("error scenario_id = %d, we use preview scenario\n",
			scenario_id);
		break;
	}
	return ERROR_NONE;
}

static kal_uint32 get_default_framerate_by_scenario(struct subdrv_ctx *ctx,
		enum MSDK_SCENARIO_ID_ENUM scenario_id, MUINT32 *framerate)
{
	/*LOG_INF("scenario_id = %d\n", scenario_id); */

	switch (scenario_id) {
	case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		*framerate = imgsensor_info.pre.max_framerate;
		break;
	case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
		*framerate = imgsensor_info.normal_video.max_framerate;
		break;
	case SENSOR_SCENARIO_ID_NORMAL_CAPTURE:
		*framerate = imgsensor_info.cap.max_framerate;
		break;
	case SENSOR_SCENARIO_ID_HIGHSPEED_VIDEO:
		*framerate = imgsensor_info.hs_video.max_framerate;
		break;
	case SENSOR_SCENARIO_ID_CUSTOM1:
		*framerate = imgsensor_info.custom1.max_framerate;
		break;
	case SENSOR_SCENARIO_ID_CUSTOM2:
		*framerate = imgsensor_info.custom2.max_framerate;
		break;
	case SENSOR_SCENARIO_ID_CUSTOM3:
		*framerate = imgsensor_info.custom3.max_framerate;
		break;
	default:
		break;
	}

	return ERROR_NONE;
}

enum {
	SHUTTER_NE = 0,
	SHUTTER_ME,
	SHUTTER_SE,
	SHUTTER_SSE,
	SHUTTER_SSSE,
	GAIN_NE,
	GAIN_ME,
	GAIN_SE,
	GAIN_SSE,
	GAIN_SSEE,
};

static kal_uint32 seamless_switch(struct subdrv_ctx *ctx,
	enum SENSOR_SCENARIO_ID_ENUM scenario_id, uint32_t *ae_ctrl)
{
	LOG_INF("Seamless switch to scenario_id %d\n", scenario_id);

	ctx->autoflicker_en = KAL_FALSE;

	switch (scenario_id) {
	case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
	case SENSOR_SCENARIO_ID_NORMAL_CAPTURE:
	case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
	{
		LOG_INF("seamless switch to linear hdr mode!\n");
		ctx->sensor_mode = IMGSENSOR_MODE_PREVIEW;
		ctx->pclk = imgsensor_info.pre.pclk;
		ctx->line_length = imgsensor_info.pre.linelength;
		ctx->frame_length = imgsensor_info.pre.framelength;
		ctx->min_frame_length = imgsensor_info.pre.framelength;

		seamless_linear_setting(ctx);

		if (ae_ctrl) {
			LOG_INF("Shutter:%d, Gain:%d",
					ae_ctrl[SHUTTER_NE], ae_ctrl[GAIN_NE]);
			set_shutter(ctx, ae_ctrl[SHUTTER_NE]);
			set_gain(ctx, ae_ctrl[GAIN_NE]);
		}
	}
		break;
	case SENSOR_SCENARIO_ID_CUSTOM1:
	{
		LOG_INF("seamless switch to 2-DOL mode!\n");
		ctx->sensor_mode = IMGSENSOR_MODE_CUSTOM1;
		ctx->pclk = imgsensor_info.custom1.pclk;
		ctx->line_length = imgsensor_info.custom1.linelength;
		ctx->frame_length = imgsensor_info.custom1.framelength;
		ctx->min_frame_length = imgsensor_info.custom1.framelength;

		seamless_2exp_setting(ctx);

		if (ae_ctrl) {
			LOG_INF("LE/SE Shutter:%d/%d, Gain:%d/%d",
				ae_ctrl[SHUTTER_NE], ae_ctrl[SHUTTER_SE],
				ae_ctrl[GAIN_NE], ae_ctrl[GAIN_SE]);
			hdr_write_shutter(ctx,
				ae_ctrl[SHUTTER_NE],
				ae_ctrl[SHUTTER_SE]);
			hdr_write_gain(ctx,
				ae_ctrl[GAIN_NE],
				ae_ctrl[GAIN_SE]);
		}
	}
		break;
	default:
	{
		LOG_INF(
		"error! wrong setting in set_seamless_switch = %d",
		scenario_id);
		return 0xff;
	}
	}
	return 0;
}

static int feature_control(struct subdrv_ctx *ctx, MSDK_SENSOR_FEATURE_ENUM feature_id,
			UINT8 *feature_para, UINT32 *feature_para_len)
{
	UINT16 *feature_return_para_16 = (UINT16 *) feature_para;
	UINT16 *feature_data_16 = (UINT16 *) feature_para;
	UINT32 *feature_return_para_32 = (UINT32 *) feature_para;
	UINT32 *feature_data_32 = (UINT32 *) feature_para;
	unsigned long long *feature_data = (unsigned long long *) feature_para;
	//unsigned long long *feature_return_para =
	//(unsigned long long *) feature_para;
	kal_uint32 rate;
	uint32_t *pScenarios;
	uint32_t *pAeCtrls;

	struct SENSOR_WINSIZE_INFO_STRUCT *wininfo;
	//struct SENSOR_VC_INFO_STRUCT *pvcinfo;
	//SET_SENSOR_AWB_GAIN *pSetSensorAWB =
	//(SET_SENSOR_AWB_GAIN *)feature_para;
	 MSDK_SENSOR_REG_INFO_STRUCT *sensor_reg_data =
		 (MSDK_SENSOR_REG_INFO_STRUCT *) feature_para;

	LOG_INF("feature_id = %d\n", feature_id);

	switch (feature_id) {
	case SENSOR_FEATURE_GET_GAIN_RANGE_BY_SCENARIO:
		*(feature_data + 1) = imgsensor_info.min_gain;
		*(feature_data + 2) = imgsensor_info.max_gain;
		break;
	case SENSOR_FEATURE_GET_BASE_GAIN_ISO_AND_STEP:
		*(feature_data + 0) = imgsensor_info.min_gain_iso;
		*(feature_data + 1) = imgsensor_info.gain_step;
		*(feature_data + 2) = imgsensor_info.gain_type;
		break;
	case SENSOR_FEATURE_GET_MIN_SHUTTER_BY_SCENARIO:
		*(feature_data + 1) = imgsensor_info.min_shutter;
		*(feature_data + 2) = imgsensor_info.exp_step;
		break;
	case SENSOR_FEATURE_GET_PERIOD:
		*feature_return_para_16++ = ctx->line_length;
		*feature_return_para_16 = ctx->frame_length;
		*feature_para_len = 4;
		break;
	case SENSOR_FEATURE_GET_PIXEL_CLOCK_FREQ:
		LOG_INF("feature_Control ctx->pclk = %d, ctx->current_fps = %d\n",
			ctx->pclk, ctx->current_fps);
		*feature_return_para_32 = ctx->pclk;
		*feature_para_len = 4;
		break;
	case SENSOR_FEATURE_SET_ESHUTTER:
		set_shutter(ctx, (UINT32)*feature_data);
		break;
	case SENSOR_FEATURE_SET_NIGHTMODE:
		break;
	case SENSOR_FEATURE_SET_GAIN:
		set_gain(ctx, (UINT32)*feature_data);
		break;
	case SENSOR_FEATURE_SET_FLASHLIGHT:
		break;
	case SENSOR_FEATURE_SET_ISP_MASTER_CLOCK_FREQ:
		break;
	case SENSOR_FEATURE_SET_REGISTER:
		write_cmos_sensor(ctx, sensor_reg_data->RegAddr,
			sensor_reg_data->RegData);
		break;
	case SENSOR_FEATURE_GET_REGISTER:
		sensor_reg_data->RegData =
			read_cmos_sensor(ctx, sensor_reg_data->RegAddr);
		break;
	case SENSOR_FEATURE_GET_LENS_DRIVER_ID:
		// get the lens driver ID from EEPROM or just
		// return LENS_DRIVER_ID_DO_NOT_CARE
		// if EEPROM does not exist in camera module.
		*feature_return_para_32 = LENS_DRIVER_ID_DO_NOT_CARE;
		*feature_para_len = 4;
		break;
	case SENSOR_FEATURE_SET_VIDEO_MODE:
		set_video_mode(ctx, *feature_data);
		break;
	case SENSOR_FEATURE_CHECK_SENSOR_ID:
		get_imgsensor_id(ctx, feature_return_para_32);
		break;
	case SENSOR_FEATURE_SET_AUTO_FLICKER_MODE:
		set_auto_flicker_mode(ctx, (BOOL)*feature_data_16,
			*(feature_data_16+1));
		break;
	case SENSOR_FEATURE_SET_MAX_FRAME_RATE_BY_SCENARIO:
		set_max_framerate_by_scenario(ctx,
			(enum MSDK_SCENARIO_ID_ENUM)*feature_data,
			*(feature_data+1));
		break;
	case SENSOR_FEATURE_GET_DEFAULT_FRAME_RATE_BY_SCENARIO:
		get_default_framerate_by_scenario(ctx,
			(enum MSDK_SCENARIO_ID_ENUM)*(feature_data),
			(MUINT32 *)(uintptr_t)(*(feature_data+1)));
		break;
	case SENSOR_FEATURE_SET_TEST_PATTERN:
		set_test_pattern_mode(ctx, (BOOL)*feature_data);
		break;
	case SENSOR_FEATURE_GET_TEST_PATTERN_CHECKSUM_VALUE:
		//for factory mode auto testing
		*feature_return_para_32 = imgsensor_info.checksum_value;
		*feature_para_len = 4;
		break;
	case SENSOR_FEATURE_SET_FRAMERATE:
		LOG_INF("current fps :%d\n", (UINT32)*feature_data);
		ctx->current_fps = *feature_data;
		break;
	case SENSOR_FEATURE_SET_HDR:
		LOG_INF("ihdr enable :%d\n", (BOOL)*feature_data);
		ctx->ihdr_mode = *feature_data;
		break;
	case SENSOR_FEATURE_GET_CROP_INFO:
		LOG_INF("SENSOR_FEATURE_GET_CROP_INFO scenarioId:%d\n",
			(UINT32)*feature_data);
		wininfo = (struct SENSOR_WINSIZE_INFO_STRUCT *)
			(uintptr_t)(*(feature_data+1));

		switch (*feature_data_32) {
		case SENSOR_SCENARIO_ID_NORMAL_CAPTURE:
			memcpy((void *)wininfo,
				(void *)&imgsensor_winsize_info[1],
				sizeof(struct SENSOR_WINSIZE_INFO_STRUCT));
			break;
		case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
			memcpy((void *)wininfo,
				(void *)&imgsensor_winsize_info[2],
				sizeof(struct SENSOR_WINSIZE_INFO_STRUCT));
			break;
		case SENSOR_SCENARIO_ID_HIGHSPEED_VIDEO:
			memcpy((void *)wininfo,
				(void *)&imgsensor_winsize_info[3],
				sizeof(struct SENSOR_WINSIZE_INFO_STRUCT));
			break;
		case SENSOR_SCENARIO_ID_SLIM_VIDEO:
			memcpy((void *)wininfo,
				(void *)&imgsensor_winsize_info[4],
				sizeof(struct SENSOR_WINSIZE_INFO_STRUCT));
			break;
		case SENSOR_SCENARIO_ID_CUSTOM1:
			memcpy((void *)wininfo,
				(void *)&imgsensor_winsize_info[5],
				sizeof(struct SENSOR_WINSIZE_INFO_STRUCT));
			break;
		case SENSOR_SCENARIO_ID_CUSTOM2:
			memcpy((void *)wininfo,
				(void *)&imgsensor_winsize_info[6],
				sizeof(struct SENSOR_WINSIZE_INFO_STRUCT));
			break;
		case SENSOR_SCENARIO_ID_CUSTOM3:
			memcpy((void *)wininfo,
				(void *)&imgsensor_winsize_info[7],
				sizeof(struct SENSOR_WINSIZE_INFO_STRUCT));
			break;
		case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		default:
			memcpy((void *)wininfo,
				(void *)&imgsensor_winsize_info[0],
				sizeof(struct SENSOR_WINSIZE_INFO_STRUCT));
			break;
		}
		break;
	case SENSOR_FEATURE_SET_IHDR_SHUTTER_GAIN:
		break;
	case SENSOR_FEATURE_GET_VC_INFO:
		LOG_INF("SENSOR_FEATURE_GET_VC_INFO %d\n",
			(UINT16)*feature_data);
		break;
	case SENSOR_FEATURE_GET_MIPI_PIXEL_RATE:
		switch (*feature_data) {
		case SENSOR_SCENARIO_ID_NORMAL_CAPTURE:
			rate = imgsensor_info.cap.mipi_pixel_rate;
			break;
		case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
			rate = imgsensor_info.normal_video.mipi_pixel_rate;
			break;
		case SENSOR_SCENARIO_ID_HIGHSPEED_VIDEO:
			rate = imgsensor_info.hs_video.mipi_pixel_rate;
			break;
		case SENSOR_SCENARIO_ID_SLIM_VIDEO:
			rate = imgsensor_info.slim_video.mipi_pixel_rate;
			break;
		case SENSOR_SCENARIO_ID_CUSTOM1:
			rate = imgsensor_info.custom1.mipi_pixel_rate;
			break;
		case SENSOR_SCENARIO_ID_CUSTOM2:
			rate = imgsensor_info.custom2.mipi_pixel_rate;
			break;
		case SENSOR_SCENARIO_ID_CUSTOM3:
			rate = imgsensor_info.custom3.mipi_pixel_rate;
			break;
		case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		default:
			rate = imgsensor_info.pre.mipi_pixel_rate;
			break;
		}
		*(MUINT32 *)(uintptr_t)(*(feature_data + 1)) = rate;
		break;
	case SENSOR_FEATURE_GET_PIXEL_RATE:
		switch (*feature_data) {
		case SENSOR_SCENARIO_ID_NORMAL_CAPTURE:
				*(MUINT32 *)(uintptr_t)(*(feature_data + 1)) =
				(imgsensor_info.cap.pclk /
				(imgsensor_info.cap.linelength - 80))*
				imgsensor_info.cap.grabwindow_width;
				break;
		case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
				*(MUINT32 *)(uintptr_t)(*(feature_data + 1)) =
				(imgsensor_info.normal_video.pclk /
				(imgsensor_info.normal_video.linelength - 80))*
				imgsensor_info.normal_video.grabwindow_width;
				break;
		case SENSOR_SCENARIO_ID_HIGHSPEED_VIDEO:
				*(MUINT32 *)(uintptr_t)(*(feature_data + 1)) =
				(imgsensor_info.hs_video.pclk /
				(imgsensor_info.hs_video.linelength - 80))*
				imgsensor_info.hs_video.grabwindow_width;
				break;
		case SENSOR_SCENARIO_ID_SLIM_VIDEO:
				*(MUINT32 *)(uintptr_t)(*(feature_data + 1)) =
				(imgsensor_info.slim_video.pclk /
				(imgsensor_info.slim_video.linelength - 80))*
				imgsensor_info.slim_video.grabwindow_width;
				break;
		case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		default:
				*(MUINT32 *)(uintptr_t)(*(feature_data + 1)) =
				(imgsensor_info.pre.pclk /
				(imgsensor_info.pre.linelength - 80))*
				imgsensor_info.pre.grabwindow_width;
				break;
		}
		break;
	case SENSOR_FEATURE_SET_STREAMING_SUSPEND:
		LOG_INF("SENSOR_FEATURE_SET_STREAMING_SUSPEND\n");
		streaming_control(ctx, KAL_FALSE);
		break;
	case SENSOR_FEATURE_SET_STREAMING_RESUME:
		LOG_INF("SENSOR_FEATURE_SET_STREAMING_RESUME, shutter:%llu\n",
			*feature_data);
		if (*feature_data != 0)
			set_shutter(ctx, *feature_data);
		streaming_control(ctx, KAL_TRUE);
		break;
	case SENSOR_FEATURE_GET_PERIOD_BY_SCENARIO:
		switch (*feature_data) {
		case SENSOR_SCENARIO_ID_NORMAL_CAPTURE:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
			= (imgsensor_info.cap.framelength << 16)
				+ imgsensor_info.cap.linelength;
			break;
		case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
			= (imgsensor_info.normal_video.framelength << 16)
				+ imgsensor_info.normal_video.linelength;
			break;
		case SENSOR_SCENARIO_ID_HIGHSPEED_VIDEO:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
			= (imgsensor_info.hs_video.framelength << 16)
				+ imgsensor_info.hs_video.linelength;
			break;
		case SENSOR_SCENARIO_ID_SLIM_VIDEO:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
			= (imgsensor_info.slim_video.framelength << 16)
				+ imgsensor_info.slim_video.linelength;
			break;
		case SENSOR_SCENARIO_ID_CUSTOM1:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
			= (imgsensor_info.custom1.framelength << 16)
				+ imgsensor_info.custom1.linelength;
			break;
		case SENSOR_SCENARIO_ID_CUSTOM2:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
			= (imgsensor_info.custom2.framelength << 16)
				+ imgsensor_info.custom2.linelength;
			break;
		case SENSOR_SCENARIO_ID_CUSTOM3:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
			= (imgsensor_info.custom3.framelength << 16)
				+ imgsensor_info.custom3.linelength;
			break;
		case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		default:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
			= (imgsensor_info.pre.framelength << 16)
				+ imgsensor_info.pre.linelength;
			break;
		}
		break;
	case SENSOR_FEATURE_GET_READOUT_BY_SCENARIO:
		switch (*feature_data) {
		case SENSOR_SCENARIO_ID_NORMAL_CAPTURE:
			(*(feature_data + 1))
			= (MUINT64)((MUINT64)imgsensor_info.cap.linelength
			  * imgsensor_winsize_info[1].h2_tg_size
			  * 1000000000) / imgsensor_info.cap.pclk;
			break;
		case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
			(*(feature_data + 1))
			= (MUINT64)((MUINT64)imgsensor_info.normal_video.linelength
			  * imgsensor_winsize_info[2].h2_tg_size
			  * 1000000000) / imgsensor_info.normal_video.pclk;
			break;
		case SENSOR_SCENARIO_ID_HIGHSPEED_VIDEO:
			(*(feature_data + 1))
			= (MUINT64)((MUINT64)imgsensor_info.hs_video.linelength
			  * imgsensor_winsize_info[3].h2_tg_size
			  * 1000000000) / imgsensor_info.hs_video.pclk;
			break;
		case SENSOR_SCENARIO_ID_SLIM_VIDEO:
			(*(feature_data + 1))
			= (MUINT64)((MUINT64)imgsensor_info.slim_video.linelength
			  * imgsensor_winsize_info[4].h2_tg_size
			  * 1000000000) / imgsensor_info.slim_video.pclk;
			break;
		case SENSOR_SCENARIO_ID_CUSTOM1:
			(*(feature_data + 1))
			= (MUINT64)((MUINT64)imgsensor_info.custom1.linelength
			  * imgsensor_winsize_info[5].h2_tg_size * 2
			  * 1000000000) / imgsensor_info.custom1.pclk;
			break;
		case SENSOR_SCENARIO_ID_CUSTOM2:
			(*(feature_data + 1))
			= (MUINT64)((MUINT64)imgsensor_info.custom2.linelength
			  * imgsensor_winsize_info[6].h2_tg_size * 3
			  * 1000000000) / imgsensor_info.custom2.pclk;
			break;
		case SENSOR_SCENARIO_ID_CUSTOM3:
			(*(feature_data + 1))
			= (MUINT64)((MUINT64)imgsensor_info.custom3.linelength
			  * imgsensor_winsize_info[7].h2_tg_size
			  * 1000000000) / imgsensor_info.custom3.pclk;
			break;
		case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		default:
			(*(feature_data + 1))
			= (MUINT64)((MUINT64)imgsensor_info.pre.linelength
			  * imgsensor_winsize_info[0].h2_tg_size
			  * 1000000000) / imgsensor_info.pre.pclk;
			break;
		}
		break;
	case SENSOR_FEATURE_GET_PIXEL_CLOCK_FREQ_BY_SCENARIO:
		switch (*feature_data) {
		case SENSOR_SCENARIO_ID_NORMAL_CAPTURE:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
				= imgsensor_info.cap.pclk;
			break;
		case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
				= imgsensor_info.normal_video.pclk;
			break;
		case SENSOR_SCENARIO_ID_HIGHSPEED_VIDEO:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
				= imgsensor_info.hs_video.pclk;
			break;
		case SENSOR_SCENARIO_ID_SLIM_VIDEO:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
				= imgsensor_info.slim_video.pclk;
			break;
		case SENSOR_SCENARIO_ID_CUSTOM1:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
				= imgsensor_info.custom1.pclk;
			break;
		case SENSOR_SCENARIO_ID_CUSTOM2:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
				= imgsensor_info.custom2.pclk;
			break;
		case SENSOR_SCENARIO_ID_CUSTOM3:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
				= imgsensor_info.custom3.pclk;
			break;
		case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		default:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
				= imgsensor_info.pre.pclk;
			break;
		}
		break;
	case SENSOR_FEATURE_GET_SENSOR_HDR_CAPACITY:
		switch (*feature_data) {
		case SENSOR_SCENARIO_ID_CUSTOM2:
			*(MUINT32 *)(uintptr_t) (*(feature_data + 1))
			= HDR_RAW_STAGGER_2EXP;
			break;
		case SENSOR_SCENARIO_ID_CUSTOM1:
			*(MUINT32 *)(uintptr_t) (*(feature_data + 1))
			= HDR_RAW_HCG_LCG_SGE;
			break;
		case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
		case SENSOR_SCENARIO_ID_NORMAL_CAPTURE:
		case SENSOR_SCENARIO_ID_HIGHSPEED_VIDEO:
		case SENSOR_SCENARIO_ID_SLIM_VIDEO:
		default:
			*(MUINT32 *)(uintptr_t) (*(feature_data + 1))
			= HDR_NONE;
			// other scenario do not support HDR
			break;
		}
		LOG_INF(
			"SENSOR_FEATURE_GET_SENSOR_HDR_CAPACITY scenarioId:%llu, HDR:%llu\n",
			*feature_data, *(feature_data+1));
		break;
	case SENSOR_FEATURE_GET_FRAME_CTRL_INFO_BY_SCENARIO:
		(*(feature_data + 1)) = 1;
		(*(feature_data + 2)) = imgsensor_info.margin;
		break;
	case SENSOR_FEATURE_GET_STAGGER_MAX_EXP_TIME:
		if (*feature_data == SENSOR_SCENARIO_ID_CUSTOM1) {
			switch (*(feature_data + 1)) {
			case VC_STAGGER_NE:
					*(feature_data + 2) = 0xffff;
					break;
			case VC_STAGGER_ME:
					*(feature_data + 2) = 0xffff;
					break;
			case VC_STAGGER_SE:
					*(feature_data + 2) = 0xffff;
					break;
			default:
					*(feature_data + 2) = 0xffff;
					break;
			}
		} else if (*feature_data == SENSOR_SCENARIO_ID_CUSTOM2) {
			switch (*(feature_data + 1)) {
			case VC_STAGGER_NE:
					*(feature_data + 2) = 0xffff;
					break;
			case VC_STAGGER_ME:
					*(feature_data + 2) = 0xffff;
					break;
			case VC_STAGGER_SE:
					*(feature_data + 2) = 0xffff;
					break;
			default:
					*(feature_data + 2) = 0xffff;
					break;
			}
		} else {
			*(feature_data + 2) = 0;
		}
		break;
	case SENSOR_FEATURE_GET_STAGGER_TARGET_SCENARIO:
		if (*feature_data == SENSOR_SCENARIO_ID_NORMAL_PREVIEW) {
			switch (*(feature_data + 1)) {
			case HDR_NONE:
				*(feature_data + 2) = SENSOR_SCENARIO_ID_NORMAL_PREVIEW;
				break;
			case HDR_RAW_HCG_LCG_SGE:
				*(feature_data + 2) = SENSOR_SCENARIO_ID_CUSTOM1;
				break;
			default:
				break;
			}
		}
		if (*feature_data == SENSOR_SCENARIO_ID_NORMAL_VIDEO) {
			switch (*(feature_data + 1)) {
			case HDR_NONE:
				*(feature_data + 2) = SENSOR_SCENARIO_ID_NORMAL_VIDEO;
				break;
			default:
				break;
			}
		}
		if (*feature_data == SENSOR_SCENARIO_ID_CUSTOM1) {
			switch (*(feature_data + 1)) {
			case HDR_RAW_HCG_LCG_SGE:
				*(feature_data + 2) = SENSOR_SCENARIO_ID_CUSTOM1;
				break;
			default:
				break;
			}
		}
		if (*feature_data == SENSOR_SCENARIO_ID_CUSTOM2) {
			switch (*(feature_data + 1)) {
			case HDR_NONE:
				*(feature_data + 2) = SENSOR_SCENARIO_ID_NORMAL_VIDEO;
				break;
			default:
				break;
			}
		}
		break;
	case SENSOR_FEATURE_SET_HDR_SHUTTER: // for 2EXP
		LOG_INF(
			"SENSOR_FEATURE_SET_HDR_SHUTTER LE=%d, SE=%d\n",
			(UINT32)*feature_data,
			(UINT32)*(feature_data + 1));
		// implement write shutter for NE/ME/SE
		hdr_write_shutter(ctx, (UINT32)*feature_data,
			(UINT32)*(feature_data+1));
		break;
	case SENSOR_FEATURE_SET_DUAL_GAIN:
		LOG_INF(
			"SENSOR_FEATURE_SET_DUAL_GAIN LG=%d, SG=%d\n",
			(UINT32)*(feature_data), (UINT32)*(feature_data + 1));
		hdr_write_gain(ctx, (UINT32)*feature_data,
				(UINT32)*(feature_data+1));
		break;
	case SENSOR_FEATURE_SET_HDR_TRI_SHUTTER: // for 3EXP
		LOG_INF(
			"SENSOR_FEATURE_SET_HDR_TRI_SHUTTER LE=%d, ME=%d, SE=%d\n",
			(UINT32)*feature_data,
			(UINT32)*(feature_data + 1),
			(UINT32)*(feature_data + 2));
		//NE ME SE feature_data_check
		if (((UINT32)*(feature_data+2) > 1) &&
			((UINT32)*(feature_data+1) > 1) &&
			((UINT32)*(feature_data) > 1))
			hdr_write_tri_shutter(ctx, (UINT32)*feature_data,
				(UINT32)*(feature_data+1),
				(UINT32)*(feature_data+2));
		else
			LOG_INF("Value Violation : feature_data<1");

		break;
	case SENSOR_FEATURE_SET_HDR_TRI_GAIN: // for 3EXP
		LOG_INF(
			"SENSOR_FEATURE_SET_HDR_TRI_GAIN LGain=%d, SGain=%d, MGain=%d\n",
			(UINT32)*feature_data,
			(UINT32)*(feature_data + 1),
			(UINT32)*(feature_data + 2));
		//LGain SGain MGain feature_data_check
		if (((UINT32)*(feature_data+2) > 1) &&
			((UINT32)*(feature_data+1) > 1) &&
			((UINT32)*(feature_data) > 1))
			hdr_write_tri_gain(ctx, (UINT32)*feature_data,
				(UINT32)*(feature_data+1),
				(UINT32)*(feature_data+2));
		else
			LOG_INF("Value Violation : feature_data<1");
		break;
	case SENSOR_FEATURE_GET_ANA_GAIN_TABLE:
		break;
	case SENSOR_FEATURE_GET_SEAMLESS_SCENARIOS:
		if ((feature_data + 1) != NULL) {
			pScenarios =
			(MUINT32 *)((uintptr_t)(*(feature_data + 1)));
		} else {
			LOG_INF("input pScenarios vector is NULL!\n");
			return ERROR_INVALID_SCENARIO_ID;
		}
		switch (*feature_data) {
		case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		case SENSOR_SCENARIO_ID_NORMAL_CAPTURE:
		case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
		case SENSOR_SCENARIO_ID_HIGHSPEED_VIDEO:
		case SENSOR_SCENARIO_ID_SLIM_VIDEO:
		case SENSOR_SCENARIO_ID_CUSTOM2:
			*pScenarios = SENSOR_SCENARIO_ID_CUSTOM1;
			break;
		case SENSOR_SCENARIO_ID_CUSTOM1:
			*pScenarios = SENSOR_SCENARIO_ID_NORMAL_PREVIEW;
			break;
		default:
			*pScenarios = 0xff;
			break;
		}
		LOG_INF("SENSOR_FEATURE_GET_SEAMLESS_SCENARIOS %lld %d\n",
		*feature_data, *pScenarios);
		break;
	case SENSOR_FEATURE_SEAMLESS_SWITCH:
	{
		LOG_INF("SENSOR_FEATURE_SEAMLESS_SWITCH");
		if ((feature_data + 1) != NULL)
			pAeCtrls = (MUINT32 *)((uintptr_t)(*(feature_data + 1)));
		else
			pr_debug("warning! no ae_ctrl input");

		if (feature_data == NULL) {
			pr_info("error! input scenario is null!");
			return ERROR_INVALID_SCENARIO_ID;
		}
		LOG_INF("call seamless_switch");
		seamless_switch(ctx, (*feature_data), pAeCtrls);
		//if (pAeCtrls != NULL) {
		//	seamless_switch(ctx, (*feature_data),
		//			*pAeCtrls, *(pAeCtrls + 1),
		//			*(pAeCtrls + 4), *(pAeCtrls + 5));
		//} else {
		//	seamless_switch(ctx, (*feature_data),
		//			0, 0, 0, 0);
		//}
	}
		break;
	case SENSOR_FEATURE_GET_BINNING_TYPE:
		switch (*(feature_data + 1)) {
		case SENSOR_SCENARIO_ID_CUSTOM1:
			*feature_return_para_32 = 1;
			/*BINNING_NONE*/
			break;
		case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		case SENSOR_SCENARIO_ID_NORMAL_CAPTURE:
		case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
		case SENSOR_SCENARIO_ID_HIGHSPEED_VIDEO:
		case SENSOR_SCENARIO_ID_SLIM_VIDEO:
		case SENSOR_SCENARIO_ID_CUSTOM2:
		default:
			*feature_return_para_32 = 1;
			/*BINNING_AVERAGED*/
			break;
		}
		pr_debug("SENSOR_FEATURE_GET_BINNING_TYPE AE_binning_type:%d,\n",
				*feature_return_para_32);
		*feature_para_len = 4;
		break;
	default:
		break;
	}

	return ERROR_NONE;
} /* feature_control(ctx)  */


static const struct subdrv_ctx defctx = {

	.ana_gain_def = 0x100,
	.ana_gain_max = 254788,
	.ana_gain_min = 64,
	.ana_gain_step = 1,
	.exposure_def = 0x3D0,
	.exposure_max = 0xfff0,
	.exposure_min = 8,
	.exposure_step = 1,
	.max_frame_length = 0xfff0,

	.mirror = IMAGE_NORMAL,	/* mirrorflip information */
	.sensor_mode = IMGSENSOR_MODE_INIT,
	.shutter = 0x3D0,	/* current shutter */
	.gain = 0x100,		/* current gain */
	.dummy_pixel = 0,	/* current dummypixel */
	.dummy_line = 0,	/* current dummyline */
	/* full size current fps : 24fps for PIP, 30fps for Normal or ZSD */
	.current_fps = 300,
	.autoflicker_en = KAL_FALSE,
	/* auto flicker enable: KAL_FALSE for disable auto flicker,
	 * KAL_TRUE for enable auto flicker
	 */
	.test_pattern = KAL_FALSE,

	/* current scenario id */
	.current_scenario_id = SENSOR_SCENARIO_ID_NORMAL_PREVIEW,
	.hdr_mode = 0,	/* sensor need support LE, SE with HDR feature */
	.i2c_write_id = 0x6c,	/* record current sensor's i2c write id */
};

static int init_ctx(struct subdrv_ctx *ctx,
		struct i2c_client *i2c_client, u8 i2c_write_id)
{
	memcpy(ctx, &defctx, sizeof(*ctx));
	ctx->i2c_client = i2c_client;
	ctx->i2c_write_id = i2c_write_id;
	return 0;
}

static struct subdrv_ops ops = {
	.get_id = get_imgsensor_id,
	.init_ctx = init_ctx,
	.open = open,
	.get_info = get_info,
	.get_resolution = get_resolution,
	.control = control,
	.feature_control = feature_control,
	.close = close,
#ifdef IMGSENSOR_VC_ROUTING
	.get_frame_desc = get_frame_desc,
#endif
};

static struct subdrv_pw_seq_entry pw_seq[] = {
	{HW_ID_MCLK, 24, 0},
	{HW_ID_MCLK_DRIVING_CURRENT, 6, 5},
	{HW_ID_RST, 0, 0},
	{HW_ID_PDN, 0, 5},
	{HW_ID_DVDD, 1, 0},
	{HW_ID_DOVDD, 1, 1}, // vcamio(pmic supply) always on
	//{HW_ID_AFVDD, 1, 1}, // vcamaf replace vcamio
	{HW_ID_AVDD, 1, 10},
	{HW_ID_PDN, 1, 10},
	{HW_ID_RST, 1, 0},
};

const struct subdrv_entry os04a10_mipi_raw_entry = {
	.name = "os04a10_mipi_raw",
	.id = OS04A10_SENSOR_ID,
	.pw_seq = pw_seq,
	.pw_seq_cnt = ARRAY_SIZE(pw_seq),
	.ops = &ops,
};
