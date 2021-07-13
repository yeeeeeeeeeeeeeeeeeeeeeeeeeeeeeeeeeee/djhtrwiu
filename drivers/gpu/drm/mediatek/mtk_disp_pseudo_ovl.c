// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <drm/drm_fourcc.h>
#include <linux/clk.h>
#include <linux/component.h>
#include <linux/of_device.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/soc/mediatek/mtk-cmdq.h>

#include "mtk_drm_drv.h"
#include "mtk_drm_crtc.h"
#include "mtk_drm_ddp_comp.h"
#include "mtk_mdp_rdma.h"
#include "mtk_ethdr.h"

#define DISP_MERGE_ENABLE	0x0
	#define MERGE_ENABLE BIT(0)
#define DISP_MERGE_CFG_0	0x10
#define DISP_MERGE_CFG_1	0x14
#define DISP_MERGE_CFG_4	0x20
#define DISP_MERGE_CFG_5	0x24
#define DISP_MERGE_CFG_10	0x38
	#define CFG_10_NO_SWAP 0
#define DISP_MERGE_CFG_12	0x40
	#define CFG12_10_10_1PI_2PO_BUF_MODE 6
	#define CFG12_11_10_1PI_2PO_MERGE 18
#define DISP_MERGE_CFG_24	0x70
#define DISP_MERGE_CFG_25	0x74
#define DISP_MERGE_CFG_26	0x78
#define DISP_MERGE_CFG_27	0x7c
#define DISP_MERGE_MUTE_0	0xf00

#define VDO1_CONFIG_SW0_RST_B 0x1d0
#define VDO1_CONFIG_MERGE0_ASYNC_CFG_WD 0xe30
#define VDO1_CONFIG_MERGE1_ASYNC_CFG_WD 0xe40
#define VDO1_CONFIG_MERGE2_ASYNC_CFG_WD 0xe50
#define VDO1_CONFIG_MERGE3_ASYNC_CFG_WD 0xe60

#define MTK_PSEUDO_OVL_SINGLE_PIPE_MAX_WIDTH 1920

enum mtk_pseudo_ovl_comp_type {
	PSEUDO_OVL_TYPE_RDMA = 0,
	PSEUDO_OVL_TYPE_MERGE,
	PSEUDO_OVL_TYPE_NUM,
};

enum mtk_pseudo_ovl_comp_id {
	PSEUDO_OVL_RDMA_BASE = 0,
	PSEUDO_OVL_MDP_RDMA0 = PSEUDO_OVL_RDMA_BASE,
	PSEUDO_OVL_MDP_RDMA1,
	PSEUDO_OVL_MDP_RDMA2,
	PSEUDO_OVL_MDP_RDMA3,
	PSEUDO_OVL_MDP_RDMA4,
	PSEUDO_OVL_MDP_RDMA5,
	PSEUDO_OVL_MDP_RDMA6,
	PSEUDO_OVL_MDP_RDMA7,
	PSEUDO_OVL_MERGE_BASE,
	PSEUDO_OVL_MERGE0 = PSEUDO_OVL_MERGE_BASE,
	PSEUDO_OVL_MERGE1,
	PSEUDO_OVL_MERGE2,
	PSEUDO_OVL_MERGE3,
	PSEUDO_OVL_ID_MAX
};

struct pseudo_ovl_data {
	unsigned int layer_nr;
	struct mtk_mdp_rdma_fifo fifo;
};

struct pseudo_ovl_comp_match {
	enum mtk_pseudo_ovl_comp_type type;
	int alias_id;
};

struct pseudo_ovl_merge_config {
	unsigned int fmt;
	unsigned int merge_mode;
	unsigned int in_w[2];
	unsigned int out_w[2];
	unsigned int in_h;
};

struct mtk_pseudo_ovl_comp {
	struct device *dev;
	struct clk *clks[2];
	struct cmdq_client_reg cmdq_base;
	void __iomem *regs;
};

struct mtk_disp_pseudo_ovl {
	struct mtk_pseudo_ovl_comp pseudo_ovl_comp[PSEUDO_OVL_ID_MAX];
	struct cmdq_client_reg top_cmdq_base;
	void __iomem *top_regs;
	const struct pseudo_ovl_data *data;
	struct device *next_dev;
};

