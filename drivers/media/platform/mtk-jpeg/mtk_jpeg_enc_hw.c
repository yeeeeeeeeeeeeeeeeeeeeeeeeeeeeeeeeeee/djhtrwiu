// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 * Author: Xia Jiang <xia.jiang@mediatek.com>
 *
 */

#include <linux/io.h>
#include <linux/kernel.h>
#include <media/videobuf2-core.h>

#include "mtk_jpeg_enc_hw.h"

void mtk_jpeg_enc_reset(void __iomem *base)
{
	writel(BIT(0) & ~BIT(0), base + JPGENC_RSTB);
	writel(BIT(0), base + JPGENC_RSTB);
	writel(BIT(0) & ~BIT(0),
	       base + JPGENC_CODEC_SEL);
}

u32 mtk_jpeg_enc_get_int_status(void __iomem *base)
{
	u32 ret;

	ret = readl(base + JPGENC_INT_STS) &
		    JPEG_DRV_ENC_INT_STATUS_MASK_ALLIRQ;
	if (ret)
		writel(0, base + JPGENC_INT_STS);

	return ret;
}

static u32 mtk_jpeg_enc_get_file_size(void __iomem *base)
{
	return readl(base + JPGENC_DMA_ADDR0) - readl(base + JPGENC_DST_ADDR0);
}

u32 mtk_jpeg_enc_enum_result(void __iomem *base, u32 irq_status, u32 *file_size)
{
	*file_size = mtk_jpeg_enc_get_file_size(base);
	if (irq_status & JPEG_DRV_ENC_INT_STATUS_DONE)
		return MTK_JPEG_ENC_RESULT_DONE;
	else if (irq_status & JPEG_DRV_ENC_INT_STATUS_STALL)
		return MTK_JPEG_ENC_RESULT_STALL;
	else if (irq_status & JPEG_DRV_ENC_INT_STATUS_VCODEC_IRQ)
		return MTK_JPEG_ENC_RESULT_VCODEC_IRQ;
	return MTK_JPEG_ENC_RESULT_ERROR_UNKNOWN;
}

static void mtk_jpeg_enc_set_blk_num(void __iomem *base, u32 blk_num)
{
	writel(blk_num, base + JPGENC_BLK_NUM);
}

static void mtk_jpeg_enc_set_encFormat(void __iomem *base, u32 enc_format)
{
	u32 val;
	u32 value;

	val = JPGENC_FORMAT(enc_format);

	value = readl(base + JPGENC_CTRL);
	value &= ~JPEG_ENC_CTRL_YUV_BIT;
	value |= val;
	writel(value, base + JPGENC_CTRL);
}

static void mtk_jpeg_enc_set_img_size(void __iomem *base, u32 width, u32 height)
{
	u32 value;

	value = JPGENC_WIDTH_HEIGHT(width, height);
	writel(value, base + JPGENC_IMG_SIZE);
}

static void mtk_jpeg_enc_set_src_img(void __iomem *base, u32 width,
				u32 height, u32 yuv_format, u32 total_encdu)
{

	mtk_jpeg_enc_set_img_size(base, width, height);
	mtk_jpeg_enc_set_encFormat(base, yuv_format);
	mtk_jpeg_enc_set_blk_num(base, total_encdu);
}

static void mtk_jpeg_enc_set_src_buf(void __iomem *base, u32 img_stride,
				u32 mem_stride, u32 src_addr, u32 src_addr_c)
{
	writel(img_stride, base + JPGENC_IMG_STRIDE);
	writel(mem_stride, base + JPGENC_STRIDE);
	writel(src_addr, base + JPGENC_SRC_LUMA_ADDR);
	writel(src_addr_c, base + JPGENC_SRC_CHROMA_ADDR);
}

static void mtk_jpeg_enc_set_dst_buf(void __iomem *base, u32 dst_addr,
			u32 stall_size, u32 init_offset, u32 offset_mask)
{

	writel(JPGENC_INIT_OFFSET(init_offset), base + JPGENC_OFFSET_ADDR);
	writel(JPGENC_OFFSET_MASK(offset_mask), base + JPGENC_BYTE_OFFSET_MASK);
	writel(JPGENC_DST_ADDR(dst_addr), base + JPGENC_DST_ADDR0);
	writel(JPGENC_STALL_ADDR(dst_addr, stall_size),
	       base + JPGENC_STALL_ADDR0);
}

static void mtk_jpeg_enc_set_quality(void __iomem *base, u32 quality)
{
	u32 value;

	value = readl(base + JPGENC_QUALITY);
	value = JPGENC_SET_QUALITY(value, quality);
	writel(value, base + JPGENC_QUALITY);
}

static void mtk_jpeg_enc_set_restart_interval(void __iomem *base,
					u32 restart_interval)
{
	u32 value;

	value = readl(base + JPGENC_CTRL);
	if (restart_interval)
		value |= JPEG_ENC_CTRL_RESTART_EN_BIT;
	else
		value &= ~JPEG_ENC_CTRL_RESTART_EN_BIT;
	writel(value, base + JPGENC_CTRL);
	writel(restart_interval, base + JPGENC_RST_MCU_NUM);
}

static void mtk_jpeg_enc_set_encode_mode(void __iomem *base, u32 exif_en)
{
	u32 value;

	value = readl(base + JPGENC_CTRL);
	value &= ~(JPEG_ENC_CTRL_FILE_FORMAT_BIT);
	writel(value, base + JPGENC_CTRL);

	if (exif_en) {
		value = readl(base + JPGENC_CTRL);
		value |= JPEG_ENC_EN_JFIF_EXIF;
		writel(value, base + JPGENC_CTRL);
	}
}

static void mtk_jpeg_enc_set_ctrl_cfg(void __iomem *base, u32 exif_en,
				u32 quality, u32 restart_interval)
{
	mtk_jpeg_enc_set_quality(base, quality);

	mtk_jpeg_enc_set_restart_interval(base, restart_interval);

	mtk_jpeg_enc_set_encode_mode(base, exif_en);
}

void mtk_jpeg_enc_start(void __iomem *base)
{
	u32 value;

	value = readl(base + JPGENC_CTRL);
	value |= (JPEG_ENC_CTRL_INT_EN_BIT | JPEG_ENC_CTRL_ENABLE_BIT);
	writel(value, base + JPGENC_CTRL);
}

void mtk_jpeg_enc_set_config(void __iomem *base,
				struct mtk_jpeg_enc_param *config,
				struct mtk_jpeg_enc_bs *bs,
				struct mtk_jpeg_enc_fb *fb)
{
	mtk_jpeg_enc_set_src_img(base, config->enc_w, config->enc_h,
				 config->enc_format, config->total_encdu);
	mtk_jpeg_enc_set_src_buf(base, config->img_stride, config->mem_stride,
				 fb->fb_addr[0].dma_addr,
				 fb->fb_addr[1].dma_addr);
	mtk_jpeg_enc_set_dst_buf(base, bs->dma_addr, bs->size,
				 bs->dma_addr_offset, bs->dma_addr_offsetmask);
	mtk_jpeg_enc_set_ctrl_cfg(base, config->enable_exif,
				  config->enc_quality,
				  config->restart_interval);
}
