/*
* Copyright (C) Fuzhou Rockchip Electronics Co.Ltd
* Author:
*      Chris Zhong <zywrock-chips.com>
*
* This program is free software; you can redistribute it and/or modify it
* under the terms of the GNU General Public License as published by the
* Free Software Foundation; either version 2 of the License, or (at your
* option) any later version.
*/

#ifndef _ROCKCHIP_EDP_CORE_H
#define _ROCKCHIP_EDP_CORE_H

#include <drm/drmP.h>
#include <drm/drm_crtc_helper.h>
#include <drm/drm_dp_helper.h>
#include <drm/drm_panel.h>
#include "rockchip_drm_drv.h"

struct cdn_dp_device {
	struct device *dev;
	void __iomem *regs;
	void __iomem *phy_regs;
	void __iomem *phy0_regs;
	void __iomem *phy1_regs;
	struct reset_control *reset0;
	struct reset_control *reset1;
	struct reset_control *tcphy_reset0;
	struct reset_control *tcphy_reset1;
	struct regmap *grf;
	struct clk *core_clk;
	struct clk *pclk;
};

struct cdn_dp_afe {
	u8 port;
	u8 lanes;
	u8 rate;
	u8 swing;
	u8 preEmphasis;
	u8 ssc;
	u8 training_type;
};

void tcphy_init_dp_only(struct cdn_dp_device *dp, u8 port, unsigned int dpmode, int rate);

void afe_test(struct cdn_dp_device *dp, struct cdn_dp_afe *afe_dev);
#endif  /* _ROCKCHIP_EDP_CORE_H */
