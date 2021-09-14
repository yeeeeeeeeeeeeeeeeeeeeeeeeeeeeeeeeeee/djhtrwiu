// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/types.h>
#include <linux/interrupt.h>
#include <linux/device.h>
#include <linux/cdev.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/remoteproc.h>
#include <linux/printk.h>
#include <linux/uaccess.h>
#include <linux/of_irq.h>
#include <linux/of.h>
#include <linux/of_platform.h>

/* internal headers */
#include "vpu_cmn.h"
#include "vpu_debug.h"
#include "vpu_loadimage.h"

/* Test code, should modify */
#include "apu.h"
#include "apu-config.h"
#include "apu-core.h"

#if 1
/* Reserve the original solution in case the later fails
 * on real system.
 */
#define VPU_NUM_MAX 2
#define VPU_DTS_NODE "mediatek,mt8192-vpu_core"

struct vpu_probe_info probe_info[VPU_NUM_MAX];

int vpu_set_init_info(struct mtk_apu *apu)
{
	int i;
	char node[32] = {0};
	struct vpu_probe_info *p;
	struct platform_device *pdev;
	struct device *dev;
	struct vpu_init_info *info;
	struct vpu_device *vd;
	struct vpu_misc *misc;
	struct device_link *sup_link;

	if (!apu || !apu->conf_buf) {
		vpu_cmd_debug("invalid argument: apu(%p) conf_buf(%p)\n",
			apu, apu->conf_buf);
		return -EINVAL;
	}

	info = (struct vpu_init_info *)
		get_apu_config_user_ptr(apu->conf_buf, VPU_INIT_INFO);

	for (i = 0; i < VPU_NUM_MAX; i++) {
		p = &probe_info[i];

		if (!p->np) {
			snprintf(node, sizeof(node), VPU_DTS_NODE"%d", i);
			p->np = of_find_compatible_node(NULL, NULL, node);

			if (!p->np)
				break;
		}

		if (p->bound)
			continue;

		pdev = of_find_device_by_node(p->np);

		if (!pdev) {
			vpu_cmd_debug("vpu pdev%d failed\n", i);
			return -EINVAL;
		}

		dev = &(pdev->dev);
		sup_link = device_link_add(apu->dev, dev,
					   DL_FLAG_AUTOREMOVE_CONSUMER);
		if (sup_link->supplier->links.status != DL_DEV_DRIVER_BOUND) {
			pr_err(" vpu links.status = %d\n", sup_link->supplier->links.status);
			return -EPROBE_DEFER;
		}

		vd = (struct vpu_device *)platform_get_drvdata(pdev);
		info->algo_info_ptr[2 * i] = vd->iova_algo_info.m.pa;
		info->algo_info_ptr[2 * i + 1] = vd->iova_preload_info.m.pa;
		info->rst_vec[i]   = vd->iova_reset.addr;
		info->dmem_addr[i] = vd->dmem.res->start;
		info->imem_addr[i] = vd->imem.res->start;
		info->iram_addr[i] = vd->iova_iram.addr;
		info->cmd_addr[i]  = vd->iova_cmd.m.pa;
		info->log_addr[i]  = vd->iova_work.m.pa;
		info->log_size[i]  = vd->iova_work.m.length;
		p->bound = 1;
	}

	info->vpu_num = i;

	if (!info->cfg_addr) {
		misc = (void *)vpu_drv->iova_cfg.m.va;
		memset(misc, 0, sizeof(*misc));
		misc->ulog_lv = 0x3;
		misc->pwr_off_delay = VPU_PWR_OFF_LATENCY;
		vpu_iova_sync_for_device(vd->dev, &vpu_drv->iova_cfg);
		info->cfg_addr = vpu_drv->iova_cfg.addr;
		info->cfg_size = vpu_drv->iova_cfg.size;
	}
	return 0;
}
#else
int vpu_set_init_info(struct mtk_apu *apu)
{
	struct device_node *np;
	struct platform_device *pdev;
	struct device *dev;
	struct vpu_init_info *info;
	struct vpu_device *vd;
	uint32_t vpu_num = 0;
	bool ret;

	if (!apu) {
		vpu_cmd_debug("invalid argument: apu\n");
		return -EINVAL;
	}
	if (!(apu->conf_buf)) {
		vpu_cmd_debug("invalid argument: apu->conf_buf\n");
		return -EINVAL;
	}

	info = &(apu->conf_buf->st_vpu_init_info);
	memset((void *)info, 0, sizeof(struct vpu_init_info));

	np = of_find_compatible_node(NULL, NULL, "mediatek,vpu_core0");
	if (!np)
		return 0;

	np = of_find_compatible_node(NULL, NULL, "mediatek,vpu_core1");
	if (!np)
		vpu_num = 1;
	else {
		np = of_find_compatible_node(NULL, NULL, "mediatek,vpu_core2");
		vpu_cmd_debug("[VPU]5\n");
		if (!np)
			vpu_num = 2;
		else
			vpu_num = 3;
	}

	np = of_find_compatible_node(NULL, NULL, "mediatek,vpu_core0");
	pdev = of_find_device_by_node(np);
	if (!pdev) {
		vpu_cmd_debug("vpu pdev0 failed\n");
		return -EINVAL;
	}
	dev = &(pdev->dev);
	device_lock(dev);
	ret = device_is_bound(dev);
	device_unlock(dev);
	if (true != ret)
		return -EPROBE_DEFER;

	if (vpu_num > 1) {
		np = of_find_compatible_node(NULL, NULL, "mediatek,vpu_core1");
		pdev = of_find_device_by_node(np);
		if (!pdev) {
			vpu_cmd_debug("vpu pdev1 failed\n");
			return -EINVAL;
		}
		dev = &(pdev->dev);
		device_lock(dev);
		ret = device_is_bound(dev);
		device_unlock(dev);
		if (true != ret)
			return -EPROBE_DEFER;
	}

	if (vpu_num > 2) {
		np = of_find_compatible_node(NULL, NULL, "mediatek,vpu_core2");
		pdev = of_find_device_by_node(np);
		if (!pdev) {
			vpu_cmd_debug("vpu pdev2 failed\n");
			return -EINVAL;
		}
		dev = &(pdev->dev);
		device_lock(dev);
		ret = device_is_bound(dev);
		device_unlock(dev);
		if (true != ret)
			return -EPROBE_DEFER;
	}

	info->vpu_num = vpu_num;

	np = of_find_compatible_node(NULL, NULL, "mediatek,vpu_core0");
	pdev = of_find_device_by_node(np);
	vd = (struct vpu_device *)platform_get_drvdata(pdev);
	info->algo_info_ptr[0] = vd->iova_algo_info.m.pa;
	info->algo_info_ptr[1] = vd->iova_preload_info.m.pa;
	info->rst_vec[0]       = vd->iova_reset.addr;
	info->dmem_addr[0]     = vd->dmem.res->start;
	info->imem_addr[0]     = vd->imem.res->start;
	info->iram_addr[0]     = vd->iova_iram.addr;
	info->cmd_addr[0]      = vd->iova_cmd.m.pa;
	info->log_addr[0]      = vd->iova_work.m.pa + VPU_LOG_OFFSET;
	info->log_size[0]      = vd->iova_work.m.length;

	if (vpu_num > 1) {
		np = of_find_compatible_node(NULL, NULL, "mediatek,vpu_core1");
		pdev = of_find_device_by_node(np);
		vd = (struct vpu_device *)platform_get_drvdata(pdev);
		info->algo_info_ptr[2] = vd->iova_algo_info.m.pa;
		info->algo_info_ptr[3] = vd->iova_preload_info.m.pa;
		info->rst_vec[1]   = vd->iova_reset.addr;
		info->dmem_addr[1] = vd->dmem.res->start;
		info->imem_addr[1] = vd->imem.res->start;
		info->iram_addr[1] = vd->iova_iram.addr;
		info->cmd_addr[1]  = vd->iova_cmd.m.pa;
		info->log_addr[1]  = vd->iova_work.m.pa + VPU_LOG_OFFSET;
		info->log_size[1]  = vd->iova_work.m.length;
	}

	if (vpu_num > 2) {
		np = of_find_compatible_node(NULL, NULL, "mediatek,vpu_core2");
		pdev = of_find_device_by_node(np);
		vd = (struct vpu_device *)platform_get_drvdata(pdev);
		info->algo_info_ptr[4] = vd->iova_algo_info.m.pa;
		info->algo_info_ptr[5] = vd->iova_preload_info.m.pa;
		info->rst_vec[2]   = vd->iova_reset.addr;
		info->dmem_addr[2] = vd->dmem.res->start;
		info->imem_addr[2] = vd->imem.res->start;
		info->iram_addr[2] = vd->iova_iram.addr;
		info->cmd_addr[2]  = vd->iova_cmd.m.pa;
		info->log_addr[2]  = vd->iova_work.m.pa + VPU_LOG_OFFSET;
		info->log_size[2]  = vd->iova_work.m.length;
	}

	return 0;
}
#endif
EXPORT_SYMBOL(vpu_set_init_info);

