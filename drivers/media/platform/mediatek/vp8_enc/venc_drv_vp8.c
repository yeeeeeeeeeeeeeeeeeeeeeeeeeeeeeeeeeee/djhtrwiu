/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: Daniel Hsiao <daniel.hsiao@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or
 * modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/interrupt.h>
#include <linux/time.h>

#include "mtk_vcodec_drv.h"
#include "mtk_vcodec_util.h"
#include "mtk_vcodec_intr.h"
#include "mtk_vcodec_enc.h"
#include "mtk_vcodec_pm.h"
#include "venc_drv_vp8.h"
#include "venc_drv_vp8_vpu.h"
#include "mtk_vpu_core.h"

#define vp8_enc_write_reg(h, addr, val)	writel(val, h->hw_base + addr)
#define vp8_enc_read_reg(h, addr) readl(h->hw_base + addr)

#define VENC_PIC_BITSTREAM_BYTE_CNT 0x0098
#define VENC_PIC_BITSTREAM_BYTE_CNT1 0x00E8
#define VENC_IRQ_STATUS_ENC_FRM_INT 0x04

int vp8_enc_alloc_work_buf(struct venc_vp8_handle *hndl)
{
	int i, j;
	int ret = 0;
	struct venc_vp8_vpu_buf *wb = hndl->vpu_inst.drv->wb;

	VP8_ENC_LOGD(hndl, "->\n");
	for (i = 0; i < VENC_VP8_VPU_WORK_BUF_MAX; i++) {
		/*
		 * Only temporal scalability mode will use RC_CODE2 & RC_CODE3
		 * Each three temporal layer has its own rate control code.
		 */
		if ((i >= VENC_VP8_VPU_WORK_BUF_RC_CODE2) && !hndl->ts_mode)
			break;

		/*
		 * This 'wb' structure is set by VPU side and shared to AP for
		 * buffer allocation and physical addr mapping. For most of
		 * the buffers, AP will allocate the buffer according to 'size'
		 * field and store the physical addr in 'pa' field. For the
		 * RC_CODEx buffers, they are pre-allocated in the VPU side,
		 * and save the VPU addr in the 'vpua' field. The AP will
		 * translate the VPU addr to the corresponding physical addr
		 * and store in 'pa' field.
		 */
		if (i < VENC_VP8_VPU_WORK_BUF_RC_CODE) {
			hndl->work_buf[i].size = wb[i].size;
			if (mtk_vcodec_mem_alloc(hndl->ctx,
						 &hndl->work_buf[i])) {
				VP8_ENC_LOGE(hndl,
					     "cannot alloc work_buf[%d]\n", i);
				ret = -ENOMEM;
				goto err_alloc;
			}
			wb[i].pa = hndl->work_buf[i].pa;

			VP8_ENC_LOGD(hndl,
				     "work_buf[%d] va=0x%p,pa=0x%p,size=0x%lx\n",
				     i, hndl->work_buf[i].va,
				     (void *)hndl->work_buf[i].pa,
				     hndl->work_buf[i].size);
		} else {
			hndl->work_buf[i].size = wb[i].size;
			hndl->work_buf[i].va =
				vpu_mapping_dm_addr(hndl->dev,
						    (uintptr_t *)
						    (unsigned long)wb[i].vpua);
#ifdef CONFIG_MTK_IOMMU
			hndl->work_buf[i].pa =
				(dma_addr_t)vpu_mapping_iommu_dm_addr(hndl->dev,
					(uintptr_t *)(unsigned long)wb[i].vpua);
#else
			hndl->work_buf[i].pa =
				(dma_addr_t)vpu_mapping_ext_mem_addr(hndl->dev,
					hndl->work_buf[i].va);
#endif
			wb[i].pa = hndl->work_buf[i].pa;
		}
	}
	VP8_ENC_LOGD(hndl, "<-\n");

	return ret;

err_alloc:
	for (j = 0; j < i; j++)
		mtk_vcodec_mem_free(hndl->ctx,
				    &hndl->work_buf[j]);
	return ret;
}

int vp8_enc_free_work_buf(struct venc_vp8_handle *hndl)
{
	int i;

	VP8_ENC_LOGD(hndl, "->\n");
	/* Except the RC_CODEx buffers, other buffers need to be freed by AP. */
	for (i = 0; i < VENC_VP8_VPU_WORK_BUF_RC_CODE; i++) {
		if (mtk_vcodec_mem_free(hndl->ctx,
					&hndl->work_buf[i])) {
			VP8_ENC_LOGE(hndl, "cannot free work_buf[%d]\n", i);
			return -ENOMEM;
		}
	}
	VP8_ENC_LOGD(hndl, "<-\n");

	return 0;
}

