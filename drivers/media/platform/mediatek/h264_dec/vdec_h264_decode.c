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

#include <linux/module.h>
#include <linux/slab.h>

#include "mtk_vcodec_intr.h"
#include "mtk_vcodec_util.h"

#include "vdec_h264_decode.h"

bool vdec_h264_debug;
module_param(vdec_h264_debug, bool, 0644);

const unsigned int WAIT_INTR_TIMEOUT = 200;

static int alloc_mv_buf(struct vdec_h264_inst *inst, unsigned int buf_sz,
			bool free)
{
	int i;
	int err;
	struct mtk_vcodec_mem *mem = NULL;

	for (i = 0; i < H264_MAX_FB_NUM; i++) {
		mem = &inst->m_mvbuf[i];
		if (free)
			err = mtk_vcodec_mem_free(inst->ctx, mem);
		mem->size = buf_sz;
		err = mtk_vcodec_mem_alloc(inst->ctx, mem);
		if (err) {
			H264_DEC_LOGE(inst, "failed to allocate mv buf\n");
			return -ENOMEM;
		}
		inst->vsi->mv_buf_pa[i] = (unsigned int)mem->pa;
	}

	return 0;
}

static void free_all_working_buf(struct vdec_h264_inst *inst)
{
	int i;
	struct mtk_vcodec_mem *mem = NULL;

	if (!inst)
		return;

	H264_DEC_LOGD(inst, "%s()->\n", __func__);

	mem = &inst->ppl_buf;
	if (mem->va)
		mtk_vcodec_mem_free(inst->ctx, mem);

	for (i = 0; i < H264_MAX_FB_NUM; i++) {
		mem = &inst->m_mvbuf[i];
		if (mem->va)
			mtk_vcodec_mem_free(inst->ctx, mem);
	}
}

static int allocate_all_working_buf(struct vdec_h264_inst *inst,
				    struct vdec_seq_info *seq)
{
	int err = 0;
	unsigned int mv_buf_sz;

	inst->ppl_buf.size = BUF_PREDICTION_SZ + BUF_PP_SZ + BUF_LD_SZ;
	err = mtk_vcodec_mem_alloc(inst->ctx, &inst->ppl_buf);
	if (err) {
		H264_DEC_LOGE(inst, "failed to allocate ppl buf\n");
		return -ENOMEM;
	}
	inst->vsi->ppl_buf_pa = (unsigned int)inst->ppl_buf.pa;

	mv_buf_sz = 4 * 16 * (seq->width/16) * (seq->height/16);
	err = alloc_mv_buf(inst, mv_buf_sz, false);
	if (err != 0)
		return -ENOMEM;

	return 0;
}

static void put_fb_to_free(struct vdec_h264_inst *inst, struct vdec_fb *fb)
{
	struct h264_ring_fb_list *list;

	list = &inst->vsi->list_free;
	if (list->count == H264_MAX_FB_NUM) {
		H264_DEC_LOGE(inst, "[FB] put fb free_list full\n");
		return;
	}

	H264_DEC_LOGD(inst, "[FB] put fb into free_list @(0x%lx, 0x%lx)\n",
		      fb->base.va, fb->base.pa);

	list->fb_list[list->w].fb = fb;
	list->w = (list->w == H264_MAX_FB_NUM - 1) ? 0 : list->w + 1;
	list->count++;
}

int vdec_h264_destroy(unsigned long h_inst)
{
	struct vdec_h264_inst *inst = NULL;

	if (!h_inst)
		return -EINVAL;

	inst = (struct vdec_h264_inst *)h_inst;

	H264_DEC_LOGD(inst, "%s()->\n", __func__);

	vdec_h264_vpu_deinit(inst);
	free_all_working_buf(inst);

	kfree(inst);
	return 0;
}

int vdec_h264_open(struct vdec_h264 *h, unsigned char *bs_buf,
		   unsigned int buf_sz, unsigned int bs_pa,
		   unsigned long *h_inst, struct vdec_seq_info *seq)
{
	struct vdec_h264_inst *inst = NULL;
	int err;

	if (!h	|| !bs_buf || (buf_sz <= 0) || !h_inst || !seq) {
		pr_err("%s() invalid args\n", __func__);
		return -EINVAL;
	}

	inst = kzalloc(sizeof(*inst), GFP_KERNEL);
	if (!inst)
		return -ENOMEM;

	inst->ctx = h->ctx;
	inst->dev = mtk_vcodec_get_plat_dev(h->ctx);
	inst->ctx_id = mtk_vcodec_get_ctx_id(h->ctx);

	H264_DEC_LOGD(inst, "%s() buf=%p pa=0x%x sz=0x%x\n", __func__, bs_buf,
		      bs_pa, buf_sz);

	err = vdec_h264_vpu_init((void *)inst, bs_pa, buf_sz);
	if (err) {
		H264_DEC_LOGE(inst, "vdec_h264 init err=%d\n", err);
		goto error;
	}

	err = vdec_h264_vpu_get_param((void *)inst, VDEC_H264_GET_SEQ_INFO,
				      seq);
	if (err)
		goto error;

	err = allocate_all_working_buf(inst, seq);
	if (err)
		goto error;

	H264_DEC_LOGD(inst, "%s() H264 Instance >> %p\n", __func__, inst);

	*h_inst = (unsigned long)inst;
	return 0;
error:
	free_all_working_buf(inst);
	kfree(inst);

	return err;
}

static int check_start_code(unsigned char *data, unsigned int data_sz,
			    unsigned int *offset)
{
	int idx = 0;

	/* A start code is 2 or 3 0x00 bytes followed with a 0x01 byte */
	if (0 == data[idx]) {
		idx = 0;
		while (data[idx] != 0x01) {
			if (data[idx] != 0x0)
				return -EILSEQ;
			idx++;
			if (idx >= data_sz)
				return -EILSEQ;
		}
		idx++;
	}

	if (idx > 4)
		return -EILSEQ;

	*offset = idx;
	return 0;
}