int vpu_init_info_remove(struct mtk_apu *apu)
{
	int i;
	struct vpu_probe_info *p;

	for (i = 0; i < VPU_NUM_MAX; i++) {
		p = &probe_info[i];
		p->bound = 0;
	}
	return 0;
}
EXPORT_SYMBOL(vpu_init_info_remove);

static struct vpu_device *vpu_alloc(struct platform_device *pdev)
{
	struct vpu_device *vd;

	vd = kzalloc(sizeof(struct vpu_device), GFP_KERNEL);
	return vd;
}

static void vpu_free(struct platform_device *pdev)
{
	struct vpu_device *vd = platform_get_drvdata(pdev);

	kfree(vd);
	platform_set_drvdata(pdev, NULL);
}

struct vpu_driver *vpu_drv;

void vpu_drv_release(struct kref *ref)
{
	vpu_mem_exit();
	vpu_drv_debug("%s:\n", __func__);
	kfree(vpu_drv);
	vpu_drv = NULL;
}

void vpu_drv_put(void)
{
	if (!vpu_drv)
		return;

	if (vpu_drv->wq) {
		flush_workqueue(vpu_drv->wq);
		destroy_workqueue(vpu_drv->wq);
		vpu_drv->wq = NULL;
	}

	vpu_drv_debug("%s:\n", __func__);
	kref_put(&vpu_drv->ref, vpu_drv_release);
}

