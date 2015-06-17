/*
* Copyright (c) 2015 MediaTek Inc.
* Author: Jungchang Tsao <jungchang.tsao@mediatek.com>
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

#include <linux/types.h>

#include "vdec_drv_vp8_if.h"
#include "vdec_drv_vp8.h"
#include "vdec_drv_vp8_utility.h"

static int vp8_rd_finish_fg(struct vdec_vp8_handle *handle)
{
	VP8_DEC_LOGD(handle->log, "vp8_rd_finish_fg +\n");

	mtk_vcodec_wait_for_done_ctx(handle->ctx, MTK_INST_IRQ_RECEIVED, 200,
				     true);

	if (0 != vp8_dec_vpu_end(handle)) {
		VP8_DEC_LOGE(handle->log, "[E]vp8_rd_finish_fg -\n");
		return VP8_WAIT_ISR_STATUS_TIMEOUT;
	}

	VP8_DEC_LOGD(handle->log, "vp8_rd_finish_fg -\n");

	return VP8_WAIT_ISR_STATUS_DONE;
}

static int vp8_dec_finish(struct vdec_vp8_handle *handle,
			  struct vdec_vp8_frm_hdr *frm_hdr)
{
	struct vdec_vp8_fb_node *node;

	VP8_DEC_LOGD(handle->log, "vp8_dec_finish +\n");

	if (0 != frm_hdr->prev_y_addr_va) {
		list_for_each_entry(node, &handle->dec_use_list, list) {
			struct vdec_fb *fb = (struct vdec_fb *)node->fb;

			if (frm_hdr->prev_y_addr_va == fb->base.va) {
				list_move_tail(&node->list,
					       &handle->dec_free_list);
				break;
			}
		}
	}

	node = list_first_entry(&handle->dec_fb_list, struct vdec_vp8_fb_node,
				list);
	node->fb = handle->cur_fb;
	list_move_tail(&node->list, &handle->dec_use_list);
	node = list_first_entry(&handle->disp_fb_list, struct vdec_vp8_fb_node,
				list);
	node->fb = handle->cur_fb;
	list_move_tail(&node->list, &handle->disp_rdy_list);

	VP8_DEC_LOGD(handle->log, "vp8_dec_finish -\n");

	return 0;
}

static int vp8_chk_crc(struct vdec_vp8_handle *handle)
{
	VP8_DEC_LOGD(handle->log, "vp8_chk_crc +\n");

	handle->crc_result.crc_y0 = vp8_read_misc(handle,
					VP8_DEC_CFGF_002);
	handle->crc_result.crc_y1 = vp8_read_misc(handle,
					VP8_DEC_CFGF_003);
	handle->crc_result.crc_y2 = vp8_read_misc(handle,
					VP8_DEC_CFGF_004);
	handle->crc_result.crc_y3 = vp8_read_misc(handle,
					VP8_DEC_CFGF_005);

	handle->crc_result.crc_c0 = vp8_read_misc(handle,
					VP8_DEC_CFGF_006);
	handle->crc_result.crc_c1 = vp8_read_misc(handle,
					VP8_DEC_CFGF_007);
	handle->crc_result.crc_c2 = vp8_read_misc(handle,
					VP8_DEC_CFGF_008);
	handle->crc_result.crc_c3 = vp8_read_misc(handle,
					VP8_DEC_CFGF_009);

#if VP8_DEC_CRC_DUMP
	VP8_DEC_LOG_CRC(handle->log, "%08x", handle->crc_result.crc_y0);
	VP8_DEC_LOG_CRC(handle->log, "%08x", handle->crc_result.crc_y1);
	VP8_DEC_LOG_CRC(handle->log, "%08x", handle->crc_result.crc_y2);
	VP8_DEC_LOG_CRC(handle->log, "%08x", handle->crc_result.crc_y3);

	VP8_DEC_LOG_CRC(handle->log, "%08x", handle->crc_result.crc_c0);
	VP8_DEC_LOG_CRC(handle->log, "%08x", handle->crc_result.crc_c1);
	VP8_DEC_LOG_CRC(handle->log, "%08x", handle->crc_result.crc_c2);
	VP8_DEC_LOG_CRC(handle->log, "%08x", handle->crc_result.crc_c3);
#endif

	VP8_DEC_LOGD(handle->log, "vp8_chk_crc -\n");

	return 0;
}

static int vp8_fb_use_list_to_fb_free_list(struct vdec_vp8_handle *handle)
{
	struct vdec_vp8_fb_node *node, *tmp;

	list_for_each_entry_safe(node, tmp, &handle->dec_use_list, list)
		list_move_tail(&node->list, &handle->dec_free_list);

	return 0;
}

int vp8_get_hw_reg_base(struct vdec_vp8_handle *handle)
{
	VP8_DEC_LOGD(handle->log, "vp8_get_hw_reg_base +\n");

	handle->hw_reg_base.sys = mtk_vcodec_get_reg_addr(
					       handle->ctx, VDEC_SYS);
	handle->hw_reg_base.misc = mtk_vcodec_get_reg_addr(
			handle->ctx, VDEC_MISC);
	handle->hw_reg_base.ld = mtk_vcodec_get_reg_addr(
			handle->ctx, VDEC_LD);
	handle->hw_reg_base.top = mtk_vcodec_get_reg_addr(
					       handle->ctx, VDEC_TOP);
	handle->hw_reg_base.cm = mtk_vcodec_get_reg_addr(
			handle->ctx, VDEC_CM);
	handle->hw_reg_base.ad = mtk_vcodec_get_reg_addr(
					      handle->ctx, VDEC_AD);
	handle->hw_reg_base.av = mtk_vcodec_get_reg_addr(
					       handle->ctx, VDEC_AV);
	handle->hw_reg_base.hwp = mtk_vcodec_get_reg_addr(
			handle->ctx, VDEC_PP);
	handle->hw_reg_base.hwd = mtk_vcodec_get_reg_addr(
					       handle->ctx, VDEC_HWD);
	handle->hw_reg_base.hwb = mtk_vcodec_get_reg_addr(
					      handle->ctx, VDEC_HWB);

	VP8_DEC_LOGD(handle->log, "vp8_get_hw_reg_base -\n");

	return 0;
}

int vp8_alloc_work_buf(struct vdec_vp8_handle *handle)
{
	int result;
	struct vdec_vp8_work_buf *work_buf = &handle->vpu.drv->work_buf;

	struct mtk_vcodec_mem *mem = NULL;

	VP8_DEC_LOGD(handle->log, "vp8_alloc_work_buf +\n");

	work_buf->work_y_buf.va = NULL;
	work_buf->work_y_buf.pa = 0;

	work_buf->dump_arf_y_buf.va = NULL;
	work_buf->dump_arf_y_buf.pa = 0;

	work_buf->dump_gld_y_buf.va = NULL;
	work_buf->dump_gld_y_buf.pa = 0;

	work_buf->dump_lst_y_buf.va = NULL;
	work_buf->dump_lst_y_buf.pa = 0;

	mem = &work_buf->vld_wrapper_work;
	mem->size = VP8_CFG_STA_008;
	result = mtk_vcodec_mem_alloc(handle->ctx, mem);
	if (result) {
		VP8_DEC_LOGE(handle->log,
			     "[E]Cannot allocate vld_wrapper_work\n");
		return -ENOMEM;
	}
	memset(mem->va, 0, VP8_CFG_STA_008);

	mem = &work_buf->pp_wrapper_work;
	mem->size = VP8_CFG_STA_009;
	result = mtk_vcodec_mem_alloc(handle->ctx, mem);
	if (result) {
		VP8_DEC_LOGE(handle->log,
			     "[E]Cannot allocate pp_wrapper_work\n");
		return -ENOMEM;
	}
	memset(mem->va, 0, VP8_CFG_STA_009);

	VP8_DEC_LOGD(handle->log, "vp8_alloc_work_buf -\n");

	return 0;
}

int vp8_free_work_buf(struct vdec_vp8_handle *handle)
{
	struct mtk_vcodec_mem *mem = NULL;
	struct vdec_vp8_work_buf *work_buf = &handle->vpu.drv->work_buf;

	VP8_DEC_LOGD(handle->log, "vp8_free_work_buf +\n");

	mem = &work_buf->vld_wrapper_work;
	if (mem->va)
		mtk_vcodec_mem_free(handle->ctx, mem);
	VP8_DEC_LOGD(handle->log, " vp8_free_work_buf <VLDWrapperWork>\n");

	mem = &work_buf->pp_wrapper_work;
	if (mem->va)
		mtk_vcodec_mem_free(handle->ctx, mem);
	VP8_DEC_LOGD(handle->log, " vp8_free_work_buf <PPWrapperWork>\n");

	VP8_DEC_LOGD(handle->log, "vp8_free_work_buf -\n");

	return 0;
}

int vp8_init_proc(struct vdec_vp8_handle *handle,
		  struct vdec_pic_info *pic_info)
{
	unsigned int i;
	struct vdec_vp8_frm_hdr *frm_hdr = &handle->vpu.drv->frm_hdr;
	struct vdec_vp8_drv_prm *drv_info = &handle->vpu.drv->drv_info;
	struct vdec_vp8_work_buf *work_buf = &handle->vpu.drv->work_buf;

	VP8_DEC_LOGD(handle->log, "vp8_init_proc +\n");

	INIT_LIST_HEAD(&handle->dec_fb_list);
	INIT_LIST_HEAD(&handle->dec_use_list);
	INIT_LIST_HEAD(&handle->dec_free_list);
	INIT_LIST_HEAD(&handle->disp_fb_list);
	INIT_LIST_HEAD(&handle->disp_rdy_list);
	for (i = 0; i < VP8_CFG_STA_004; i++) {
		INIT_LIST_HEAD(&handle->dec_fb[i].list);
		handle->dec_fb[i].fb = NULL;
		list_add_tail(&handle->dec_fb[i].list, &handle->dec_fb_list);
		INIT_LIST_HEAD(&handle->disp_fb[i].list);
		handle->disp_fb[i].fb = NULL;
		list_add_tail(&handle->disp_fb[i].list, &handle->disp_fb_list);
	}

	drv_info->byte_cnt = 0;
	drv_info->cur_buf_idx = 0; /* Current frame buf Index */
	drv_info->lst_buf_idx = 1; /* Last frame buf Index */
	drv_info->gld_buf_idx = 2; /* Golden frame buf Index */
	drv_info->alt_buf_idx = 3; /* Alternative frame buf Index */

	pic_info->pic_w = frm_hdr->width;
	pic_info->pic_h = frm_hdr->height;
	pic_info->buf_w = work_buf->frmbuf_width;
	pic_info->buf_h = work_buf->frmbuf_height;

	VP8_DEC_LOGI(handle->log,
		     "vp8_init_proc (PicW, PicH, BufW, BufH) = (%d, %d, %d, %d) -\n",
		     pic_info->pic_w, pic_info->pic_h, pic_info->buf_w,
		     pic_info->buf_h);

	VP8_DEC_LOGD(handle->log, "vp8_init_proc -\n");

	return 0;
}

