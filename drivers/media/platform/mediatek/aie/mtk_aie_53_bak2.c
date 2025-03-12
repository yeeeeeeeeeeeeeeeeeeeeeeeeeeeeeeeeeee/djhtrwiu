// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 *
 * Author: Fish Wu <fish.wu@mediatek.com>
 *
 */

#include <linux/clk.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/vfio.h>
#include <linux/pm_runtime.h>
#include <linux/platform_device.h>

#include "../../../../vfio/platform/vfio_platform_private.h"

#define DRIVER_VERSION  "0.10"
#define DRIVER_AUTHOR   "Antonios Motakis <a.motakis@virtualopensystems.com>"
#define DRIVER_DESC     "VFIO for platform devices - User Level meta-driver"

#include "mtk_aie.h"

static bool reset_required = true;
module_param(reset_required, bool, 0444);
MODULE_PARM_DESC(reset_required, "override reset requirement (default: 1)");

/* probing devices from the linux platform bus */

static int mtk_aie_suspend(struct device *dev)
{
	dev_info(dev, "%s: @@@ \n", __func__);
	struct mtk_aie_dev *fd = dev_get_drvdata(dev);
	int ret = -EINVAL, num = 0;

	if (pm_runtime_suspended(dev))
		return 0;

	num = atomic_read(&fd->num_composing);
	dev_info(dev, "%s: suspend aie job start, num(%d)\n", __func__, num);

	ret = wait_event_timeout(fd->flushing_waitq,
				 !(num = atomic_read(&fd->num_composing)),
				 msecs_to_jiffies(MTK_FD_HW_TIMEOUT_IN_MSEC)
		);
	if (!ret && num) {
		dev_dbg(dev,
			"%s: flushing aie job timeout num %d\n",
			__func__,
			num
		);

		return -EBUSY;
	}

	dev_info(dev, "%s: suspend aie job end num(%d)\n", __func__, num);

	ret = pm_runtime_force_suspend(dev);
	if (ret)
		return ret;

	return 0;
}

static int mtk_aie_resume(struct device *dev)
{
	int ret = -EINVAL;

	dev_info(dev, "%s: resume aie job start)\n", __func__);

	if (pm_runtime_suspended(dev)) {
		dev_info(dev,
			 "%s: pm_runtime_suspended is true, no action\n",
			 __func__
		);
		return 0;
	}

	ret = pm_runtime_force_resume(dev);
	if (ret)
		return ret;

	dev_info(dev, "%s: resume aie job end)\n", __func__);
	return 0;
}

static int mtk_aie_runtime_suspend(struct device *dev)
{
	dev_info(dev, "%s: @@@ \n", __func__);
	struct mtk_aie_dev *fd = dev_get_drvdata(dev);

	clk_bulk_disable_unprepare(fd->aie_clk.clk_num, fd->aie_clk.clks);

	return 0;
}

static int mtk_aie_runtime_resume(struct device *dev)
{
	dev_info(dev, "%s: @@@ \n", __func__);
	struct mtk_aie_dev *fd = dev_get_drvdata(dev);
	int ret = -EINVAL;

	ret = clk_bulk_prepare_enable(fd->aie_clk.clk_num, fd->aie_clk.clks);
	if (ret) {
		dev_err(dev, "failed to enable clock:%d\n", ret);
		return ret;
	}

	return 0;
}

static const struct dev_pm_ops mtk_aie_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(mtk_aie_suspend, mtk_aie_resume)
	SET_RUNTIME_PM_OPS(mtk_aie_runtime_suspend, mtk_aie_runtime_resume, NULL)
};

static const struct mtk_aie_variant aie_30_drvdata = {
	.hw_version = 30,
	.fld_enable = 0,
	.y2r_cfg_size = 32,
	.rs_cfg_size = 28,
	.fd_cfg_size = 54,
};

static const struct mtk_aie_variant aie_31_drvdata = {
	.hw_version = 31,
	.fld_enable = 1,
	.y2r_cfg_size = 34,
	.rs_cfg_size = 30,
	.fd_cfg_size = 56,
};

