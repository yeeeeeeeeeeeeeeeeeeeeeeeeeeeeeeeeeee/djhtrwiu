// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2016 MediaTek Inc.
 * Author: Ming Hsiu Tsai <minghsiu.tsai@mediatek.com>
 */

#include <linux/clk.h>
#include <linux/component.h>
#include <linux/device.h>
#include <linux/module.h>
#include <linux/of_address.h>
#include <linux/of_device.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>

#include "mtk_mdp_comp.h"
#include "mtk_mdp_core.h"

static const struct of_device_id mtk_mdp_comp_driver_dt_match[] = {
	{
		.compatible = "mediatek,mt8173-mdp-rdma",
		.data = (void *)MTK_MDP_RDMA
	}, {
		.compatible = "mediatek,mt8173-mdp-rsz",
		.data = (void *)MTK_MDP_RSZ
	}, {
		.compatible = "mediatek,mt8173-mdp-wdma",
		.data = (void *)MTK_MDP_WDMA
	}, {
		.compatible = "mediatek,mt8173-mdp-wrot",
		.data = (void *)MTK_MDP_WROT
	},
	{ },
};
MODULE_DEVICE_TABLE(of, mtk_mdp_comp_driver_dt_match);

static const char * const mtk_mdp_comp_stem[MTK_MDP_COMP_TYPE_MAX] = {
	"mdp-rdma",
	"mdp-rsz",
	"mdp-wdma",
	"mdp-wrot",
};

struct mtk_mdp_comp_match {
	enum mtk_mdp_comp_type type;
	int alias_id;
};

static const struct mtk_mdp_comp_match mtk_mdp_matches[MTK_MDP_COMP_ID_MAX] = {
	{ MTK_MDP_RDMA,	0 },
	{ MTK_MDP_RDMA,	1 },
	{ MTK_MDP_RSZ,	0 },
	{ MTK_MDP_RSZ,	1 },
	{ MTK_MDP_RSZ,	2 },
	{ MTK_MDP_WDMA,	0 },
	{ MTK_MDP_WROT,	0 },
	{ MTK_MDP_WROT,	1 },
};

int mtk_mdp_comp_get_id(struct device *dev, struct device_node *node,
			enum mtk_mdp_comp_type comp_type)
{
	int id = of_alias_get_id(node, mtk_mdp_comp_stem[comp_type]);
	int i;

	for (i = 0; i < ARRAY_SIZE(mtk_mdp_matches); i++) {
		if (comp_type == mtk_mdp_matches[i].type &&
		    id == mtk_mdp_matches[i].alias_id)
			return i;
	}

	dev_err(dev, "Failed to get id. type: %d, id: %d\n", comp_type, id);

	return -EINVAL;
}

void mtk_mdp_comp_clock_on(struct device *dev, struct mtk_mdp_comp *comp)
{
	int i, err;

	dev_info(dev, "%s(%s)\n", __func__, dev_name(comp->dev));
	if (dev != comp->dev) {
		err = pm_runtime_get_sync(comp->dev);

		if (err < 0)
			dev_err(comp->dev,
				"failed to runtime get, err %d. type:%d id:%d\n",
				err, comp->type, comp->id);
	}

	for (i = 0; i < ARRAY_SIZE(comp->clk); i++) {
		if (IS_ERR(comp->clk[i]))
			continue;
		err = clk_prepare_enable(comp->clk[i]);
		if (err)
			dev_err(dev,
			"failed to enable clock, err %d. type:%d id:%d i:%d\n",
				err, comp->type, comp->id, i);
	}
}

void mtk_mdp_comp_clock_off(struct device *dev, struct mtk_mdp_comp *comp)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(comp->clk); i++) {
		if (IS_ERR(comp->clk[i]))
			continue;
		clk_disable_unprepare(comp->clk[i]);
	}

	dev_info(dev, "%s(%s)\n", __func__, dev_name(comp->dev));
	if (dev != comp->dev) {
		pm_runtime_put(comp->dev);
	}
}

int mtk_mdp_comp_init(struct device *dev, struct device_node *node,
		      struct mtk_mdp_comp *comp, enum mtk_mdp_comp_id comp_id)
{
	struct platform_device *pdev;
	int i;

	if (comp_id < 0 || comp_id >= MTK_MDP_COMP_ID_MAX) {
		dev_err(dev, "Invalid comp_id %d\n", comp_id);
		return -EINVAL;
	}

