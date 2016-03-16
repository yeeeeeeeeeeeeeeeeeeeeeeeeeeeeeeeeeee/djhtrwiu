/*
 * Copyright (c) 2014 MediaTek Inc.
 * Author: Jie Qiu <jie.qiu@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
*/
#include "mtk_hdmi.h"

int mtk_hdmi_hdcp_enable(struct mtk_hdmi *hdmi);
int mtk_hdmi_hdcp_disable(struct mtk_hdmi *hdmi);
int mtk_hdmi_hdcp_init(struct mtk_hdmi *hdmi);
void mtk_hdmi_hdcp_exit(struct mtk_hdmi *hdmi);