void vpu_drv_get(void)
{
	kref_get(&vpu_drv->ref);
}

static int vpu_init_bin(void)
{
	struct device_node *node;
	uint32_t phy_addr;
	uint32_t phy_size;
	uint32_t bin_head_ofs;
	uint32_t bin_preload_ofs;

	/* skip, if vpu firmware had ready been mapped */
	if (vpu_drv && vpu_drv->bin_va)
		return 0;

	node = of_find_compatible_node(NULL, NULL, VPU_DTS_NODE"0");
	probe_info[0].np = node;

	if (of_property_read_u32(node, "bin-phy-addr", &phy_addr) ||
		of_property_read_u32(node, "bin-size", &phy_size) ||
		of_property_read_u32(node, "img-head", &bin_head_ofs) ||
		of_property_read_u32(node, "pre-bin", &bin_preload_ofs)) {
		pr_info("%s: unable to get vpu firmware.\n", __func__);
		//return -ENODEV;
		vpu_drv->vpu_load_image = true;
		return 0;
	}

	/* map vpu firmware to kernel virtual address */
	vpu_drv->bin_va = ioremap_wc(phy_addr, phy_size);
	vpu_drv->bin_pa = phy_addr;
	vpu_drv->bin_size = phy_size;

	vpu_drv->bin_head_ofs = bin_head_ofs;
	vpu_drv->bin_preload_ofs = bin_preload_ofs;

	pr_info("%s: mapped vpu firmware: pa: 0x%lx, size: 0x%x, kva: 0x%lx, header: 0x%x, preload:0x%x\n",
		__func__, vpu_drv->bin_pa, vpu_drv->bin_size,
		(unsigned long)vpu_drv->bin_va,
		vpu_drv->bin_head_ofs, vpu_drv->bin_preload_ofs);

	return 0;
}