static void vp8_enc_lock_hw(struct venc_vp8_handle *hndl)
{
	struct mtk_vcodec_ctx *ctx = hndl->ctx;

	VP8_ENC_LOGD(hndl, "->\n");

	mtk_venc_lock(ctx);
	mtk_vcodec_enc_pw_on();
	enable_irq(ctx->dev->enc_lt_irq);

	VP8_ENC_LOGD(hndl, "<-\n");
}

static void vp8_enc_unlock_hw(struct venc_vp8_handle *hndl)
{
	struct mtk_vcodec_ctx *ctx = hndl->ctx;

	VP8_ENC_LOGD(hndl, "->\n");

	disable_irq(ctx->dev->enc_lt_irq);
	mtk_vcodec_enc_pw_off();
	mtk_venc_unlock(ctx);

	VP8_ENC_LOGD(hndl, "<-\n");
}

static unsigned int vp8_enc_wait_venc_done(struct venc_vp8_handle *hndl)
{
	struct mtk_vcodec_ctx *ctx = (struct mtk_vcodec_ctx *)hndl->ctx;
	unsigned int irq_status;

	mtk_vcodec_wait_for_done_ctx(ctx, MTK_INST_IRQ_RECEIVED, 1000, true);
	irq_status = ctx->irq_status;
	VP8_ENC_LOGD(hndl, "isr return %x\n", irq_status);

	return irq_status;
}

/*
 * Compose ac_tag, bitstream header and bitstream payload into
 * one bitstream buffer.
 */
static int vp8_enc_compose_one_frame(struct venc_vp8_handle *hndl,
				     struct venc_bs_buf *bs_buf)
{
	unsigned int is_key;
	unsigned int tag_sz;
	unsigned int bs_size;
	unsigned int bs_hdr_len;
	unsigned char ac_tag[10];

	bs_size = vp8_enc_read_reg(hndl,
				   VENC_PIC_BITSTREAM_BYTE_CNT);
	bs_hdr_len = vp8_enc_read_reg(hndl,
				      VENC_PIC_BITSTREAM_BYTE_CNT1);

	/* if a frame is key frame, is_key is 0 */
	is_key = (hndl->frm_cnt %
		  hndl->vpu_inst.drv->config.intra_period) ? 1 : 0;
	*(unsigned int *)ac_tag = (bs_hdr_len << 5) | 0x10 | is_key;
	/* key frame */
	if (is_key == 0) {
		ac_tag[3] = 0x9d;
		ac_tag[4] = 0x01;
		ac_tag[5] = 0x2a;
		ac_tag[6] = hndl->vpu_inst.drv->config.pic_w;
		ac_tag[7] = hndl->vpu_inst.drv->config.pic_w >> 8;
		ac_tag[8] = hndl->vpu_inst.drv->config.pic_h;
		ac_tag[9] = hndl->vpu_inst.drv->config.pic_h >> 8;
	}
	tag_sz = (is_key == 0) ? 10 : 3;

	if (bs_buf->bs_addr.size <= bs_hdr_len + bs_size + tag_sz) {
		VP8_ENC_LOGE(hndl, "bitstream buf size is too small(%ld)\n",
			     bs_buf->bs_addr.size);
		return -EINVAL;
	}
	memmove((void *)(bs_buf->bs_addr.va + bs_hdr_len + tag_sz),
		(void *)(bs_buf->bs_addr.va), bs_size);
	memcpy((void *)(bs_buf->bs_addr.va + tag_sz),
	       hndl->work_buf[VENC_VP8_VPU_WORK_BUF_BS_HD].va,
	       bs_hdr_len);
	memcpy((void *)(bs_buf->bs_addr.va), ac_tag, tag_sz);
	bs_buf->bs_size = bs_size + bs_hdr_len + tag_sz;

	return 0;
}

int vp8_enc_encode_frame(struct venc_vp8_handle *hndl,
			 struct venc_frm_buf *frm_buf,
			 struct venc_bs_buf *bs_buf)
{
	unsigned int irq_status;

	VP8_ENC_LOGD(hndl, "->frm_cnt=%d\n", hndl->frm_cnt);

	vp8_enc_lock_hw(hndl);

	if (vp8_enc_vpu_encode(hndl, frm_buf, bs_buf)) {
		VP8_ENC_LOGE(hndl, "vp8_enc_vpu_encode failed\n");
		return -EINVAL;
	}

	irq_status = vp8_enc_wait_venc_done(hndl);
	if (irq_status != VENC_IRQ_STATUS_ENC_FRM_INT) {
		VP8_ENC_LOGE(hndl, "irq_status=%d failed\n", irq_status);
		return -EINVAL;
	}

	if (vp8_enc_compose_one_frame(hndl, bs_buf)) {
		VP8_ENC_LOGE(hndl, "vp8_enc_compose_one_frame failed\n");
		return -EINVAL;
	}

	vp8_enc_unlock_hw(hndl);

	hndl->frm_cnt++;
	VP8_ENC_LOGD(hndl, "<-size=%ld\n", bs_buf->bs_size);

	return 0;
}