static const char * const pseudo_ovl_comp_str[] = {
	"PSEUDO_OVL_MDP_RDMA0",
	"PSEUDO_OVL_MDP_RDMA1",
	"PSEUDO_OVL_MDP_RDMA2",
	"PSEUDO_OVL_MDP_RDMA3",
	"PSEUDO_OVL_MDP_RDMA4",
	"PSEUDO_OVL_MDP_RDMA5",
	"PSEUDO_OVL_MDP_RDMA6",
	"PSEUDO_OVL_MDP_RDMA7",
	"PSEUDO_OVL_MERGE0",
	"PSEUDO_OVL_MERGE1",
	"PSEUDO_OVL_MERGE2",
	"PSEUDO_OVL_MERGE3",
	"PSEUDO_OVL_ID_MAX"
};

static const char * const private_comp_stem[PSEUDO_OVL_TYPE_NUM] = {
	[PSEUDO_OVL_TYPE_RDMA] = "vdo1_rdma",
	[PSEUDO_OVL_TYPE_MERGE] = "merge",
};

static const struct pseudo_ovl_comp_match comp_matches[PSEUDO_OVL_ID_MAX] = {
	[PSEUDO_OVL_MDP_RDMA0] =	{ PSEUDO_OVL_TYPE_RDMA, 0 },
	[PSEUDO_OVL_MDP_RDMA1] =	{ PSEUDO_OVL_TYPE_RDMA, 1 },
	[PSEUDO_OVL_MDP_RDMA2] =	{ PSEUDO_OVL_TYPE_RDMA, 2 },
	[PSEUDO_OVL_MDP_RDMA3] =	{ PSEUDO_OVL_TYPE_RDMA, 3 },
	[PSEUDO_OVL_MDP_RDMA4] =	{ PSEUDO_OVL_TYPE_RDMA, 4 },
	[PSEUDO_OVL_MDP_RDMA5] =	{ PSEUDO_OVL_TYPE_RDMA, 5 },
	[PSEUDO_OVL_MDP_RDMA6] =	{ PSEUDO_OVL_TYPE_RDMA, 6 },
	[PSEUDO_OVL_MDP_RDMA7] =	{ PSEUDO_OVL_TYPE_RDMA, 7 },
	[PSEUDO_OVL_MERGE0] =	{ PSEUDO_OVL_TYPE_MERGE, 1 },
	[PSEUDO_OVL_MERGE1] =	{ PSEUDO_OVL_TYPE_MERGE, 2 },
	[PSEUDO_OVL_MERGE2] =	{ PSEUDO_OVL_TYPE_MERGE, 3 },
	[PSEUDO_OVL_MERGE3] =	{ PSEUDO_OVL_TYPE_MERGE, 4 },
};

static const unsigned int merge_async_offset[] = {
	VDO1_CONFIG_MERGE0_ASYNC_CFG_WD,
	VDO1_CONFIG_MERGE1_ASYNC_CFG_WD,
	VDO1_CONFIG_MERGE2_ASYNC_CFG_WD,
	VDO1_CONFIG_MERGE3_ASYNC_CFG_WD,
};

static const unsigned int merge_async_reset_bit[] = {
	BIT(25), BIT(26), BIT(27), BIT(28)};

static int mtk_pseudo_ovl_fifo_setting(struct mtk_disp_pseudo_ovl *pseudo_ovl,
				       struct cmdq_pkt *handle)
{
	struct mtk_pseudo_ovl_comp *rdma = NULL;
	const struct pseudo_ovl_data *data = pseudo_ovl->data;
	const struct mtk_mdp_rdma_fifo *fifo = &data->fifo;
	int i;

	for (i = PSEUDO_OVL_MDP_RDMA0; i <= PSEUDO_OVL_MDP_RDMA7; i++) {
		rdma = &pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_RDMA_BASE + i];
		mtk_mdp_rdma_fifo_config(rdma->regs, handle, &rdma->cmdq_base, fifo);
	}

	return 0;
}

