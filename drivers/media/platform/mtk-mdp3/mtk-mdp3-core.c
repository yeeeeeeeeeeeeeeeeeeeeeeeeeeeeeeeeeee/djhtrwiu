// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Ping-Hsun Wu <ping-hsun.wu@mediatek.com>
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

#include <linux/module.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/remoteproc.h>
#include <linux/platform_data/mtk_scp.h>
#include <media/videobuf2-dma-contig.h>
#include "mtk-mdp3-core.h"
#ifdef MDP_DEBUG
#include "mtk-mdp3-debug.h"
#endif
#include "mtk-mdp3-m2m.h"


/* MDP debug log level (0-3). 3 shows all the logs. */
int mtk_mdp_debug;
EXPORT_SYMBOL(mtk_mdp_debug);
module_param_named(debug, mtk_mdp_debug, int, 0644);

static const struct of_device_id mdp_of_ids[] = {
	{ .compatible = "mediatek,mt8183-mdp3", },
	{},
};
MODULE_DEVICE_TABLE(of, mdp_of_ids);

#ifdef MDP_UT
extern ssize_t mdp_ut_run(struct device *dev, struct device_attribute *attr,
			  char *buf);

ssize_t ut_show(struct device *dev, struct device_attribute *attr,
			  char *buf)
{
	return mdp_ut_run(dev, attr, buf);
}

static DEVICE_ATTR_RO(ut);
#endif

struct platform_device *mdp_get_plat_device(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *mdp_node;
	struct platform_device *mdp_pdev;

	mdp_node = of_parse_phandle(dev->of_node, "mediatek,mdp3", 0);
	if (!mdp_node) {
		dev_err(dev, "can't get mdp node\n");
		return NULL;
	}

	mdp_pdev = of_find_device_by_node(mdp_node);
	if (WARN_ON(!mdp_pdev)) {
		dev_err(dev, "mdp pdev failed\n");
		of_node_put(mdp_node);
		return NULL;
	}

	return mdp_pdev;
}
EXPORT_SYMBOL_GPL(mdp_get_plat_device);

int mdp_vpu_get_locked(struct mdp_dev *mdp)
{
	int ret = 0;

	if (mdp->vpu_count++ == 0) {
		ret = rproc_boot(mdp->rproc_handle);
		if (ret < 0) {
			dev_err(&mdp->pdev->dev,
				"vpu_load_firmware failed %d\n", ret);
			goto err_load_vpu;
		}
		ret = mdp_vpu_register(mdp->vpu_dev);
		if (ret < 0) {
			dev_err(&mdp->pdev->dev,
				"mdp_vpu register failed %d\n", ret);
			goto err_reg_vpu;
		}
		ret = mdp_vpu_dev_init(&mdp->vpu, mdp->vpu_dev, &mdp->vpu_lock);
		if (ret) {
			dev_err(&mdp->pdev->dev,
				"mdp_vpu device init failed %d\n", ret);
			goto err_init_vpu;
		}
	}
	return 0;

err_init_vpu:
	mdp_vpu_unregister(mdp->vpu_dev);
err_reg_vpu:
err_load_vpu:
	mdp->vpu_count--;
	return ret;
}

void mdp_vpu_put_locked(struct mdp_dev *mdp)
{
	if (--mdp->vpu_count == 0) {
		mdp_vpu_dev_deinit(&mdp->vpu);
		mdp_vpu_unregister(mdp->vpu_dev);
	}
}