	comp->dev_node = of_node_get(node);
	comp->id = comp_id;
	comp->type = mtk_mdp_matches[comp_id].type;
	comp->regs = of_iomap(node, 0);

	for (i = 0; i < ARRAY_SIZE(comp->clk); i++) {
		comp->clk[i] = of_clk_get(node, i);

		/* Only RDMA needs two clocks */
		if (comp->type != MTK_MDP_RDMA)
			break;
	}

	pdev = of_find_device_by_node(node);
	if (!pdev) {
		dev_warn(dev, "Unable to find comp device %s\n",
			node->full_name);
		of_node_put(node);
		return -EPROBE_DEFER;
	}
	comp->dev = &pdev->dev;

	return 0;
}

void mtk_mdp_comp_deinit(struct device *dev, struct mtk_mdp_comp *comp)
{
	of_node_put(comp->dev_node);
}

static int mtk_mdp_comp_bind(struct device *dev, struct device *master,
			void *data)
{
	struct mtk_mdp_comp *comp;
	int comp_id;
	enum mtk_mdp_comp_type comp_type;
	struct mtk_mdp_dev *mdp;
	struct device_node *node;
	int status;
	const struct of_device_id *of_id;

	dev_info(dev, "%s() dev=%p master=%p data=%p\n", __func__, dev, master, data);
	mdp = data;
	dev_info(dev, "%s: mdp=%p\n", __func__, mdp);

	node = dev->of_node;
	of_id = of_match_node(mtk_mdp_comp_driver_dt_match, node);
	if (!of_id) {
		dev_info(dev, "%s: could not match node in table\n", __func__);
		return -ENODEV;
	}

	comp_type = (enum mtk_mdp_comp_type)of_id->data;
	dev_info(dev, "setting up component %s (%s) type=%d\n",
		 node->name, node->full_name, comp_type);
	comp_id = mtk_mdp_comp_get_id(dev, node, comp_type);
	if (comp_id < 0) {
		dev_warn(dev, "unknown component %pOF\n",
			 node);
		return -ENODEV;
	}

	comp = devm_kzalloc(dev, sizeof(*comp), GFP_KERNEL);
	if (!comp) {
		return -ENOMEM;
	}
	status = mtk_mdp_comp_init(dev, node, comp, comp_id);
	if (status) {
		dev_err(dev, "could not init mdp component\n");
		return status;
	}
	dev_set_drvdata(dev, comp);

	status = mtk_mdp_register_component(mdp, comp, comp_id);
	if (status) {
		dev_err(dev, "mdp component %s already registered\n",
			node->full_name);
		return status;
	}

	pm_runtime_enable(dev);

	return 0;
}

static void mtk_mdp_comp_unbind(struct device *dev, struct device *master,
			   void *data)
{
	struct mtk_mdp_comp *comp;
	struct mtk_mdp_dev *mdp;
	int status;

	dev_info(dev, "%s()\n", __func__);
	mdp = data;
	comp = dev_get_drvdata(dev);
	pm_runtime_disable(dev);
	status = mtk_mdp_unregister_component(mdp, comp);
	if (status)
		dev_err(dev, "error unregistering component: %d\n", status);
	mtk_mdp_comp_deinit(dev, comp);
}

static const struct component_ops mtk_mdp_component_ops = {
	.bind   = mtk_mdp_comp_bind,
	.unbind = mtk_mdp_comp_unbind,
};

static int mtk_mdp_comp_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *vpu_node;
	int ret;

	dev_info(dev, "%s()\n", __func__);

	vpu_node = of_parse_phandle(dev->of_node, "mediatek,vpu", 0);
	if (vpu_node) {
		dev_info(dev, "vpu node found, not probing\n");
		return -ENODEV;
	}

	ret = component_add(dev, &mtk_mdp_component_ops);
	if (ret)
		dev_err(dev, "Failed to add component: %d\n", ret);
	return ret;
}

static int mtk_mdp_comp_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;

	dev_info(dev, "%s()\n", __func__);
	component_del(dev, &mtk_mdp_component_ops);
	return 0;
}

struct platform_driver mtk_mdp_component_driver = {
	.probe          = mtk_mdp_comp_probe,
	.remove         = mtk_mdp_comp_remove,
	.driver         = {
		.name   = "mediatek-mdp-comp",
		.owner  = THIS_MODULE,
		.of_match_table = mtk_mdp_comp_driver_dt_match,
	},
};
