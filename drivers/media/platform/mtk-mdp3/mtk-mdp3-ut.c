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

#include <linux/of_platform.h>
#include <linux/of_address.h>
#include "mtk-mdp3-core.h"
#include "mtk-mdp3-m2m.h"
#include "mtk-mdp3-vpu.h"
#include "mtk-mdp3-regs.h"
#include "mtk-mdp3-comp.h"
#include "mtk-mdp3-cmdq.h"
#include "mdp-platform.h"

#include "mmsys_config.h"
#include "mdp_reg_rdma.h"
#include "mdp_reg_rsz.h"
#include "mdp_reg_wrot.h"
#include "mdp_reg_wdma.h"
#include "isp_reg.h"

static void dump_config(struct img_config *config)
{
	struct img_compparam *comp;
	struct img_mmsys_ctrl *ctrl;
	int i, j;

	mdp_dbg(1, "comps:%d subfrms:%d",
		config->num_components, config->num_subfrms);
	for (i = 0; i < config->num_components; i++) {
		comp = &config->components[i];
		mdp_dbg(1, "comp-%d type:%d input:%d outputs:%d",
			i, comp->type, comp->input, comp->num_outputs);
		for (j = 0; j < comp->num_outputs; j++)
			mdp_dbg(1, "%6c output%d:%d", ' ', j,
				comp->outputs[j]);
		mdp_dbg(1, "%6c disable:%d bypass:%d in:%dx%d out:%dx%d", ' ',
			comp->frame.output_disable, comp->frame.bypass,
			comp->frame.in_width, comp->frame.in_height,
			comp->frame.out_width, comp->frame.out_height);
		mdp_dbg(1, "crop:(%d %d %d %d) total:%d->%d",
			comp->frame.crop.left, comp->frame.crop.top,
			comp->frame.crop.width, comp->frame.crop.height,
			comp->frame.in_total_width,
			comp->frame.out_total_width);
		switch (comp->type) {
		case MDP_RDMA0:
			mdp_dbg(1, "%6c rdma src:%#08x ctrl:%#08x", ' ',
				comp->rdma.src_ctrl, comp->rdma.control);
			mdp_dbg(1, "iova[%#x %#x %#x] mf:%d sf:%d trans:%#08x",
				comp->rdma.iova[0], comp->rdma.iova[1],
				comp->rdma.iova[2], comp->rdma.mf_bkgd,
				comp->rdma.sf_bkgd, comp->rdma.transform);
			break;
		case MDP_SCL0:
		case MDP_SCL1:
			mdp_dbg(1, "%6c rsz %#08x %#08x", ' ',
				comp->rsz.coeff_step_x, comp->rsz.coeff_step_y);
			break;
		case MDP_WROT0:
			mdp_dbg(1, "%6c wrot iova[%#x %#x %#x]", ' ',
				comp->wrot.iova[0], comp->wrot.iova[1],
				comp->wrot.iova[2]);
			mdp_dbg(1, "stride[%d %d %d]",
				comp->wrot.stride[0], comp->wrot.stride[1],
				comp->wrot.stride[2]);
			mdp_dbg(1, "ctrl:%#08x mat:%#08x",
				comp->wrot.control, comp->wrot.mat_ctrl);
			break;
		}
	}
	for (j = 0; j < config->num_subfrms; j++) {
		ctrl = &config->ctrls[j];
		mdp_dbg(1, "%3c sub-%d ctrls:%d", ' ', j, ctrl->num_sets);
		for (i = 0; i < ctrl->num_sets; i++)
			mdp_dbg(1, "%9c ctrl %#08x %#x", ' ',
				ctrl->sets[i].reg, ctrl->sets[i].value);
		for (i = 0; i < config->num_components; i++) {
			comp = &config->components[i];
			mdp_dbg(1, "%9c comp %d disable:%d in:[%d %d %d %d]",
				' ',
				comp->type, comp->subfrms[j].tile_disable,
				comp->subfrms[j].in.left,
				comp->subfrms[j].in.top,
				comp->subfrms[j].in.right,
				comp->subfrms[j].in.bottom);
			mdp_dbg(1, "out:[%d %d %d %d]",
				comp->subfrms[j].out.left,
				comp->subfrms[j].out.top,
				comp->subfrms[j].out.right,
				comp->subfrms[j].out.bottom);
			switch (comp->type) {
			case MDP_RDMA0:
				mdp_dbg(1, "%14c rdma ofst[%#x %#x %#x]", ' ',
					comp->rdma.subfrms[j].offset[0],
					comp->rdma.subfrms[j].offset[1],
					comp->rdma.subfrms[j].offset[2]);
				mdp_dbg(1, "src:%#08x clip:%#08x ofst:%#08x",
					comp->rdma.subfrms[j].src,
					comp->rdma.subfrms[j].clip,
					comp->rdma.subfrms[j].clip_ofst);
				break;
			case MDP_SCL0:
			case MDP_SCL1:
				mdp_dbg(1, "%14c rsz src:%#08x clip:%#08x", ' ',
					comp->rsz.subfrms[j].src,
					comp->rsz.subfrms[j].clip);
				break;
			case MDP_WROT0:
				mdp_dbg(1, "%14c wrot ofst[%#x %#x %#x]", ' ',
					comp->wrot.subfrms[j].offset[0],
					comp->wrot.subfrms[j].offset[1],
					comp->wrot.subfrms[j].offset[2]);
				mdp_dbg(1, "src:%#08x clip:%#08x ofst:%#08x",
					comp->wrot.subfrms[j].src,
					comp->wrot.subfrms[j].clip,
					comp->wrot.subfrms[j].clip_ofst);
				break;
			}
		}
	}
}

