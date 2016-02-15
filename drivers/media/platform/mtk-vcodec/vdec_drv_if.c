/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: PC Chen <pc.chen@mediatek.com>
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

#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/slab.h>

#include "vdec_drv_base.h"
#include "vdec_drv_if.h"

#include "mtk_vcodec_pm.h"
#include "mtk_vcodec_util.h"
#include "mtk_vpu.h"

#include "h264_dec/vdec_h264_if.h"
#include "vp8_dec/vdec_vp8_if.h"
#include "vp9_dec/vdec_vp9_if.h"


#define MONITOR_WINDOW	1000
#define MBPS_THRESHOLD	40 * 1000000
#define MM_DVFS_THRESHOLD_DENOMINATOR	3
#define MM_DVFS_THRESHOLD_NUMERATOR	2

#if ENABLE_MMDVFS_VDEC
static void vdec_if_mm_dvfs_preprocessing(struct mtk_vcodec_ctx *ctx,
		struct mtk_vcodec_mem *bs)
{
	if (bs) {
		ctx->total_bs_size += bs->size;
		ctx->dev->decode_bs_size += bs->size;
		ctx->dev->one_sec_bs_size += bs->size;
	}
	if (ctx->dev->disable_mm_dvfs == 0) {
		if ((ctx->dev->decode_bs_size * 8) > MBPS_THRESHOLD) {
			if (ctx->dev->pm.vdec_mm_dvfs != MM_DVFS_FREQ_HIGH) {
				mtk_v4l2_debug(0, "Should transfer to use high freq, %zu/%lld bytes, %lld ms",
						bs->size,
						ctx->dev->decode_bs_size,
						ktime_to_ms(ctx->dev->monitor_window));
				ctx->dev->pm.vdec_mm_dvfs = MM_DVFS_FREQ_HIGH;
				ctx->dev->monitor_window = ktime_set(0,0);
				ctx->dev->decode_bs_size = bs->size;
			}
		} else if ((ctx->picinfo.pic_w >= VCODEC_DEC_4K_CODED_WIDTH) ||
				(ctx->picinfo.pic_h >= VCODEC_DEC_4K_CODED_HEIGHT)){

			if (ctx->dev->pm.vdec_mm_dvfs != MM_DVFS_FREQ_HIGH)
				mtk_v4l2_debug(1, "Should transfer to use high freq, %lld bytes, %lld ms",
						ctx->dev->decode_bs_size,
						ktime_to_ms(ctx->dev->monitor_window));

			ctx->dev->pm.vdec_mm_dvfs = MM_DVFS_FREQ_HIGH;
		}
	}

}

static void vdec_if_mm_dvfs_postprocessing(struct mtk_vcodec_ctx *ctx)
{
	ctx->dev->decode_time = ktime_sub(ktime_get(), ctx->dev->start_time);
	ctx->dev->monitor_window = ktime_add(ctx->dev->monitor_window, ctx->dev->decode_time);

	if (ktime_to_ms(ctx->dev->monitor_window) >= MONITOR_WINDOW) {
		mtk_v4l2_debug(1, "last decode time %2lldms, Time taken for decode execution: %lldms  %10lld bytes",
				ktime_to_ms(ctx->dev->decode_time),
				ktime_to_ms(ctx->dev->monitor_window),
				ctx->dev->decode_bs_size);
		if (ctx->dev->disable_mm_dvfs == 0)
			ctx->dev->pm.vdec_mm_dvfs = MM_DVFS_FREQ_DEFAULT;
		ctx->dev->monitor_window = ktime_set(0,0);
		ctx->dev->decode_bs_size = 0;
	}

	ctx->dev->one_sec_window = ktime_add(ctx->dev->one_sec_window, ctx->dev->decode_time);
	if (ktime_to_ms(ctx->dev->one_sec_window) >= MONITOR_WINDOW) {
		mtk_v4l2_debug(0, "Time taken for decode execution: %lldms,  %10lld bytes, freq=%d",
				ktime_to_ms(ctx->dev->one_sec_window),
				ctx->dev->one_sec_bs_size,
				ctx->dev->pm.vdec_mm_dvfs);
		ctx->dev->one_sec_window = ktime_set(0,0);
		ctx->dev->one_sec_bs_size = 0;
	}

}

