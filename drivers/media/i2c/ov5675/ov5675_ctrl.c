#include <asm/unaligned.h>
#include <linux/acpi.h>
#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/pm_runtime.h>

#include <linux/clk.h>
#include <linux/device.h>
#include <linux/gpio/consumer.h>
#include <linux/regulator/consumer.h>
#include <media/media-entity.h>
#include <media/v4l2-async.h>
#include <media/v4l2-subdev.h>

#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-fwnode.h>
#include "ov5675.h"


#define USER_DESC_TO_IMGSENSOR_ENUM(DESC) \
				(DESC - VC_STAGGER_NE + \
				IMGSENSOR_STAGGER_EXPOSURE_LE)
#define IS_HDR_STAGGER(DESC) \
				((DESC >= VC_STAGGER_NE) && \
				 (DESC <= VC_STAGGER_SE))

static struct mtk_mbus_frame_desc_entry frame_desc_prev[] = {
  {
    .bus.csi2 = {
      .channel = 0,
      .data_type = 0x2b,
      .hsize = 0x0a20,
      .vsize = 0x0798,
//      .user_data_desc = V4L2_MBUS_CSI2_USER_DEFINED_DATA_DESC_HDR_ME,
    },
  },
};

static int get_frame_desc(int scenario_id, struct mtk_mbus_frame_desc *fd)
{ 

    fd->type = MTK_MBUS_FRAME_DESC_TYPE_CSI2;
    fd->num_entries = ARRAY_SIZE(frame_desc_prev);
    memcpy(fd->entry, frame_desc_prev, sizeof(frame_desc_prev));
 
    return 0;
}

static int get_static_params(struct ov5675 *ov5675, 
  int scenario_id, struct mtk_sensor_static_param *info)
{ 
    info->scenario_id = scenario_id;
    info->fps = ov5675->cur_mode->max_framerate / 10;
    info->vblank = ov5675->cur_mode->vts_def - ov5675->cur_mode->height;
    info->hblank = to_pixels_per_line(ov5675->cur_mode->hts,
        ov5675->cur_mode->link_freq_index) - ov5675->cur_mode->width;

     if (info->hblank < 1)
        info->hblank = 1;
    
    info->pixelrate = ov5675->cur_mode->mipi_pixel_rate;
    info->cust_pixelrate = to_pixel_rate(OV5675_LINK_FREQ_900MBPS);

    return 0;
}

int g_stagger_info(int scenario, struct mtk_stagger_info *info)
{
	int ret = 0;
	struct mtk_mbus_frame_desc fd;
	int hdr_cnt = 0;
	unsigned int i = 0;

	if (!info)
		return 0;

	ret = get_frame_desc(scenario, &fd);

	if (!ret) {
		for (i = 0; i < fd.num_entries; ++i) {
			u16 udd =
				fd.entry[i].bus.csi2.user_data_desc;

			if (IS_HDR_STAGGER(udd)) {
				hdr_cnt++;
				info->order[i] = USER_DESC_TO_IMGSENSOR_ENUM(udd);
			}
		}
	}

	info->count = hdr_cnt;

	return ret;
}


