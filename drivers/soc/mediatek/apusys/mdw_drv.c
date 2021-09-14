// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/module.h>
#include <linux/slab.h>
#include <linux/of_device.h>
#include <linux/types.h>
#include <linux/dma-direct.h>
#include <linux/rpmsg.h>

#include "apu-core.h"
#include "mdw.h"
#include "mdw_mem.h"

int mdw_dev_init(struct mdw_device *mdev)
{
	int ret = -ENODEV;

	mdw_rv_set_func(mdev);

	if (mdev->dev_funcs)
		ret = mdev->dev_funcs->late_init(mdev);

	return ret;
}

void mdw_dev_deinit(struct mdw_device *mdev)
{
	if (mdev->dev_funcs) {
		mdev->dev_funcs->late_deinit(mdev);
		mdev->dev_funcs = NULL;
	}
}

static void mdw_drv_priv_delete(struct kref *ref)
{
	struct mdw_fpriv *mpriv =
			container_of(ref, struct mdw_fpriv, ref);

	kfree(mpriv);
}

static void mdw_drv_priv_get(struct mdw_fpriv *mpriv)
{
	kref_get(&mpriv->ref);
}

static void mdw_drv_priv_put(struct mdw_fpriv *mpriv)
{
	kref_put(&mpriv->ref, mdw_drv_priv_delete);
}

static int mdw_drv_open(struct inode *inode, struct file *filp)
{
	struct mdw_device *mdev;
	struct mdw_fpriv *mpriv = NULL;
	int ret = 0;

	mdev = container_of(filp->private_data, struct mdw_device, misc_dev);
	if (!mdev) {
		pr_warn("apusys/mdw: apu mdw no dev\n");
		return -ENODEV;
	}

	if (!mdev->inited) {
		dev_dbg(mdev->dev, "apu mdw dev not init");
		return -EBUSY;
	}

	if (!atomic_read(&mdev->sw_inited)) {
		ret = mdev->dev_funcs->sw_init(mdev);
		if (ret) {
			dev_err(mdev->dev, "mdw sw init fail(%d)\n", ret);
			return -EFAULT;
		}
		atomic_inc(&mdev->sw_inited);
	}

	mpriv = kzalloc(sizeof(*mpriv), GFP_KERNEL);
	if (!mpriv)
		return -ENOMEM;

	mpriv->mdev = mdev;
	filp->private_data = mpriv;
	mutex_init(&mpriv->mtx);
	INIT_LIST_HEAD(&mpriv->mems);
	INIT_LIST_HEAD(&mpriv->cmds);

	mpriv->get = mdw_drv_priv_get;
	mpriv->put = mdw_drv_priv_put;
	kref_init(&mpriv->ref);

	return ret;
}

static int mdw_drv_close(struct inode *inode, struct file *filp)
{
	struct mdw_fpriv *mpriv = NULL;

	mpriv = filp->private_data;
	mutex_lock(&mpriv->mtx);
	mdw_mem_mpriv_release(mpriv);
	mutex_unlock(&mpriv->mtx);
	mpriv->put(mpriv);

	return 0;
}

static const struct file_operations mdw_fops = {
	.owner = THIS_MODULE,
	.open = mdw_drv_open,
	.release = mdw_drv_close,
	.unlocked_ioctl = mdw_ioctl,
	.compat_ioctl = mdw_ioctl,
};

static int mdw_rpmsg_probe(struct rpmsg_device *rpdev)
{
	struct device *dev = &rpdev->dev;
	struct mdw_device *mdev = NULL;
	int ret = 0;

	mdev = kzalloc(sizeof(*mdev), GFP_KERNEL);
	if (!mdev)
		return -ENOMEM;

	mdev->rpdev = rpdev;
	mdev->dev = dev;
	mdev->dma_dev = dev->parent;
	mdev->misc_dev.minor = MISC_DYNAMIC_MINOR;
	mdev->misc_dev.name = MDW_NAME;
	mdev->misc_dev.fops = &mdw_fops;
	ret = misc_register(&mdev->misc_dev);

	if (ret)
		goto out;

	dev_set_drvdata(dev, mdev);

	ret = mdw_mem_init(mdev);
	if (ret)
		goto misc_unreg;
#ifdef CONFIG_DEBUG_FS
	ret = mdw_sysfs_init(mdev);
	if (ret)
		goto deinit_mem;
#endif
	ret = mdw_dev_init(mdev);
	if (ret)
		goto deinit_dbg;

	goto out;

#ifdef CONFIG_DEBUG_FS
deinit_dbg:
	mdw_sysfs_deinit(mdev);
#endif
deinit_mem:
	mdw_mem_deinit(mdev);
misc_unreg:
	misc_deregister(&mdev->misc_dev);
out:
	return ret;
}

static void mdw_rpmsg_remove(struct rpmsg_device *rpdev)
{
	struct mdw_device *mdev = dev_get_drvdata(&rpdev->dev);

	mdev->dev_funcs->sw_deinit(mdev);
	mdw_dev_deinit(mdev);
#ifdef CONFIG_DEBUG_FS
	mdw_sysfs_deinit(mdev);
#endif
	mdw_mem_deinit(mdev);
	misc_deregister(&mdev->misc_dev);
	kfree(mdev);
}

static const struct of_device_id mdw_rpmsg_of_match[] = {
	{ .compatible = "mediatek,apu-mdw-rpmsg", },
	{ },
};

static struct rpmsg_driver mdw_rpmsg_driver = {
	.drv	= {
		.name	= "apu-mdw-rpmsg",
		.owner = THIS_MODULE,
		.of_match_table = mdw_rpmsg_of_match,
	},
	.probe = mdw_rpmsg_probe,
	.remove = mdw_rpmsg_remove,
};

int mdw_init(struct apusys_core_info *info)
{
	int ret = 0;

	ret = register_rpmsg_driver(&mdw_rpmsg_driver);
	if (ret)
		pr_err("Failed to register apu mdw rpmsg driver\n");

	return ret;
}

void mdw_exit(void)
{
	unregister_rpmsg_driver(&mdw_rpmsg_driver);
}