#define FRAMEHEIGHT	48
#define IOVABASE	0x50000000
#define PLANESIZE	0x00100000
#define PLANEOFFSET	0x00001000
#define SRCBASE	(IOVABASE + 0x0)
#define SRCOFFSET	0x00010000
#define DSTBASE	(IOVABASE + 0x01000000)
#define DSTOFFSET	0X00020000

#define CROP { \
	.width = FRAMEWIDTH, \
	.height = FRAMEHEIGHT, \
}
#define REGION { \
	.right = FRAMEWIDTH - 1, \
	.bottom = FRAMEHEIGHT - 1, \
}
#define FRAME_STRUCT { \
	.output_disable = false, \
	.bypass = false, \
	.in_width = FRAMEWIDTH, \
	.in_height = FRAMEHEIGHT, \
	.out_width = FRAMEWIDTH, \
	.out_height = FRAMEHEIGHT, \
	.crop = CROP, \
	.in_total_width = FRAMEWIDTH, \
	.out_total_width = FRAMEWIDTH, \
}
#define SUBFRM_STRUCT { \
	.tile_disable = false, \
	.in = REGION, \
	.out = REGION, \
}
#define COMP_STRUCT { \
	.input = 0, \
	.outputs[0] = 0, \
	.num_outputs = 1, \
	.frame = FRAME_STRUCT, \
	.subfrms = { SUBFRM_STRUCT }, \
	.num_subfrms = 1, \
}
#define PIX_FORMAT(colr) { \
	.width = FRAMEWIDTH, \
	.height = FRAMEHEIGHT, \
	.colorformat = (colr), \
	.plane_fmt = { { \
		.size = FRAMEWIDTH * FRAMEHEIGHT * 4, \
		.stride = FRAMEWIDTH * 4, \
	}, }, \
}
#define SRCIOVA { SRCBASE, SRCBASE + PLANESIZE, SRCBASE + PLANESIZE * 2 }
#define SRCIOVAEND { \
	SRCBASE + PLANESIZE - 1, \
	SRCBASE + PLANESIZE * 2 - 1, \
	SRCBASE + PLANESIZE * 3 - 1 }
#define SRCSUBOFFSET { \
	SRCOFFSET, \
	SRCOFFSET + PLANEOFFSET, \
	SRCOFFSET + PLANEOFFSET * 2 }
#define DSTIOVA { DSTBASE, DSTBASE + PLANESIZE, DSTBASE + PLANESIZE * 2 }
#define DSTSUBOFFSET { \
	DSTOFFSET, \
	DSTOFFSET + PLANEOFFSET, \
	DSTOFFSET + PLANEOFFSET * 2 }