static void vpu_shared_release(struct kref *ref)
{
	vpu_drv_debug("%s:\n", __func__);

	if (vpu_drv->mva_algo) {
		vpu_iova_free(vpu_drv->iova_dev, &vpu_drv->iova_algo);
		vpu_drv->mva_algo = 0;
	}

	if (vpu_drv->mva_cfg) {
		vpu_iova_free(vpu_drv->iova_dev, &vpu_drv->iova_cfg);
		vpu_drv->mva_cfg = 0;
	}
}

static int vpu_shared_put(struct platform_device *pdev,
	struct vpu_device *vd)
{
	vpu_drv->iova_dev = &pdev->dev;
	kref_put(&vpu_drv->iova_ref, vpu_shared_release);
	return 0;
}

static int vpu_shared_get(struct platform_device *pdev,
	struct vpu_device *vd)
{
	dma_addr_t iova = 0;

	if (vpu_drv->mva_algo) {
		kref_get(&vpu_drv->iova_ref);
		return 0;
	}

	kref_init(&vpu_drv->iova_ref);

	if (!vpu_drv->mva_algo) {
		/*if (vpu_iova_dts(pdev, "algo", &vpu_drv->iova_algo))
			goto error;*/
		iova = vpu_iova_alloc(pdev, &vpu_drv->iova_algo);
		if (!iova)
			goto error;
		vpu_drv->mva_algo = iova;
		vpu_drv->iova_algo.addr = iova;
	}

	if (!vpu_drv->mva_cfg) {
		vpu_drv->iova_cfg.bin = VPU_MEM_ALLOC;
		vpu_drv->iova_cfg.size = __ALIGN_KERNEL(sizeof(struct vpu_misc),
			0x1000);
		iova = vpu_iova_alloc(pdev, &vpu_drv->iova_cfg);
		if (!iova)
			goto error;
		vpu_drv->mva_cfg = iova;
		vpu_drv->iova_cfg.addr = iova;
	}

	return 0;

error:
	vpu_shared_put(pdev, vd);
	return -ENOMEM;
}

static int vpu_exit_dev_mem(struct platform_device *pdev,
	struct vpu_device *vd)
{
	vpu_iova_free(&pdev->dev, &vd->iova_reset);
	vpu_iova_free(&pdev->dev, &vd->iova_main);
	vpu_iova_free(&pdev->dev, &vd->iova_kernel);
	vpu_iova_free(&pdev->dev, &vd->iova_work);
	vpu_iova_free(&pdev->dev, &vd->iova_iram);
	vpu_iova_free(&pdev->dev, &vd->iova_cmd);
	vpu_shared_put(pdev, vd);

	return 0;
}

static int vpu_iomem_dts(struct platform_device *pdev,
	const char *name, int i, struct vpu_iomem *m)
{
	if (!m)
		return 0;

	m->res = platform_get_resource(pdev, IORESOURCE_MEM, i);

	if (!m->res) {
		dev_info(&pdev->dev, "unable to get resource: %s\n", name);
		return -ENODEV;
	}

	m->m = devm_ioremap_resource(&pdev->dev, m->res);

	if (!m->m) {
		dev_info(&pdev->dev, "unable to map iomem: %s\n", name);
		return -ENODEV;
	}

	dev_info(&pdev->dev, "mapped %s: 0x%lx: 0x%lx ~ 0x%lx\n", name,
		(unsigned long)m->m,
		(unsigned long)m->res->start,
		(unsigned long)m->res->end);

	return 0;
}

