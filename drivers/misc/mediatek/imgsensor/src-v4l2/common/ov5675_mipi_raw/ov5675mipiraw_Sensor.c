// SPDX-License-Identifier: GPL-2.0
// Copyright (c) 2019 MediaTek Inc.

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

#include "ov5675mipiraw_Sensor.h"
#include "adaptor-subdrv.h"
#include "adaptor-i2c.h"



#define read_cmos_sensor_8(...) subdrv_i2c_rd_u8(__VA_ARGS__)
//#define read_cmos_sensor(ctx, ...) subdrv_i2c_rd_u16(__VA_ARGS__)
#define write_cmos_sensor_8(...) subdrv_i2c_wr_u8(__VA_ARGS__)
//#define write_cmos_sensor_8(ctx, ctx, ...) subdrv_i2c_wr_u16(__VA_ARGS__)
//#define table_write_cmos_sensor_8(ctx, ...) subdrv_i2c_wr_regs_u8(__VA_ARGS__)
//#define table_write_cmos_sensor_8(ctx, ...) subdrv_i2c_wr_regs_u16(__VA_ARGS__)

#define PFX "ov5675_camera_sensor"
#define cam_pr_debug(format, args...)\
	pr_err(PFX "[%s] " format, __func__, ##args)


static DEFINE_SPINLOCK(imgsensor_drv_lock);

static void capture_setting(struct subdrv_ctx *ctx, kal_uint16 currefps);

/* 30, 85, 120, 14 */
#define SETTLE_DELAY 180

static struct imgsensor_info_struct imgsensor_info = {
	.sensor_id = OV5675MIPI_SENSOR_ID,	/* record sensor id defined in Kd_imgsensor.h */

	.checksum_value = 0x6252c5ee,	/* checksum value for Camera Auto Test */

	.pre = {
		.pclk = 45000000,	/* 45000000      //record different mode's pclk */
		.linelength = 750,	/* record different mode's linelength */
		.framelength = 2000,	/* record different mode's framelength */
		.startx = 0,	/* record different mode's startx of grabwindow */
		.starty = 0,	/* record different mode's starty of grabwindow */
		.grabwindow_width = 2592,	/* 2592  //record different mode's width of grabwindow */
		.grabwindow_height = 1944,	/* 1944,             //record different mode's height of grabwindow */
		/*       following for MIPIDataLowPwr2HighSpeedSettleDelayCount by different scenario   */
		.mipi_data_lp2hs_settle_dc = SETTLE_DELAY,	/* unit , ns, 20 */
		.mipi_pixel_rate = 174000000,
		/*       following for GetDefaultFramerateByScenario()  */
		.max_framerate = 300,
		},
	.cap = {
		.pclk = 45000000,
		.linelength = 750,
		.framelength = 2000,
		.startx = 0,
		.starty = 0,
		.grabwindow_width = 2592,
		.grabwindow_height = 1944,
		.mipi_data_lp2hs_settle_dc = SETTLE_DELAY,	/* unit , ns */
    .mipi_pixel_rate = 174000000,
		.max_framerate = 300,
		},
	.cap1 = {
		 .pclk = 45000000,
		 .linelength = 750,
		 .framelength = 2000,
		 .startx = 0,
		 .starty = 0,
		 .grabwindow_width = 2592,
		 .grabwindow_height = 1944,
		 .mipi_data_lp2hs_settle_dc = SETTLE_DELAY,	/* unit , ns */
     .mipi_pixel_rate = 174000000,
		 .max_framerate = 150,
		 },
	/* full size */
	.normal_video = {
			 .pclk = 45000000,
			 .linelength = 750,
			 .framelength = 2000,
			 .startx = 0,
			 .starty = 0,
			 .grabwindow_width = 2592,
			 .grabwindow_height = 1944,
			 .mipi_data_lp2hs_settle_dc = SETTLE_DELAY,	/* unit , ns */
       .mipi_pixel_rate = 174000000,
			 .max_framerate = 300,
			 },
	.hs_video = {
		     .pclk = 45000000,
		     .linelength = 750,
		     .framelength = 500,
		     .startx = 0,
		     .starty = 0,
		     .grabwindow_width = 640,
		     .grabwindow_height = 480,
		     .mipi_data_lp2hs_settle_dc = SETTLE_DELAY,	/* unit , ns */
         .mipi_pixel_rate = 174000000,
		     .max_framerate = 1200,
		     },
	.slim_video = {
		       .pclk = 45000000,
		       .linelength = 750,
		       .framelength = 2000,
		       .startx = 0,
		       .starty = 0,
		       .grabwindow_width = 1280,
		       .grabwindow_height = 960,
		       .mipi_data_lp2hs_settle_dc = SETTLE_DELAY,	/* unit , ns */
           .mipi_pixel_rate = 87000000,
		       .max_framerate = 300,
		       },
	.margin = 4,		/* sensor framelength & shutter margin */
	.min_shutter = 4,	/* min shutter */
	.max_frame_length = 0x7FFF,	/* max framelength by sensor register's limitation */
	.ae_shut_delay_frame = 0,
	.ae_sensor_gain_delay_frame = 0,
	.ae_ispGain_delay_frame = 2,	/* isp gain delay frame for AE cycle */
	.ihdr_support = 0,	/* 1, support; 0,not support */
	.ihdr_le_firstline = 0,	/* 1,le first ; 0, se first */
	.sensor_mode_num = 5,	/* support sensor mode num */

	.pre_delay_frame = 2,   /* enter preview delay frame num */
	.cap_delay_frame = 2,	/* enter capture delay frame num */
	.video_delay_frame = 2,	/* enter video delay frame num */
	.hs_video_delay_frame = 2,	/* enter high speed video  delay frame num */
	.slim_video_delay_frame = 2,	/* enter slim video delay frame num */

	.isp_driving_current = ISP_DRIVING_8MA,	/* mclk driving current */
	.sensor_interface_type = SENSOR_INTERFACE_TYPE_MIPI,	/* sensor_interface_type */
	.mipi_sensor_type = MIPI_OPHY_NCSI2,	/* 0,MIPI_OPHY_NCSI2;  1,MIPI_OPHY_CSI2 */
	.mipi_settle_delay_mode = MIPI_SETTLEDELAY_MANUAL,
	.sensor_output_dataformat = SENSOR_OUTPUT_FORMAT_RAW_B,	/* sensor output first pixel color */
	.mclk = 24,		/* mclk value, suggest 24 or 26 for 24Mhz or 26Mhz */
	.mipi_lane_num = SENSOR_MIPI_2_LANE,	/* mipi lane num */
	.i2c_addr_table = {0x6c, 0xff},	/* record sensor support all write id addr, only supprt 4must end with 0xff */
};


static imgsensor_struct imgsensor = {
	.mirror = IMAGE_H_MIRROR,	/* IMAGE_NORMAL,                                //mirrorflip information */
	.sensor_mode = IMGSENSOR_MODE_INIT,
	.shutter = 0x2000,	/* current shutter */
	.gain = 0x0200,		/* current gain */
	.dummy_pixel = 0,	/* current dummypixel */
	.dummy_line = 0,	/* current dummyline */
	.current_fps = 0,	/* full size current fps : 24fps for PIP, 30fps for Normal or ZSD */
	.autoflicker_en = KAL_FALSE,
	.test_pattern = KAL_FALSE,
	.current_scenario_id = SENSOR_SCENARIO_ID_NORMAL_PREVIEW,	/* current scenario id */
	.ihdr_en = 0,		/* sensor need support LE, SE with HDR feature */
	.i2c_write_id = 0x6c,	/* record current sensor's i2c write id */
};


/* Sensor output window information */
static struct SENSOR_WINSIZE_INFO_STRUCT imgsensor_winsize_info[5] = {
	{2592, 1944, 0, 0, 2592, 1944, 2592, 1944, 
   0000, 0000, 2592, 1944, 0, 0, 2592, 1944},  /* Preview */
	{2592, 1944, 0, 0, 2592, 1944, 2592, 1944, 
   0000, 0000, 2592, 1944, 0, 0, 2592, 1944},  /* capture */
	{2592, 1944, 0, 0, 2592, 1944, 2592, 1944, 
   0000, 0000, 2592, 1944, 0, 0, 2592, 1944},  /* video */
	{2592, 1944, 0, 0, 2592, 1944, 644, 480, 
   0000, 0000, 644, 480, 0, 0, 640, 480},  /* hight speed video */
	{2592, 1944, 0, 0, 2592, 1944, 1296, 972, 
   0000, 0000, 1296, 972, 0, 0, 1280, 960} /* slim video */
};


static void set_dummy(struct subdrv_ctx *ctx)
{
	cam_pr_debug("dummyline = %d, dummypixels = %d\n", ctx->dummy_line, ctx->dummy_pixel);
	write_cmos_sensor_8(ctx,0x380e, (ctx->frame_length >> 8) & 0xFF);
	write_cmos_sensor_8(ctx,0x380f, ctx->frame_length & 0xFF);
	write_cmos_sensor_8(ctx,0x380c, (ctx->line_length >> 8) & 0xFF);
	write_cmos_sensor_8(ctx,0x380d, ctx->line_length & 0xFF);

}	/*	set_dummy  */


static void set_max_framerate(struct subdrv_ctx *ctx, UINT16 framerate, kal_bool min_framelength_en)
{
	kal_uint32 frame_length = ctx->frame_length;
	/* unsigned long flags; */

	cam_pr_debug("framerate = %d, min framelength enable = %d\n", framerate,
		min_framelength_en);

	frame_length = ctx->pclk / framerate * 10 / ctx->line_length;

	ctx->frame_length =
	    (frame_length > ctx->min_frame_length) ? frame_length : ctx->min_frame_length;
	ctx->dummy_line = ctx->frame_length - ctx->min_frame_length;

	cam_pr_debug("line = %d, frame = %d, dummy line:%d, max_framelen:%d\n",
		ctx->line_length, ctx->frame_length,
		ctx->dummy_line, imgsensor_info.max_frame_length);

	/* dummy_line = frame_length - ctx->min_frame_length; */
	/* if (dummy_line < 0) */
	/* ctx->dummy_line = 0; */
	/* else */
	/* ctx->dummy_line = dummy_line; */
	/* ctx->frame_length = frame_length + ctx->dummy_line; */
	if (ctx->frame_length > imgsensor_info.max_frame_length) {
		ctx->frame_length = imgsensor_info.max_frame_length;
		ctx->dummy_line = ctx->frame_length - ctx->min_frame_length;
	}
	if (min_framelength_en)
		ctx->min_frame_length = ctx->frame_length;

	set_dummy(ctx);
}				/*      set_max_framerate  */


static void write_shutter(struct subdrv_ctx *ctx, kal_uint16 shutter)
{
	unsigned long flags;
	kal_uint16 realtime_fps = 0;
	kal_uint16 Reg_shutter = 0;

	spin_lock_irqsave(&imgsensor_drv_lock, flags);
	ctx->shutter = shutter;
	spin_unlock_irqrestore(&imgsensor_drv_lock, flags);

	/* 0x3500, 0x3501, 0x3502 will increase VBLANK to get exposure larger than frame exposure */
	/* AE doesn't update sensor gain at capture mode, thus extra exposure lines must be updated here. */

	/* OV Recommend Solution */
	/* if shutter bigger than (frame_length-4), should extend frame length first */
	spin_lock(&imgsensor_drv_lock);
	if (shutter > ctx->min_frame_length - imgsensor_info.margin)
		ctx->frame_length = shutter + imgsensor_info.margin;
	else
		ctx->frame_length = ctx->min_frame_length;
	if (ctx->frame_length > imgsensor_info.max_frame_length)
		ctx->frame_length = imgsensor_info.max_frame_length;
	/* ctx->frame_length = (ctx->frame_length>>1)<<1; */
	spin_unlock(&imgsensor_drv_lock);
	shutter = (shutter < imgsensor_info.min_shutter) ? imgsensor_info.min_shutter : shutter;
	shutter =
	    (shutter >
	     (imgsensor_info.max_frame_length -
	      imgsensor_info.margin)) ? (imgsensor_info.max_frame_length -
					 imgsensor_info.margin) : shutter;
	/* shutter = (shutter>>1)<<1; */

	if (ctx->autoflicker_en) {
		realtime_fps = ctx->pclk / ctx->line_length * 10 / ctx->frame_length;
		if (realtime_fps >= 297 && realtime_fps <= 305)
			set_max_framerate(ctx,296, 0);
		else if (realtime_fps >= 147 && realtime_fps <= 150)
			set_max_framerate(ctx,146, 0);
		else {
			/* Extend frame length */
			write_cmos_sensor_8(ctx, 0x380e, ctx->frame_length >> 8);
			write_cmos_sensor_8(ctx, 0x380f, ctx->frame_length & 0xFF);
		}
	} else {
		/* Extend frame length */
		write_cmos_sensor_8(ctx, 0x380e, (ctx->frame_length >> 8) & 0xFF);
		write_cmos_sensor_8(ctx, 0x380f, ctx->frame_length & 0xFF);
	}

	/* Update Shutter */
	Reg_shutter = shutter >> 1;	/* expo is twice as before. Ex. [3501,3502]=0040 means 8 Tline exposure. */
	write_cmos_sensor_8(ctx, 0x3502, (Reg_shutter << 4) & 0xF0);
	write_cmos_sensor_8(ctx, 0x3501, (Reg_shutter >> 4) & 0xFF);
	write_cmos_sensor_8(ctx, 0x3500, (Reg_shutter >> 12) & 0x0F);
	cam_pr_debug("Exit! shutter =%d, framelength =%d\n", Reg_shutter, ctx->frame_length);

	/* cam_pr_debug("frame_length = %d ", frame_length); */

}				/*      write_shutter  */



/*************************************************************************
 * FUNCTION
 * set_shutter
 *
 * DESCRIPTION
 * This function set e-shutter of sensor to change exposure time.
 *
 * PARAMETERS
 * iShutter : exposured lines
 *
 * RETURNS
 * None
 *
 * GLOBALS AFFECTED
 *
 *************************************************************************/
static void set_shutter(struct subdrv_ctx *ctx, kal_uint16 shutter)
{
	ctx->shutter = shutter;

	write_shutter(ctx, shutter);
} /* set_shutter */

static kal_uint16 gain2reg(struct subdrv_ctx *ctx, const kal_uint16 gain)
{
	kal_uint16 iReg = 0x0000;
	/* kal_uint16 iGain=gain; */

	iReg = gain * 128 / BASEGAIN;
	if (iReg < 0x80)
		iReg = 0x80;
	if (iReg > 0x7c0)
		iReg = 0x7c0;
	return iReg;
}

/*************************************************************************
 * FUNCTION
 * set_gain
 *
 * DESCRIPTION
 * This function is to set global gain to sensor.
 *
 * PARAMETERS
 * iGain : sensor global gain(base: 0x40)
 *
 * RETURNS
 * the actually gain set to sensor.
 *
 * GLOBALS AFFECTED
 *
 *************************************************************************/
static kal_uint16 set_gain(struct subdrv_ctx *ctx, kal_uint16 gain)
{
	kal_uint16 reg_gain;

	reg_gain = gain2reg(ctx, gain);

	ctx->gain = reg_gain;

	cam_pr_debug("gain = %d , reg_gain = 0x%x\n ", gain, reg_gain);

	write_cmos_sensor_8(ctx, 0x3508, reg_gain >> 8);
	write_cmos_sensor_8(ctx, 0x3509, reg_gain & 0xFF);

	cam_pr_debug("gain = %d, reg_gain = 0x%x, 0x4018 %x\n",
		gain, reg_gain, read_cmos_sensor_8(ctx, 0x4018));

	return gain;
}				/*      set_gain  */

static void ihdr_write_shutter_gain(struct subdrv_ctx *ctx, kal_uint16 le,
		kal_uint16 se, kal_uint16 gain)
{
	cam_pr_debug("le:0x%x, se:0x%x, gain:0x%x\n", le, se, gain);
#if 0
	write_cmos_sensor_8(ctx, 0x3820, 0x81);   /* enable ihdr */

	if (ctx->ihdr_en) {

		spin_lock(&imgsensor_drv_lock);
			if (le > ctx->min_frame_length - imgsensor_info.margin)
				ctx->frame_length = le + imgsensor_info.margin;
			else
				ctx->frame_length = ctx->min_frame_length;
			if (ctx->frame_length > imgsensor_info.max_frame_length)
				ctx->frame_length = imgsensor_info.max_frame_length;
			spin_unlock(&imgsensor_drv_lock);
			if (le < imgsensor_info.min_shutter)
				le = imgsensor_info.min_shutter;
			if (se < imgsensor_info.min_shutter)
				se = imgsensor_info.min_shutter;


				/* Extend frame length first */
				write_cmos_sensor_8(ctx, 0x380e, (ctx->frame_length >> 8) & 0xFF);
				write_cmos_sensor_8(ctx, 0x380f, ctx->frame_length & 0xFF);

		write_cmos_sensor_8(ctx, 0x3502, (le << 4) & 0xFF);
		write_cmos_sensor_8(ctx, 0x3501, (le >> 4) & 0xFF);
		write_cmos_sensor_8(ctx, 0x3500, (le >> 12) & 0x0F);

		write_cmos_sensor_8(ctx, 0x3512, (se << 4) & 0xFF);
		write_cmos_sensor_8(ctx, 0x3511, (se >> 4) & 0xFF);
		write_cmos_sensor_8(ctx, 0x3510, (se >> 12) & 0x0F);

		set_gain(gain);
	}
#endif
}

#if 0
static void set_mirror_flip(struct subdrv_ctx *ctx,kal_uint8 image_mirror)
{
	cam_pr_debug("image_mirror = %d\n", image_mirror);

	/********************************************************
	   *
	   *   0x3820[3]=1  hmirror
	   *   0x3820[5:4]=11 ;373d[1]=1 Vertical flip
	   *
	   ********************************************************/

	switch (image_mirror) {
	case IMAGE_NORMAL:
		write_cmos_sensor_8(ctx, 0x3820, ((read_cmos_sensor_8(ctx, 0x3820) & 0xF7)));	/* mirror off */
		write_cmos_sensor_8(ctx, 0x3820, ((read_cmos_sensor_8(ctx, 0x3820) & 0xcf)));	/* flip off */
		write_cmos_sensor_8(ctx, 0x373d, ((read_cmos_sensor_8(ctx, 0x373d) & 0xFD)));	/* flip off */
		break;
	case IMAGE_H_MIRROR:
		write_cmos_sensor_8(ctx, 0x3820, ((read_cmos_sensor_8(ctx, 0x3820) | 0x08)));	/* mirror on */
		write_cmos_sensor_8(ctx, 0x3820, ((read_cmos_sensor_8(ctx, 0x3820) & 0xcf)));	/* flip off */
		write_cmos_sensor_8(ctx, 0x373d, ((read_cmos_sensor_8(ctx, 0x373d) & 0xFD)));	/* flip off */
		break;
	case IMAGE_V_MIRROR:
		write_cmos_sensor_8(ctx, 0x3820, ((read_cmos_sensor_8(ctx, 0x3820) & 0xF7)));	/* mirror off */
		write_cmos_sensor_8(ctx, 0x3820, ((read_cmos_sensor_8(ctx, 0x3820) | 0x30)));	/* flip on */
		write_cmos_sensor_8(ctx, 0x373d, ((read_cmos_sensor_8(ctx, 0x373d) | 0x02)));	/* flip on */
		break;
	case IMAGE_HV_MIRROR:
		write_cmos_sensor_8(ctx, 0x3820, ((read_cmos_sensor_8(ctx, 0x3820) | 0x08)));	/* mirror on */
		write_cmos_sensor_8(ctx, 0x3820, ((read_cmos_sensor_8(ctx, 0x3820) | 0x30)));	/* flip on */
		write_cmos_sensor_8(ctx, 0x373d, ((read_cmos_sensor_8(ctx, 0x373d) | 0x02)));	/* flip on */
		break;
	default:
		cam_pr_debug("Error image_mirror setting\n");
	}

}
#endif
/*************************************************************************
 * FUNCTION
 * night_mode
 *
 * DESCRIPTION
 * This function night mode of sensor.
 *
 * PARAMETERS
 * bEnable: KAL_TRUE -> enable night mode, otherwise, disable night mode
 *
 * RETURNS
 * None
 *
 * GLOBALS AFFECTED
 *
 *************************************************************************/
static void night_mode(struct subdrv_ctx *ctx, kal_bool enable)
{
/*No Need to implement this function*/
} /* night_mode */

static void sensor_init(struct subdrv_ctx *ctx)
{
	cam_pr_debug("OV5675_Sensor_Init_2lane E\n");
	/* OV5675R1A_AM01d */
/* ;;base_on_1280x720_30FPS_MIPI_2_LANE_900Mbps */
/* ;Xclk 24Mhz */
/* ;Pclk clock frequency: 45Mhz */
/* ;linelength = 750(0x2ee) */
/* ;framelength = 2000(0x7d0) */
/* ;grabwindow_width  = 1296 */
/* ;grabwindow_height = 972 */
/* ;max_framerate: 30fps */
/* ;mipi_datarate per lane: 900Mbps */

	write_cmos_sensor_8(ctx, 0x0100, 0x00);
	write_cmos_sensor_8(ctx, 0x0103, 0x01);
	mDELAY(10);
	write_cmos_sensor_8(ctx, 0x0300, 0x05);
	write_cmos_sensor_8(ctx, 0x0302, 0x96);
	write_cmos_sensor_8(ctx, 0x0303, 0x00);
	write_cmos_sensor_8(ctx, 0x3002, 0x21);
	write_cmos_sensor_8(ctx, 0x3107, 0x23);
	write_cmos_sensor_8(ctx, 0x3501, 0x20);
	write_cmos_sensor_8(ctx, 0x3503, 0x0c);
	write_cmos_sensor_8(ctx, 0x3508, 0x03);
	write_cmos_sensor_8(ctx, 0x3509, 0x00);
	write_cmos_sensor_8(ctx, 0x3600, 0x66);
	write_cmos_sensor_8(ctx, 0x3602, 0x30);
	write_cmos_sensor_8(ctx, 0x3610, 0xa5);
	write_cmos_sensor_8(ctx, 0x3612, 0x93);
	write_cmos_sensor_8(ctx, 0x3620, 0x80);
	write_cmos_sensor_8(ctx, 0x3642, 0x0e);
	write_cmos_sensor_8(ctx, 0x3661, 0x00);
	write_cmos_sensor_8(ctx, 0x3662, 0x10);
/* write_cmos_sensor_8(ctx, 0x3663,0x34); */
	write_cmos_sensor_8(ctx, 0x3664, 0xf3);
	write_cmos_sensor_8(ctx, 0x3665, 0x9e);
	write_cmos_sensor_8(ctx, 0x3667, 0xa5);
	write_cmos_sensor_8(ctx, 0x366e, 0x55);
	write_cmos_sensor_8(ctx, 0x366f, 0x55);
	write_cmos_sensor_8(ctx, 0x3670, 0x11);
	write_cmos_sensor_8(ctx, 0x3671, 0x11);
	write_cmos_sensor_8(ctx, 0x3672, 0x11);
	write_cmos_sensor_8(ctx, 0x3673, 0x11);
	write_cmos_sensor_8(ctx, 0x3714, 0x24);
	write_cmos_sensor_8(ctx, 0x371a, 0x3e);
	write_cmos_sensor_8(ctx, 0x3733, 0x10);
	write_cmos_sensor_8(ctx, 0x3734, 0x00);
	write_cmos_sensor_8(ctx, 0x373d, 0x24);	/* "24"flip off ; "26"flip on */
	write_cmos_sensor_8(ctx, 0x3764, 0x20);
	write_cmos_sensor_8(ctx, 0x3765, 0x20);
	write_cmos_sensor_8(ctx, 0x3766, 0x12);
	write_cmos_sensor_8(ctx, 0x37a1, 0x14);
	write_cmos_sensor_8(ctx, 0x37a8, 0x1c);
	write_cmos_sensor_8(ctx, 0x37ab, 0x0f);
	write_cmos_sensor_8(ctx, 0x37c2, 0x04);
	write_cmos_sensor_8(ctx, 0x37cb, 0x09);
	write_cmos_sensor_8(ctx, 0x37cc, 0x15);
	write_cmos_sensor_8(ctx, 0x37cd, 0x1f);
	write_cmos_sensor_8(ctx, 0x37ce, 0x1f);
	write_cmos_sensor_8(ctx, 0x37d8, 0x02);
	write_cmos_sensor_8(ctx, 0x37d9, 0x08);
	write_cmos_sensor_8(ctx, 0x37dc, 0x04);
	write_cmos_sensor_8(ctx, 0x3800, 0x00);
	write_cmos_sensor_8(ctx, 0x3801, 0x00);
	write_cmos_sensor_8(ctx, 0x3802, 0x00);
	write_cmos_sensor_8(ctx, 0x3803, 0x04);
	write_cmos_sensor_8(ctx, 0x3804, 0x0a);
	write_cmos_sensor_8(ctx, 0x3805, 0x3f);
	write_cmos_sensor_8(ctx, 0x3806, 0x07);
	write_cmos_sensor_8(ctx, 0x3807, 0xb3);
	write_cmos_sensor_8(ctx, 0x3808, 0x0a);	/* x output size H */
	write_cmos_sensor_8(ctx, 0x3809, 0x20);	/* x output size L */
	write_cmos_sensor_8(ctx, 0x380a, 0x07);	/* y outout size H */
	write_cmos_sensor_8(ctx, 0x380b, 0x98);	/* y output size L */
	write_cmos_sensor_8(ctx, 0x380c, 0x02);	/* HTS H */
	write_cmos_sensor_8(ctx, 0x380d, 0xee);	/* HTS L */
	write_cmos_sensor_8(ctx, 0x380e, 0x07);	/* VTS H */
	write_cmos_sensor_8(ctx, 0x380f, 0xd0);	/* VTS L */
	write_cmos_sensor_8(ctx, 0x3811, 0x10);
	write_cmos_sensor_8(ctx, 0x3813, 0x0c);
	write_cmos_sensor_8(ctx, 0x3814, 0x01);
	write_cmos_sensor_8(ctx, 0x3815, 0x01);
	write_cmos_sensor_8(ctx, 0x3816, 0x01);
	write_cmos_sensor_8(ctx, 0x3817, 0x01);
	write_cmos_sensor_8(ctx, 0x381e, 0x02);
	write_cmos_sensor_8(ctx, 0x3820, 0x88);	/* "88" mirror on    "80" mirror off */
	write_cmos_sensor_8(ctx, 0x3821, 0x01);
	write_cmos_sensor_8(ctx, 0x3832, 0x04);
	write_cmos_sensor_8(ctx, 0x3c80, 0x01);
	write_cmos_sensor_8(ctx, 0x3c82, 0x00);
	write_cmos_sensor_8(ctx, 0x3c83, 0xc8);
	write_cmos_sensor_8(ctx, 0x3c8c, 0x0f);
	write_cmos_sensor_8(ctx, 0x3c8d, 0xa0);
	write_cmos_sensor_8(ctx, 0x3c90, 0x07);
	write_cmos_sensor_8(ctx, 0x3c91, 0x00);
	write_cmos_sensor_8(ctx, 0x3c92, 0x00);
	write_cmos_sensor_8(ctx, 0x3c93, 0x00);
	write_cmos_sensor_8(ctx, 0x3c94, 0xd0);
	write_cmos_sensor_8(ctx, 0x3c95, 0x50);
	write_cmos_sensor_8(ctx, 0x3c96, 0x35);
	write_cmos_sensor_8(ctx, 0x3c97, 0x00);
	write_cmos_sensor_8(ctx, 0x4001, 0xe0);
	write_cmos_sensor_8(ctx, 0x4008, 0x02);
	write_cmos_sensor_8(ctx, 0x4009, 0x0d);
	write_cmos_sensor_8(ctx, 0x400f, 0x80);
	write_cmos_sensor_8(ctx, 0x4013, 0x02);
	write_cmos_sensor_8(ctx, 0x4040, 0x00);
	write_cmos_sensor_8(ctx, 0x4041, 0x07);
	write_cmos_sensor_8(ctx, 0x404c, 0x50);
	write_cmos_sensor_8(ctx, 0x404e, 0x20);
	write_cmos_sensor_8(ctx, 0x4500, 0x06);
	write_cmos_sensor_8(ctx, 0x4503, 0x00);
	write_cmos_sensor_8(ctx, 0x450a, 0x04);
	write_cmos_sensor_8(ctx, 0x4800, 0x20);	/* mipi连续非连续  20非连续   00连续 */
	write_cmos_sensor_8(ctx, 0x4809, 0x04);
	write_cmos_sensor_8(ctx, 0x480c, 0x12);
	write_cmos_sensor_8(ctx, 0x4819, 0x70);
	write_cmos_sensor_8(ctx, 0x4825, 0x32);
	write_cmos_sensor_8(ctx, 0x4826, 0x32);
	write_cmos_sensor_8(ctx, 0x482a, 0x06);
	write_cmos_sensor_8(ctx, 0x4833, 0x08);
	write_cmos_sensor_8(ctx, 0x4837, 0x0d);
	write_cmos_sensor_8(ctx, 0x5000, 0x77);
	write_cmos_sensor_8(ctx, 0x5b00, 0x01);
	write_cmos_sensor_8(ctx, 0x5b01, 0x10);
	write_cmos_sensor_8(ctx, 0x5b02, 0x01);
	write_cmos_sensor_8(ctx, 0x5b03, 0xdb);
	write_cmos_sensor_8(ctx, 0x5b05, 0x6c);
	write_cmos_sensor_8(ctx, 0x5e10, 0xfc);
	write_cmos_sensor_8(ctx, 0x3500, 0x00);
	write_cmos_sensor_8(ctx, 0x3501, 0x3E);	/* max expo= ([380e,380f]-4)/2. */
	write_cmos_sensor_8(ctx, 0x3502, 0x60);
	write_cmos_sensor_8(ctx, 0x3503, 0x08);
	write_cmos_sensor_8(ctx, 0x3508, 0x04);
	write_cmos_sensor_8(ctx, 0x3509, 0x00);
	write_cmos_sensor_8(ctx, 0x3832, 0x48);
	write_cmos_sensor_8(ctx, 0x3c90, 0x00);
	write_cmos_sensor_8(ctx, 0x5780, 0x3e);
	write_cmos_sensor_8(ctx, 0x5781, 0x0f);
	write_cmos_sensor_8(ctx, 0x5782, 0x44);
	write_cmos_sensor_8(ctx, 0x5783, 0x02);
	write_cmos_sensor_8(ctx, 0x5784, 0x01);
	write_cmos_sensor_8(ctx, 0x5785, 0x01);
	write_cmos_sensor_8(ctx, 0x5786, 0x00);
	write_cmos_sensor_8(ctx, 0x5787, 0x04);
	write_cmos_sensor_8(ctx, 0x5788, 0x02);
	write_cmos_sensor_8(ctx, 0x5789, 0x0f);
	write_cmos_sensor_8(ctx, 0x578a, 0xfd);
	write_cmos_sensor_8(ctx, 0x578b, 0xf5);
	write_cmos_sensor_8(ctx, 0x578c, 0xf5);
	write_cmos_sensor_8(ctx, 0x578d, 0x03);
	write_cmos_sensor_8(ctx, 0x578e, 0x08);
	write_cmos_sensor_8(ctx, 0x578f, 0x0c);
	write_cmos_sensor_8(ctx, 0x5790, 0x08);
	write_cmos_sensor_8(ctx, 0x5791, 0x06);
	write_cmos_sensor_8(ctx, 0x5792, 0x00);
	write_cmos_sensor_8(ctx, 0x5793, 0x52);
	write_cmos_sensor_8(ctx, 0x5794, 0xa3);
	write_cmos_sensor_8(ctx, 0x4003, 0x40);
	write_cmos_sensor_8(ctx, 0x3107, 0x01);
	write_cmos_sensor_8(ctx, 0x3c80, 0x08);
	write_cmos_sensor_8(ctx, 0x3c83, 0xb1);
	write_cmos_sensor_8(ctx, 0x3c8c, 0x10);
	write_cmos_sensor_8(ctx, 0x3c8d, 0x00);
	write_cmos_sensor_8(ctx, 0x3c90, 0x00);
	write_cmos_sensor_8(ctx, 0x3c94, 0x00);
	write_cmos_sensor_8(ctx, 0x3c95, 0x00);
	write_cmos_sensor_8(ctx, 0x3c96, 0x00);
	write_cmos_sensor_8(ctx, 0x3d8c, 0x71);
	write_cmos_sensor_8(ctx, 0x3d8d, 0xE7);
/* write_cmos_sensor_8(ctx, 0x0100,0x01); */

	mDELAY(10);


	cam_pr_debug("OV5675_Sensor_Init_2lane down\n");

}				/*      sensor_init  */


static void preview_setting(struct subdrv_ctx *ctx)
{
	capture_setting(ctx, 300);
#if 0
	cam_pr_debug(" OV5675PreviewSetting_2lane enter\n");

/* @@1296X972_30fps */
/* ;;1296X972_HBIN_VBIN_30FPS_MIPI_2_LANE */
/* 102 3601 1770 */
/* ;Xclk 24Mhz */
/* ;Pclk clock frequency: 45Mhz */
/* ;linelength = 672(0x2a0) */
/* ;framelength = 2232(0x8b8) */
/* ;grabwindow_width  = 1296 */
/* ;grabwindow_height = 972 */
/* ;max_framerate: 30fps */
/* ;mipi_datarate per lane: 840Mbps */

	write_cmos_sensor_8(ctx, 0x0100, 0x00);	/*  */
	write_cmos_sensor_8(ctx, 0x3501, 0x45);
	write_cmos_sensor_8(ctx, 0x366e, 0x0c);
	write_cmos_sensor_8(ctx, 0x3800, 0x00);
	write_cmos_sensor_8(ctx, 0x3801, 0x00);
	write_cmos_sensor_8(ctx, 0x3802, 0x00);
	write_cmos_sensor_8(ctx, 0x3803, 0x00);
	write_cmos_sensor_8(ctx, 0x3804, 0x0a);
	write_cmos_sensor_8(ctx, 0x3805, 0x3f);
	write_cmos_sensor_8(ctx, 0x3806, 0x07);
	write_cmos_sensor_8(ctx, 0x3807, 0xaf);
	write_cmos_sensor_8(ctx, 0x3808, 0x05);
	write_cmos_sensor_8(ctx, 0x3809, 0x10);
	write_cmos_sensor_8(ctx, 0x380a, 0x03);
	write_cmos_sensor_8(ctx, 0x380b, 0xcc);
	write_cmos_sensor_8(ctx, 0x380c, 0x02);
	write_cmos_sensor_8(ctx, 0x380d, 0xa0);
	write_cmos_sensor_8(ctx, 0x380e, 0x08);
	write_cmos_sensor_8(ctx, 0x380f, 0xb8);
	write_cmos_sensor_8(ctx, 0x3811, 0x06);
	write_cmos_sensor_8(ctx, 0x3813, 0x06);
	write_cmos_sensor_8(ctx, 0x3814, 0x03);
	write_cmos_sensor_8(ctx, 0x3816, 0x03);
	write_cmos_sensor_8(ctx, 0x3817, 0x01);
	write_cmos_sensor_8(ctx, 0x3820, 0x8b);
	write_cmos_sensor_8(ctx, 0x3821, 0x01);
	write_cmos_sensor_8(ctx, 0x4501, 0x00);
	write_cmos_sensor_8(ctx, 0x4008, 0x02);
	write_cmos_sensor_8(ctx, 0x4009, 0x09);
	write_cmos_sensor_8(ctx, 0x0100, 0x01);	/*  */
#endif

} /* preview_setting  */

static void capture_setting(struct subdrv_ctx *ctx, kal_uint16 currefps)
{
#if 1
	cam_pr_debug("OV5675CaptureSetting_2lane enter! currefps:%d\n", currefps);
	if (currefps == 150) {	/* 15fps for PIP */

		write_cmos_sensor_8(ctx, 0x0100, 0x00);
		write_cmos_sensor_8(ctx, 0x3662, 0x10);
		write_cmos_sensor_8(ctx, 0x3714, 0x24);
		write_cmos_sensor_8(ctx, 0x371a, 0x3e);
		write_cmos_sensor_8(ctx, 0x37c2, 0x04);
		write_cmos_sensor_8(ctx, 0x37d9, 0x08);
		write_cmos_sensor_8(ctx, 0x3800, 0x00);
		write_cmos_sensor_8(ctx, 0x3801, 0x00);
		write_cmos_sensor_8(ctx, 0x3802, 0x00);
		write_cmos_sensor_8(ctx, 0x3803, 0x04);
		write_cmos_sensor_8(ctx, 0x3804, 0x0a);
		write_cmos_sensor_8(ctx, 0x3805, 0x3f);
		write_cmos_sensor_8(ctx, 0x3806, 0x07);
		write_cmos_sensor_8(ctx, 0x3807, 0xb3);
		write_cmos_sensor_8(ctx, 0x3808, 0x0a);
		write_cmos_sensor_8(ctx, 0x3809, 0x20);
		write_cmos_sensor_8(ctx, 0x380a, 0x07);
		write_cmos_sensor_8(ctx, 0x380b, 0x98);
		write_cmos_sensor_8(ctx, 0x380c, 0x02);
		write_cmos_sensor_8(ctx, 0x380d, 0xee);
		write_cmos_sensor_8(ctx, 0x380e, 0x0f);
		write_cmos_sensor_8(ctx, 0x380f, 0xa0);
		write_cmos_sensor_8(ctx, 0x3811, 0x10);
		write_cmos_sensor_8(ctx, 0x3813, 0x0c);
		write_cmos_sensor_8(ctx, 0x3814, 0x01);
		write_cmos_sensor_8(ctx, 0x3815, 0x01);
		write_cmos_sensor_8(ctx, 0x3816, 0x01);
		write_cmos_sensor_8(ctx, 0x3820, 0x88);
		write_cmos_sensor_8(ctx, 0x3821, 0x01);
		write_cmos_sensor_8(ctx, 0x4008, 0x02);
		write_cmos_sensor_8(ctx, 0x4009, 0x0d);
		write_cmos_sensor_8(ctx, 0x4041, 0x07);
		write_cmos_sensor_8(ctx, 0x0100, 0x01);

	} else {		/* for 30fps need ti update */
		write_cmos_sensor_8(ctx, 0x0100, 0x00);
		write_cmos_sensor_8(ctx, 0x3662, 0x10);
		write_cmos_sensor_8(ctx, 0x3714, 0x24);
		write_cmos_sensor_8(ctx, 0x371a, 0x3e);
		write_cmos_sensor_8(ctx, 0x37c2, 0x04);
		write_cmos_sensor_8(ctx, 0x37d9, 0x08);
		write_cmos_sensor_8(ctx, 0x3800, 0x00);
		write_cmos_sensor_8(ctx, 0x3801, 0x00);
		write_cmos_sensor_8(ctx, 0x3802, 0x00);
		write_cmos_sensor_8(ctx, 0x3803, 0x04);
		write_cmos_sensor_8(ctx, 0x3804, 0x0a);
		write_cmos_sensor_8(ctx, 0x3805, 0x3f);
		write_cmos_sensor_8(ctx, 0x3806, 0x07);
		write_cmos_sensor_8(ctx, 0x3807, 0xb3);
		write_cmos_sensor_8(ctx, 0x3808, 0x0a);
		write_cmos_sensor_8(ctx, 0x3809, 0x20);
		write_cmos_sensor_8(ctx, 0x380a, 0x07);
		write_cmos_sensor_8(ctx, 0x380b, 0x98);
		write_cmos_sensor_8(ctx, 0x380c, 0x02);
		write_cmos_sensor_8(ctx, 0x380d, 0xee);
		write_cmos_sensor_8(ctx, 0x380e, 0x07);
		write_cmos_sensor_8(ctx, 0x380f, 0xd0);
		write_cmos_sensor_8(ctx, 0x3811, 0x10);
		write_cmos_sensor_8(ctx, 0x3813, 0x0c);
		write_cmos_sensor_8(ctx, 0x3814, 0x01);
		write_cmos_sensor_8(ctx, 0x3815, 0x01);
		write_cmos_sensor_8(ctx, 0x3816, 0x01);
		write_cmos_sensor_8(ctx, 0x3820, 0x88);
		write_cmos_sensor_8(ctx, 0x3821, 0x01);
		write_cmos_sensor_8(ctx, 0x4008, 0x02);
		write_cmos_sensor_8(ctx, 0x4009, 0x0d);
		write_cmos_sensor_8(ctx, 0x4041, 0x07);
		write_cmos_sensor_8(ctx, 0x0100, 0x01);

	}

#endif
	mDELAY(10);
}

static void normal_video_setting(struct subdrv_ctx *ctx, kal_uint16 currefps)
{
#if 1
	cam_pr_debug("normal_video_setting Enter! currefps:%d\n", currefps);
	/* preview_setting(); */
	capture_setting(ctx, currefps);
#endif
}

static void hs_video_setting(struct subdrv_ctx *ctx)
{
#if 1
	cam_pr_debug("hs_video_setting enter!\n");

/* VGA 120fps */
	write_cmos_sensor_8(ctx, 0x0100, 0x00);
	write_cmos_sensor_8(ctx, 0x3662, 0x08);
	write_cmos_sensor_8(ctx, 0x3714, 0x24);
	write_cmos_sensor_8(ctx, 0x371a, 0x3f);
	write_cmos_sensor_8(ctx, 0x37c2, 0x24);
	write_cmos_sensor_8(ctx, 0x37d9, 0x04);
	write_cmos_sensor_8(ctx, 0x3800, 0x00);
	write_cmos_sensor_8(ctx, 0x3801, 0x00);
	write_cmos_sensor_8(ctx, 0x3802, 0x00);
	write_cmos_sensor_8(ctx, 0x3803, 0x10);
	write_cmos_sensor_8(ctx, 0x3804, 0x0a);
	write_cmos_sensor_8(ctx, 0x3805, 0x3f);
	write_cmos_sensor_8(ctx, 0x3806, 0x07);
	write_cmos_sensor_8(ctx, 0x3807, 0xaf);
	write_cmos_sensor_8(ctx, 0x3808, 0x02);
	write_cmos_sensor_8(ctx, 0x3809, 0x80);
	write_cmos_sensor_8(ctx, 0x380a, 0x01);
	write_cmos_sensor_8(ctx, 0x380b, 0xe0);
	write_cmos_sensor_8(ctx, 0x380c, 0x02);
	write_cmos_sensor_8(ctx, 0x380d, 0xee);
	write_cmos_sensor_8(ctx, 0x380e, 0x01);
	write_cmos_sensor_8(ctx, 0x380f, 0xf4);
	write_cmos_sensor_8(ctx, 0x3811, 0x08);
	write_cmos_sensor_8(ctx, 0x3813, 0x02);
	write_cmos_sensor_8(ctx, 0x3814, 0x07);
	write_cmos_sensor_8(ctx, 0x3815, 0x01);
	write_cmos_sensor_8(ctx, 0x3816, 0x07);
	write_cmos_sensor_8(ctx, 0x3820, 0x8d);
	write_cmos_sensor_8(ctx, 0x3821, 0x00);
	write_cmos_sensor_8(ctx, 0x4008, 0x00);
	write_cmos_sensor_8(ctx, 0x4009, 0x03);
	write_cmos_sensor_8(ctx, 0x4041, 0x03);
	write_cmos_sensor_8(ctx, 0x0100, 0x01);

#endif

}


static void slim_video_setting(struct subdrv_ctx *ctx)
{
#if 1
	cam_pr_debug("slim_video_setting enter!\n");
	preview_setting(ctx);
#endif
}

/*************************************************************************
 * FUNCTION
 * get_imgsensor_id
 *
 * DESCRIPTION
 * This function get the sensor ID
 *
 * PARAMETERS
 * *sensorID : return the sensor ID
 *
 * RETURNS
 * None
 *
 * GLOBALS AFFECTED
 *
 *************************************************************************/
static int get_imgsensor_id(struct subdrv_ctx *ctx, UINT32 *sensor_id)
{
	kal_uint8 i = 0;
	kal_uint8 retry = 2;
	//sensor have two i2c address 0x6c 0x6d & 0x21 0x20,
	//we should detect the module used i2c address
	while (imgsensor_info.i2c_addr_table[i] != 0xff) {
		ctx->i2c_write_id = imgsensor_info.i2c_addr_table[i];
		do {
			*sensor_id = ((read_cmos_sensor_8(ctx,0x300B) << 8) | 
		   	    read_cmos_sensor_8(ctx,0x300C));
			if (*sensor_id == imgsensor_info.sensor_id) {
				cam_pr_debug(" i2c write id: 0x%x, sensor id: 0x%x\n",
					ctx->i2c_write_id, *sensor_id);
				return ERROR_NONE;
			}
			cam_pr_debug(" Read sensor id fail, write id:0x%x id: 0x%x\n",
				ctx->i2c_write_id, *sensor_id);
			retry--;
		} while (retry > 0);
		i++;
		retry = 2;
	}
	if (*sensor_id != imgsensor_info.sensor_id) {
		// if Sensor ID is not correct,
		// Must set *sensor_id to 0xFFFFFFFF
		*sensor_id = 0xFFFFFFFF;
		return ERROR_SENSOR_CONNECT_FAIL;
	}
	return ERROR_NONE;
}


/*************************************************************************
 * FUNCTION
 * open
 *
 * DESCRIPTION
 * This function initialize the registers of CMOS sensor
 *
 * PARAMETERS
 * None
 *
 * RETURNS
 * None
 *
 * GLOBALS AFFECTED
 *
 *************************************************************************/
static int open(struct subdrv_ctx *ctx)
{
	/* const kal_uint8 i2c_addr[] = {IMGSENSOR_WRITE_ID_1, IMGSENSOR_WRITE_ID_2}; */
	kal_uint8 i = 0;
	kal_uint8 retry = 2;
	kal_uint16 sensor_id = 0;

	cam_pr_debug
	    ("preview 1280*960@30fps,864Mbps/lane; video 1280*960@30fps,864Mbps/lane; capture 5M@30fps,864Mbps/lane\n");

	/* sensor have two i2c address 0x6c 0x6d & 0x21 0x20, we should detect the module used i2c address */
	while (imgsensor_info.i2c_addr_table[i] != 0xff) {
		ctx->i2c_write_id = imgsensor_info.i2c_addr_table[i];
		do {
			sensor_id = ((read_cmos_sensor_8(ctx, 0x300B) << 8) | 
			read_cmos_sensor_8(ctx, 0x300C));
			if (sensor_id == imgsensor_info.sensor_id) {
				cam_pr_debug("---- i2c write id: 0x%x, sensor id: 0x%x\n",
					ctx->i2c_write_id, sensor_id);
				break;
			}
			cam_pr_debug("---- Read sensor id fail, write id:0x%x id: 0x%x\n",
				ctx->i2c_write_id, sensor_id);
			retry--;
		} while (retry > 0);
		i++;
		if (sensor_id == imgsensor_info.sensor_id)
			break;
		retry = 2;
	}
	if (imgsensor_info.sensor_id != sensor_id) {
		cam_pr_debug("Read sensor id fail, return not connect\n");
		return ERROR_SENSOR_CONNECT_FAIL;
	}

	/* initail sequence write in  */
	sensor_init(ctx);


	ctx->autoflicker_en = KAL_FALSE;
	ctx->sensor_mode = IMGSENSOR_MODE_INIT;
	ctx->shutter = 0x2000;
	ctx->gain = 0x0200;
	ctx->pclk = imgsensor_info.pre.pclk;
	ctx->frame_length = imgsensor_info.pre.framelength;
	ctx->line_length = imgsensor_info.pre.linelength;
	ctx->min_frame_length = imgsensor_info.pre.framelength;
	ctx->dummy_pixel = 0;
	ctx->dummy_line = 0;
	ctx->ihdr_mode = 0;
	ctx->test_pattern = KAL_FALSE;
	ctx->current_fps = imgsensor_info.pre.max_framerate;


	return ERROR_NONE;
} /* open  */



/*************************************************************************
 * FUNCTION
 * close
 *
 * DESCRIPTION
 *
 *
 * PARAMETERS
 * None
 *
 * RETURNS
 * None
 *
 * GLOBALS AFFECTED
 *
 *************************************************************************/
static int close(struct subdrv_ctx *ctx)
{
	cam_pr_debug("E\n");

	/*No Need to implement this function*/

	return ERROR_NONE;
} /* close  */


/*************************************************************************
 * FUNCTION
 * preview
 *
 * DESCRIPTION
 * This function start the sensor preview.
 *
 * PARAMETERS
 * *image_window : address pointer of pixel numbers in one period of HSYNC
 *  *sensor_config_data : address pointer of line numbers in one period of VSYNC
 *
 * RETURNS
 * None
 *
 * GLOBALS AFFECTED
 *
 *************************************************************************/
static kal_uint32 preview(struct subdrv_ctx *ctx, MSDK_SENSOR_EXPOSURE_WINDOW_STRUCT *image_window,
		MSDK_SENSOR_CONFIG_STRUCT *sensor_config_data)
{
	cam_pr_debug("E\n");

	ctx->sensor_mode = IMGSENSOR_MODE_PREVIEW;
	ctx->pclk = imgsensor_info.pre.pclk;
	//ctx->video_mode = KAL_FALSE;
	ctx->line_length = imgsensor_info.pre.linelength;
	ctx->frame_length = imgsensor_info.pre.framelength;
	ctx->min_frame_length = imgsensor_info.pre.framelength;
	ctx->autoflicker_en = KAL_FALSE;

	preview_setting(ctx);
	//hs_video_setting(ctx);
	return ERROR_NONE;
} /* preview */

/*************************************************************************
 * FUNCTION
 * capture
 *
 * DESCRIPTION
 * This function setup the CMOS sensor in capture MY_OUTPUT mode
 *
 * PARAMETERS
 *
 * RETURNS
 * None
 *
 * GLOBALS AFFECTED
 *
 *************************************************************************/
static kal_uint32 capture(struct subdrv_ctx *ctx, MSDK_SENSOR_EXPOSURE_WINDOW_STRUCT *image_window,
		MSDK_SENSOR_CONFIG_STRUCT *sensor_config_data)
{
	cam_pr_debug("E\n");
	ctx->sensor_mode = IMGSENSOR_MODE_CAPTURE;
	if (ctx->current_fps == imgsensor_info.cap1.max_framerate) {
		ctx->pclk = imgsensor_info.cap1.pclk;
		ctx->line_length = imgsensor_info.cap1.linelength;
		ctx->frame_length = imgsensor_info.cap1.framelength;
		ctx->min_frame_length = imgsensor_info.cap1.framelength;
		ctx->autoflicker_en = KAL_FALSE;
	} else {
		if (ctx->current_fps != imgsensor_info.cap.max_framerate)
			cam_pr_debug
			    ("Warning: current_fps %d fps is not support, so use cap's setting: %d fps!\n",
			     ctx->current_fps, imgsensor_info.cap.max_framerate / 10);
		ctx->pclk = imgsensor_info.cap.pclk;
		ctx->line_length = imgsensor_info.cap.linelength;
		ctx->frame_length = imgsensor_info.cap.framelength;
		ctx->min_frame_length = imgsensor_info.cap.framelength;
		ctx->autoflicker_en = KAL_FALSE;
	}



	capture_setting(ctx, ctx->current_fps);


	return ERROR_NONE;
}	/* capture(ctx) */

static kal_uint32 normal_video(struct subdrv_ctx *ctx,
		MSDK_SENSOR_EXPOSURE_WINDOW_STRUCT *image_window,
		MSDK_SENSOR_CONFIG_STRUCT *sensor_config_data)
{
	cam_pr_debug("E\n");

	ctx->sensor_mode = IMGSENSOR_MODE_VIDEO;
	ctx->pclk = imgsensor_info.normal_video.pclk;
	ctx->line_length = imgsensor_info.normal_video.linelength;
	ctx->frame_length = imgsensor_info.normal_video.framelength;
	ctx->min_frame_length = imgsensor_info.normal_video.framelength;
	/* ctx->current_fps = 300; */
	ctx->autoflicker_en = KAL_FALSE;
	normal_video_setting(ctx, ctx->current_fps);


	return ERROR_NONE;
} /* normal_video   */

static kal_uint32 hs_video(struct subdrv_ctx *ctx, MSDK_SENSOR_EXPOSURE_WINDOW_STRUCT *image_window,
		MSDK_SENSOR_CONFIG_STRUCT *sensor_config_data)
{
	cam_pr_debug("E\n");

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

	return ERROR_NONE;
} /* hs_video   */

static kal_uint32 slim_video(struct subdrv_ctx *ctx,
			MSDK_SENSOR_EXPOSURE_WINDOW_STRUCT *image_window,
			MSDK_SENSOR_CONFIG_STRUCT *sensor_config_data)
{
	cam_pr_debug("E\n");

	ctx->sensor_mode = IMGSENSOR_MODE_SLIM_VIDEO;
	ctx->pclk = imgsensor_info.slim_video.pclk;
	ctx->line_length = imgsensor_info.slim_video.linelength;
	ctx->frame_length = imgsensor_info.slim_video.framelength;
	ctx->min_frame_length = imgsensor_info.slim_video.framelength;
	ctx->dummy_line = 0;
	ctx->dummy_pixel = 0;
	ctx->autoflicker_en = KAL_FALSE;
	slim_video_setting(ctx);

	return ERROR_NONE;
} /* slim_video  */



static int get_resolution(struct subdrv_ctx *ctx,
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
} /* get_resolution */

static int get_info(struct subdrv_ctx *ctx, enum MSDK_SCENARIO_ID_ENUM scenario_id,
	MSDK_SENSOR_INFO_STRUCT *sensor_info,
	MSDK_SENSOR_CONFIG_STRUCT *sensor_config_data)
{
	cam_pr_debug("scenario_id = %d\n", scenario_id);

	sensor_info->SensorClockPolarity = SENSOR_CLOCK_POLARITY_LOW;
	 /* not use */
	sensor_info->SensorClockFallingPolarity = SENSOR_CLOCK_POLARITY_LOW;
	sensor_info->SensorHsyncPolarity =
		SENSOR_CLOCK_POLARITY_LOW;// inverse with datasheet
	sensor_info->SensorVsyncPolarity = SENSOR_CLOCK_POLARITY_LOW;
	sensor_info->SensorInterruptDelayLines = 4; /* not use */
	sensor_info->SensorResetActiveHigh = FALSE; /* not use */
	sensor_info->SensorResetDelayCount = 5; /* not use */

	sensor_info->SensroInterfaceType = imgsensor_info.sensor_interface_type;
	sensor_info->MIPIsensorType = imgsensor_info.mipi_sensor_type;
	//sensor_info->SettleDelayMode = imgsensor_info.mipi_settle_delay_mode;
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
	sensor_info->DelayFrame[SENSOR_SCENARIO_ID_SLIM_VIDEO] =
		imgsensor_info.slim_video_delay_frame;

	sensor_info->SensorMasterClockSwitch = 0; /* not use */
	sensor_info->SensorDrivingCurrent = imgsensor_info.isp_driving_current;

	/* The frame of setting shutter default 0 for TG int */
	sensor_info->AEShutDelayFrame =
		imgsensor_info.ae_shut_delay_frame;
	/* The frame of setting sensor gain */
	sensor_info->AESensorGainDelayFrame =
		imgsensor_info.ae_sensor_gain_delay_frame;
	sensor_info->AEISPGainDelayFrame =
		imgsensor_info.ae_ispGain_delay_frame;
	sensor_info->IHDR_Support = imgsensor_info.ihdr_support;
	sensor_info->IHDR_LE_FirstLine = imgsensor_info.ihdr_le_firstline;
	sensor_info->SensorModeNum = imgsensor_info.sensor_mode_num;

	sensor_info->SensorMIPILaneNumber = imgsensor_info.mipi_lane_num;
	sensor_info->SensorClockFreq = imgsensor_info.mclk;
	sensor_info->SensorClockDividCount = 3; /* not use */
	sensor_info->SensorClockRisingCount = 0;
	sensor_info->SensorClockFallingCount = 2; /* not use */
	sensor_info->SensorPixelClockCount = 3; /* not use */
	sensor_info->SensorDataLatchCount = 2; /* not use */

	sensor_info->SensorWidthSampling = 0;  // 0 is default 1x
	sensor_info->SensorHightSampling = 0; // 0 is default 1x
	sensor_info->SensorPacketECCOrder = 1;

	return ERROR_NONE;
}	/*	get_info  */

static int control(struct subdrv_ctx *ctx, enum MSDK_SCENARIO_ID_ENUM scenario_id,
	MSDK_SENSOR_EXPOSURE_WINDOW_STRUCT *image_window,
	MSDK_SENSOR_CONFIG_STRUCT *sensor_config_data)
{
	cam_pr_debug("scenario_id = %d\n", scenario_id);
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
	case SENSOR_SCENARIO_ID_SLIM_VIDEO:
		slim_video(ctx, image_window, sensor_config_data);
		break;
	default:
		cam_pr_debug("Error ScenarioId setting");
		preview(ctx, image_window, sensor_config_data);
		return ERROR_INVALID_SCENARIO_ID;
	}
	return ERROR_NONE;
} /* control(ctx) */



