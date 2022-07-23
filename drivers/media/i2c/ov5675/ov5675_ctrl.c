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

//        dev_info(&client->dev, "---- V4L2_CID_MTK_SOF_TIMEOUT_VALUE:%d",
//            ctrl->val);
		break;

	case V4L2_CID_MTK_STAGGER_INFO:
        {
            struct mtk_stagger_info *info = ctrl->p_new.p;
            u32 scenario_id = 0;
            g_stagger_info(scenario_id, info);
        }
		break;

	case V4L2_CID_VBLANK://seninf
		ctrl->val = ov5675->cur_mode->vts_def - ov5675->cur_mode->height;
        dev_info(&client->dev, "---- V4L2_CID_VBLANK:val=%d ",ctrl->val);
 		break;
	case V4L2_CID_HBLANK://seninf
		ctrl->val = to_pixels_per_line(ov5675->cur_mode->hts,
            ov5675->cur_mode->link_freq_index) - ov5675->cur_mode->width;
		if (ctrl->val < 1)
			ctrl->val = 1;
        dev_info(&client->dev, "---- V4L2_CID_HBLANK:val=%d ",ctrl->val);
		break;

	case V4L2_CID_MTK_FRAME_DESC://seninf
        dev_info(&client->dev, "---- V4L2_CID_MTK_FRAME_DESC:cmd=0x%x ",
                V4L2_CID_MTK_FRAME_DESC);
        {
        	struct mtk_mbus_frame_desc *fd = ctrl->p_new.p;
        	get_frame_desc(0, fd);
        }
		break;

	case V4L2_CID_MTK_SENSOR_STATIC_PARAM://camsys
//    dev_info(&client->dev, "---- V4L2_CID_MTK_SENSOR_STATIC_PARAM:cmd=0x%x ",
//        V4L2_CID_MTK_SENSOR_STATIC_PARAM);
        {
          struct mtk_sensor_static_param *info = ctrl->p_new.p;
          u32 scenario_id = 0;
          get_static_params(ov5675,scenario_id,info);
          dev_info(&client->dev,
            "[scenario %d]:fps: %d vb: %d hb: %d pixelrate: %d cust_pixel_rate: %d\n",
            info->scenario_id,
            info->fps,
            info->vblank,
            info->hblank,
            info->pixelrate, info->cust_pixelrate);
        }
    	break;

//	case V4L2_CID_MTK_CUST_SENSOR_PIXEL_RATE: //seninf
//    dev_info(&client->dev, "---- V4L2_CID_MTK_CUST_SENSOR_PIXEL_RATE:0x%x ",
//        V4L2_CID_MTK_CUST_SENSOR_PIXEL_RATE);
//		ctrl->val = to_pixel_rate(OV5675_LINK_FREQ_900MBPS);
//		break;

//	case V4L2_CID_MTK_SENSOR_PIXEL_RATE:
//    dev_info(&client->dev, "---- V4L2_CID_MTK_SENSOR_PIXEL_RATE:0x%x ",
//        V4L2_CID_MTK_SENSOR_PIXEL_RATE);
//    dev_info(&client->dev, "----pixel_rate: %d ",ov5675->pixel_rate);
//		ctrl->val = to_pixel_rate(OV5675_LINK_FREQ_900MBPS);
//		break;

//	case V4L2_CID_MTK_CSI_PARAM:
//        dev_info(&client->dev, "---- V4L2_CID_MTK_CSI_PARAM:0x%x ",V4L2_CID_MTK_CSI_PARAM);
//		break;

//    case V4L2_CID_MTK_SENSOR_POWER:
//        dev_info(&client->dev, "---- V4L2_CID_MTK_SENSOR_POWER ");
//        break;

//    case V4L2_CID_MTK_MAX_FPS:
//        dev_info(&client->dev, "---- V4L2_CID_MTK_MAX_FPS ");
//        break;

//    case V4L2_CID_MTK_ANTI_FLICKER:
//        dev_info(&client->dev, "---- V4L2_CID_MTK_ANTI_FLICKER ");
//        break;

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

extern const struct v4l2_ctrl_ops ov5675_ctrl_ops;

static const struct v4l2_ctrl_config cfg_mtkcam_pixel_rate = {
	.ops = &ov5675_ctrl_ops,
	.id = V4L2_CID_MTK_SENSOR_PIXEL_RATE,
	.name = "pixel rate",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE,
	.max = 0x7fffffff,
	.step = 1,
};

static const struct v4l2_ctrl_config cfg_mtkcam_cust_pixel_rate = {
	.ops = &ov5675_ctrl_ops,
	.id = V4L2_CID_MTK_CUST_SENSOR_PIXEL_RATE,
	.name = "customized pixel rate",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE,
	.max = 0x7fffffff,
	.step = 1,
};

