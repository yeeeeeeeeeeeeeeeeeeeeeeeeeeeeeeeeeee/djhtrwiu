/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright 2023 Google LLC.
 */

int chv3_hdmi_rx_enum_dv_timings(void *priv, struct v4l2_enum_dv_timings *timings);
int chv3_hdmi_rx_dv_timings_cap(void *priv, struct v4l2_dv_timings_cap *cap);