static kal_uint32 set_video_mode(struct subdrv_ctx *ctx,UINT16 framerate)
{
	cam_pr_debug("framerate = %d\n ", framerate);
	/* SetVideoMode Function should fix framerate */
	if (framerate == 0)
		/* Dynamic frame rate */
		return ERROR_NONE;

	if ((framerate == 300) && (ctx->autoflicker_en == KAL_TRUE))
		ctx->current_fps = 296;
	else if ((framerate == 150) && (ctx->autoflicker_en == KAL_TRUE))
		ctx->current_fps = 146;
	else
		ctx->current_fps = framerate;
	set_max_framerate(ctx, ctx->current_fps, 1);

	return ERROR_NONE;
}

static kal_uint32 set_auto_flicker_mode(struct subdrv_ctx *ctx, kal_bool enable, UINT16 framerate)
{
	cam_pr_debug("enable = %d, framerate = %d\n", enable, framerate);
	if (enable) //enable auto flicker
		ctx->autoflicker_en = KAL_TRUE;
	else //Cancel Auto flick
		ctx->autoflicker_en = KAL_FALSE;
	return ERROR_NONE;
}

static kal_uint32 set_max_framerate_by_scenario(struct subdrv_ctx *ctx,
		enum MSDK_SCENARIO_ID_ENUM scenario_id, MUINT32 framerate)
{
	kal_uint32 frame_length;