int vp8_dec_proc(struct vdec_vp8_handle *handle)
{
	struct vdec_vp8_frm_hdr *frm_hdr = &handle->vpu.drv->frm_hdr;

	VP8_DEC_LOGD(handle->log, "vp8_dec_proc +\n");

	frm_hdr->cur_fb_addr_va = handle->cur_fb->base.va;
	frm_hdr->cur_fb_addr_pa = handle->cur_fb->base.pa;

	if (0 != vp8_dec_vpu_start(handle)) {
		VP8_DEC_LOGE(handle->log, "[E]vp8_dec_vpu_start -\n");
		return -EINVAL;
	}

	VP8_DEC_LOGD(handle->log, "vp8_dec_proc -\n");

	return 0;
}

int vp8_check_proc(struct vdec_vp8_handle *handle)
{
	struct vdec_vp8_frm_hdr *frm_hdr = &handle->vpu.drv->frm_hdr;
	enum vdec_vp8_wait_isr_status  irq_sta;

	VP8_DEC_LOGD(handle->log, "vp8_check_proc +\n");

	irq_sta = vp8_rd_finish_fg(handle);

	switch (irq_sta) {
	case VP8_WAIT_ISR_STATUS_DONE:
		handle->dec_err = false;
		handle->dec_status = VP8_DEC_FRAME_DONE;
		break;

	case VP8_WAIT_ISR_STATUS_TIMEOUT:
		VP8_DEC_LOGE(handle->log, "[E]Decoding Timeout !\n");
	default:
		handle->dec_err = true;
		handle->dec_status = VP8_DEC_PROCESSING;
		return -EINVAL;
	}

	vp8_dec_finish(handle, frm_hdr);

	vp8_chk_crc(handle);

	VP8_DEC_LOGD(handle->log, "vp8_check_proc -\n");

	return 0;
}

