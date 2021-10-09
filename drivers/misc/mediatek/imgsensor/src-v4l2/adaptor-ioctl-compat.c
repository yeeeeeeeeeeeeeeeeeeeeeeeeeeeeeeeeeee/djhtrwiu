// SPDX-License-Identifier: GPL-2.0
// Copyright (c) 2020 MediaTek Inc.

#include <linux/pm_runtime.h>

#include "kd_imgsensor_define_v4l2.h"
#include "imgsensor-user.h"
#include "adaptor.h"
#include "adaptor-ioctl.h"
#include "adaptor-i2c.h"

/* =================================================*/
/* =================================================*/
#ifdef CONFIG_COMPAT
static int g_exposure_margin_by_scenario_compat(struct adaptor_ctx *ctx, void *arg)
{
	//struct mtk_exp_margin *exp_margin = arg;
	union feature_para para;
	u32 len;

  struct mtk_exp_margin info;
  struct mtk_exp_margin __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }

	para.u64[0] = info.scenario_id;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_FRAME_CTRL_INFO_BY_SCENARIO,
		para.u8, &len);

	info.margin = para.u64[2];

	dev_info(ctx->dev, "scenario %d exp margin %d\n",
			 info.scenario_id, info.margin);
  
	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	return 0;
}

static int g_4cell_data_compat(struct adaptor_ctx *ctx, void *arg)
{
	//struct mtk_4cell_data *info = arg;
	struct workbuf workbuf;
	union feature_para para;
	u32 len;
	int ret;

  struct mtk_4cell_data_compat info;
  struct mtk_4cell_data_compat __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }


	ret = workbuf_get(&workbuf, compat_ptr(info.p_buf), info.size, F_ZERO | F_WRITE);
	if (ret)
		return ret;

	para.u64[0] = info.type;
	para.u64[1] = (u64)workbuf.kbuf;
	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_4CELL_DATA,
		para.u8, &len);

	ret = workbuf_put(&workbuf);
	if (ret)
		return ret;

	return 0;
}

static int g_ae_frame_mode_for_le_compat(struct adaptor_ctx *ctx, void *arg)
{
#if 0
	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_AE_FRAME_MODE_FOR_LE,
		0, arg);
#endif
	return 0;
}

static int g_ae_effective_frame_for_le_compat(struct adaptor_ctx *ctx, void *arg)
{
#if 0
	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_AE_EFFECTIVE_FRAME_FOR_LE,
		0, arg);
#endif
	return 0;
}

static int g_hdr_cap_compat(struct adaptor_ctx *ctx, void *arg)
{
	union feature_para para;
	u32 len, tmp = 0;
  
  struct mtk_cap info;
  struct mtk_cap __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }

	para.u64[0] = info.scenario_id;
	para.u64[1] = (u64)&tmp;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_SENSOR_HDR_CAPACITY,
		para.u8, &len);

	info.cap = tmp;
  
	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	return 0;
}

static int g_delay_info_compat(struct adaptor_ctx *ctx, void *arg)
{
	//struct SENSOR_DELAY_INFO_STRUCT *info = arg;
	union feature_para para;
	u32 len;
  
  struct SENSOR_DELAY_INFO_STRUCT info;
  struct SENSOR_DELAY_INFO_STRUCT __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }

	para.u64[0] = (u64)&info;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_DELAY_INFO,
		para.u8, &len);
  
	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	return 0;
}

static int g_resolution_compat(struct adaptor_ctx *ctx, void *arg)
{
  struct ACDK_SENSOR_RESOLUTION_INFO_STRUCT *info = arg;
  struct workbuf workbuf;
  int ret;

  ret = workbuf_get(&workbuf, info,
      sizeof(*info), F_WRITE);
  if (ret)
    return ret;

  subdrv_call(ctx, get_resolution, workbuf.kbuf);

  ret = workbuf_put(&workbuf);
  if (ret)
    return ret;

  return 0;
}



static int g_pdaf_regs_compat(struct adaptor_ctx *ctx, void *arg)
{
	struct workbuf workbuf;
	int ret;

  struct mtk_regs_compat info;
  struct mtk_regs_compat __user *p_user_info = arg;

  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }

	ret = workbuf_get(&workbuf, compat_ptr(info.p_buf), info.size, F_READ | F_WRITE);
	if (ret)
		return ret;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_PDAF_REG_SETTING,
		workbuf.kbuf, &info.size);

	ret = workbuf_put(&workbuf);
	if (ret)
		return ret;

	return 0;
}