#endif


int vdec_if_create(struct mtk_vcodec_ctx *ctx, unsigned int fourcc)
{

	switch (fourcc) {
	case V4L2_PIX_FMT_H264:
		ctx->dec_if = get_h264_dec_comm_if();
		break;
	case V4L2_PIX_FMT_VP8:
		ctx->dec_if = get_vp8_dec_comm_if();
		break;
	case V4L2_PIX_FMT_VP9:
		ctx->dec_if = get_vp9_dec_comm_if();
		break;
	default:
		goto err_out;
	}

	return 0;

err_out:
	return -EINVAL;
}

int vdec_if_init(struct mtk_vcodec_ctx *ctx, struct mtk_vcodec_mem *bs,
		 struct vdec_pic_info *pic)
{
	int ret = 0;

	if (ctx->dec_if == NULL)
		return -EINVAL;

	mtk_vdec_lock(ctx);
	mtk_vcodec_dec_clock_on(&ctx->dev->pm);
	ret = ctx->dec_if->init(ctx, bs, &ctx->drv_handle, pic);
	mtk_vcodec_dec_clock_off(&ctx->dev->pm);
	mtk_vdec_unlock(ctx);

	return ret;
}

int vdec_if_decode(struct mtk_vcodec_ctx *ctx, struct mtk_vcodec_mem *bs,
		   struct vdec_fb *fb, bool *res_chg)
{
	int ret = 0;

	if (bs) {
		if ((bs->dma_addr & 63) != 0)
			return -EINVAL;

		if (((fb->base_y.dma_addr & 511) != 0) ||
		    ((fb->base_c.dma_addr & 511) != 0))
			return -EINVAL;
	}

	mtk_vdec_lock(ctx);

#if ENABLE_MMDVFS_VDEC
	vdec_if_mm_dvfs_preprocessing(ctx, bs);
#endif

	mtk_vcodec_dec_clock_on(&ctx->dev->pm);
	enable_irq(ctx->dev->dec_irq);

#if ENABLE_MMDVFS_VDEC
	ctx->dev->start_time = ktime_get();
#endif

	ret = ctx->dec_if->decode(ctx->drv_handle, bs, fb, res_chg);

#if ENABLE_MMDVFS_VDEC
	vdec_if_mm_dvfs_postprocessing(ctx);
#endif

	disable_irq(ctx->dev->dec_irq);
	mtk_vcodec_dec_clock_off(&ctx->dev->pm);
	mtk_vdec_unlock(ctx);

	return ret;
}

int vdec_if_get_param(struct mtk_vcodec_ctx *ctx, enum vdec_get_param_type type,
		      void *out)
{
	int ret = 0;

	mtk_vdec_lock(ctx);
	ret = ctx->dec_if->get_param(ctx->drv_handle, type, out);
	mtk_vdec_unlock(ctx);

	return ret;
}

int vdec_if_release(struct mtk_vcodec_ctx *ctx)
{
	int ret = 0;

	if (ctx->drv_handle == 0)
		return 0;

#if ENABLE_MMDVFS_VDEC
	mtk_v4l2_debug(0, "last decode time %lldms, Time taken for decode execution: %lldms  %10lld bytes\n",
			ktime_to_ms(ctx->dev->decode_time),
			ktime_to_ms(ctx->dev->monitor_window),
			ctx->dev->decode_bs_size);

	mtk_v4l2_debug(0, "[%d] Time taken for decode execution: %4lldms, total_bs_size=%10lld B, %10lld bpms\n",
			ctx->idx,
			ktime_to_ms(ctx->decode_time),
			ctx->total_bs_size,
			((ctx->total_bs_size * 8)/(ktime_to_ms(ctx->decode_time))));

#endif

	mtk_vdec_lock(ctx);
	mtk_vcodec_dec_clock_on(&ctx->dev->pm);
	ret = ctx->dec_if->deinit(ctx->drv_handle);
	mtk_vcodec_dec_clock_off(&ctx->dev->pm);
	mtk_vdec_unlock(ctx);

	ctx->drv_handle = 0;
	return ret;
}