static void mtk_pseudo_ovl_merge_config(struct mtk_pseudo_ovl_comp *comp,
					struct pseudo_ovl_merge_config *merge_cfg,
					struct cmdq_pkt *cmdq_pkt)
{
	switch (merge_cfg->merge_mode) {
	case 6:
		mtk_ddp_write_mask(cmdq_pkt, (merge_cfg->in_h << 16 | merge_cfg->in_w[0]),
				   &comp->cmdq_base, comp->regs, DISP_MERGE_CFG_0, ~0);
		mtk_ddp_write_mask(cmdq_pkt, (merge_cfg->in_h << 16 | merge_cfg->out_w[0]),
				   &comp->cmdq_base, comp->regs, DISP_MERGE_CFG_4, ~0);
		mtk_ddp_write_mask(cmdq_pkt, (merge_cfg->in_h << 16 | merge_cfg->in_w[0]),
				   &comp->cmdq_base, comp->regs, DISP_MERGE_CFG_24, ~0);
		mtk_ddp_write_mask(cmdq_pkt, (merge_cfg->in_h << 16 | merge_cfg->in_w[0]),
				   &comp->cmdq_base, comp->regs, DISP_MERGE_CFG_25, ~0);
		break;
	case 18:
		mtk_ddp_write_mask(cmdq_pkt, (merge_cfg->in_h << 16 | merge_cfg->in_w[0]),
				   &comp->cmdq_base, comp->regs, DISP_MERGE_CFG_0, ~0);
		mtk_ddp_write_mask(cmdq_pkt, (merge_cfg->in_h << 16 | merge_cfg->in_w[1]),
				   &comp->cmdq_base, comp->regs, DISP_MERGE_CFG_1, ~0);
		mtk_ddp_write_mask(cmdq_pkt, (merge_cfg->in_h << 16 | merge_cfg->out_w[0]),
				   &comp->cmdq_base, comp->regs, DISP_MERGE_CFG_4, ~0);
		mtk_ddp_write_mask(cmdq_pkt, (merge_cfg->in_h << 16 | merge_cfg->in_w[0]),
				   &comp->cmdq_base, comp->regs, DISP_MERGE_CFG_24, ~0);
		mtk_ddp_write_mask(cmdq_pkt, (merge_cfg->in_h << 16 | merge_cfg->in_w[1]),
				   &comp->cmdq_base, comp->regs, DISP_MERGE_CFG_25, ~0);
		mtk_ddp_write_mask(cmdq_pkt, (merge_cfg->in_h << 16 | merge_cfg->in_w[0]),
				   &comp->cmdq_base, comp->regs, DISP_MERGE_CFG_26, ~0);
		mtk_ddp_write_mask(cmdq_pkt, (merge_cfg->in_h << 16 | merge_cfg->in_w[1]),
				   &comp->cmdq_base, comp->regs, DISP_MERGE_CFG_27, ~0);
		break;
	default:
		mtk_ddp_write_mask(cmdq_pkt, (merge_cfg->in_h << 16 | merge_cfg->in_w[0]),
				   &comp->cmdq_base, comp->regs, DISP_MERGE_CFG_0, ~0);
		mtk_ddp_write_mask(cmdq_pkt, (merge_cfg->in_h << 16 | merge_cfg->in_w[1]),
				   &comp->cmdq_base, comp->regs, DISP_MERGE_CFG_1, ~0);
		mtk_ddp_write_mask(cmdq_pkt, (merge_cfg->in_h << 16 | merge_cfg->out_w[0]),
				   &comp->cmdq_base, comp->regs, DISP_MERGE_CFG_4, ~0);
		mtk_ddp_write_mask(cmdq_pkt, (merge_cfg->in_h << 16 | merge_cfg->out_w[1]),
				   &comp->cmdq_base, comp->regs, DISP_MERGE_CFG_5, ~0);
		break;
	}

	mtk_ddp_write_mask(cmdq_pkt, merge_cfg->merge_mode, &comp->cmdq_base,
			   comp->regs, DISP_MERGE_CFG_12, ~0);
	mtk_ddp_write_mask(cmdq_pkt, CFG_10_NO_SWAP, &comp->cmdq_base,
			   comp->regs, DISP_MERGE_CFG_10, ~0);
	mtk_ddp_write_mask(cmdq_pkt, 1, &comp->cmdq_base, comp->regs,
			   DISP_MERGE_ENABLE, ~0);
}

unsigned int mtk_pseudo_ovl_layer_nr(struct device *dev)
{
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(dev);

	return pseudo_ovl->data->layer_nr;
}