int vp8_reset(struct vdec_vp8_handle *handle)
{
	struct vdec_vp8_drv_prm *drv_info = &handle->vpu.drv->drv_info;
	struct vdec_vp8_work_buf *work_buf = &handle->vpu.drv->work_buf;

	VP8_DEC_LOGD(handle->log, "vp8_reset +\n");

	vp8_fb_use_list_to_fb_free_list(handle);

	drv_info->byte_cnt = 0;
	drv_info->cur_buf_idx = 0;	/* Current frame buf Index */
	drv_info->lst_buf_idx = 1;	/* Last frame buf Index */
	drv_info->gld_buf_idx = 2;	/* Golden frame buf Index */
	drv_info->alt_buf_idx = 3;	/* Alternative frame buf Index */

	work_buf->work_y_buf.va = NULL;
	work_buf->work_y_buf.pa = 0;
	work_buf->work_y_buf.va = NULL;
	work_buf->work_y_buf.pa = 0;

	work_buf->dump_arf_y_buf.va = NULL;
	work_buf->dump_arf_y_buf.pa = 0;
	work_buf->dump_arf_y_buf.va = NULL;
	work_buf->dump_arf_y_buf.pa = 0;

	work_buf->dump_gld_y_buf.va = NULL;
	work_buf->dump_gld_y_buf.pa = 0;
	work_buf->dump_gld_y_buf.va = NULL;
	work_buf->dump_gld_y_buf.pa = 0;

	work_buf->dump_lst_y_buf.va = NULL;
	work_buf->dump_lst_y_buf.pa = 0;
	work_buf->dump_lst_y_buf.va = NULL;
	work_buf->dump_lst_y_buf.pa = 0;

	VP8_DEC_LOGD(handle->log, "vp8_reset -\n");

	return 0;
}

int vp8_add_to_fb_free_list(struct vdec_vp8_handle *handle, void *fb)
{
	struct vdec_vp8_fb_node *node;

	node = list_first_entry(&handle->dec_fb_list, struct vdec_vp8_fb_node,
				list);
	node->fb = fb;
	list_move_tail(&node->list, &handle->dec_free_list);

	return 0;
}