static int vpu_init_dev_mem(struct platform_device *pdev,
	struct vpu_device *vd)
{
	struct resource *res;
	dma_addr_t iova = 0;
	int ret = 0;

	/* registers */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);

	if (vpu_iomem_dts(pdev, "reg", 0, &vd->reg) ||
		vpu_iomem_dts(pdev, "dmem", 1, &vd->dmem) ||
		vpu_iomem_dts(pdev, "imem", 2, &vd->imem) ||
		vpu_iomem_dts(pdev, "dbg", 3, &vd->dbg)) {
		goto error;
	}

	/* iova */
	if (vpu_iova_dts(pdev, "reset-vector", &vd->iova_reset) ||
		vpu_iova_dts(pdev, "main-prog", &vd->iova_main) ||
		vpu_iova_dts(pdev, "kernel-lib", &vd->iova_kernel) ||
		//vpu_iova_dts(pdev, "iram-data", &vd->iova_iram) ||
		vpu_iova_dts(pdev, "work-buf", &vd->iova_work)) {
		goto error;
	}

	if (vd->iova_work.size < (VPU_LOG_OFFSET))
		goto error;

	vd->wb_log_size = vd->iova_work.size;
	vd->wb_log_data = vd->wb_log_size - VPU_LOG_OFFSET;

	ret = vpu_shared_get(pdev, vd);
	if (ret)
		goto error;
	iova = vpu_iova_alloc(pdev, &vd->iova_reset);
	if (!iova)
		goto error;
	iova = vpu_iova_alloc(pdev, &vd->iova_main);
	if (!iova)
		goto error;

	iova = vpu_iova_alloc(pdev, &vd->iova_kernel);
	if (!iova)
		goto error;

	iova = vpu_iova_alloc(pdev, &vd->iova_work);
	if (!iova)
		goto error;

	iova = vpu_iova_alloc(pdev, &vd->iova_iram);
	vd->mva_iram = iova;
	vd->iova_iram.addr = iova;

	return 0;
error:
	return -ENOMEM;
}

static int vpu_init_dev_plat(struct platform_device *pdev,
	struct vpu_device *vd)
{
	int ret = 0;
	mutex_lock(&vpu_drv->lock);
	ret = vpu_mem_init();
	mutex_unlock(&vpu_drv->lock);
	return ret;
}

static int vpu_probe(struct platform_device *pdev)
{
	struct vpu_device *vd;
	int ret;

	vd = vpu_alloc(pdev);
	if (!vd)
		return -ENOMEM;

	vd->dev = &pdev->dev;
	platform_set_drvdata(pdev, vd);

	if (of_property_read_u32(pdev->dev.of_node, "id", &vd->id)) {
		dev_info(&pdev->dev, "unable to get core id from dts\n");
		ret = -ENODEV;
		goto out;
	}

	vd->pd.dev_type = (VPU0 + vd->id);
	vd->pd.dev_core = vd->id;

#if 0
	ret = apu_power_device_register(vd->pd.dev_type, pdev);
	if (ret)
		dev_info(&pdev->dev, "vpu%d apu_power_device_register: %d\n",
							vd->pd.dev_type, ret);
#endif
	snprintf(vd->name, sizeof(vd->name), "vpu%d", vd->id);

	if (list_empty(&vpu_drv->devs) && vd->id != 0) {
		ret = -EPROBE_DEFER;
		if (ret){
			pr_info("%s: wait for vpu_core0 %d\n", __func__, ret);
			goto out;
		}
	}
	if (vpu_drv->vpu_load_image) {
		ret = vpu_lk(vd, pdev);
		if (ret){
			pr_info("%s: probe_error: vpu_load_image with error %d\n", __func__, ret);
			goto out;
		}
	}

	ret = vpu_init_dev_plat(pdev, vd);
	if (ret)
		goto out;

	/* put efuse judgement at beginning */
	if (vpu_is_disabled(vd)) {
		ret = -ENODEV;
		vd->state = VS_DISALBED;
		goto out;
	} else {
		vd->state = VS_DOWN;
	}

	/* allocate resources */
	ret = vpu_init_dev_mem(pdev, vd);
	if (ret)
		goto free;

	/* cmd buffer initialization */
	ret = vpu_alloc_cmd(pdev, vd);
	if (ret)
		goto free;

	/* device algo initialization */
	ret = vpu_init_dev_algo(pdev, vd);
	if (ret)
		goto free;

	/* register debugfs nodes */
	ret = vpu_init_dev_debug(pdev, vd);
	if (ret)
		goto free;

	/* add to vd list */
	mutex_lock(&vpu_drv->lock);
	vpu_drv_get();
	list_add_tail(&vd->list, &vpu_drv->devs);
	mutex_unlock(&vpu_drv->lock);

	dev_info(&pdev->dev, "%s: succeed\n", __func__);
	return 0;

	// TODO: add error handling free algo
free:
	vpu_exit_dev_mem(pdev, vd);
out:
	vpu_free(pdev);
	dev_info(&pdev->dev, "%s: failed\n", __func__);
	return ret;
}