void mtk_pseudo_ovl_layer_config(struct device *dev, unsigned int idx,
				 struct mtk_plane_state *state,
				 struct cmdq_pkt *cmdq_pkt)
{
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(dev);
	struct mtk_plane_pending_state *pending = &state->pending;
	struct pseudo_ovl_merge_config merge_cfg = {0};
	struct mtk_mdp_rdma_cfg rdma_config = {0};
	struct mtk_pseudo_ovl_comp *rdma_l;
	struct mtk_pseudo_ovl_comp *rdma_r;
	struct mtk_pseudo_ovl_comp *merge;
	const struct drm_format_info *fmt_info = drm_format_info(pending->format);
	bool use_dual_pipe = false;

	dev_dbg(dev, "%s+ idx:%d, enable:%d, fmt:0x%x\n", __func__, idx,
		pending->enable, pending->format);
	dev_dbg(dev, "addr 0x%lx, fb w:%d, {%d,%d,%d,%d}\n",
		pending->addr, (pending->pitch / fmt_info->cpp[0]),
		pending->x, pending->y, pending->width, pending->height);

	rdma_l = &pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_RDMA_BASE + 2 * idx];
	rdma_r = &pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_RDMA_BASE + 2 * idx + 1];
	merge = &pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_MERGE_BASE + idx];

	if (!pending->enable) {
		mtk_ethdr_layer_off(pseudo_ovl->next_dev, idx, cmdq_pkt);
		mtk_ddp_write_mask(cmdq_pkt, 0x0, &merge->cmdq_base, merge->regs,
				   DISP_MERGE_ENABLE, 0x1);
		mtk_mdp_rdma_stop(rdma_l->regs, cmdq_pkt, &rdma_l->cmdq_base);
		mtk_mdp_rdma_stop(rdma_r->regs, cmdq_pkt, &rdma_r->cmdq_base);
		return;
	}

	if (pending->width > MTK_PSEUDO_OVL_SINGLE_PIPE_MAX_WIDTH)
		use_dual_pipe = true;

	merge_cfg.out_w[0] = pending->width;
	merge_cfg.in_h = pending->height;
	merge_cfg.fmt = pending->format;
	if (use_dual_pipe) {
		merge_cfg.merge_mode = CFG12_11_10_1PI_2PO_MERGE;
		merge_cfg.in_w[0] = (pending->width / 2) + ((pending->width / 2) % 2);
		merge_cfg.in_w[1] = (pending->width / 2) - ((pending->width / 2) % 2);
	} else {
		merge_cfg.merge_mode = CFG12_10_10_1PI_2PO_BUF_MODE;
		merge_cfg.in_w[0] = pending->width;
	}

	mtk_pseudo_ovl_merge_config(merge, &merge_cfg, cmdq_pkt);
	mtk_ddp_write_mask(cmdq_pkt, (pending->height << 16 | (pending->width / 2)),
			   &pseudo_ovl->top_cmdq_base, pseudo_ovl->top_regs,
			   merge_async_offset[idx], ~0);

	rdma_config.source_width = pending->pitch / fmt_info->cpp[0];
	rdma_config.csc_enable = fmt_info->is_yuv ? true : false;
	rdma_config.profile = RDMA_CSC_FULL709_TO_RGB;
	rdma_config.encode_type = RDMA_ENCODE_NONE;
	rdma_config.block_size = RDMA_BLOCK_NONE;
	rdma_config.width = merge_cfg.in_w[0];
	rdma_config.height = pending->height;
	rdma_config.addr0 = pending->addr;
	rdma_config.fmt = pending->format;
	mtk_mdp_rdma_config(rdma_l->regs, &rdma_config, cmdq_pkt, &rdma_l->cmdq_base);

	rdma_config.x_left = merge_cfg.in_w[0];
	rdma_config.width = merge_cfg.in_w[1];
	mtk_mdp_rdma_config(rdma_r->regs, &rdma_config, cmdq_pkt, &rdma_r->cmdq_base);

	mtk_ddp_write_mask(cmdq_pkt, 0x1, &merge->cmdq_base, merge->regs,
			   DISP_MERGE_ENABLE, 0x1);
	mtk_ddp_write_mask(cmdq_pkt, 0x0, &merge->cmdq_base, merge->regs,
			   DISP_MERGE_MUTE_0, 0x1);

	mtk_mdp_rdma_start(rdma_l->regs, cmdq_pkt, &rdma_l->cmdq_base);
	if (use_dual_pipe)
		mtk_mdp_rdma_start(rdma_r->regs, cmdq_pkt, &rdma_r->cmdq_base);
	else
		mtk_mdp_rdma_stop(rdma_r->regs, cmdq_pkt, &rdma_r->cmdq_base);

	mtk_ethdr_layer_config(pseudo_ovl->next_dev, idx, state, cmdq_pkt);
	mtk_ethdr_layer_on(pseudo_ovl->next_dev, idx, cmdq_pkt);
}