#define RDMADATA { \
	.src_ctrl = (MDP_COLOR_GET_HW_FORMAT(SRCCOLR) <<  0) + \
		(3 <<  9) + \
		(0 << 11) + \
		(0 << 12) + \
		(MDP_COLOR_IS_SWAPPED(SRCCOLR) << 14) + \
		(MDP_COLOR_IS_BLOCK_MODE(SRCCOLR) << 15) + \
		(1 << 19) + \
		(MDP_COLOR_IS_10BIT_PACKED(SRCCOLR) << 22) + \
		(MDP_COLOR_IS_10BIT_TILE(SRCCOLR) << 23) + \
		(0 << 24) + \
		(0 << 25), /* alpha rotation */ \
	.control = ((!MDP_COLOR_IS_BLOCK_MODE(SRCCOLR)) << 12) + \
		(0 <<  8) + \
		(1 <<  4), \
	.iova = SRCIOVA, \
	.iova_end = SRCIOVAEND, \
	.mf_bkgd = FRAMEWIDTH * 4, \
	.sf_bkgd = 0, \
	.transform = (0 << 24) + \
		(0 << 20) + \
		(0 << 16), \
	.subfrms = { { \
		.offset = SRCSUBOFFSET, \
		.src = (FRAMEHEIGHT << 16) + (FRAMEWIDTH <<  0), \
		.clip = (FRAMEHEIGHT << 16) + (FRAMEWIDTH <<  0), \
		.clip_ofst = 0, \
	}, }, \
}
#define WROTDATA { \
	.iova = DSTIOVA, \
	.control = (0 << 30) + \
		(0 << 28) + \
		(1 << 24) + \
		(0 << 20) + \
		(0 << 16) + /* alpha rotation */ \
		(1 << 14) + \
		(1 << 12) + \
		(MDP_COLOR_IS_SWAPPED(DSTCOLR) <<  8) + \
		(MDP_COLOR_GET_HW_FORMAT(DSTCOLR) <<  0), \
	.stride = { FRAMEWIDTH * 4, 0, 0 }, \
	.mat_ctrl = (0 << 4) + \
		(0 << 1) + \
		(0 << 0), \
	.fifo_test = 128, \
	.filter = (0 << 4) + \
		(0 << 0), \
	.subfrms = { { \
		.offset = DSTSUBOFFSET, \
		.src = (FRAMEHEIGHT << 16) + (FRAMEWIDTH <<  0), \
		.clip = (FRAMEHEIGHT << 16) + (FRAMEWIDTH <<  0), \
		.clip_ofst = 0, \
		.main_buf = 0x401000, \
	}, }, \
}
#define MDPINPUT { \
	.buffer = { \
		.format = PIX_FORMAT(SRCCOLR), \
		.iova = SRCIOVA, \
		.usage = MDP_BUFFER_USAGE_HW_READ, \
	}, \
	.flags = 0, \
}
#define MDPOUTPUT { \
	.buffer = { \
		.format = PIX_FORMAT(DSTCOLR), \
		.iova = DSTIOVA, \
		.usage = MDP_BUFFER_USAGE_MDP, \
	}, \
	.crop = CROP, \
	.flags = IMG_CTRL_FLAG_HFLIP, \
}
#define _PARAM_COMMON \
	.type = MDP_STREAM_TYPE_BITBLT, \
	.num_inputs = 1, \
	.num_outputs = 1, \
	.inputs = { MDPINPUT }, \
	.outputs = { MDPOUTPUT }
#define PARAM_CMDQ { \
	_PARAM_COMMON, \
}
#define PARAM_VPU { \
	_PARAM_COMMON, \
	.config_data = { \
		.va = (unsigned long)vpu->config, \
		.pa = vpu->inst_addr, \
	}, \
}
#define TASK(cfg) { \
	.config = (cfg), \
	.param = &param, \
	.composes = { &compose, }, \
	.wait = 1, \
}

