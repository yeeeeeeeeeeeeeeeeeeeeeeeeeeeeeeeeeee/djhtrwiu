/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: YT SHEN <yt.shen@mediatek.com>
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

#include <drm/drmP.h>
#include <drm/drm_atomic.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_crtc_helper.h>
#include <drm/drm_gem.h>
#include <linux/component.h>
#include <linux/dma-iommu.h>
#include <linux/of_address.h>
#include <linux/of_platform.h>
#include <linux/pm_runtime.h>
#include <soc/mediatek/smi.h>
#include <drm/mediatek_drm.h>

#include "mtk_drm_crtc.h"
#include "mtk_drm_ddp_comp.h"
#include "mtk_drm_debugfs.h"
#include "mtk_drm_drv.h"
#include "mtk_drm_fb.h"
#include "mtk_drm_gem.h"

#define DRIVER_NAME "mediatek"
#define DRIVER_DESC "Mediatek SoC DRM"
#define DRIVER_DATE "20150513"
#define DRIVER_MAJOR 1
#define DRIVER_MINOR 0

static void mtk_atomic_schedule(struct mtk_drm_private *private,
				struct drm_atomic_state *state)
{
	private->commit.state = state;
	schedule_work(&private->commit.work);
}

static void mtk_atomic_complete(struct mtk_drm_private *private,
				struct drm_atomic_state *state)
{
	struct drm_device *drm = private->drm;

	drm_atomic_helper_commit_modeset_disables(drm, state);
	drm_atomic_helper_commit_planes(drm, state);
	drm_atomic_helper_commit_modeset_enables(drm, state);
	drm_atomic_helper_wait_for_vblanks(drm, state);
	drm_atomic_helper_cleanup_planes(drm, state);
	drm_atomic_state_free(state);
}

static void mtk_atomic_work(struct work_struct *work)
{
	struct mtk_drm_private *private = container_of(work,
			struct mtk_drm_private, commit.work);

	mtk_atomic_complete(private, private->commit.state);
}

static int mtk_atomic_commit(struct drm_device *drm,
			     struct drm_atomic_state *state,
			     bool async)
{
	struct mtk_drm_private *private = drm->dev_private;
	int ret;

	ret = drm_atomic_helper_prepare_planes(drm, state);
	if (ret)
		return ret;

	mutex_lock(&private->commit.lock);
	flush_work(&private->commit.work);

	drm_atomic_helper_swap_state(drm, state);

	if (async)
		mtk_atomic_schedule(private, state);
	else
		mtk_atomic_complete(private, state);

	mutex_unlock(&private->commit.lock);

	return 0;
}

static const struct drm_mode_config_funcs mtk_drm_mode_config_funcs = {
	.fb_create = mtk_drm_mode_fb_create,
	.atomic_check = drm_atomic_helper_check,
	.atomic_commit = mtk_atomic_commit,
#ifdef CONFIG_DRM_MEDIATEK_FBDEV
	.output_poll_changed = mtk_drm_mode_output_poll_changed,
#endif
};

static const enum mtk_ddp_comp_type mtk_ddp_main[] = {
	DDP_COMPONENT_OVL0,
	DDP_COMPONENT_COLOR0,
	DDP_COMPONENT_AAL,
	DDP_COMPONENT_OD,
	DDP_COMPONENT_RDMA0,
	DDP_COMPONENT_UFOE,
	DDP_COMPONENT_DSI0,
	DDP_COMPONENT_PWM0,
};

static const enum mtk_ddp_comp_type mtk_ddp_ext[] = {
	DDP_COMPONENT_OVL1,
	DDP_COMPONENT_COLOR1,
	DDP_COMPONENT_GAMMA,
	DDP_COMPONENT_RDMA1,
	DDP_COMPONENT_DPI0,
};