static int g_pdaf_cap_compat(struct adaptor_ctx *ctx, void *arg)
{
	union feature_para para;
	u32 len, tmp = 0;

  struct mtk_cap info;
  struct mtk_cap __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }


	para.u64[0] = info.scenario_id;
	para.u64[1] = (u64)&tmp;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_SENSOR_PDAF_CAPACITY,
		para.u8, &len);

	info.cap = tmp;
  
	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	return 0;
}

static int g_offset_to_start_of_exposure_compat(struct adaptor_ctx *ctx, void *arg)
{
	union feature_para para;
	u32 len, tmp = 0;

  u32 info;
  u32 __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }

	para.u64[0] = 0;
	para.u64[1] = (u64)&tmp;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_OFFSET_TO_START_OF_EXPOSURE,
		para.u8, &len);

	info = tmp;
  
	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	return 0;
}

static int g_test_pattern_checksum_compat(struct adaptor_ctx *ctx, void *arg)
{
	//u32 *info = arg;
	union feature_para para;
	u32 len;

  u32 info;
  u32 __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }


	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_TEST_PATTERN_CHECKSUM_VALUE,
		para.u8, &len);

	info = para.u32[0];
  
	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	return 0;
}

static int g_base_gain_iso_n_step_compat(struct adaptor_ctx *ctx, void *arg)
{
	union feature_para para;
	u32 len;

  struct mtk_base_gain_iso_n_step info;
  struct mtk_base_gain_iso_n_step __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }

	para.u64[0] =
	para.u64[1] =
	para.u64[2] = 0;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_BASE_GAIN_ISO_AND_STEP,
		para.u8, &len);

	info.min_gain_iso = para.u64[0];
	info.gain_step = para.u64[1];
	info.gain_type = para.u64[2];
  
	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	return 0;
}

static int g_binning_type_compat(struct adaptor_ctx *ctx, void *arg)
{
	union feature_para para;
	u32 len;

  struct mtk_binning_type info;
  struct mtk_binning_type __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }

	para.u64[0] = 0;
	para.u64[1] = info.scenario_id;
	para.u64[2] = info.HDRMode;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_BINNING_TYPE,
		para.u8, &len);

	info.binning_type = para.u32[0];
  
	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	return 0;
}

static int g_min_shutter_by_scenario_compat(struct adaptor_ctx *ctx, void *arg)
{
	union feature_para para;
	u32 len;

  struct mtk_min_shutter_by_scenario info;
  struct mtk_min_shutter_by_scenario __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }


	para.u64[0] = info.scenario_id;
	para.u64[1] = 0;
	para.u64[2] = 0;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_MIN_SHUTTER_BY_SCENARIO,
		para.u8, &len);

	info.min_shutter = para.u64[1];
	info.shutter_step = para.u64[2];

	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	return 0;
}

static int g_gain_range_by_scenario_compat(struct adaptor_ctx *ctx, void *arg)
{
	//struct mtk_gain_range_by_scenario *info = arg;
	union feature_para para;
	u32 len;

  struct mtk_gain_range_by_scenario info;
  struct mtk_gain_range_by_scenario __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }


	para.u64[0] = info.scenario_id;
	para.u64[1] = 0;
	para.u64[2] = 0;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_GAIN_RANGE_BY_SCENARIO,
		para.u8, &len);

	info.min_gain = para.u64[1];
	info.max_gain = para.u64[2];
  
	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	return 0;
}

static int g_llp_fll_compat(struct adaptor_ctx *ctx, void *arg)
{
	//struct mtk_llp_fll *info = arg;
	union feature_para para;
	u32 len;

  struct mtk_llp_fll info;
  struct mtk_llp_fll __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }


	para.u16[0] = 0;
	para.u16[1] = 0;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_PERIOD,
		para.u8, &len);

	info.llp = para.u16[0];
	info.fll = para.u16[1];

	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	return 0;
}

static int g_pclk_compat(struct adaptor_ctx *ctx, void *arg)
{
//	u32 *info = arg;
	union feature_para para;
	u32 len;
  
  u32 info;
  u32 __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }

	para.u32[0] = 0;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_PIXEL_CLOCK_FREQ,
		para.u8, &len);

	info = para.u32[0];

	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	return 0;
}

