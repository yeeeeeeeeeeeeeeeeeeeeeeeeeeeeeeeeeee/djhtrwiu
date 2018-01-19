/* Copyright (c) 2016-2018, The Linux Foundation. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */


#ifndef __RPM_INTERNAL_H__
#define __RPM_INTERNAL_H__

#include <soc/qcom/tcs.h>

struct rsc_drv;

int rpmh_rsc_send_data(struct rsc_drv *drv, struct tcs_mbox_msg *msg);

void rpmh_tx_done(struct tcs_mbox_msg *msg, int r);

#endif /* __RPM_INTERNAL_H__ */