static int mtk_drm_kms_init(struct drm_device *drm)
{
	struct mtk_drm_private *private = drm->dev_private;
	struct device_node *node;
	struct platform_device *pdev;
	int i;
	int err;

	mutex_init(&private->commit.lock);
	INIT_WORK(&private->commit.work, mtk_atomic_work);

	drm_mode_config_init(drm);

	drm->mode_config.min_width = 64;
	drm->mode_config.min_height = 64;

	/*
	 * set max width and height as default value(4096x4096).
	 * this value would be used to check framebuffer size limitation
	 * at drm_mode_addfb().
	 */
	drm->mode_config.max_width = 4096;
	drm->mode_config.max_height = 4096;
	drm->mode_config.funcs = &mtk_drm_mode_config_funcs;

	/*
	 * We currently support two fixed data streams,
	 * OVL0 -> COLOR0 -> AAL -> OD -> RDMA0 -> UFOE -> DSI0
	 * and OVL1 -> COLOR1 -> GAMMA -> RDMA1 -> DPI0.
	 */
	private->path_len[0] = ARRAY_SIZE(mtk_ddp_main);
	private->path[0] = mtk_ddp_main;
	private->path_len[1] = ARRAY_SIZE(mtk_ddp_ext);
	private->path[1] = mtk_ddp_ext;

	err = component_bind_all(drm->dev, drm);
	if (err)
		goto err_crtc;

	/*
	 * We don't use the drm_irq_install() helpers provided by the DRM
	 * core, so we need to set this manually in order to allow the
	 * DRM_IOCTL_WAIT_VBLANK to operate correctly.
	 */
	drm->irq_enabled = true;
	err = drm_vblank_init(drm, MAX_CRTC);
	if (err < 0)
		goto err_unbind;

	for (i = 0; i < MAX_CRTC; i++) {
		node = of_parse_phandle(drm->dev->of_node, "larb", i);
		if (!node)
			break;

		pdev = of_find_device_by_node(node);
		of_node_put(node);
		if (WARN_ON(!pdev))
			goto err_vblank_cleanup;

		private->larb_dev[i] = &pdev->dev;
	}

	for (i = 0; i < MAX_CRTC; i++) {
		if (!private->larb_dev[i])
			break;

		err = mtk_smi_larb_get(private->larb_dev[i]);
		if (err) {
			DRM_ERROR("mtk_smi_larb_get fail %d\n", err);
			goto err_larb_get;
		}
	}

	drm_kms_helper_poll_init(drm);
	drm_mode_config_reset(drm);

	mtk_drm_debugfs_init(drm);

#ifdef CONFIG_DRM_MEDIATEK_FBDEV
	err = mtk_fbdev_create(drm);
	if (err)
		goto err_larb_get;
#endif

	return 0;

err_larb_get:
	for (i = i - 1; i >= 0; i--)
		mtk_smi_larb_put(private->larb_dev[i]);
err_vblank_cleanup:
	drm_kms_helper_poll_fini(drm);
	drm_vblank_cleanup(drm);
err_unbind:
	component_unbind_all(drm->dev, drm);
err_crtc:
	drm_mode_config_cleanup(drm);

	return err;
}

static void mtk_drm_kms_deinit(struct drm_device *drm)
{
	mtk_drm_debugfs_deinit();
	drm_kms_helper_poll_fini(drm);

#ifdef CONFIG_DRM_MEDIATEK_FBDEV
	mtk_fbdev_destroy(drm);
#endif

	drm_vblank_cleanup(drm);
	drm_mode_config_cleanup(drm);
}

static int mtk_drm_load(struct drm_device *drm, unsigned long flags)
{
	struct mtk_drm_private *priv;
	struct device_node *config_node, *mutex_node;
	struct platform_device *mutex_pdev;
	struct device *dev = drm->dev;

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	drm->dev_private = priv;
	priv->drm = drm;
	platform_set_drvdata(drm->platformdev, drm);

	config_node = of_parse_phandle(dev->of_node, "mmsys-config", 0);
	if (!config_node) {
		dev_err(dev, "Failed to get mmsys-config node\n");
		return -EINVAL;
	}

	priv->config_regs = of_iomap(config_node, 0);
	if (!priv->config_regs) {
		dev_err(dev, "Failed to map mmsys-config registers\n");
		return -EINVAL;
	}

	mutex_node = of_parse_phandle(dev->of_node, "disp-mutex", 0);
	if (!mutex_node) {
		dev_err(dev, "Failed to get disp-mutex node\n");
		return -EINVAL;
	}

	mutex_pdev = of_find_device_by_node(mutex_node);
	if (!mutex_pdev) {
		dev_err(dev, "Failed to find disp-mutex device\n");
		return -EPROBE_DEFER;
	}
	priv->mutex_dev = &mutex_pdev->dev;

	return mtk_drm_kms_init(drm);
}

static int mtk_drm_unload(struct drm_device *drm)
{
	mtk_drm_kms_deinit(drm);
	drm->dev_private = NULL;

	return 0;
}

static const struct vm_operations_struct mtk_drm_gem_vm_ops = {
	.open = drm_gem_vm_open,
	.close = drm_gem_vm_close,
};

static const struct drm_ioctl_desc mtk_ioctls[] = {
	DRM_IOCTL_DEF_DRV(MTK_GEM_CREATE, mtk_gem_create_ioctl,
			  DRM_UNLOCKED | DRM_AUTH),
	DRM_IOCTL_DEF_DRV(MTK_GEM_MAP_OFFSET,
			  mtk_gem_map_offset_ioctl,
			  DRM_UNLOCKED | DRM_AUTH),
};