static int mdp_cmdq_alpharot_ut(struct mdp_dev *mdp)
{
#undef  SRCCOLR
#undef  DSTCOLR
#undef  FRAMEWIDTH
#define SRCCOLR	MDP_COLOR_RGBA8888
#define DSTCOLR	MDP_COLOR_ABGR8888
#define FRAMEWIDTH	64
	static const struct mdp_rdma_data initrdma = RDMADATA;
	static const struct mdp_wrot_data initwrot = WROTDATA;
	static const struct img_config initcfg = {
		.components = { COMP_STRUCT, COMP_STRUCT, COMP_STRUCT },
		.num_components = 3,
		.ctrls = { {
			.sets = { {
				.reg = MDP_RDMA0_MOUT_EN,
				.value = 4,
			}, {
				.reg = MDP_PATH0_SEL_IN,
				.value = 3,
			}, {
				.reg = MDP_WROT0_SEL_IN,
				.value = 0,
			}, {
				.reg = MDP_PATH0_SOUT_SEL,
				.value = 0,
			}, },
			.num_sets = 4,
		}, },
		.num_subfrms = 1,
	};

	struct img_config *config = kzalloc(sizeof(*config), GFP_KERNEL);
	struct img_ipi_frameparam param = PARAM_CMDQ;
	struct v4l2_rect compose;
	struct mdp_cmdq_param task = TASK(config);
	int ret;

	mdp_dbg(1, "");
	*config = initcfg;
	config->components[0].type = MDP_RDMA0;
	config->components[0].id = 0;
	config->components[0].rdma = initrdma;
	config->components[0].rdma.src_ctrl |= (1 << 25); /* alpha rotation */
	config->components[1].type = MDP_PATH0_SOUT;
	config->components[1].id = 0;
	config->components[2].type = MDP_WROT0;
	config->components[2].id = 0;
	config->components[2].wrot = initwrot;
	config->components[2].wrot.control &= ~((1 << 16) | (1 << 8));
	config->components[2].wrot.control |= (1 << 16) + /* alpha rotation */
		/* workaround for alpha rotation */
		((MDP_COLOR_IS_SWAPPED(DSTCOLR) ? 0 : 1) <<  8);

	compose.left = param.outputs[0].crop.left;
	compose.top = param.outputs[0].crop.top;
	compose.width = param.outputs[0].crop.width;
	compose.height = param.outputs[0].crop.height;

	ret = mdp_cmdq_send(mdp, &task);
	if (ret)
		dev_err(&mdp->pdev->dev, "%s failed: %d\n", __func__, ret);
	/* print cmdq result */
	kfree(config);
	return ret;
}

static int mdp_vpu_alpharot_ut(struct mdp_dev *mdp, struct mdp_vpu_ctx *vpu)
{
#undef  SRCCOLR
#undef  DSTCOLR
#undef  FRAMEWIDTH
#define SRCCOLR	MDP_COLOR_RGBA8888
#define DSTCOLR	MDP_COLOR_ABGR8888
#define FRAMEWIDTH	64
	struct img_ipi_frameparam param = PARAM_VPU;
	struct v4l2_rect compose;
	struct mdp_cmdq_param task = TASK(vpu->config);
	int ret;

	mdp_dbg(1, "");
	ret = mdp_vpu_process(vpu, &param);
	if (ret) {
		dev_err(&mdp->pdev->dev, "%s processing failed: %d\n",
			__func__, ret);
		return ret;
	}
	dump_config(vpu->config);

	compose.left = param.outputs[0].crop.left;
	compose.top = param.outputs[0].crop.top;
	compose.width = param.outputs[0].crop.width;
	compose.height = param.outputs[0].crop.height;

	ret = mdp_cmdq_send(mdp, &task);
	if (ret)
		dev_err(&mdp->pdev->dev, "%s failed: %d\n", __func__, ret);
	/* print cmdq result */
	return ret;
}