	cam_pr_debug("scenario_id = %d, framerate = %d\n",
		scenario_id, framerate);

	switch (scenario_id) {
	case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		frame_length = imgsensor_info.pre.pclk / 
		framerate * 10 / imgsensor_info.pre.linelength;

		ctx->dummy_line = (frame_length >
		     imgsensor_info.pre.framelength) ? 
			 (frame_length - imgsensor_info.pre.framelength) : 0;
		ctx->frame_length = 
		     imgsensor_info.pre.framelength + ctx->dummy_line;
		ctx->min_frame_length = ctx->frame_length;
		//set_dummy(ctx);
		break;
	case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
		if (framerate == 0)
			return ERROR_NONE;
		frame_length =
		    imgsensor_info.normal_video.pclk / 
			framerate * 10 / imgsensor_info.normal_video.linelength;

		ctx->dummy_line =
		    (frame_length > imgsensor_info.normal_video.framelength) 
			? (frame_length -
			imgsensor_info.normal_video.framelength) : 0;
		ctx->frame_length =
		    imgsensor_info.normal_video.framelength + 
			ctx->dummy_line;
		ctx->min_frame_length = ctx->frame_length;
		//set_dummy(ctx);
		break;
	case SENSOR_SCENARIO_ID_NORMAL_CAPTURE:
		if (ctx->current_fps == 
		         imgsensor_info.cap1.max_framerate) {
			frame_length =
			    imgsensor_info.cap1.pclk / 
				framerate * 10 / imgsensor_info.cap1.linelength;
			ctx->dummy_line =
			    (frame_length >
			     imgsensor_info.cap1.framelength) ? (frame_length -
								 imgsensor_info.cap1.
								 framelength) : 0;
			ctx->frame_length =
			    imgsensor_info.cap1.framelength + ctx->dummy_line;
			ctx->min_frame_length = ctx->frame_length;

		} else {
			if (ctx->current_fps != 
			    imgsensor_info.cap.max_framerate)
				cam_pr_debug("Warning: current_fps %d fps is not support, so use cap's setting: %d fps!\n",
				     framerate, 
					 imgsensor_info.cap.max_framerate / 10);
			frame_length =
			    imgsensor_info.cap.pclk / framerate * 10 /
			    imgsensor_info.cap.linelength;

			ctx->dummy_line =
			    (frame_length >
			     imgsensor_info.cap.framelength) 
				 ? (frame_length -
								imgsensor_info.cap.framelength) : 0;
			ctx->frame_length =
			    imgsensor_info.cap.framelength + ctx->dummy_line;
			ctx->min_frame_length = ctx->frame_length;

		}
		/* set_dummy(); */
		break;
	case SENSOR_SCENARIO_ID_HIGHSPEED_VIDEO:
		frame_length =
		    imgsensor_info.hs_video.pclk / framerate * 10 /
		    imgsensor_info.hs_video.linelength;

		ctx->dummy_line =
		    (frame_length > imgsensor_info.hs_video.framelength) 
			? (frame_length - imgsensor_info.hs_video.framelength) : 0;
		ctx->frame_length = imgsensor_info.hs_video.framelength + ctx->dummy_line;
		ctx->min_frame_length = ctx->frame_length;

		/* set_dummy(); */
		break;
	case SENSOR_SCENARIO_ID_SLIM_VIDEO:
		frame_length =
		    imgsensor_info.slim_video.pclk / framerate * 10 /
		    imgsensor_info.slim_video.linelength;

		ctx->dummy_line =
		    (frame_length >
		     imgsensor_info.slim_video.framelength) ? (frame_length -
							       imgsensor_info.slim_video.
							       framelength) : 0;
		ctx->frame_length =
		    imgsensor_info.slim_video.framelength + ctx->dummy_line;
		ctx->min_frame_length = ctx->frame_length;

		/* set_dummy(); */
		break;
	default:		/* coding with  preview scenario by default */
		frame_length =
		    imgsensor_info.pre.pclk / framerate * 10 / imgsensor_info.pre.linelength;

		ctx->dummy_line =
		    (frame_length >
		     imgsensor_info.pre.framelength) ? (frame_length -
							imgsensor_info.pre.framelength) : 0;
		ctx->frame_length = imgsensor_info.pre.framelength + ctx->dummy_line;
		ctx->min_frame_length = ctx->frame_length;
		//set_dummy(ctx);
		cam_pr_debug("error scenario_id = %d, we use preview scenario\n",
			scenario_id);
		break;
	}
	return ERROR_NONE;
}


