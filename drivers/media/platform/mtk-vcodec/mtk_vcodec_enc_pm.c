// SPDX-License-Identifier: GPL-2.0
/*
* Copyright (c) 2016 MediaTek Inc.
* Author: Tiffany Lin <tiffany.lin@mediatek.com>
*/

#include <linux/clk.h>
#include <linux/of_address.h>
#include <linux/of_platform.h>
#include <linux/pm_runtime.h>

#include "mtk_vcodec_enc_pm.h"
#include "mtk_vcodec_util.h"
#include "mtk_vcodec_enc_hw.h"

int mtk_vcodec_init_enc_pm(struct platform_device *pdev,
			   struct mtk_vcodec_pm *pm)
{
	struct mtk_vcodec_clk *enc_clk;
	struct mtk_vcodec_clk_info *clk_info;
	int ret = 0, i = 0;

	pm->dev = &pdev->dev;
	enc_clk = &pm->venc_clk;

	enc_clk->clk_num = of_property_count_strings(pdev->dev.of_node,
		"clock-names");
	if (enc_clk->clk_num > 0) {
		enc_clk->clk_info = devm_kcalloc(&pdev->dev,
			enc_clk->clk_num, sizeof(*clk_info),
			GFP_KERNEL);
		if (!enc_clk->clk_info)
			return -ENOMEM;
	} else {
		mtk_v4l2_err("Failed to get venc clock count");
		return -EINVAL;
	}

	for (i = 0; i < enc_clk->clk_num; i++) {
		clk_info = &enc_clk->clk_info[i];
		ret = of_property_read_string_index(pdev->dev.of_node,
			"clock-names", i, &clk_info->clk_name);
		if (ret) {
			mtk_v4l2_err("venc failed to get clk name %d", i);
			return ret;
		}
		clk_info->vcodec_clk = devm_clk_get(&pdev->dev,
			clk_info->clk_name);
		if (IS_ERR(clk_info->vcodec_clk)) {
			mtk_v4l2_err("venc devm_clk_get (%d)%s fail", i,
				clk_info->clk_name);
			return PTR_ERR(clk_info->vcodec_clk);
		}
	}

	return 0;
}

void mtk_vcodec_release_enc_pm(struct mtk_vcodec_pm *pm)
{
	pm_runtime_disable(pm->dev);
}


void mtk_vcodec_enc_clock_on(struct mtk_vcodec_dev *dev, int core_id)
{
	struct mtk_venc_comp_dev *venc;
	struct mtk_vcodec_pm *enc_pm;
	struct mtk_vcodec_clk *enc_clk;
	struct clk	*clk;
	int ret, i;

	if (dev->venc_pdata->hw_mode == VENC_FRAME_RACING_MODE) {
		venc = (struct mtk_venc_comp_dev *)dev->enc_comp_dev[core_id];
		enc_pm = &venc->pm;
		enc_clk = &enc_pm->venc_clk;

		for (i = 0; i < enc_clk->clk_num; i++) {
			clk = enc_clk->clk_info[i].vcodec_clk;
			ret = clk_enable(clk);
			if (ret) {
				mtk_v4l2_err("clk_enable %d %s fail %d", i,
					     enc_clk->clk_info[i].clk_name,
					     ret);
				goto comp_clk_err;
			}
		}
	} else {
		enc_pm = &dev->pm;
		enc_clk = &enc_pm->venc_clk;

		for (i = 0; i < enc_clk->clk_num; i++) {
			clk = enc_clk->clk_info[i].vcodec_clk;
			ret = clk_prepare_enable(clk);
			if (ret) {
				mtk_v4l2_err("clk_prepare_enable %d %s fail %d",
					     i, enc_clk->clk_info[i].clk_name,
					     ret);
				goto clkerr;
			}
		}
	}

	return;

comp_clk_err:
	for (i -= 1; i >= 0; i--)
		clk_disable(enc_clk->clk_info[i].vcodec_clk);
	return;

clkerr:
	for (i -= 1; i >= 0; i--)
		clk_disable_unprepare(enc_clk->clk_info[i].vcodec_clk);
}