static int g_pclk_by_scenario_compat(struct adaptor_ctx *ctx, void *arg)
{
	union feature_para para;
	u32 len;

  struct mtk_pclk_by_scenario info;
  struct mtk_pclk_by_scenario __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }

	para.u64[0] = info.scenario_id;
	para.u64[1] = (u64)&info.pclk;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_PIXEL_CLOCK_FREQ_BY_SCENARIO,
		para.u8, &len);

	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}


	return 0;
}

static int g_llp_fll_by_scenario_compat(struct adaptor_ctx *ctx, void *arg)
{
	//struct mtk_llp_fll_by_scenario *info = arg;
	union feature_para para;
	u32 len, tmp = 0;
  
  struct mtk_llp_fll_by_scenario info;
  struct mtk_llp_fll_by_scenario __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }

	para.u64[0] = info.scenario_id;
	para.u64[1] = (u64)&tmp;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_PERIOD_BY_SCENARIO,
		para.u8, &len);

	info.llp = tmp & 0xffff;
	info.fll = tmp >> 16;
  
	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	return 0;
}

static int g_custom_readout_compat(struct adaptor_ctx *ctx, void *arg)
{
	int ret = 0;
	union feature_para para;
	u32 len = 0;

  struct mtk_sensor_value info;
  struct mtk_sensor_value __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }

	if (!ctx)
		return -EINVAL;

	dev_info(ctx->dev, "[%s]scenario %u\n", __func__, info.scenario_id);

	para.u64[0] = info.scenario_id;
	para.u64[1] = 0;
	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_READOUT_BY_SCENARIO,
		para.u8, &len);

	info.value = para.u64[1];
  
	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	return ret;
}


static int g_mipi_pixel_rate_compat(struct adaptor_ctx *ctx, void *arg)
{
	union feature_para para;
	u32 len, tmp = 0;

  struct mtk_mipi_pixel_rate info;
  struct mtk_mipi_pixel_rate __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }

	para.u64[0] = info.scenario_id;
	para.u64[1] = (u64)&tmp;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_MIPI_PIXEL_RATE,
		para.u8, &len);

	info.mipi_pixel_rate = tmp;

	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	return 0;
}


static int g_ana_gain_table_size_compat(struct adaptor_ctx *ctx, void *arg)
{
	union feature_para para;
	u32 len;

  struct mtk_ana_gain_table info;
  struct mtk_ana_gain_table __user *p_user_info = arg;
  
  if (copy_from_user(&info, p_user_info, sizeof(info))) {
    dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
      p_user_info, sizeof(info));
    return -EFAULT;
  }

	para.u64[0] = 0;
	para.u64[1] = 0;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_ANA_GAIN_TABLE,
		para.u8, &len);

	info.size = para.u64[0];
  
	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	return 0;
}