static const struct file_operations mtk_drm_fops = {
	.owner = THIS_MODULE,
	.open = drm_open,
	.release = drm_release,
	.unlocked_ioctl = drm_ioctl,
	.mmap = mtk_drm_gem_mmap,
	.poll = drm_poll,
	.read = drm_read,
#ifdef CONFIG_COMPAT
	.compat_ioctl = drm_compat_ioctl,
#endif
};

static struct drm_driver mtk_drm_driver = {
	.driver_features = DRIVER_MODESET | DRIVER_GEM | DRIVER_PRIME,
	.load = mtk_drm_load,
	.unload = mtk_drm_unload,
	.set_busid = drm_platform_set_busid,

	.get_vblank_counter = drm_vblank_count,
	.enable_vblank = mtk_drm_crtc_enable_vblank,
	.disable_vblank = mtk_drm_crtc_disable_vblank,

	.gem_free_object = mtk_drm_gem_free_object,
	.gem_vm_ops = &mtk_drm_gem_vm_ops,
	.dumb_create = mtk_drm_gem_dumb_create,
	.dumb_map_offset = mtk_drm_gem_dumb_map_offset,
	.dumb_destroy = drm_gem_dumb_destroy,

	.prime_handle_to_fd = drm_gem_prime_handle_to_fd,
	.prime_fd_to_handle = drm_gem_prime_fd_to_handle,
	.gem_prime_export = drm_gem_prime_export,
	.gem_prime_import = drm_gem_prime_import,
	.gem_prime_get_sg_table = mtk_gem_prime_get_sg_table,
	.gem_prime_mmap = mtk_drm_gem_mmap_buf,
	.ioctls = mtk_ioctls,
	.num_ioctls = ARRAY_SIZE(mtk_ioctls),
	.fops = &mtk_drm_fops,

	.set_busid = drm_platform_set_busid,

	.name = DRIVER_NAME,
	.desc = DRIVER_DESC,
	.date = DRIVER_DATE,
	.major = DRIVER_MAJOR,
	.minor = DRIVER_MINOR,
};

static int compare_of(struct device *dev, void *data)
{
	return dev->of_node == data;
}

static int mtk_drm_bind(struct device *dev)
{
	return drm_platform_init(&mtk_drm_driver, to_platform_device(dev));
}

static void mtk_drm_unbind(struct device *dev)
{
	drm_put_dev(dev_get_drvdata(dev));
}

static const struct component_master_ops mtk_drm_ops = {
	.bind		= mtk_drm_bind,
	.unbind		= mtk_drm_unbind,
};

static int mtk_drm_probe(struct platform_device *pdev)
{
	struct device_node *child;
	struct component_match *match = NULL;

	for_each_child_of_node(pdev->dev.of_node, child) {
		const char *comp_name = child->name;
		int comp_type;

		if (!of_device_is_available(child)) {
			dev_dbg(&pdev->dev, "Skipping disabled component %s\n",
				comp_name);
			continue;
		}

		comp_type = mtk_ddp_comp_get_type(comp_name);
		if (comp_type < 0) {
			dev_dbg(&pdev->dev, "Skipping unknown component %s\n",
				comp_name);
			continue;
		}

		/*
		 * Currently only the OVL, DSI, and DPI blocks have separate
		 * component platform drivers.
		 */
		if (comp_type == DDP_COMPONENT_OVL0 ||
		    comp_type == DDP_COMPONENT_OVL1 ||
		    comp_type == DDP_COMPONENT_DSI0 ||
		    comp_type == DDP_COMPONENT_DPI0) {
			dev_info(&pdev->dev, "Adding component match for %s\n",
				 comp_name);
			component_match_add(&pdev->dev, &match, compare_of,
					    child);
		}
	}

	pm_runtime_enable(&pdev->dev);

	return component_master_add_with_match(&pdev->dev, &mtk_drm_ops, match);
}

static int mtk_drm_remove(struct platform_device *pdev)
{
	component_master_del(&pdev->dev, &mtk_drm_ops);
	pm_runtime_disable(&pdev->dev);

	return 0;
}

#ifdef CONFIG_PM_SLEEP
static int mtk_drm_sys_suspend(struct device *dev)
{
	struct drm_device *drm = dev_get_drvdata(dev);
	struct mtk_drm_private *private = drm->dev_private;
	struct drm_connector *conn;
	int i;

	drm_kms_helper_poll_disable(drm);

	drm_modeset_lock_all(drm);
	list_for_each_entry(conn, &drm->mode_config.connector_list, head) {
		int old_dpms = conn->dpms;

		if (conn->funcs->dpms)
			conn->funcs->dpms(conn, DRM_MODE_DPMS_OFF);

		/* Set the old mode back to the connector for resume */
		conn->dpms = old_dpms;
	}
	drm_modeset_unlock_all(drm);

	for (i = 0; i < MAX_CRTC; i++) {
		if (!private->larb_dev[i])
			break;

		mtk_smi_larb_put(private->larb_dev[i]);
	}

	DRM_INFO("mtk_drm_sys_suspend\n");
	return 0;
}

