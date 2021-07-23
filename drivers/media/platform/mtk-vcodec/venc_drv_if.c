// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2016 MediaTek Inc.
 * Author: Daniel Hsiao <daniel.hsiao@mediatek.com>
 *	Jungchang Tsao <jungchang.tsao@mediatek.com>
 *	Tiffany Lin <tiffany.lin@mediatek.com>
 */

#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/slab.h>

#include "venc_drv_base.h"
#include "venc_drv_if.h"

#include "mtk_vcodec_enc.h"
#include "mtk_vcodec_enc_pm.h"
#include "mtk_vcodec_enc_hw.h"

#define MTK_VENC_HW_TIMEOUT_MSEC 1000

int venc_if_init(struct mtk_vcodec_ctx *ctx, unsigned int fourcc)
{
	int ret = 0;

	switch (fourcc) {
	case V4L2_PIX_FMT_VP8:
		ctx->enc_if = &venc_vp8_if;
		break;
	case V4L2_PIX_FMT_H264:
		if (MTK_ENC_HW_MODE(ctx) == VENC_FRAME_RACING_MODE)
			ctx->enc_if = &venc_if;
		else
			ctx->enc_if = &venc_h264_if;
		break;
	default:
		return -EINVAL;
	}

	mtk_venc_lock(ctx, 0);
	ret = ctx->enc_if->init(ctx);
	mtk_venc_unlock(ctx, 0);

	return ret;
}

int venc_if_set_param(struct mtk_vcodec_ctx *ctx,
		enum venc_set_param_type type, struct venc_enc_param *in)
{
	int ret = 0;

	mtk_venc_lock(ctx, 0);
	ret = ctx->enc_if->set_param(ctx->drv_handle, type, in);
	mtk_venc_unlock(ctx, 0);

	return ret;
}

int venc_if_encode(struct mtk_vcodec_ctx *ctx,
		   enum venc_start_opt opt, struct venc_frm_buf *frm_buf,
		   struct mtk_vcodec_mem *bs_buf,
		   struct venc_done_result *result)
{
	int ret = 0;

	ret = venc_encode_prepare(ctx, opt);
	if (ret)
		return ret;

	ret = ctx->enc_if->encode(ctx->drv_handle, opt, frm_buf,
				  bs_buf, result);
	venc_encode_unprepare(ctx, opt);

	return ret;
}

int venc_if_deinit(struct mtk_vcodec_ctx *ctx)
{
	int ret = 0;

	if (!ctx->drv_handle)
		return 0;

	mtk_venc_lock(ctx, 0);
	ret = ctx->enc_if->deinit(ctx->drv_handle);
	mtk_venc_unlock(ctx, 0);

	ctx->drv_handle = NULL;

	return ret;
}

int venc_encode_prepare(struct mtk_vcodec_ctx *ctx,
			 enum venc_start_opt opt)
{
	unsigned long flags;
	struct mtk_venc_comp_dev *venc;
	unsigned long timeout;

	if (ctx->dev->venc_pdata->hw_mode == VENC_FRAME_RACING_MODE) {
		if (ctx->enc_idx & 0x01)
			ctx->hw_id = MTK_VENC_CORE1;
		else
			ctx->hw_id = MTK_VENC_CORE0;
	} else {
		ctx->hw_id = MTK_VENC_CORE0;
	}
	mtk_venc_lock(ctx, ctx->hw_id);

	spin_lock_irqsave(&ctx->dev->irqlock, flags);

	if (ctx->dev->venc_pdata->hw_mode == VENC_FRAME_RACING_MODE) {
		venc = ctx->dev->enc_comp_dev[ctx->hw_id];
		if (!venc) {
			mtk_v4l2_err("Invalid venc hw id : %d", ctx->hw_id);
			spin_unlock_irqrestore(&ctx->dev->irqlock, flags);
			mtk_venc_unlock(ctx, ctx->hw_id);
			return -EINVAL;
		}

		venc->curr_ctx = ctx;
		if (opt == VENC_START_OPT_ENCODE_FRAME) {
			timeout = msecs_to_jiffies(MTK_VENC_HW_TIMEOUT_MSEC);
			schedule_delayed_work(&venc->enc_timeout_worker,
					      timeout);
		}
	} else {
		ctx->dev->curr_ctx = ctx;
	}

	spin_unlock_irqrestore(&ctx->dev->irqlock, flags);

	mtk_vcodec_enc_clock_on(ctx->dev, ctx->hw_id);

	return 0;
}

void venc_encode_unprepare(struct mtk_vcodec_ctx *ctx,
			   enum venc_start_opt opt)
{
	unsigned long flags;
	struct mtk_venc_comp_dev *venc;

	/*clock off and unlock after irq done*/
	if (ctx->dev->venc_pdata->hw_mode == VENC_FRAME_RACING_MODE) {
		if (opt == VENC_START_OPT_ENCODE_SEQUENCE_HEADER) {
			mtk_vcodec_enc_clock_off(ctx->dev, ctx->hw_id);
			spin_lock_irqsave(&ctx->dev->irqlock, flags);
			venc = ctx->dev->enc_comp_dev[ctx->hw_id];
			venc->curr_ctx = NULL;
			spin_unlock_irqrestore(&ctx->dev->irqlock, flags);
			mtk_venc_unlock(ctx, ctx->hw_id);
		}
	} else {
		mtk_vcodec_enc_clock_off(ctx->dev, ctx->hw_id);
		spin_lock_irqsave(&ctx->dev->irqlock, flags);
		ctx->dev->curr_ctx = NULL;
		spin_unlock_irqrestore(&ctx->dev->irqlock, flags);
		mtk_venc_unlock(ctx, ctx->hw_id);
	}
}