int ext_ctrl(struct v4l2_ctrl *ctrl)
{
	int ret = 0;
	struct ov5675 *ov5675 = container_of(ctrl->handler,
					     struct ov5675, ctrl_handler);
	struct i2c_client *client = v4l2_get_subdevdata(&ov5675->sd);

//    dev_info(&client->dev, "---- %s, CMD:0x%x +", __func__,ctrl->id);
	switch (ctrl->id) {
	case V4L2_CID_MTK_SOF_TIMEOUT_VALUE:
#if 0
		if (ctx->shutter_for_timeout != 0) {
			ctrl->val =
				(mode->linetime_in_ns / 1000) * ctx->shutter_for_timeout;
		}
		dev_info(ctx->dev, "[%s] sof timeout value %d|%llu|%d|%d\n",
			__func__,
			ctx->shutter_for_timeout,
			mode->linetime_in_ns,
			ctrl->val,
			10000000 / ov5675->cur_mode->max_framerate);
#endif
		if (ctrl->val < (10000000 / ov5675->cur_mode->max_framerate))
			ctrl->val = 10000000 / ov5675->cur_mode->max_framerate;
        
        dev_info(&client->dev, "---- V4L2_CID_MTK_SOF_TIMEOUT_VALUE:%d", 
            ctrl->val);
		break;
    
	case V4L2_CID_MTK_STAGGER_INFO:
	{
		struct mtk_stagger_info *info = ctrl->p_new.p;      
        u32 scenario_id = 0;
		g_stagger_info(scenario_id, info);
	}
		break;

	case V4L2_CID_VBLANK://seninf
        dev_info(&client->dev, "---- V4L2_CID_VBLANK:0x%x ",V4L2_CID_VBLANK);
		ctrl->val = ov5675->cur_mode->vts_def - ov5675->cur_mode->height;
 		break;
	case V4L2_CID_HBLANK://seninf
        dev_info(&client->dev, "---- V4L2_CID_HBLANK:0x%x ",V4L2_CID_HBLANK);
		ctrl->val = to_pixels_per_line(ov5675->cur_mode->hts,
            ov5675->cur_mode->link_freq_index) - ov5675->cur_mode->width;
		if (ctrl->val < 1)
			ctrl->val = 1;
		break;

//	case V4L2_CID_MTK_CSI_PARAM:
//        dev_info(&client->dev, "---- V4L2_CID_MTK_CSI_PARAM:0x%x ",V4L2_CID_MTK_CSI_PARAM);
//		break;

	case V4L2_CID_MTK_FRAME_DESC://seninf
    dev_info(&client->dev, "---- V4L2_CID_MTK_FRAME_DESC:0x%x ",
        V4L2_CID_MTK_FRAME_DESC);
    {
  		struct mtk_mbus_frame_desc *fd = ctrl->p_new.p;
  		get_frame_desc(0, fd);
  	}
		break;

	case V4L2_CID_MTK_CUST_SENSOR_PIXEL_RATE: //seninf
    dev_info(&client->dev, "---- V4L2_CID_MTK_CUST_SENSOR_PIXEL_RATE:0x%x ",
        V4L2_CID_MTK_CUST_SENSOR_PIXEL_RATE);
		ctrl->val = ov5675->cur_mode->mipi_pixel_rate;
		break;

	case V4L2_CID_MTK_SENSOR_PIXEL_RATE:
    dev_info(&client->dev, "---- V4L2_CID_MTK_SENSOR_PIXEL_RATE:0x%x ",
        V4L2_CID_MTK_SENSOR_PIXEL_RATE);
    dev_info(&client->dev, "----mipi_pixel_rate: %d ",ov5675->cur_mode->mipi_pixel_rate);
		ctrl->val = ov5675->cur_mode->mipi_pixel_rate;
		break;

	case V4L2_CID_MTK_SENSOR_STATIC_PARAM://camsys
    dev_info(&client->dev, "---- V4L2_CID_MTK_SENSOR_STATIC_PARAM:0x%x ",
        V4L2_CID_MTK_SENSOR_STATIC_PARAM);
    {
      struct mtk_sensor_static_param *info = ctrl->p_new.p;
      u32 scenario_id = 0;
      get_static_params(ov5675,scenario_id,info);
      dev_info(&client->dev,
        "[scenario %d]:fps: %d vb: %d hb: %d pixelrate: %d cust_pixel_rate: %d\n",
        info->scenario_id, info->fps, info->vblank,
        info->hblank, info->pixelrate, info->cust_pixelrate);
    }
		break;
    
    case V4L2_CID_MTK_SENSOR_POWER:
        dev_info(&client->dev, "---- V4L2_CID_MTK_SENSOR_POWER ");
        break;
    case V4L2_CID_MTK_MAX_FPS:
//        dev_info(&client->dev, "---- V4L2_CID_MTK_MAX_FPS ");
        break;
    case V4L2_CID_MTK_ANTI_FLICKER:
//        dev_info(&client->dev, "---- V4L2_CID_MTK_ANTI_FLICKER ");
        break;

//    case V4L2_CID_VSYNC_NOTIFY:
//        dev_info(&client->dev, "---- V4L2_CID_VSYNC_NOTIFY ");
//        break;

	default:
//        dev_info(&client->dev, "---- %s,un-support CMD:0x%x +", __func__,ctrl->id);
		break;
	}
//    dev_info(&client->dev, "---- %s, CMD:0x%x -", __func__,ctrl->id);

	return ret;
}