static int g_ana_gain_table_compat(struct adaptor_ctx *ctx, void *arg)
{
	struct mtk_ana_gain_table_compat info;
	struct mtk_ana_gain_table_compat __user *p_user_info = arg;
  
	union feature_para para;
	u32 len;
	struct workbuf workbuf;
	int ret;

	if (copy_from_user(&info, p_user_info, sizeof(info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	if (!info.size || !(compat_ptr(info.p_buf)))
		return -EINVAL;

	if (info.size > GAIN_TBL_SIZE)
		return -E2BIG;

	ret = workbuf_get(&workbuf, compat_ptr(info.p_buf), info.size, F_ZERO | F_WRITE);
	if (ret)
		return ret;

	para.u64[0] = info.size;
	para.u64[1] = (u64)workbuf.kbuf;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_ANA_GAIN_TABLE,
		para.u8, &len);

	ret = workbuf_put(&workbuf);
	if (ret)
		return ret;

	return 0;
}

static int g_pdaf_data_compat(struct adaptor_ctx *ctx, void *arg)
{
	struct mtk_pdaf_data_compat info;
	struct mtk_pdaf_data_compat __user *p_user_info = arg;
  
	union feature_para para;
	u32 len;
	struct workbuf workbuf;
	int ret;

	if (copy_from_user(&info, p_user_info, sizeof(info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}


	ret = workbuf_get(&workbuf, compat_ptr(info.p_buf), info.size, F_ZERO | F_WRITE);
	if (ret)
		return ret;

	para.u64[0] = info.offset;
	para.u64[1] = (u64)workbuf.kbuf;
	para.u64[2] = info.size;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_PDAF_DATA,
		para.u8, &len);

	ret = workbuf_put(&workbuf);
	if (ret)
		return ret;

	return 0;
}


static int g_def_fps_by_scenario_compat(struct adaptor_ctx *ctx, void *arg)
{
	struct mtk_fps_by_scenario info;
	struct mtk_fps_by_scenario __user *p_user_info = arg;
	union feature_para para;
	u32 len;

	if (copy_from_user(&info, p_user_info, sizeof(info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	para.u64[0] = info.scenario_id;
	para.u64[1] = (u64)&info.fps;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_DEFAULT_FRAME_RATE_BY_SCENARIO,
		para.u8, &len);

	if (copy_to_user(p_user_info, &info, sizeof(info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	return 0;
}

static int g_crop_by_scenario_compat(struct adaptor_ctx *ctx, void *arg)
{
	struct mtk_crop_by_scenario_compat crop_info;
	struct mtk_crop_by_scenario_compat __user *p_crop_info = arg;
	union feature_para para;
	u32 len;
	struct SENSOR_WINSIZE_INFO_STRUCT winsize;

	if (copy_from_user(&crop_info, p_crop_info, sizeof(crop_info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_crop_info, sizeof(crop_info));
		return -EFAULT;
	}

	para.u64[0] = crop_info.scenario_id;
	para.u64[1] = (u64)&winsize;

	memset(&winsize, 0, sizeof(winsize));

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_CROP_INFO,
		para.u8, &len);

	if (copy_to_user(compat_ptr(crop_info.p_winsize), &winsize, sizeof(winsize)))
		return -EFAULT;

	return 0;
}

static int g_vcinfo_by_scenario_compat(struct adaptor_ctx *ctx, void *arg)
{
	struct mtk_vcinfo_by_scenario_compat vc_info;
	struct mtk_vcinfo_by_scenario_compat  __user *p_vc_info = arg;

  MSDK_SENSOR_INFO_STRUCT sinfo;
	MSDK_SENSOR_CONFIG_STRUCT config;
	struct SENSOR_VC_INFO2_STRUCT vcinfo2;
#ifdef IMGSENSOR_VC_ROUTING
  struct v4l2_mbus_frame_desc fd;
#else
  union feature_para para;
  u32 len;
#endif

	if (copy_from_user(&vc_info, p_vc_info, sizeof(vc_info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_vc_info, sizeof(vc_info));
		return -EFAULT;
	}
  

#ifdef IMGSENSOR_VC_ROUTING
	memset(&fd, 0, sizeof(fd));
#else
	u32 len;

	para.u64[0] = vc_info.scenario_id;
	para.u64[1] = (u64)&vcinfo2;
#endif

	memset(&sinfo, 0, sizeof(sinfo));
	memset(&config, 0, sizeof(config));
	memset(&vcinfo2, 0, sizeof(vcinfo2));

	subdrv_call(ctx, get_info, vc_info.scenario_id, &sinfo, &config);

#ifdef IMGSENSOR_VC_ROUTING
	subdrv_call(ctx, get_frame_desc, vc_info.scenario_id, &fd);
	frame_desc_to_vcinfo2(&fd, &vcinfo2);
#else
	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_VC_INFO2,
		para.u8, &len);

	if (!vcinfo2.updated) {
		struct SENSOR_VC_INFO_STRUCT vcinfo;

		para.u64[1] = (u64)&vcinfo;
		memset(&vcinfo, 0, sizeof(vcinfo));
		subdrv_call(ctx, feature_control,
			SENSOR_FEATURE_GET_VC_INFO,
			para.u8, &len);
		vcinfo_to_vcinfo2(&vcinfo, &vcinfo2);
	}
#endif

	vcinfo2_fill_output_format(&vcinfo2, sinfo.SensorOutputDataFormat);

	if (copy_to_user(compat_ptr(vc_info.p_vcinfo), &vcinfo2, sizeof(vcinfo2)))
		return -EFAULT;

	return 0;
}

static int g_pdaf_info_by_scenario_compat(struct adaptor_ctx *ctx, void *arg)
{
	union feature_para para;
	u32 len;
	struct SET_PD_BLOCK_INFO_T pd;

	struct mtk_pdaf_info_by_scenario_compat pdaf_info;
	struct mtk_pdaf_info_by_scenario_compat  __user *p_pdaf_info = arg;

	if (copy_from_user(&pdaf_info, p_pdaf_info, sizeof(pdaf_info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_pdaf_info, sizeof(pdaf_info));
		return -EFAULT;
	}
  
	para.u64[0] = pdaf_info.scenario_id;
	para.u64[1] = (u64)&pd;

	memset(&pd, 0, sizeof(pd));

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_PDAF_INFO,
		para.u8, &len);

	if (copy_to_user((compat_ptr)(pdaf_info.p_pd), &pd, sizeof(pd)))
		return -EFAULT;

	return 0;
}

static int g_feature_info_compat(struct adaptor_ctx *ctx, void *arg)
{
	struct mtk_feature_info_compat feature_info;
	struct mtk_feature_info_compat __user *p_feature_info = arg;
	struct workbuf workbuf1, workbuf2;
	int ret;

	if (copy_from_user(&feature_info, p_feature_info, sizeof(feature_info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_feature_info, sizeof(feature_info));
		return -EFAULT;
	}

	ret = workbuf_get(&workbuf1, compat_ptr(feature_info.p_info),
			sizeof(struct ACDK_SENSOR_INFO_STRUCT),
			F_ZERO | F_WRITE);
	if (ret)
		return ret;

	ret = workbuf_get(&workbuf2, compat_ptr(feature_info.p_config),
			sizeof(struct ACDK_SENSOR_CONFIG_STRUCT),
			F_ZERO | F_WRITE);
	if (ret) {
		workbuf_put(&workbuf1);
		return ret;
	}

	subdrv_call(ctx, get_info,
		feature_info.scenario_id, workbuf1.kbuf, workbuf2.kbuf);

	ret = workbuf_put(&workbuf1);

	ret = workbuf_put(&workbuf2);

	if (ret)
		return ret;

	if (compat_ptr(feature_info.p_resolution))
		ret = g_resolution_compat(ctx, compat_ptr(feature_info.p_resolution));

	return ret;
}

static int g_scenario_combo_info_compat(struct adaptor_ctx *ctx, void *arg)
{
	int ret;

	struct mtk_scenario_combo_info_compat combo_info;
	struct mtk_scenario_combo_info_compat __user *p_combo_info = arg;
  
	if (copy_from_user(&combo_info, p_combo_info, sizeof(combo_info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_combo_info, sizeof(combo_info));
		return -EFAULT;
	}


	if (compat_ptr(combo_info.p_timing)) {
		struct sensor_mode *mode;
		struct mtk_scenario_timing timing;

		mode = find_sensor_mode_by_scenario(ctx, combo_info.scenario_id);
		if (!mode)
			return -EINVAL;
		timing.llp = mode->llp;
		timing.fll = mode->fll;
		timing.width = mode->width;
		timing.height = mode->height;
		timing.mipi_pixel_rate = mode->mipi_pixel_rate;
		timing.max_framerate = mode->max_framerate;
		timing.pclk = mode->pclk;
		timing.linetime_in_ns = mode->linetime_in_ns;
		if (copy_to_user((compat_ptr)(combo_info.p_timing), &timing, sizeof(timing)))
			return -EFAULT;
	}

	if (compat_ptr(combo_info.p_vcinfo)) {
		struct mtk_vcinfo_by_scenario_compat vcinfo = {
			.scenario_id = combo_info.scenario_id,
			.p_vcinfo = combo_info.p_vcinfo,
		};
		ret = g_vcinfo_by_scenario_compat(ctx, &vcinfo);
		if (ret)
			return ret;
	}

	if (compat_ptr(combo_info.p_winsize)) {
		struct mtk_crop_by_scenario_compat crop = {
			.scenario_id = combo_info.scenario_id,
			.p_winsize = combo_info.p_winsize,
		};
		ret = g_crop_by_scenario_compat(ctx, &crop);
		if (ret)
			return ret;
	}

	if (compat_ptr(combo_info.p_pd)) {
		struct mtk_pdaf_info_by_scenario_compat pdaf = {
			.scenario_id = combo_info.scenario_id,
			.p_pd = combo_info.p_pd,
		};
		ret = g_pdaf_info_by_scenario_compat(ctx, &pdaf);
		if (ret)
			return ret;
	}

	return 0;
}

static int g_sensor_info_compat(struct adaptor_ctx *ctx, void *arg)
{
	struct mtk_sensor_info sensor_info;
	struct mtk_sensor_info __user *p_user_info = arg;

	if (copy_from_user(&sensor_info, p_user_info, sizeof(sensor_info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_user_info, sizeof(sensor_info));
		return -EFAULT;
	}

	snprintf(sensor_info.name, sizeof(sensor_info.name), "%s", ctx->subdrv->name);
	sensor_info.id = ctx->subdrv->id;

	/* read property */
	of_property_read_u32(ctx->dev->of_node, "dir", &sensor_info.dir);
	of_property_read_u32(ctx->dev->of_node, "orientation",
			&sensor_info.orientation);
	of_property_read_u32(ctx->dev->of_node, "h_fov", &sensor_info.horizontalFov);
	of_property_read_u32(ctx->dev->of_node, "v_fov", &sensor_info.verticalFov);


	if (copy_to_user(p_user_info, &sensor_info, sizeof(sensor_info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_user_info, sizeof(sensor_info));
		return -EFAULT;
	}

	return 0;
}

static int g_seamless_switch_scenario_compat(struct adaptor_ctx *ctx, void *arg)
{
	struct mtk_seamless_target_scenarios_compat target_info;
	struct mtk_seamless_target_scenarios_compat __user *p_target = arg;

	u32 target_scenario_ids[SENSOR_SCENARIO_ID_MAX];
	int ret = 0, i = 0;
	union feature_para para;
	u32 len, count = 0;

	if (!ctx || !p_target)
		return -EINVAL;

	if (copy_from_user(&target_info, p_target, sizeof(target_info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_target, sizeof(target_info));
		return -EFAULT;
	}


	dev_info(ctx->dev, "[%s]scenario %u\n", __func__, target_info.scenario_id);

	for (i = 0; i < SENSOR_SCENARIO_ID_MAX; ++i)
		target_scenario_ids[i] = SENSOR_SCENARIO_ID_NONE;

	para.u64[0] = target_info.scenario_id;
	para.u64[1] = (uintptr_t)target_scenario_ids;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_GET_SEAMLESS_SCENARIOS,
		para.u8, &len);

	while (count < SENSOR_SCENARIO_ID_MAX &&
		target_scenario_ids[count] != SENSOR_SCENARIO_ID_NONE) {
		dev_info(ctx->dev, "%s target %u\n", __func__,
				target_scenario_ids[count]);
		++count;
	}

	if(!copy_to_user(compat_ptr(target_info.target_scenario_ids),
				 target_scenario_ids, sizeof(target_scenario_ids)))
		dev_err(ctx->dev, "copy_to_user failed\n");

	target_info.count = count;
	if (copy_to_user(p_target, &target_info, sizeof(target_info))) {
		dev_err(ctx->dev,
			"Failed to copy to user_ptr=%p, size=%zu",
			p_target, sizeof(target_info));
		return -EFAULT;
	}

	return ret;
}

static int s_control_compat(struct adaptor_ctx *ctx, void *arg)
{
	struct mtk_sensor_control_compat info;
	struct mtk_sensor_control_compat __user *p_user_info = arg;
  
	struct workbuf workbuf1, workbuf2;
	int ret;

	if (copy_from_user(&info, p_user_info, sizeof(info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	ret = workbuf_get(&workbuf1, compat_ptr(info.p_window),
		sizeof(struct ACDK_SENSOR_EXPOSURE_WINDOW_STRUCT), F_READ);
	if (ret)
		return ret;

	ret = workbuf_get(&workbuf2, compat_ptr(info.p_config),
		sizeof(struct ACDK_SENSOR_CONFIG_STRUCT), F_READ);
	if (ret)
		return ret;

	subdrv_call(ctx, control,
		info.scenario_id, workbuf1.kbuf, workbuf2.kbuf);

	ret = workbuf_put(&workbuf1);
	ret = workbuf_put(&workbuf2);
	if (ret)
		return ret;

	return 0;
}


static int s_video_framerate_compat(struct adaptor_ctx *ctx, void *arg)
{
	union feature_para para;
	u32 len;

	u32 info;
	u32 __user *p_user_info = arg;
  
	if (copy_from_user(&info, p_user_info, sizeof(info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	para.u64[0] = info;
	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_SET_VIDEO_MODE,
		para.u8, &len);

	return 0;
}

static int s_max_fps_by_scenario_compat(struct adaptor_ctx *ctx, void *arg)
{
	union feature_para para;
	u32 len;

	struct mtk_fps_by_scenario info;
	struct mtk_fps_by_scenario __user *p_user_info = arg;
  
	if (copy_from_user(&info, p_user_info, sizeof(info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	para.u64[0] = info.scenario_id;
	para.u64[1] = info.fps;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_SET_MAX_FRAME_RATE_BY_SCENARIO,
		para.u8, &len);

	return 0;
}

static int s_framerate_compat(struct adaptor_ctx *ctx, void *arg)
{
	union feature_para para;
	u32 len;

	u32 info;
	u32 __user *p_user_info = arg;
  
	if (copy_from_user(&info, p_user_info, sizeof(info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	para.u32[0] = info;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_SET_FRAMERATE,
		para.u8, &len);

	return 0;
}

static int s_hdr_compat(struct adaptor_ctx *ctx, void *arg)
{
	union feature_para para;
	u32 len;

	u32 info;
	u32 __user *p_user_info = arg;
  
	if (copy_from_user(&info, p_user_info, sizeof(info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	para.u32[0] = info;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_SET_HDR,
		para.u8, &len);

	return 0;
}

static int s_pdaf_regs_compat(struct adaptor_ctx *ctx, void *arg)
{
	struct workbuf workbuf;
	int ret;

	struct mtk_regs_compat info;
	struct mtk_regs_compat __user *p_user_info = arg;
  
	if (copy_from_user(&info, p_user_info, sizeof(info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	ret = workbuf_get(&workbuf, compat_ptr(info.p_buf), info.size, F_READ);
	if (ret)
		return ret;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_SET_PDAF_REG_SETTING,
		workbuf.kbuf, &info.size);

	ret = workbuf_put(&workbuf);
	if (ret)
		return ret;

	return 0;
}

static int s_pdaf_compat(struct adaptor_ctx *ctx, void *arg)
{
	union feature_para para;
	u32 len;
  
	u32 info;
	u32 __user *p_user_info = arg;
  
	if (copy_from_user(&info, p_user_info, sizeof(info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}

	para.u32[0] = info;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_SET_PDAF,
		para.u8, &len);

	return 0;
}

static int s_min_max_fps_compat(struct adaptor_ctx *ctx, void *arg)
{
	union feature_para para;
	u32 len;

	struct mtk_min_max_fps info;
	struct mtk_min_max_fps __user *p_user_info = arg;
  
	if (copy_from_user(&info, p_user_info, sizeof(info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}


	para.u64[0] = info.min_fps;
	para.u64[1] = info.max_fps;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_SET_MIN_MAX_FPS,
		para.u8, &len);

	return 0;
}

static int s_lsc_tbl_compat(struct adaptor_ctx *ctx, void *arg)
{
	struct workbuf workbuf;
	int ret;

	struct mtk_lsc_tbl_compat info;
	struct mtk_lsc_tbl_compat __user *p_user_info = arg;
  
	if (copy_from_user(&info, p_user_info, sizeof(info))) {
		dev_err(ctx->dev, "Failed to copy from user_ptr=%p, size=%zu",
			p_user_info, sizeof(info));
		return -EFAULT;
	}


	ret = workbuf_get(&workbuf, compat_ptr(info.p_buf), info.size + 1, F_READ);
	if (ret)
		return ret;

	/* store index in last byte */
	*(((u8 *)workbuf.kbuf) + info.size) = info.index;

	subdrv_call(ctx, feature_control,
		SENSOR_FEATURE_SET_LSC_TBL,
		workbuf.kbuf, &info.size);

	ret = workbuf_put(&workbuf);
	if (ret)
		return ret;

	return 0;
}


static int s_tg_compat(struct adaptor_ctx *ctx, void *arg)
{
#if 0  
	int *p_tg = arg;

	dev_info(ctx->dev, "notify frame-sync module of TG %d\n", *p_tg);
#endif
	return 0;
}


static const struct ioctl_entry compat_ioctl_list[] = {
	/* GET */
	{VIDIOC_MTK_G_DEF_FPS_BY_SCENARIO, g_def_fps_by_scenario_compat},
	{VIDIOC_MTK_G_PCLK_BY_SCENARIO, g_pclk_by_scenario_compat},
	{VIDIOC_MTK_G_LLP_FLL_BY_SCENARIO, g_llp_fll_by_scenario_compat},
	{VIDIOC_MTK_G_GAIN_RANGE_BY_SCENARIO, g_gain_range_by_scenario_compat},
	{VIDIOC_MTK_G_MIN_SHUTTER_BY_SCENARIO, g_min_shutter_by_scenario_compat},
	{VIDIOC_MTK_G_CROP_BY_SCENARIO, g_crop_by_scenario_compat},
	{VIDIOC_MTK_G_VCINFO_BY_SCENARIO, g_vcinfo_by_scenario_compat},
	{VIDIOC_MTK_G_PDAF_INFO_BY_SCENARIO, g_pdaf_info_by_scenario_compat},
	{VIDIOC_MTK_G_LLP_FLL, g_llp_fll_compat},
	{VIDIOC_MTK_G_PCLK, g_pclk_compat},
	{VIDIOC_MTK_G_BINNING_TYPE, g_binning_type_compat},
	{VIDIOC_MTK_G_TEST_PATTERN_CHECKSUM, g_test_pattern_checksum_compat},
	{VIDIOC_MTK_G_BASE_GAIN_ISO_N_STEP, g_base_gain_iso_n_step_compat},
	{VIDIOC_MTK_G_OFFSET_TO_START_OF_EXPOSURE,	g_offset_to_start_of_exposure_compat},
	{VIDIOC_MTK_G_ANA_GAIN_TABLE_SIZE, g_ana_gain_table_size_compat},
	{VIDIOC_MTK_G_ANA_GAIN_TABLE, g_ana_gain_table_compat},
	{VIDIOC_MTK_G_PDAF_DATA, g_pdaf_data_compat},
	{VIDIOC_MTK_G_PDAF_CAP, g_pdaf_cap_compat},
	{VIDIOC_MTK_G_PDAF_REGS, g_pdaf_regs_compat},
	{VIDIOC_MTK_G_MIPI_PIXEL_RATE, g_mipi_pixel_rate_compat},
	{VIDIOC_MTK_G_HDR_CAP, g_hdr_cap_compat},
	{VIDIOC_MTK_G_DELAY_INFO, g_delay_info_compat},
	{VIDIOC_MTK_G_FEATURE_INFO, g_feature_info_compat},
	{VIDIOC_MTK_G_4CELL_DATA, g_4cell_data_compat},
	{VIDIOC_MTK_G_AE_FRAME_MODE_FOR_LE, g_ae_frame_mode_for_le_compat},
	{VIDIOC_MTK_G_AE_EFFECTIVE_FRAME_FOR_LE, g_ae_effective_frame_for_le_compat},
	{VIDIOC_MTK_G_SCENARIO_COMBO_INFO, g_scenario_combo_info_compat},
	{VIDIOC_MTK_G_SENSOR_INFO, g_sensor_info_compat},
	{VIDIOC_MTK_G_EXPOSURE_MARGIN_BY_SCENARIO, g_exposure_margin_by_scenario_compat},
	{VIDIOC_MTK_G_SEAMLESS_SCENARIO, g_seamless_switch_scenario_compat},
	{VIDIOC_MTK_G_CUSTOM_READOUT_BY_SCENARIO, g_custom_readout_compat},
	/* SET */
	{VIDIOC_MTK_S_VIDEO_FRAMERATE, s_video_framerate_compat},
	{VIDIOC_MTK_S_MAX_FPS_BY_SCENARIO, s_max_fps_by_scenario_compat},
	{VIDIOC_MTK_S_FRAMERATE, s_framerate_compat},
	{VIDIOC_MTK_S_HDR, s_hdr_compat},
	{VIDIOC_MTK_S_PDAF_REGS, s_pdaf_regs_compat},
	{VIDIOC_MTK_S_PDAF, s_pdaf_compat},
	{VIDIOC_MTK_S_MIN_MAX_FPS, s_min_max_fps_compat},
	{VIDIOC_MTK_S_LSC_TBL, s_lsc_tbl_compat},
	{VIDIOC_MTK_S_CONTROL, s_control_compat},
	{VIDIOC_MTK_S_TG, s_tg_compat},
};

long compat_ioctl(struct v4l2_subdev *sd, unsigned int cmd, void *arg)
{
	int i, ret = -ENOIOCTLCMD;
	struct adaptor_ctx *ctx = sd_to_ctx(sd);

	/* dispatch ioctl request */
	for (i = 0; i < ARRAY_SIZE(compat_ioctl_list); i++) {
		if (compat_ioctl_list[i].cmd == cmd) {
			ret = compat_ioctl_list[i].func(ctx, arg);
			break;
		}
	}

	return ret;
}

long adaptor_compat_ioctl(struct v4l2_subdev *sd, unsigned int cmd, unsigned long ularg)
{
	int ret = compat_ioctl(sd, cmd, (void *)ularg);

	return ret;
}
#endif