void mtk_pseudo_ovl_config(struct device *dev, unsigned int w, unsigned int h,
			   unsigned int vrefresh, unsigned int bpc,
			   struct cmdq_pkt *cmdq_pkt)
{
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(dev);

	dev_info(dev, "%s w:%d, h:%d\n", __func__, w, h);
	mtk_pseudo_ovl_fifo_setting(pseudo_ovl, cmdq_pkt);
}

void mtk_pseudo_ovl_start(struct device *dev)
{
}

void mtk_pseudo_ovl_stop(struct device *dev)
{
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(dev);
	struct mtk_pseudo_ovl_comp *rdma_l;
	struct mtk_pseudo_ovl_comp *rdma_r;
	struct mtk_pseudo_ovl_comp *merge;
	unsigned int reg;
	u32 i;

	for (i = 0; i < pseudo_ovl->data->layer_nr; i++) {
		rdma_l = &pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_RDMA_BASE + 2 * i];
		rdma_r = &pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_RDMA_BASE + 2 * i + 1];
		merge = &pseudo_ovl->pseudo_ovl_comp[PSEUDO_OVL_MERGE_BASE + i];

		mtk_mdp_rdma_stop(rdma_l->regs, NULL, &rdma_l->cmdq_base);
		mtk_mdp_rdma_stop(rdma_r->regs, NULL, &rdma_r->cmdq_base);

		reg = readl(merge->regs + DISP_MERGE_ENABLE);
		reg = reg & ~MERGE_ENABLE;
		writel_relaxed(reg, merge->regs + DISP_MERGE_ENABLE);

		mtk_ddp_write_mask(NULL, 0, &pseudo_ovl->top_cmdq_base,
				   pseudo_ovl->top_regs, VDO1_CONFIG_SW0_RST_B,
				   merge_async_reset_bit[i]);
		mtk_ddp_write_mask(NULL, merge_async_reset_bit[i],
				   &pseudo_ovl->top_cmdq_base,
				   pseudo_ovl->top_regs, VDO1_CONFIG_SW0_RST_B,
				   merge_async_reset_bit[i]);
	}
}

int mtk_pseudo_ovl_clk_enable(struct device *dev)
{
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(dev);
	struct mtk_pseudo_ovl_comp *comp;
	int ret;
	int i;
	int j;

	for (i = PSEUDO_OVL_MDP_RDMA0; i < PSEUDO_OVL_ID_MAX; i++) {
		comp = &pseudo_ovl->pseudo_ovl_comp[i];
		if (!comp->dev)
			continue;

		/* Need to power on for private rdma devices */
		if (i < PSEUDO_OVL_MERGE_BASE) {
			ret = pm_runtime_get_sync(comp->dev);
			if (ret < 0)
				dev_err(dev,
					"Failed to power on, err %d-%s\n",
					ret, pseudo_ovl_comp_str[i]);
		}

		for (j = 0; j < ARRAY_SIZE(comp->clks); j++) {
			if (IS_ERR(comp->clks[j]))
				break;

			ret = clk_prepare_enable(comp->clks[j]);
			if (ret)
				dev_err(dev,
					"Failed to enable clock %d, err %d-%s\n",
					i, ret, pseudo_ovl_comp_str[i]);
		}
	}

	return ret;
}

void mtk_pseudo_ovl_clk_disable(struct device *dev)
{
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(dev);
	struct mtk_pseudo_ovl_comp *comp;
	int ret;
	int i;
	int j;

	for (i = PSEUDO_OVL_MDP_RDMA0; i < PSEUDO_OVL_ID_MAX; i++) {
		comp = &pseudo_ovl->pseudo_ovl_comp[i];
		if (!comp->dev)
			continue;

		for (j = 0; i < ARRAY_SIZE(comp->clks); j++) {
			if (IS_ERR(comp->clks[j]))
				break;
			clk_disable_unprepare(comp->clks[j]);
		}

		/* Need to power off for private rdma devices */
		if (i < PSEUDO_OVL_MERGE_BASE) {
			ret = pm_runtime_put(comp->dev);
			if (ret < 0)
				dev_err(dev,
					"Failed to power off, err-%s\n",
					ret, pseudo_ovl_comp_str[i]);
		}
	}
}

