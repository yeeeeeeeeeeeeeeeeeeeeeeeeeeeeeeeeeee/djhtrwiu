/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 * Author: Xia Jiang <xia.jiang@mediatek.com>
 *
 */
#ifndef _MTK_JPEG_ENC_REG_H
#define _MTK_JPEG_ENC_REG_H
#define MTK_JPEG_COMP_MAX		3

#define JPEG_DRV_ENC_INT_STATUS_DONE			BIT(0)
#define JPEG_DRV_ENC_INT_STATUS_STALL			BIT(1)
#define JPEG_DRV_ENC_INT_STATUS_VCODEC_IRQ		BIT(4)
#define JPEG_DRV_ENC_INT_STATUS_MASK_ALLIRQ		0x13

#define JPGENC_RSTB				0x100
#define JPGENC_CTRL				0x104
#define JPGENC_QUALITY				0x108
#define JPGENC_BLK_NUM				0x10C
#define JPGENC_BLK_CNT				0x110
#define JPGENC_INT_STS				0x11C
#define JPGENC_DST_ADDR0			0x120
#define JPGENC_DMA_ADDR0			0x124
#define JPGENC_STALL_ADDR0			0x128
#define JPGENC_OFFSET_ADDR			0x138
#define JPGENC_RST_MCU_NUM			0x150
#define JPGENC_IMG_SIZE				0x154
#define JPGENC_DEBUG_INFO0			0x160
#define JPGENC_DEBUG_INFO1			0x164
#define JPGENC_TOTAL_CYCLE			0x168
#define JPGENC_BYTE_OFFSET_MASK			0x16C
#define JPGENC_SRC_LUMA_ADDR			0x170
#define JPGENC_SRC_CHROMA_ADDR			0x174
#define JPGENC_STRIDE				0x178
#define JPGENC_IMG_STRIDE			0x17C
#define JPGENC_DCM_CTRL				0x300
#define JPGENC_CODEC_SEL			0x314
#define JPGENC_ULTRA_THRES			0x318

#define JPGENC_FORMAT(x)		(((x) & 3) << 3)
#define JPGENC_WIDTH_HEIGHT(w, h)	(((w) << 16) | (h))
#define JPGENC_INIT_OFFSET(x)		((x) & (~0xF))
#define JPGENC_OFFSET_MASK(x)		((x) & 0xF)
#define JPGENC_DST_ADDR(x)		((x) & (~0xF))
#define JPGENC_STALL_ADDR(x, y)		(((x) + (y)) & (~0xF))
#define JPGENC_QUALITY_MASK		0xFFFF0000
#define JPGENC_SET_QUALITY(x, y)	(((x) & JPGENC_QUALITY_MASK) | (y))

#endif /* _MTK_JPEG_ENC_REG_H */
