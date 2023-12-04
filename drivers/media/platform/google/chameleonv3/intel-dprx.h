/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright 2023 Google LLC.
 */

#ifndef __INTEL_DPRX_H__
#define __INTEL_DPRX_H__

#include <linux/videodev2.h>
#include "dp-sink-device.h"

struct intel_dprx {
	struct device *dev;
	void __iomem *iobase;
	void __iomem *iobase_irq;
	struct dp_sink_device sink_dev;
	struct chv3_video *chv3_video;
};

struct intel_dprx_config {
	const char *reg_core_name;
	const char *reg_irq_name;
	const char *irq_name;
	int mst_count;
};

int intel_dprx_register(struct intel_dprx *dprx,
			struct intel_dprx_config *config,
			struct platform_device *pdev);

int intel_dprx_g_edid(void *priv, int index, struct v4l2_edid *edid);
int intel_dprx_s_edid(void *priv, int index, struct v4l2_edid *edid);
int intel_dprx_query_dv_timings(void *priv, int index,
				struct v4l2_dv_timings *timings);
int intel_dprx_enum_dv_timings(void *priv, struct v4l2_enum_dv_timings *timings);
int intel_dprx_dv_timings_cap(void *priv, struct v4l2_dv_timings_cap *cap);

#endif