static int mtk_disp_pseudo_ovl_bind(struct device *dev, struct device *master,
				    void *data)
{
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(dev);
	struct drm_device *drm_dev = data;
	struct mtk_drm_private *drm_private = drm_dev->dev_private;
	struct device *mmsys_dev = drm_private->mmsys_dev;

	pseudo_ovl->next_dev = mtk_drm_find_next_comp(drm_dev, dev);

	pseudo_ovl->top_regs = of_iomap(mmsys_dev->of_node, 0);
#if IS_REACHABLE(CONFIG_MTK_CMDQ)
	if (cmdq_dev_get_client_reg(mmsys_dev, &pseudo_ovl->top_cmdq_base, 0))
		dev_dbg(dev, "get mediatek,gce-client-reg fail!\n");
#endif

	return 0;
}

static void mtk_disp_pseudo_ovl_unbind(struct device *dev, struct device *master,
				       void *data)
{
}

static const struct component_ops mtk_disp_pseudo_ovl_component_ops = {
	.bind	= mtk_disp_pseudo_ovl_bind,
	.unbind = mtk_disp_pseudo_ovl_unbind,
};

static int pseudo_ovl_comp_get_id(struct device *dev, struct device_node *node,
				  enum mtk_pseudo_ovl_comp_type type)
{
	int alias_id = of_alias_get_id(node, private_comp_stem[type]);
	int ret;
	int i;

	for (i = 0; i < ARRAY_SIZE(comp_matches); i++)
		if (comp_matches[i].type == type &&
		    comp_matches[i].alias_id == alias_id)
			return i;

	dev_err(dev, "Failed to get id. type: %d, alias: %d\n", type, alias_id);
	return -EINVAL;
}

static int private_comp_init(struct device *dev, struct device_node *node,
			     struct mtk_pseudo_ovl_comp *comp,
			     enum mtk_pseudo_ovl_comp_id id)
{
	struct platform_device *comp_pdev;
	int ret;
	int i;

	if (id < 0 || id >= PSEUDO_OVL_ID_MAX) {
		dev_err(dev, "Invalid component id %d\n", id);
		return -EINVAL;
	}

	comp_pdev = of_find_device_by_node(node);
	if (!comp_pdev) {
		dev_warn(dev, "can't find platform device of node:%s\n",
			 node->name);
		return -ENODEV;
	}
	comp->dev = &comp_pdev->dev;
	comp->regs = of_iomap(node, 0);

	for (i = 0; i < ARRAY_SIZE(comp->clks); i++) {
		comp->clks[i] = of_clk_get(node, i);
		if (IS_ERR(comp->clks[i]))
			break;
	}

#if IS_REACHABLE(CONFIG_MTK_CMDQ)
	ret = cmdq_dev_get_client_reg(comp->dev, &comp->cmdq_base, 0);
	if (ret)
		dev_info(dev, "get mediatek,gce-client-reg fail!\n");
#endif

	if (id < PSEUDO_OVL_MERGE_BASE)
		pm_runtime_enable(comp->dev);

	dev_info(dev, "[DRM]regs:0x%p, node:%s\n", comp->regs, pseudo_ovl_comp_str[id]);

	return 0;
}

static int mtk_disp_pseudo_ovl_comp_probe(struct platform_device *pdev)
{
	return 0;
}

static int mtk_disp_pseudo_ovl_comp_remove(struct platform_device *pdev)
{
	return 0;
}

static const struct of_device_id mtk_pseudo_ovl_comp_dt_ids[] = {
	{
		.compatible = "mediatek,mt8195-vdo1-rdma",
		.data = (void *)PSEUDO_OVL_TYPE_RDMA,
	}, {
		.compatible = "mediatek,mt8195-vdo1-merge",
		.data = (void *)PSEUDO_OVL_TYPE_MERGE,
	},
	{},
};

static struct platform_driver mtk_disp_pseudo_ovl_comp_driver = {
	.probe		= mtk_disp_pseudo_ovl_comp_probe,
	.remove		= mtk_disp_pseudo_ovl_comp_remove,
	.driver = {
		.name	= "mediatek-disp-pseudo-ovl-comp",
		.owner	= THIS_MODULE,
		.of_match_table = mtk_pseudo_ovl_comp_dt_ids,
	},
};
module_platform_driver(mtk_disp_pseudo_ovl_comp_driver);