static int mdp_cmdq_resizer_ut(struct mdp_dev *mdp)
{
#undef  SRCCOLR
#undef  DSTCOLR
#undef  FRAMEWIDTH
#define SRCCOLR	MDP_COLOR_RGBA8888
#define DSTCOLR	MDP_COLOR_ABGR8888
#define FRAMEWIDTH	64
	static const struct mdp_rdma_data initrdma = RDMADATA;
	static const struct mdp_wrot_data initwrot = WROTDATA;
	static const struct img_config initcfg = {
		.components = {
			COMP_STRUCT, COMP_STRUCT, COMP_STRUCT,
			COMP_STRUCT, COMP_STRUCT
		},
		.num_components = 5,
		.ctrls = { {
			.sets = { {
				.reg = MDP_RDMA0_MOUT_EN,
				.value = 1,
			}, {
				.reg = MDP_PRZ0_MOUT_EN,
				.value = 1,
			}, {
				.reg = MDP_CCORR_SEL_IN,
				.value = 1,
			}, {
				.reg = MDP_PRZ0_SEL_IN,
				.value = 1,
			}, {
				.reg = MDP_PATH0_SEL_IN,
				.value = 0,
			}, {
				.reg = MDP_WROT0_SEL_IN,
				.value = 0,
			}, {
				.reg = MDP_CCORR_SOUT_SEL,
				.value = 1,
			}, {
				.reg = MDP_PATH0_SOUT_SEL,
				.value = 0,
			}, },
			.num_sets = 8,
		}, },
		.num_subfrms = 1,
	};

	struct img_config *config = kzalloc(sizeof(*config), GFP_KERNEL);
	struct img_ipi_frameparam param = PARAM_CMDQ;
	struct v4l2_rect compose;
	struct mdp_cmdq_param task = TASK(config);
	int ret;

	mdp_dbg(1, "");
	*config = initcfg;
	config->components[0].type = MDP_RDMA0;
	config->components[0].id = 0;
	config->components[0].rdma = initrdma;
	config->components[1].type = MDP_CCORR0;
	config->components[1].id = 0;
	config->components[2].type = MDP_SCL0;
	config->components[2].id = 0;
	config->components[2].frame.bypass = true;
	config->components[3].type = MDP_PATH0_SOUT;
	config->components[3].id = 0;
	config->components[4].type = MDP_WROT0;
	config->components[4].id = 0;
	config->components[4].wrot = initwrot;

	compose.left = param.outputs[0].crop.left;
	compose.top = param.outputs[0].crop.top;
	compose.width = param.outputs[0].crop.width;
	compose.height = param.outputs[0].crop.height;

	ret = mdp_cmdq_send(mdp, &task);
	if (ret)
		dev_err(&mdp->pdev->dev, "%s failed: %d\n", __func__, ret);
	/* print cmdq result */
	kfree(config);
	return ret;
}

static int mdp_vpu_resizer_ut(struct mdp_dev *mdp, struct mdp_vpu_ctx *vpu)
{
#undef  SRCCOLR
#undef  DSTCOLR
#undef  FRAMEWIDTH
#define SRCCOLR	MDP_COLOR_RGB888
#define DSTCOLR	MDP_COLOR_ABGR8888
#define FRAMEWIDTH	64
	struct img_ipi_frameparam param = PARAM_VPU;
	struct v4l2_rect compose;
	struct mdp_cmdq_param task = TASK(vpu->config);
	int ret;

	mdp_dbg(1, "");
	ret = mdp_vpu_process(vpu, &param);
	if (ret) {
		dev_err(&mdp->pdev->dev, "%s processing failed: %d\n",
			__func__, ret);
		return ret;
	}
	dump_config(vpu->config);

	compose.left = param.outputs[0].crop.left;
	compose.top = param.outputs[0].crop.top;
	compose.width = param.outputs[0].crop.width;
	compose.height = param.outputs[0].crop.height;

	ret = mdp_cmdq_send(mdp, &task);
	if (ret)
		dev_err(&mdp->pdev->dev, "%s failed: %d\n", __func__, ret);
	/* print cmdq result */
	return ret;
}

static int mdp_vpu_tile_ut(struct mdp_dev *mdp, struct mdp_vpu_ctx *vpu)
{
#undef  SRCCOLR
#undef  DSTCOLR
#undef  FRAMEWIDTH
#define SRCCOLR	MDP_COLOR_RGB888
#define DSTCOLR	MDP_COLOR_ABGR8888
#define FRAMEWIDTH	1920
	struct img_ipi_frameparam param = PARAM_VPU;
	struct v4l2_rect compose;
	struct mdp_cmdq_param task = TASK(vpu->config);
	int ret;

	mdp_dbg(1, "");
	ret = mdp_vpu_process(vpu, &param);
	if (ret) {
		dev_err(&mdp->pdev->dev, "%s processing failed: %d\n",
			__func__, ret);
		return ret;
	}
	dump_config(vpu->config);

	compose.left = param.outputs[0].crop.left;
	compose.top = param.outputs[0].crop.top;
	compose.width = param.outputs[0].crop.width;
	compose.height = param.outputs[0].crop.height;

	ret = mdp_cmdq_send(mdp, &task);
	if (ret)
		dev_err(&mdp->pdev->dev, "%s failed: %d\n", __func__, ret);
	/* print cmdq result */
	return ret;
}