int vdec_h264_decode(unsigned long h_inst, unsigned char *buf,
		     unsigned int buf_sz, struct vdec_ringbuf *bs,
		     struct vdec_fb *fb)
{
	struct vdec_h264_inst *inst = NULL;
	int idx = 0;
	int err = 0;
	unsigned int nal_start;
	unsigned int nal_type;
	unsigned int res_chg;
	unsigned long vdec_fb_addr;
	unsigned int fb_pa;

	if (!h_inst)
		goto err_free_fb_out;

	inst = (struct vdec_h264_inst *)h_inst;

	fb_pa = fb ? (unsigned int)fb->base.pa : 0;

	H264_DEC_LOGD(inst, "\n ### %s() ### [%d] FB PA=0x%x(0x%lx)->\n",
		      __func__, inst->num_nalu, fb_pa, (unsigned long)fb);

	vdec_fb_addr = (unsigned long)fb;

	if (bs == NULL) {
		vdec_h264_vpu_dec_start(inst, 0, 0, vdec_fb_addr, fb_pa,
					0, &res_chg);
		return 0;
	}

	err = check_start_code(buf, buf_sz, &idx);
	if (err)
		goto err_free_fb_out;

	nal_start = buf[idx];
	nal_type = NAL_TYPE(buf[idx]);
	H264_DEC_LOGD(inst, "\n -- NALU[%d] type %d --\n", inst->num_nalu,
		      nal_type);

	if (nal_type == H264_PPS) {
		if (buf_sz > BUF_HDR_PARSING_SZ) {
			err = -EILSEQ;
			goto err_free_fb_out;
		}
		buf_sz -= idx;
		memcpy(inst->vpu.hdr_buf, buf+idx, buf_sz);
	}

	err = vdec_h264_vpu_dec_start(inst, bs->base.pa, buf_sz, vdec_fb_addr,
				      fb_pa, nal_start, &res_chg);
	if (err) {
		H264_DEC_LOGE(inst, "dec_start err = %d\n", err);
		return err;
	}

	if (res_chg) {
		struct vdec_pic_info pic;
		unsigned int mv_buf_sz;

		err = vdec_h264_vpu_get_param(inst, VDEC_H264_GET_PIC_INFO,
					      &pic);
		if (err)
			return err;

		mv_buf_sz = 4 * 16 * (pic.buf_w/16) * (pic.buf_h/16);
		err = alloc_mv_buf(inst, mv_buf_sz, true);
		if (err)
			return err;
	}

	if ((nal_type == NON_IDR_SLICE) ||
	    (nal_type == IDR_SLICE)) {
		/* wait decoder done interrupt */
		mtk_vcodec_wait_for_done_ctx(inst->ctx, MTK_INST_IRQ_RECEIVED,
					     WAIT_INTR_TIMEOUT, true);
		vdec_h264_vpu_dec_end(inst);
	}

	H264_DEC_LOGD(inst, "\n ### %s() ### [%d] <-\n", __func__,
		      inst->num_nalu);
	inst->num_nalu++;
	return 0;

err_free_fb_out:
	put_fb_to_free(inst, fb);
	return err;
}

static void vdec_h264_get_fb(struct vdec_h264_inst *inst,
			     struct vdec_fb **pp_fb,
			     struct h264_ring_fb_list *list,
			     int list_no)
{
	if (list->count == 0) {
		*pp_fb = NULL;
		H264_DEC_LOGD(inst, "[FB] there is no fb on %s list\n",
			      list_no ? "disp" : "free");
	} else {
		H264_DEC_LOGD(inst, "[FB] get fb poc=%d %p from %s list\n",
			      list->fb_list[list->r].poc,
			      list->fb_list[list->r].fb,
			      list_no ? "disp" : "free");

		*pp_fb = list->fb_list[list->r].fb;
		list->r = (list->r == H264_MAX_FB_NUM - 1) ? 0 : list->r + 1;
		list->count--;
	}
}

void vdec_h264_get_disp_fb(unsigned long h_inst, struct vdec_fb **pp_fb)
{
	struct vdec_h264_inst *inst;

	inst = (struct vdec_h264_inst *)h_inst;
	vdec_h264_get_fb(inst, pp_fb, &inst->vsi->list_disp, 1);
}

void vdec_h264_get_free_fb(unsigned long h_inst, struct vdec_fb **pp_fb)
{
	struct vdec_h264_inst *inst;

	inst = (struct vdec_h264_inst *)h_inst;
	vdec_h264_get_fb(inst, pp_fb, &inst->vsi->list_free, 0);
}

int vdec_h264_get_param(unsigned long h_inst, enum vdec_get_param_type type,
			void *in, void *out)
{
	struct vdec_h264_inst *inst;
	unsigned int param_id;
	int err;

	inst = (struct vdec_h264_inst *)h_inst;

	switch (type) {
	case GET_PARAM_PICTURE_INFO:
		param_id = VDEC_H264_GET_PIC_INFO;
		break;

	case GET_PARAM_VIDEO_DPB_SIZE:
		param_id = VDEC_H264_GET_DPB_SIZE;
		break;

	case GET_PARAM_FRAME_CROP_INFO:
		param_id = VDEC_H264_GET_CROP_INFO;
		break;

	default:
		H264_DEC_LOGE(inst, "invalid get parameter type=%d\n", type);
		return -EINVAL;
	}

	err = vdec_h264_vpu_get_param(inst, param_id, out);
	return err;
}