static int vpu_remove(struct platform_device *pdev)
{
	struct vpu_device *vd = platform_get_drvdata(pdev);

#if 0
	apu_power_device_unregister(vd->pd.dev_type, pdev);
#endif
	vpu_exit_dev_debug(pdev, vd);
	vpu_exit_dev_algo(pdev, vd);
	vpu_exit_dev_mem(pdev, vd);
	vpu_free(pdev);
	vpu_drv_put();

	return 0;
}

static const struct of_device_id vpu_of_ids[] = {
	{.compatible = VPU_DTS_NODE"0",},
	{.compatible = VPU_DTS_NODE"1",},
	{}
};

static struct platform_driver vpu_plat_drv = {
	.probe   = vpu_probe,
	.remove  = vpu_remove,
	.driver  = {
	.name = "vpu",
	.owner = THIS_MODULE,
	.of_match_table = vpu_of_ids,
	}
};

static int __init vpu_init(void)
{
	int ret;

	vpu_drv = kzalloc(sizeof(struct vpu_driver), GFP_KERNEL);

	if (!vpu_drv)
		return -ENOMEM;

	kref_init(&vpu_drv->ref);

	ret = vpu_init_bin();
	if (ret)
		goto error_out;

	vpu_init_debug();

	INIT_LIST_HEAD(&vpu_drv->devs);
	mutex_init(&vpu_drv->lock);

	vpu_drv->mva_algo = 0;
	vpu_drv->mva_cfg = 0;
	vpu_drv->wq = create_workqueue("vpu_wq");

	ret = platform_driver_register(&vpu_plat_drv);

	return ret;

error_out:
	kfree(vpu_drv);
	vpu_drv = NULL;
	return ret;
}

static void __exit vpu_exit(void)
{
	struct vpu_device *vd;
	struct list_head *ptr, *tmp;

	/* notify all devices that we are going to be removed
	 *  wait and stop all on-going requests
	 **/
	mutex_lock(&vpu_drv->lock);
	list_for_each_safe(ptr, tmp, &vpu_drv->devs) {
		vd = list_entry(ptr, struct vpu_device, list);
		list_del(ptr);
		vd->state = VS_REMOVING;
	}
	mutex_unlock(&vpu_drv->lock);

	vpu_exit_debug();

	if (vpu_drv) {
		vpu_drv_debug("%s: iounmap\n", __func__);
		if (vpu_drv->bin_va) {
			iounmap(vpu_drv->bin_va);
			vpu_drv->bin_va = NULL;
		}

		vpu_drv_put();
	}

	vpu_drv_debug("%s: platform_driver_unregister\n", __func__);
	platform_driver_unregister(&vpu_plat_drv);
}

module_init(vpu_init);
module_exit(vpu_exit);
MODULE_DESCRIPTION("Mediatek VPU Driver");
MODULE_LICENSE("GPL");