static int mdp_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mdp_dev *mdp;
	phandle rproc_phandle;
	int ret;

	mdp = devm_kzalloc(dev, sizeof(*mdp), GFP_KERNEL);
	if (!mdp)
		return -ENOMEM;

	mdp->pdev = pdev;
	ret = mdp_component_init(dev, mdp);
	if (ret) {
		dev_err(dev, "Failed to initialize mdp components\n");
		goto err_init_comp;
	}

	mdp->job_wq = create_singlethread_workqueue(MDP_MODULE_NAME);
	if (!mdp->job_wq) {
		dev_err(dev, "Unable to create job workqueue\n");
		ret = -ENOMEM;
		goto err_create_job_wq;
	}

	mdp->clock_wq = create_singlethread_workqueue(MDP_MODULE_NAME"-clock");
	if (!mdp->clock_wq) {
		dev_err(dev, "Unable to create clock workqueue\n");
		ret = -ENOMEM;
		goto err_create_clock_wq;
	}

	mdp->vpu_dev = scp_get_pdev(pdev);

	if (of_property_read_u32(pdev->dev.of_node, "mediatek,scp",
				 &rproc_phandle))
		dev_err(&pdev->dev, "Could not get scp device\n");
	else
		dev_info(&pdev->dev, "Find mediatek,scp phandle:%llx\n",
			 (unsigned long long)rproc_phandle);

	mdp->rproc_handle = rproc_get_by_phandle(rproc_phandle);

	dev_info(&pdev->dev, "MDP rproc_handle: %llx",
		 (unsigned long long)mdp->rproc_handle);

	if (!mdp->rproc_handle)
		dev_err(&pdev->dev, "Could not get MDP's rproc_handle\n");

	/* vpu_wdt_reg_handler(mdp->vpu_dev, mdp_reset_handler, mdp,
	 *		       VPU_RST_MDP);
	 */
	mutex_init(&mdp->vpu_lock);
	mdp->vpu_count = 0;
	mdp->id_count = 0;

	mdp->cmdq_clt = cmdq_mbox_create(dev, 0, 1200);
	if (IS_ERR(mdp->cmdq_clt))
		goto err_mbox_create;

	ret = v4l2_device_register(dev, &mdp->v4l2_dev);
	if (ret) {
		dev_err(dev, "Failed to register v4l2 device\n");
		ret = -EINVAL;
		goto err_v4l2_register;
	}

	ret = mdp_m2m_device_register(mdp);
	if (ret) {
		v4l2_err(&mdp->v4l2_dev, "Failed to register m2m device\n");
		goto err_m2m_register;
	}
	mutex_init(&mdp->m2m_lock);

	platform_set_drvdata(pdev, mdp);

#ifdef MDP_DEBUG
	mdp_debug_init(pdev);
#endif

	vb2_dma_contig_set_max_seg_size(&pdev->dev, DMA_BIT_MASK(32));
	pm_runtime_enable(dev);
	dev_dbg(dev, "mdp-%d registered successfully\n", pdev->id);
#ifdef MDP_UT
	device_create_file(&pdev->dev, &dev_attr_ut);
#endif
	return 0;

err_m2m_register:
	v4l2_device_unregister(&mdp->v4l2_dev);
err_v4l2_register:
err_mbox_create:
err_create_clock_wq:
	destroy_workqueue(mdp->clock_wq);
err_create_job_wq:
	destroy_workqueue(mdp->job_wq);
err_init_comp:
	kfree(mdp);

	dev_dbg(dev, "Errno %d\n", ret);
	return ret;
}

static int mdp_remove(struct platform_device *pdev)
{
	struct mdp_dev *mdp = platform_get_drvdata(pdev);

	pm_runtime_disable(&pdev->dev);
	vb2_dma_contig_clear_max_seg_size(&pdev->dev);
	mdp_m2m_device_unregister(mdp);
	v4l2_device_unregister(&mdp->v4l2_dev);

	flush_workqueue(mdp->job_wq);
	destroy_workqueue(mdp->job_wq);

	flush_workqueue(mdp->clock_wq);
	destroy_workqueue(mdp->clock_wq);

	mdp_component_deinit(&pdev->dev, mdp);
	kfree(mdp);

	dev_dbg(&pdev->dev, "%s driver unloaded\n", pdev->name);
#ifdef MDP_UT
	device_remove_file(&pdev->dev, &dev_attr_ut);
#endif
	return 0;
}

static int __maybe_unused mdp_pm_suspend(struct device *dev)
{
	// TODO: mdp clock off
	return 0;
}

static int __maybe_unused mdp_pm_resume(struct device *dev)
{
	// TODO: mdp clock on
	return 0;
}

static int __maybe_unused mdp_suspend(struct device *dev)
{
	if (pm_runtime_suspended(dev))
		return 0;

	return mdp_pm_suspend(dev);
}

static int __maybe_unused mdp_resume(struct device *dev)
{
	if (pm_runtime_suspended(dev))
		return 0;

	return mdp_pm_resume(dev);
}

static const struct dev_pm_ops mdp_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(mdp_suspend, mdp_resume)
	SET_RUNTIME_PM_OPS(mdp_pm_suspend, mdp_pm_resume, NULL)
};

static struct platform_driver mdp_driver = {
	.probe		= mdp_probe,
	.remove		= mdp_remove,
	.driver = {
		.name	= MDP_MODULE_NAME,
		.pm	= &mdp_pm_ops,
		.of_match_table = mdp_of_ids,
	},
};

module_platform_driver(mdp_driver);

MODULE_AUTHOR("Ping-Hsun Wu <ping-hsun.wu@mediatek.com>");
MODULE_DESCRIPTION("Mediatek image processor 3 driver");
MODULE_LICENSE("GPL v2");

