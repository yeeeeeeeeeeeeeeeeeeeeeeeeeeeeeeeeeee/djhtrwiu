/*
 * Copyright (c) 2016 MediaTek Inc.
 * Author: Tiffany Lin <tiffany.lin@mediatek.com>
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

#include <linux/clk.h>
#include <linux/of_address.h>
#include <linux/of_platform.h>
#include <linux/pm_runtime.h>
#include <soc/mediatek/smi.h>

#include "mtk_vcodec_enc_pm.h"
#include "mtk_vcodec_util.h"
#include "mtk_vpu.h"

int mtk_vcodec_init_enc_pm(struct mtk_vcodec_dev *mtkdev)
{
	struct device_node *node;
	struct platform_device *pdev;
	struct device *dev;
	struct mtk_vcodec_pm *pm;
	struct mtk_vcodec_clk *enc_clk;
	int ret = 0, i = 0, larb_nr = 0;

	pdev = mtkdev->plat_dev;
	pm = &mtkdev->pm;
	memset(pm, 0, sizeof(struct mtk_vcodec_pm));
	pm->mtkdev = mtkdev;
	pm->dev = &pdev->dev;
	dev = &pdev->dev;
	enc_clk = &pm->venc_clk;

	larb_nr = of_count_phandle_with_args(dev->of_node,
		"mediatek,larb", NULL);
	if (larb_nr > 0) {
		pm->larbvenc = devm_kcalloc(&pdev->dev,
			larb_nr, sizeof(struct mtk_vcodec_larb), GFP_KERNEL);
		if (!pm->larbvenc)
			return -ENOMEM;
	} else {
		mtk_v4l2_err("venc larb_nr %d is error!", larb_nr);
		return -EINVAL;
	}

	for (i = 0; i < larb_nr; i++) {
		node = of_parse_phandle(dev->of_node, "mediatek,larb", i);
		if (!node) {
			mtk_v4l2_err("venc no mediatek,larb found");
			return -ENODEV;
		}
		pdev = of_find_device_by_node(node);
		if (!pdev) {
			mtk_v4l2_err("venc no mediatek,larb device found");
			of_node_put(node);
			return -ENODEV;
		}
		pm->larbvenc[i].larb_idx = i;
		pm->larbvenc[i].codec_larb = &pdev->dev;
		of_node_put(node);
	}
	pdev = mtkdev->plat_dev;
	pm->dev = &pdev->dev;

	enc_clk->clk_num = of_property_count_strings(pdev->dev.of_node,
		"clock-names");
	if (enc_clk->clk_num > 0) {
		enc_clk->clk_info = devm_kcalloc(&pdev->dev,
			enc_clk->clk_num, sizeof(struct mtk_vcodec_clk_info),
			GFP_KERNEL);
		if (!enc_clk->clk_info)
			return -ENOMEM;
	} else {
		mtk_v4l2_err("Failed to get venc clock count");
		return -EINVAL;
	}

	for (i = 0; i < enc_clk->clk_num; i++) {
		ret = of_property_read_string_index(pdev->dev.of_node,
			"clock-names", i, &enc_clk->clk_info[i].clk_name);
		if (ret) {
			mtk_v4l2_err("venc failed to get clk name %d", i);
			return ret;
		}
		enc_clk->clk_info[i].vcodec_clk = devm_clk_get(&pdev->dev,
			enc_clk->clk_info[i].clk_name);
		if (IS_ERR(enc_clk->clk_info[i].vcodec_clk)) {
			mtk_v4l2_err("venc devm_clk_get (%d)%s fail", i,
				enc_clk->clk_info[i].clk_name);
			return PTR_ERR(enc_clk->clk_info[i].vcodec_clk);
		}
	}
	return ret;
}

void mtk_vcodec_release_enc_pm(struct mtk_vcodec_dev *mtkdev)
{
}


void mtk_vcodec_enc_clock_on(struct mtk_vcodec_pm *pm)
{
	int ret, i = 0;
	struct mtk_vcodec_clk *enc_clk = &pm->venc_clk;

	for (i = 0; i < enc_clk->clk_num; i++) {
		ret = clk_prepare_enable(enc_clk->clk_info[i].vcodec_clk);
		if (ret)
			mtk_v4l2_err("venc clk_prepare_enable %d %s fail %d", i,
				enc_clk->clk_info[i].clk_name, ret);
			goto clkerr;
	}

	for (i = 0; i < pm->larb_num; i++) {
		ret = pm_runtime_get_sync(pm->larbvenc[i].codec_larb);
		if (ret) {
			mtk_v4l2_err("venc pm_runtime_get_sync larb idx %d fail %d",
				pm->larbvenc[i].larb_idx, ret);
			goto larberr;
		}
	}
	return;

clkerr:
	for (i -= 1; i >= 0; i--)
		clk_disable_unprepare(enc_clk->clk_info[i].vcodec_clk);
	return;
larberr:
	for (i -= 1; i >= 0; i--)
		pm_runtime_put_sync(pm->larbvenc[i].codec_larb);
	for (i = enc_clk->clk_num - 1; i >= 0; i--)
		clk_disable_unprepare(enc_clk->clk_info[i].vcodec_clk);

}

void mtk_vcodec_enc_clock_off(struct mtk_vcodec_pm *pm)
{
	struct mtk_vcodec_clk *enc_clk = &pm->venc_clk;
	int i = 0;

	for (i = enc_clk->clk_num - 1; i >= 0; i--)
		clk_disable_unprepare(enc_clk->clk_info[i].vcodec_clk);

	for (i = pm->larb_num - 1; i >= 0; i--)
		pm_runtime_put_sync(pm->larbvenc[i].codec_larb);
}