static kal_uint32 get_default_framerate_by_scenario(struct subdrv_ctx *ctx,
		enum MSDK_SCENARIO_ID_ENUM scenario_id, MUINT32 *framerate)
{
	cam_pr_debug("scenario_id = %d\n", scenario_id);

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
	case SENSOR_SCENARIO_ID_SLIM_VIDEO:
		*framerate = imgsensor_info.slim_video.max_framerate;
		break;
	default:
		break;
	}

	return ERROR_NONE;
}

static kal_uint32 set_test_pattern_mode(struct subdrv_ctx *ctx, kal_bool enable)
{
	cam_pr_debug("enable: %d\n", enable);

	if (enable)
		write_cmos_sensor_8(ctx, 0x4503, 0x80);
	else
		write_cmos_sensor_8(ctx, 0x4503, 0x00);

	ctx->test_pattern = enable;

	return ERROR_NONE;
}

static kal_uint32 streaming_control(struct subdrv_ctx *ctx, kal_bool enable)
{
	cam_pr_debug("streaming_enable(0=Sw Standby,1=streaming): %d\n",
		enable);

	mdelay(10);
	return ERROR_NONE;
}

static int feature_control(struct subdrv_ctx *ctx, MSDK_SENSOR_FEATURE_ENUM feature_id,
			UINT8 *feature_para, UINT32 *feature_para_len)
{
	UINT16 *feature_return_para_16 = (UINT16 *) feature_para;
	UINT16 *feature_data_16 = (UINT16 *) feature_para;
	UINT32 *feature_return_para_32 = (UINT32 *) feature_para;
	UINT32 *feature_data_32 = (UINT32 *) feature_para;
	unsigned long long *feature_data = (unsigned long long *)feature_para;
	/* unsigned long long *feature_return_data = (unsigned long long*)feature_para; */
	kal_uint32 rate;

	struct SENSOR_WINSIZE_INFO_STRUCT *wininfo;
	struct SENSOR_VC_INFO_STRUCT *pvcinfo;
	MSDK_SENSOR_REG_INFO_STRUCT *sensor_reg_data = 
	   (MSDK_SENSOR_REG_INFO_STRUCT *) feature_para;

	cam_pr_debug("feature_id = %d\n", feature_id);
	switch (feature_id) {
	case SENSOR_FEATURE_GET_PERIOD:
		*feature_return_para_16++ = ctx->line_length;
		*feature_return_para_16 = ctx->frame_length;
		*feature_para_len = 4;
		break;
	case SENSOR_FEATURE_GET_PIXEL_CLOCK_FREQ:
		*feature_return_para_32 = ctx->pclk;
		*feature_para_len = 4;
		break;
	case SENSOR_FEATURE_SET_ESHUTTER:
		set_shutter(ctx, *feature_data);
		break;
	case SENSOR_FEATURE_SET_NIGHTMODE:
		night_mode(ctx, (BOOL) * feature_data);
		break;
	case SENSOR_FEATURE_SET_GAIN:
		set_gain(ctx, (UINT16) *feature_data);
		break;
	case SENSOR_FEATURE_SET_FLASHLIGHT:
		break;
	case SENSOR_FEATURE_SET_ISP_MASTER_CLOCK_FREQ:
		break;
	case SENSOR_FEATURE_SET_REGISTER:
		write_cmos_sensor_8(ctx, sensor_reg_data->RegAddr,
			sensor_reg_data->RegData);
		break;
	case SENSOR_FEATURE_GET_REGISTER:
		sensor_reg_data->RegData =
			read_cmos_sensor_8(ctx, sensor_reg_data->RegAddr);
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
		cam_pr_debug("current fps :%d\n", (UINT32)*feature_data);
		ctx->current_fps = *feature_data;
		break;
	case SENSOR_FEATURE_SET_HDR:
		cam_pr_debug("ihdr enable :%d\n", (BOOL)*feature_data);
		ctx->ihdr_mode = *feature_data;
		break;
	case SENSOR_FEATURE_GET_CROP_INFO:
		cam_pr_debug("SENSOR_FEATURE_GET_CROP_INFO scenarioId:%d\n",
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
		case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		default:
			memcpy((void *)wininfo,
				(void *)&imgsensor_winsize_info[0],
				sizeof(struct SENSOR_WINSIZE_INFO_STRUCT));
			break;
		}
		break;
	case SENSOR_FEATURE_SET_IHDR_SHUTTER_GAIN:
		cam_pr_debug("SENSOR_SET_SENSOR_IHDR LE=%d, SE=%d, Gain=%d\n",
			(UINT16)*feature_data,
			(UINT16)*(feature_data+1),
			(UINT16)*(feature_data+2));
		ihdr_write_shutter_gain(ctx, (UINT16)*feature_data,
			(UINT16)*(feature_data+1), (UINT16)*(feature_data+2));
		break;
#if 0    
	case SENSOR_FEATURE_GET_VC_INFO:
		cam_pr_debug("SENSOR_FEATURE_GET_VC_INFO %d\n",
			(UINT16)*feature_data);
		pvcinfo = (struct SENSOR_VC_INFO_STRUCT *)
			(uintptr_t)(*(feature_data+1));
		switch (*feature_data_32) {
		case SENSOR_SCENARIO_ID_NORMAL_CAPTURE:
			memcpy((void *)pvcinfo,
				(void *)&SENSOR_VC_INFO[1],
				sizeof(struct SENSOR_VC_INFO_STRUCT));
			break;
		case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
			memcpy((void *)pvcinfo,
				(void *)&SENSOR_VC_INFO[2],
				sizeof(struct SENSOR_VC_INFO_STRUCT));
			break;
		case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		default:
			memcpy((void *)pvcinfo,
				(void *)&SENSOR_VC_INFO[0],
				sizeof(struct SENSOR_VC_INFO_STRUCT));
			break;
		}
		break;
	case SENSOR_FEATURE_SET_HDR_SHUTTER:
		cam_pr_debug("SENSOR_FEATURE_SET_HDR_SHUTTER LE=%d, SE=%d\n",
			(UINT16)*feature_data, (UINT16)*(feature_data+1));
		ihdr_write_shutter(ctx, (UINT16)*feature_data,
			(UINT16)*(feature_data+1));
		break;
#endif 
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
		cam_pr_debug("SENSOR_FEATURE_SET_STREAMING_SUSPEND\n");
		streaming_control(ctx, KAL_FALSE);
		break;
	case SENSOR_FEATURE_SET_STREAMING_RESUME:
		cam_pr_debug("SENSOR_FEATURE_SET_STREAMING_RESUME, shutter:%llu\n",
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
		case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		default:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
			= (imgsensor_info.pre.framelength << 16)
				+ imgsensor_info.pre.linelength;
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
		case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		default:
			*(MUINT32 *)(uintptr_t)(*(feature_data + 1))
				= imgsensor_info.pre.pclk;
			break;
		}
		break;
	case SENSOR_FEATURE_GET_BINNING_TYPE:
		switch (*(feature_data + 1)) {
		case SENSOR_SCENARIO_ID_NORMAL_PREVIEW:
		case SENSOR_SCENARIO_ID_HIGHSPEED_VIDEO:
		case SENSOR_SCENARIO_ID_SLIM_VIDEO:
		case SENSOR_SCENARIO_ID_NORMAL_CAPTURE:
		case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
		default:
			*feature_return_para_32 = 1; /*BINNING_AVERAGE*/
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

#ifdef IMGSENSOR_VC_ROUTING
static struct v4l2_mbus_frame_desc_entry frame_desc_prev[] = {
	{
		.bus.csi2 = {
			.channel = 0,
			.data_type = 0x2b,
			.hsize = 0x0838,
			.vsize = 0x0618,
		},
	},
	{
		.bus.csi2 = {
			.channel = 0,
			.data_type = 0x35,
			.hsize = 0x0200,
			.vsize = 0x0001,
			.user_data_desc = V4L2_MBUS_CSI2_USER_DEFINED_DATA_DESC_Y_HIST,
		},
	},
};

static struct v4l2_mbus_frame_desc_entry frame_desc_cap[] = {
	{
		.bus.csi2 = {
			.channel = 0,
			.data_type = 0x2b,
			.hsize = 0x1070,
			.vsize = 0x0c30,
		},
	},
	{
		.bus.csi2 = {
			.channel = 0,
			.data_type = 0x35,
			.hsize = 0x0200,
			.vsize = 0x0001,
			.user_data_desc = V4L2_MBUS_CSI2_USER_DEFINED_DATA_DESC_Y_HIST,
		},
	},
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
	case SENSOR_SCENARIO_ID_NORMAL_VIDEO:
		fd->type = V4L2_MBUS_FRAME_DESC_TYPE_CSI2;
		fd->num_entries = ARRAY_SIZE(frame_desc_cap);
		memcpy(fd->entry, frame_desc_cap, sizeof(frame_desc_cap));
		break;
	default:
		return -1;
	}

	return 0;
}
#endif
static int vsync_notify(struct subdrv_ctx *ctx, unsigned int sof_cnt)
{
	kal_uint16 reg_gain;

	reg_gain = ctx->gain;
	if (reg_gain) {
		//write_cmos_sensor_8(ctx, 0x0104, 1);
		/* Global analog Gain for Long expo*/
		write_cmos_sensor_8(ctx, 0x0204, (reg_gain>>8) & 0xFF);
		write_cmos_sensor_8(ctx, 0x0205, reg_gain & 0xFF);
		/* Global analog Gain for Short expo*/
		write_cmos_sensor_8(ctx, 0x0216, (reg_gain>>8) & 0xFF);
		write_cmos_sensor_8(ctx, 0x0217, reg_gain & 0xFF);
		//write_cmos_sensor_8(ctx, 0x0104, 0);
	}

	cam_pr_debug("sof_cnt %d reg_gain = 0x%x, 0x4018 %x\n",
		sof_cnt, reg_gain, read_cmos_sensor_8(ctx, 0x4018));

	return 0;
};

static const struct subdrv_ctx defctx = {

	.ana_gain_def = 0x100,
	.ana_gain_max = 1024,
	.ana_gain_min = 64,
	.ana_gain_step = 1,
	.exposure_def = 0x3D0,
	.exposure_max = 0xffff - 10,
	.exposure_min = 1,
	.exposure_step = 1,
	.max_frame_length = 0xffff,

	.mirror = IMAGE_NORMAL,//mirrorflip information
	//IMGSENSOR_MODE enum value,record current sensor mode,
	//such as: INIT, Preview, Capture, Video,High Speed Video, Slim Video
	.sensor_mode = IMGSENSOR_MODE_INIT,
	.shutter = 0x3D0,//current shutter
	.gain = 0x100,//current gain
	.dummy_pixel = 0,//current dummypixel
	.dummy_line = 0,  //current dummyline
	//full size current fps : 24fps for PIP, 30fps for Normal or ZSD
	.current_fps = 300,
	//auto flicker enable: KAL_FALSE for disable auto flicker,
	//KAL_TRUE for enable auto flicker
	.autoflicker_en = KAL_FALSE,
	//test pattern mode or not. KAL_FALSE for in test pattern mode,
	//KAL_TRUE for normal output
	.test_pattern = KAL_FALSE,
	//current scenario id
	.current_scenario_id = SENSOR_SCENARIO_ID_NORMAL_PREVIEW,
	.ihdr_mode = 0, //sensor need support LE, SE with HDR feature
	.i2c_write_id = 0x34,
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
	.vsync_notify = vsync_notify,
};

static struct subdrv_pw_seq_entry pw_seq[] = {
	{HW_ID_MCLK, 24, 0},
	{HW_ID_MCLK_DRIVING_CURRENT, 2, 1},
	{HW_ID_DOVDD, 1800000, 0},
	{HW_ID_AVDD, 2800000, 0},
	{HW_ID_AFVDD, 1800000, 0},
	{HW_ID_DVDD, 1000000, 0},
	{HW_ID_RST, 0, 10},
	{HW_ID_RST, 1, 5},
	{HW_ID_PDN, 0, 5},
	{HW_ID_PDN, 1, 5},
};

const struct subdrv_entry ov5675_mipi_raw_entry = {
	.name = "ov5675_mipi_raw",
	.id = OV5675MIPI_SENSOR_ID,
	.pw_seq = pw_seq,
	.pw_seq_cnt = ARRAY_SIZE(pw_seq),
	.ops = &ops,
};