static struct v4l2_ctrl_config cfg_fd_ctrl = {
	.ops = &ov5675_ctrl_ops,
	.id = V4L2_CID_MTK_FRAME_DESC,
	.name = "frame_des_ctrl",
	.type = V4L2_CTRL_TYPE_U32,
	//.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.flags = V4L2_CTRL_FLAG_READ_ONLY | V4L2_CTRL_FLAG_VOLATILE,
	.max = 0xffffffff,
	.step = 1,
	.dims = {sizeof_u32(struct mtk_mbus_frame_desc)},
};

static struct v4l2_ctrl_config cfg_csi_param_ctrl = {
	.ops = &ov5675_ctrl_ops,
	.id = V4L2_CID_MTK_CSI_PARAM,
	.name = "mtk_csi_param",
	.type = V4L2_CTRL_TYPE_U32,
	//.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.flags = V4L2_CTRL_FLAG_READ_ONLY | V4L2_CTRL_FLAG_VOLATILE,
	.max = 0xffffffff,
	.step = 1,
	.dims = {sizeof_u32(struct mtk_csi_param)},
};

static const struct v4l2_ctrl_config cfg_static_param = {
	.ops = &ov5675_ctrl_ops,
	.id = V4L2_CID_MTK_SENSOR_STATIC_PARAM,
	.name = "static param by scenario",
	.type = V4L2_CTRL_TYPE_U32,
	.flags = V4L2_CTRL_FLAG_VOLATILE,
	.max = 0xffff,
	.step = 1,
	.dims = {sizeof_u32(struct mtk_sensor_static_param)},
};

//static const struct v4l2_ctrl_config cfg_sensor_power = {
//	.ops = &ov5675_ctrl_ops,
//	.id = V4L2_CID_MTK_SENSOR_POWER,
//	.name = "sensor_power",
//	.type = V4L2_CTRL_TYPE_BOOLEAN,
//	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
//	.max = 1,
//	.step = 1,
//};

static struct v4l2_ctrl_config cfg_ae_ctrl = {
	.ops = &ov5675_ctrl_ops,
	.id = V4L2_CID_MTK_STAGGER_AE_CTRL,
	.name = "ae_ctrl",
	.type = V4L2_CTRL_TYPE_U32,
	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.max = 0xffffffff,
	.step = 1,
	.dims = {sizeof_u32(struct mtk_hdr_ae)},
};


static const struct v4l2_ctrl_config cfg_mtkcam_sof_timeout_value = {
	.ops = &ov5675_ctrl_ops,
	.id = V4L2_CID_MTK_SOF_TIMEOUT_VALUE,
	.name = "sof timeout value",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE,
	.max = 0x7fffffff,
	.step = 1,
};

static const struct v4l2_ctrl_config cfg_stagger_info = {
	.ops = &ov5675_ctrl_ops,
	.id = V4L2_CID_MTK_STAGGER_INFO,
	.name = "stagger info",
	.type = V4L2_CTRL_TYPE_U32,
	.flags = V4L2_CTRL_FLAG_VOLATILE,
	.max = 0xffff,
	.step = 1,
	.dims = {sizeof_u32(struct mtk_stagger_info)},
};

static const struct v4l2_ctrl_config cfg_max_fps = {
	.ops = &ov5675_ctrl_ops,
	.id = V4L2_CID_MTK_MAX_FPS,
	.name = "max_fps",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.max = 0xffff,
	.step = 1,
};

static const struct v4l2_ctrl_config cfg_anti_flicker = {
	.ops = &ov5675_ctrl_ops,
	.id = V4L2_CID_MTK_ANTI_FLICKER,
	.name = "anti_flicker",
	.type = V4L2_CTRL_TYPE_BOOLEAN,
	.max = 1,
	.step = 1,
};


static const struct v4l2_ctrl_config cfg_vsync_notify = {
	.ops = &ov5675_ctrl_ops,
	.id = V4L2_CID_VSYNC_NOTIFY,
	.name = "vsync_notify",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.max = 0xffff,
	.step = 1,
};

static const struct v4l2_ctrl_config cfg_test_pattern_data = {
	.ops = &ov5675_ctrl_ops,
	.id = V4L2_CID_MTK_SENSOR_TEST_PATTERN_DATA,
	.name = "test_pattern_data",
	.type = V4L2_CTRL_TYPE_U32,
	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.max = 0xffffffff,
	.step = 1,
	.dims = {sizeof_u32(struct mtk_test_pattern_data)},
};

int ov5675_init_ext_controls(struct v4l2_ctrl_handler *ctrl_hdlr)
{
    v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_fd_ctrl, NULL);

    /* pixel rate for try control*/
    v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_mtkcam_pixel_rate, NULL);

    /* pixel rate for special output timing*/
    v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_mtkcam_cust_pixel_rate, NULL);

    v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_csi_param_ctrl, NULL);
    v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_static_param, NULL);
//    v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_sensor_power, NULL);
    v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_max_fps, NULL);
    v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_test_pattern_data, NULL);
    v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_vsync_notify, NULL);
    v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_anti_flicker, NULL);
    v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_stagger_info, NULL);
    v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_mtkcam_sof_timeout_value, NULL);
    v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_ae_ctrl, NULL);//
    //
    return 0;
}


