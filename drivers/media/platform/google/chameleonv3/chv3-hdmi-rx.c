// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright 2023 Google LLC.
 */

#include <linux/videodev2.h>
#include <media/v4l2-dv-timings.h>

/* Timing capabilities for IT68051 chip */

static const struct v4l2_dv_timings_cap hdmi_rx_dv_timings_cap = {
	.type = V4L2_DV_BT_656_1120,
	.bt = {
		.min_width = 640,
		.max_width = 4096,
		.min_height = 480,
		.max_height = 2160,
		.min_pixelclock = 25000000,  /* 25 MHz */
		.max_pixelclock = 600000000, /* 600 MHz */
		.standards = V4L2_DV_BT_STD_CEA861 | V4L2_DV_BT_STD_DMT |
			V4L2_DV_BT_STD_CVT | V4L2_DV_BT_STD_GTF,
		.capabilities = V4L2_DV_BT_CAP_PROGRESSIVE |
			V4L2_DV_BT_CAP_REDUCED_BLANKING |
			V4L2_DV_BT_CAP_CUSTOM,
	},
};

int chv3_hdmi_rx_enum_dv_timings(void *priv, struct v4l2_enum_dv_timings *timings)
{
	return v4l2_enum_dv_timings_cap(timings, &hdmi_rx_dv_timings_cap,
					NULL, NULL);
}

int chv3_hdmi_rx_dv_timings_cap(void *priv, struct v4l2_dv_timings_cap *cap)
{
	*cap = hdmi_rx_dv_timings_cap;

	return 0;
}
