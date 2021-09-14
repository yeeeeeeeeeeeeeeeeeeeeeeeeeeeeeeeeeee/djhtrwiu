// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include "mdw_ioctl.h"
#include "mdw.h"

int mdw_hs_ioctl(struct mdw_fpriv *mpriv, void *data)
{
	union mdw_hs_args *args = (union mdw_hs_args *)data;
	struct mdw_device *mdev = mpriv->mdev;
	unsigned int type = 0;
	int ret = 0;

	switch (args->in.op) {
	case MDW_HS_IOCTL_OP_BASIC:
		memset(args, 0, sizeof(*args));
		args->out.basic.version = mdev->uapi_ver;
		memcpy(&args->out.basic.dev_bitmask,
		       mdev->dev_mask, sizeof(args->out.basic.dev_bitmask));
		args->out.basic.meta_size = MDW_DEV_META_SIZE;
		args->out.basic.vlm_start = mdev->vlm_start;
		args->out.basic.vlm_size = mdev->vlm_size;
		break;

	case MDW_HS_IOCTL_OP_DEV:
		type = args->in.dev.type;
		if (type >= MDW_DEV_MAX) {
			ret = -EINVAL;
			break;
		}

		if (!mdev->dinfos[type]) {
			ret = -EINVAL;
			break;
		}

		memset(args, 0, sizeof(*args));
		args->out.dev.type = type;
		args->out.dev.num = mdev->dinfos[type]->num;
		memcpy(args->out.dev.meta, mdev->dinfos[type]->meta,
		       sizeof(args->out.dev.meta));
		break;

	default:
		dev_err(mpriv->mdev->dev,
			"invalid handshake op code(%d)\n", args->in.op);
		ret = -EINVAL;
		break;
	}

	return ret;
}