static const struct of_device_id mtk_aie_of_ids[] = {
	{
		.compatible = "mediatek,aie-hw3.0",
		.data = &aie_30_drvdata,
	},
	{
		.compatible = "mediatek,aie-hw3.1",
		.data = &aie_31_drvdata,
	},
	{ /* end of list */ },
};

static struct resource *get_platform_resource(struct vfio_platform_device *vdev,
					      int num)
{
	printk("@@@ [mtk_aie_53]--> %s", __func__);
	struct platform_device *dev = (struct platform_device *) vdev->opaque;

	return platform_get_mem_or_io(dev, num);
}

static int get_platform_irq(struct vfio_platform_device *vdev, int i)
{
	printk("@@@ [mtk_aie_53]--> %s", __func__);
	struct platform_device *pdev = (struct platform_device *) vdev->opaque;

	return platform_get_irq_optional(pdev, i);
}

static int vfio_platform_init_dev(struct vfio_device *core_vdev)
{
	printk("@@@ [mtk_aie_53]--> %s", __func__);
	struct vfio_platform_device *vdev =
		container_of(core_vdev, struct vfio_platform_device, vdev);
	struct platform_device *pdev = to_platform_device(core_vdev->dev);

	vdev->opaque = (void *) pdev;
	vdev->name = pdev->name;
	vdev->flags = VFIO_DEVICE_FLAGS_PLATFORM;
	vdev->get_resource = get_platform_resource;
	vdev->get_irq = get_platform_irq;
	vdev->reset_required = reset_required;

	return vfio_platform_init_common(vdev);
}

static const struct vfio_device_ops vfio_platform_ops;
static int vfio_platform_probe(struct platform_device *pdev)
{
	printk("@@@ [mtk_aie_53]--> %s", __func__);
	struct vfio_platform_device *vdev;
	int ret;

	vdev = vfio_alloc_device(vfio_platform_device, vdev, &pdev->dev,
				 &vfio_platform_ops);
	if (IS_ERR(vdev))
		return PTR_ERR(vdev);

	ret = vfio_register_group_dev(&vdev->vdev);
	if (ret)
		goto out_put_vdev;

	pm_runtime_enable(&pdev->dev);
	dev_set_drvdata(&pdev->dev, vdev);
	return 0;

out_put_vdev:
	vfio_put_device(&vdev->vdev);
	return ret;
}

static void vfio_platform_release_dev(struct vfio_device *core_vdev)
{
	printk("@@@ [mtk_aie_53]--> %s", __func__);

	struct vfio_platform_device *vdev =
		container_of(core_vdev, struct vfio_platform_device, vdev);

	vfio_platform_release_common(vdev);
	vfio_free_device(core_vdev);
}

static int vfio_platform_remove(struct platform_device *pdev)
{
	printk("@@@ [mtk_aie_53]--> %s", __func__);
	struct vfio_platform_device *vdev = dev_get_drvdata(&pdev->dev);

	vfio_unregister_group_dev(&vdev->vdev);
	pm_runtime_disable(vdev->device);
	vfio_put_device(&vdev->vdev);
	return 0;
}

static const struct vfio_device_ops vfio_platform_ops = {
	.name		= "vfio-platform",
	.init		= vfio_platform_init_dev,
	.release	= vfio_platform_release_dev,
	.open_device	= vfio_platform_open_device,
	.close_device	= vfio_platform_close_device,
	.ioctl		= vfio_platform_ioctl,
	.read		= vfio_platform_read,
	.write		= vfio_platform_write,
	.mmap		= vfio_platform_mmap,
};

static struct platform_driver mtk_aie_driver = {
	.probe = vfio_platform_probe,
	.remove = vfio_platform_remove,
	.driver = {
			.name = "mtk-aie-5.3",
			.of_match_table = of_match_ptr(mtk_aie_of_ids),
			.pm = pm_ptr(&mtk_aie_pm_ops),
	}
};

module_platform_driver(mtk_aie_driver);
MODULE_AUTHOR("Fish Wu <fish.wu@mediatek.com>");
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Mediatek AIE driver");