/* define SMI register settings */
#define REG_SMI_LARBx_NONSEC_CON(base, port)	((base) + 0x380 + ((port) << 2))

static int mdp_cmdq_ut(struct mdp_dev *mdp)
{
	int ret;

	mdp_dbg(1, "");
	ret = mdp_cmdq_alpharot_ut(mdp);
	if (ret)
		return ret;
	mdp_dbg(1, "pass");
	ret = mdp_cmdq_resizer_ut(mdp);
	if (ret)
		return ret;
	mdp_dbg(1, "pass");
	return ret;
}

static int mdp_vpu_ut(struct mdp_dev *mdp)
{
	struct mdp_vpu_ctx vpu;
	int ret;

	mdp_dbg(1, "");
	ret = mdp_vpu_ctx_init(&vpu, &mdp->vpu, MDP_DEV_M2M);
	if (ret) {
		dev_err(&mdp->pdev->dev, "VPU init failed %d\n", ret);
		return -EINVAL;
	}

	ret = mdp_vpu_alpharot_ut(mdp, &vpu);
	if (ret)
		goto teardown;
	mdp_dbg(1, "pass");
	ret = mdp_vpu_resizer_ut(mdp, &vpu);
	if (ret)
		goto teardown;
	mdp_dbg(1, "pass");
	ret = mdp_vpu_tile_ut(mdp, &vpu);
	if (ret)
		goto teardown;
	mdp_dbg(1, "pass");

teardown:
	mdp_vpu_ctx_deinit(&vpu);
	return ret;
}

int mdp_ut(struct mdp_dev *mdp)
{
	struct device_node *node;
	void __iomem *va;
	int ret;

	/* Set SMI LARB to disable MMU (VA) */
	node = of_parse_phandle(mdp->pdev->dev.of_node, "mediatek,larb", 0);
	if (!node) {
		dev_err(&mdp->pdev->dev, "Cannot get SMI larb node\n");
		return -EINVAL;
	}

	va = of_iomap(node, 0);
	of_node_put(node);
	/* larb0 port6 rdma0 */
	writel(0, REG_SMI_LARBx_NONSEC_CON(va, 6));
	/* larb0 port7 wrot0 */
	writel(0, REG_SMI_LARBx_NONSEC_CON(va, 7));
	/* larb1 port8 wdma */
	writel(0, REG_SMI_LARBx_NONSEC_CON(va, 8));

	ret = mdp_cmdq_ut(mdp);
	if (ret)
		goto teardown;
	ret = mdp_vpu_ut(mdp);
	if (ret)
		goto teardown;
	//ret = mdp_m2m_ut(mdp);

teardown:
	/* larb0 port6 rdma0 */
	writel(1, REG_SMI_LARBx_NONSEC_CON(va, 6));
	/* larb0 port7 wrot0 */
	writel(1, REG_SMI_LARBx_NONSEC_CON(va, 7));
	/* larb1 port8 wdma */
	writel(1, REG_SMI_LARBx_NONSEC_CON(va, 8));
	return ret;
}

ssize_t mdp_ut_run(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct platform_device *pdev =
		container_of(dev, struct platform_device, dev);
	struct mdp_dev *mdp = platform_get_drvdata(pdev);
	int ret = 0;

	if (mutex_lock_interruptible(&mdp->m2m_lock)) {
		ret = -ERESTARTSYS;
		goto err_lock;
	}

	ret = mdp_vpu_get_locked(mdp);
	if (ret < 0)
		goto err_load_vpu;

	ret = mdp_ut(mdp);
	if (ret)
		dev_err(dev, "mdp_ut ret=%d\n", ret);

	mdp_vpu_put_locked(mdp);

err_load_vpu:
	mutex_unlock(&mdp->m2m_lock);

err_lock:

	return sizeof(buf);
}

