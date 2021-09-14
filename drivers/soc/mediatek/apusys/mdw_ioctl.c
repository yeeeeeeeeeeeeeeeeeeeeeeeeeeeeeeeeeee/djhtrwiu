// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/slab.h>
#include <linux/uaccess.h>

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

int mdw_util_ioctl(struct mdw_fpriv *mpriv, void *data)
{
	union mdw_util_args *args = (union mdw_util_args *)data;
	struct mdw_util_in *in = (struct mdw_util_in *)args;
	struct mdw_device *mdev = mpriv->mdev;
	void *mem_ucmd = NULL;
	int ret = 0;

	switch (args->in.op) {
	case MDW_UTIL_IOCTL_SETPOWER:
		ret = mdev->dev_funcs->set_power(mdev, in->power.dev_type,
			in->power.core_idx, in->power.boost);
		break;

	case MDW_UTIL_IOCTL_UCMD:
		if (!in->ucmd.size || !in->ucmd.handle) {
			dev_err(mpriv->mdev->dev, "invalid ucmd param\n");
			ret = -EINVAL;
			break;
		}

		mem_ucmd = vzalloc(args->in.ucmd.size);
		if (!mem_ucmd) {
			ret = -ENOMEM;
			break;
		}

		if (copy_from_user(mem_ucmd,
				   (void __user *)in->ucmd.handle,
				   in->ucmd.size)) {
			ret = -EFAULT;
			goto free_ucmd;
		}
		ret = mdev->dev_funcs->ucmd(mdev, in->ucmd.dev_type,
			mem_ucmd, in->ucmd.size);
		if (ret) {
			dev_err(mpriv->mdev->dev, "dev(%d) ucmd fail\n",
				in->ucmd.dev_type);
			goto free_ucmd;
		}

		if (copy_to_user((void __user *)in->ucmd.handle,
				 mem_ucmd, in->ucmd.size))
			ret = -EFAULT;

free_ucmd:
		vfree(mem_ucmd);
		break;

	default:
		dev_err(mpriv->mdev->dev, "invalid util op code(%d)\n",
			args->in.op);
		ret = -EINVAL;
		break;
	}

	return ret;
}

long mdw_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	int ret = 0;
	unsigned int usize = 0;
	void *kdata = NULL;
	struct mdw_fpriv *mpriv = filp->private_data;

	usize = _IOC_SIZE(cmd);
	kdata = kzalloc(usize, GFP_KERNEL);
	if (!kdata)
		return -ENOMEM;

	if (cmd & IOC_IN) {
		if (copy_from_user(kdata, (void __user *)arg, usize)) {
			ret = -EFAULT;
			goto out;
		}
	}

	switch (cmd) {
	case APU_MDW_IOCTL_HANDSHAKE:
		ret = mdw_hs_ioctl(mpriv, kdata);
		break;
	case APU_MDW_IOCTL_MEM:
		ret = mdw_mem_ioctl(mpriv, kdata);
		break;
	case APU_MDW_IOCTL_CMD:
		ret = mdw_cmd_ioctl(mpriv, kdata);
		break;
	case APU_MDW_IOCTL_UTIL:
		ret = mdw_util_ioctl(mpriv, kdata);
		break;
	default:
		ret = -EFAULT;
		goto out;
	}

	if (cmd & IOC_OUT) {
		if (copy_to_user((void __user *)arg, kdata, usize)) {
			ret = -EFAULT;
			goto out;
		}
	}

out:
	kfree(kdata);

	return ret;
}