void mtk_vcodec_enc_clock_off(struct mtk_vcodec_dev *dev, int core_id)
{
	struct mtk_venc_comp_dev *venc;
	struct mtk_vcodec_pm *enc_pm;
	struct mtk_vcodec_clk *enc_clk;
	int i;

	if (dev->venc_pdata->hw_mode == VENC_FRAME_RACING_MODE) {
		venc = (struct mtk_venc_comp_dev *)dev->enc_comp_dev[core_id];
		enc_pm = &venc->pm;
		enc_clk = &enc_pm->venc_clk;

		for (i = enc_clk->clk_num - 1; i >= 0; i--)
			clk_disable(enc_clk->clk_info[i].vcodec_clk);
	} else {
		enc_pm = &dev->pm;
		enc_clk = &enc_pm->venc_clk;

		for (i = enc_clk->clk_num - 1; i >= 0; i--)
			clk_disable_unprepare(enc_clk->clk_info[i].vcodec_clk);
	}
}

int mtk_venc_enable_comp_hw(struct mtk_vcodec_dev *dev)
{
	int i, ret;
	struct mtk_venc_comp_dev *venc_comp;
	struct mtk_vcodec_clk *enc_clk;
	int j = 0;

	/*
	 * frame_racing mode needs power on all available component devices.
	 */
	for (i = 0; i < MTK_VENC_HW_MAX; i++) {
		venc_comp = (struct mtk_venc_comp_dev *)dev->enc_comp_dev[i];
		if (!venc_comp)
			return 0;

		ret = pm_runtime_resume_and_get(&venc_comp->plat_dev->dev);
		if (ret < 0) {
			mtk_v4l2_err("power on core[%d] fail %d", i, ret);
				goto pw_err;
			}

		enc_clk = &venc_comp->pm.venc_clk;
		for (j = 0; j < enc_clk->clk_num; j++) {
			ret = clk_prepare(enc_clk->clk_info[j].vcodec_clk);
			if (ret) {
				mtk_v4l2_err("prepare clk [%s] fail %d",
					     enc_clk->clk_info[j].clk_name,
					     ret);
				goto pw_err;
			}
		}
	}
	return 0;

pw_err:
	for (i -= 1; i >= 0; i--) {
		venc_comp = (struct mtk_venc_comp_dev *)dev->enc_comp_dev[i];
		enc_clk = &venc_comp->pm.venc_clk;

		for (j -= 1; j >= 0; j--)
			clk_unprepare(enc_clk->clk_info[j].vcodec_clk);

		pm_runtime_put_sync(&venc_comp->plat_dev->dev);
	}

	return ret;
}

int mtk_venc_disable_comp_hw(struct mtk_vcodec_dev *dev)
{
	int i, ret, j;
	struct mtk_venc_comp_dev *venc_comp;
	struct mtk_vcodec_clk *enc_clk;

	/*power off all available component device*/
	for (i = 0; i < MTK_VENC_HW_MAX; i++) {
		venc_comp = (struct mtk_venc_comp_dev *)dev->enc_comp_dev[i];
		if (!venc_comp)
			return 0;

		enc_clk = &venc_comp->pm.venc_clk;
		for (j = enc_clk->clk_num - 1; j >= 0; j--)
			clk_unprepare(enc_clk->clk_info[j].vcodec_clk);

		ret = pm_runtime_put_sync(&venc_comp->plat_dev->dev);
		if (ret < 0) {
			mtk_v4l2_err("power off core[%d] fail %d", i, ret);
		}
	}
	return ret;
}

int mtk_vcodec_enc_power_on(struct mtk_vcodec_ctx *ctx)
{
	int ret;
	struct mtk_vcodec_dev *dev = ctx->dev;

	if (dev->venc_pdata->hw_mode == VENC_FRAME_RACING_MODE) {
		ret = mtk_venc_enable_comp_hw(dev);
		if (ret < 0) {
			mtk_v4l2_err("enable venc comp hw fail :%d", ret);
			return ret;
		}
	} else {
		ret = pm_runtime_resume_and_get(&dev->plat_dev->dev);
		if (ret < 0) {
			mtk_v4l2_err("pm_runtime_resume_and_get fail %d", ret);
			return ret;
		}
	}
	return 0;
}

int mtk_vcodec_enc_power_off(struct mtk_vcodec_ctx *ctx)
{
	int ret;
	struct mtk_vcodec_dev *dev = ctx->dev;

	if (dev->venc_pdata->hw_mode == VENC_FRAME_RACING_MODE) {
		ret = mtk_venc_disable_comp_hw(dev);
		if (ret < 0)
			mtk_v4l2_err("disable venc comp hw fail :%d", ret);

	} else {
		ret = pm_runtime_put_sync(&dev->plat_dev->dev);
		if (ret < 0)
			mtk_v4l2_err("pm_runtime_put_sync fail %d", ret);
	}
	return ret;
}