static int pseudo_ovl_comp_init(struct device *dev)
{
	struct mtk_disp_pseudo_ovl *priv = dev_get_drvdata(dev);
	struct device_node *node, *parent;
	int i, ret;

	parent = dev->of_node->parent;

	for_each_child_of_node(parent, node) {
		const struct of_device_id *of_id;
		enum mtk_pseudo_ovl_comp_type type;
		struct mtk_pseudo_ovl_comp *comp;
		int id;

		of_id = of_match_node(mtk_pseudo_ovl_comp_dt_ids, node);
		if (!of_id)
			continue;

		if (!of_device_is_available(node)) {
			dev_info(dev, "Skipping disabled component %pOF\n",
				 node);
			continue;
		}

		type = (enum mtk_pseudo_ovl_comp_type)of_id->data;
		id = pseudo_ovl_comp_get_id(dev, node, type);
		if (id < 0) {
			dev_warn(dev, "Skipping unknown component %pOF\n",
				 node);
			continue;
		}

		ret = private_comp_init(dev, node, &priv->pseudo_ovl_comp[id], id);
		if (ret)
			return ret;
	}

	return 0;
}

static int mtk_disp_pseudo_ovl_probe(struct platform_device *pdev)
{
	struct mtk_disp_pseudo_ovl *priv;
	struct device *dev = &pdev->dev;
	int ret;
	int i;

	dev_info(dev, "%s+\n", __func__);

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->data = of_device_get_match_data(dev);

	platform_set_drvdata(pdev, priv);

	ret = pseudo_ovl_comp_init(dev);
	if (ret) {
		dev_notice(dev, "pseudo_ovl comp init fail\n");
		return ret;
	}

	ret = component_add(dev, &mtk_disp_pseudo_ovl_component_ops);
	if (ret != 0) {
		dev_notice(dev, "Failed to add component: %d\n", ret);

		for (i = PSEUDO_OVL_MDP_RDMA0; i < PSEUDO_OVL_MERGE_BASE; i++)
			pm_runtime_disable(priv->pseudo_ovl_comp[i].dev);
	}
	dev_info(dev, "%s-\n", __func__);
	return ret;
}

static int mtk_disp_pseudo_ovl_remove(struct platform_device *pdev)
{
	struct mtk_disp_pseudo_ovl *pseudo_ovl = dev_get_drvdata(&pdev->dev);
	int i;

	component_del(&pdev->dev, &mtk_disp_pseudo_ovl_component_ops);

	for (i = PSEUDO_OVL_MDP_RDMA0; i < PSEUDO_OVL_MERGE_BASE; i++)
		pm_runtime_disable(pseudo_ovl->pseudo_ovl_comp[i].dev);

	return 0;
}

static const struct pseudo_ovl_data mt8195_pseudo_ovl_driver_data = {
	.layer_nr = 4,
	.fifo.read_request_type = 7,
	.fifo.command_div = 1,
	.fifo.ext_preutra_en = 1,
	.fifo.ultra_en = 0,
	.fifo.pre_ultra_en = 1,
	.fifo.ext_ultra_en = 1,
	.fifo.extrd_arb_max_0 = 3,
	.fifo.buf_resv_size_0 = 0,
	.fifo.issue_req_th_0 = 0,
	.fifo.ultra_h_con_0 = 156,
	.fifo.ultra_l_con_0 = 104,
};

static const struct of_device_id mtk_disp_pseudo_ovl_driver_dt_match[] = {
	{ .compatible = "mediatek,mt8195-disp-pseudo-ovl",
	  .data = &mt8195_pseudo_ovl_driver_data},
	{},
};

MODULE_DEVICE_TABLE(of, mtk_disp_pseudo_ovl_driver_dt_match);

struct platform_driver mtk_disp_pseudo_ovl_driver = {
	.probe = mtk_disp_pseudo_ovl_probe,
	.remove = mtk_disp_pseudo_ovl_remove,
	.driver = {
			.name = "mediatek-disp-pseudo-ovl",
			.owner = THIS_MODULE,
			.of_match_table = mtk_disp_pseudo_ovl_driver_dt_match,
		},
};
