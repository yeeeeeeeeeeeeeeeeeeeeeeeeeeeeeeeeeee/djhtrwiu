/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2025 MediaTek Inc.
 */
#ifndef __MVPU_CONFIG_H__
#define __MVPU_CONFIG_H__

#include <linux/device.h>
#include "linux/remoteproc/mtk_apu.h"

int mvpu_config_init(struct mtk_apu_mvpu_preempt_data *data, struct device *dev);
int mvpu_config_remove(struct mtk_apu_mvpu_preempt_data *data, struct device *dev);

#endif