static int mtk_drm_sys_resume(struct device *dev)
{
	struct drm_device *drm = dev_get_drvdata(dev);
	struct mtk_drm_private *private = drm->dev_private;
	struct drm_connector *conn;
	int i;
	int err;

	for (i = 0; i < MAX_CRTC; i++) {
		if (!private->larb_dev[i])
			break;

		err = mtk_smi_larb_get(private->larb_dev[i]);
		if (err) {
			DRM_ERROR("mtk_smi_larb_get fail %d\n", err);
			return err;
		}
	}

	drm_modeset_lock_all(drm);
	list_for_each_entry(conn, &drm->mode_config.connector_list, head) {
		int desired_mode = conn->dpms;

		/*
		 * at suspend time, we save dpms to connector->dpms,
		 * restore the old_dpms, and at current time, the connector
		 * dpms status must be DRM_MODE_DPMS_OFF.
		 */
		conn->dpms = DRM_MODE_DPMS_OFF;

		/*
		 * If the connector has been disconnected during suspend,
		 * disconnect it from the encoder and leave it off. We'll notify
		 * userspace at the end.
		 */
		if (conn->funcs->dpms)
			conn->funcs->dpms(conn, desired_mode);
	}
	drm_modeset_unlock_all(drm);

	drm_kms_helper_poll_enable(drm);

	DRM_INFO("mtk_drm_sys_resume\n");
	return 0;
}

SIMPLE_DEV_PM_OPS(mtk_drm_pm_ops, mtk_drm_sys_suspend, mtk_drm_sys_resume);
#endif

static const struct of_device_id mtk_drm_of_ids[] = {
	{ .compatible = "mediatek,mt8173-disp", },
	{ }
};

static struct platform_driver mtk_drm_platform_driver = {
	.probe	= mtk_drm_probe,
	.remove	= mtk_drm_remove,
	.driver	= {
		.name	= "mediatek-drm",
		.of_match_table = mtk_drm_of_ids,
#ifdef CONFIG_PM_SLEEP
		.pm     = &mtk_drm_pm_ops,
#endif
	},
};

static int __init mtk_drm_init(void)
{
	int ret;

	ret = platform_driver_register(&mtk_drm_platform_driver);
	if (ret < 0) {
		pr_err("Failed to register DRM platform driver: %d\n", ret);
		goto err;
	}

	ret = platform_driver_register(&mtk_disp_ovl_driver);
	if (ret < 0) {
		pr_err("Failed to register OVL platform driver: %d\n", ret);
		goto drm_err;
	}

	ret = platform_driver_register(&mtk_dsi_driver);
	if (ret < 0) {
		pr_err("Failed to register DSI platform driver: %d\n!", ret);
		goto disp_ovl_err;
	}

	ret = platform_driver_register(&mtk_mipi_tx_driver);
	if (ret < 0) {
		pr_err("Failed to register MIPI TX platform driver: %d\n!",
		       ret);
		goto dsi_err;
	}

	ret = platform_driver_register(&mtk_dpi_driver);
	if (ret < 0) {
		pr_err("Failed to register DPI platform driver: %d\n!", ret);
		goto mipi_tx_err;
	}

	return 0;

mipi_tx_err:
	platform_driver_unregister(&mtk_mipi_tx_driver);
dsi_err:
	platform_driver_unregister(&mtk_dsi_driver);
disp_ovl_err:
	platform_driver_unregister(&mtk_disp_ovl_driver);
drm_err:
	platform_driver_unregister(&mtk_drm_platform_driver);
err:
	return ret;
}

static void __exit mtk_drm_exit(void)
{
	platform_driver_unregister(&mtk_dpi_driver);
	platform_driver_unregister(&mtk_mipi_tx_driver);
	platform_driver_unregister(&mtk_dsi_driver);
	platform_driver_unregister(&mtk_disp_ovl_driver);
	platform_driver_unregister(&mtk_drm_platform_driver);
}

module_init(mtk_drm_init);
module_exit(mtk_drm_exit);

MODULE_AUTHOR("YT SHEN <yt.shen@mediatek.com>");
MODULE_DESCRIPTION("Mediatek SoC DRM driver");
MODULE_LICENSE("GPL v2");
