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

#include "mtk_vpu_core.h"

#include "vdec_h264_vpu.h"
#include "vdec_h264_decode.h"
#include "vdec_h264_ipi.h"

#define VDEC_H264_WAIT_VPU_TIMOUT_MS		(10000)

static void handle_init_ack_msg(struct vdec_h264_ipi_init_ack *msg)
{
	struct vdec_h264_inst *inst;
	unsigned long *va;
	unsigned long vpu_addr;
	void *shmem_va[VDEC_SHMEM_MAX];
	int i;

	inst = (struct vdec_h264_inst *)msg->vdec_inst;

	H264_DEC_LOGD(inst, "%s()+: vdec_inst = 0x%lx\n", __func__,
		      msg->vdec_inst);

	/* mapping VPU address to kernel virtual address */
	for (i = 0; i < VDEC_SHMEM_MAX; i++) {
		vpu_addr = (unsigned long)msg->shmem_addr[i];
		va = vpu_mapping_dm_addr(inst->dev, (uintptr_t *)vpu_addr);
		shmem_va[i] = (void *)va;
		pr_debug("shmem[%d] va@0x%p\n", i, va);
	}

	inst->vsi = (struct vdec_h264_vsi *)shmem_va[VDEC_SHMEM_VSI];
	inst->vpu.hdr_buf = (unsigned char *)shmem_va[VDEC_SHMEM_HDR_BS];
	inst->vpu.id = msg->inst_id;

	H264_DEC_LOGD(inst, "%s()-: vpu_id = %d\n", __func__, inst->vpu.id);
}

static void handle_dec_start_ack_msg(struct vdec_h264_ipi_dec_start_ack *msg)
{
	struct vdec_h264_inst *inst;

	inst = (struct vdec_h264_inst *)msg->vdec_inst;

	H264_DEC_LOGD(inst, "%s() res_chg=%d->\n", __func__, msg->res_chg);
	inst->vpu.param[0] = msg->res_chg;
}

static void handle_get_param_ack_msg(struct vdec_h264_ipi_get_param_ack *msg)
{
	struct vdec_h264_inst *inst;
	int i;

	inst = (struct vdec_h264_inst *)msg->vdec_inst;
	H264_DEC_LOGD(inst, "%s() param_id=%d\n", __func__, msg->param_id);

	for (i = 0; i < 7; i++)
		inst->vpu.param[i] = msg->param_value[i];
}

static void h264_dec_vpu_ipi_handler(void *data, unsigned int len, void *priv)
{
	struct vdec_h264_ipi_comm_ack *msg;
	struct vdec_h264_inst *inst;

	msg = (struct vdec_h264_ipi_comm_ack *)data;
	inst = (struct vdec_h264_inst *)msg->vdec_inst;

	H264_DEC_LOGD(inst, "%s()+: msg=%X\n", __func__, msg->msg_id);

	if (msg->status != VDEC_IPI_MSG_STATUS_OK) {
		inst->vpu.failure = msg->status;
	} else {
		inst->vpu.failure = 0;

		switch (msg->msg_id) {
		case VPU_IPIMSG_H264_DEC_INIT_ACK:
			handle_init_ack_msg(data);
			break;

		case VPU_IPIMSG_H264_DEC_START_ACK:
			handle_dec_start_ack_msg(data);
			break;

		case VPU_IPIMSG_H264_DEC_GET_PARAM_ACK:
			handle_get_param_ack_msg(data);
			break;

		default:
			break;
		}
	}

	H264_DEC_LOGD(inst, "%s()-\n", __func__);
	inst->vpu.signaled = 1;
	wake_up_interruptible(&inst->vpu.wq);
}

static int h264_dec_vpu_wait_ack(struct vdec_h264_inst *inst, unsigned int ms)
{
	int ret;
	struct vdec_h264_vpu_inst *vpu = &inst->vpu;

	ret = wait_event_interruptible_timeout(vpu->wq,
					       vpu->signaled == 1,
					       msecs_to_jiffies(ms));
	if (0 == ret) {
		H264_DEC_LOGE(inst, "wait vpu ack time out !\n");
		return 1;
	} else if (-ERESTARTSYS == ret) {
		H264_DEC_LOGE(inst, "wait vpu ack interrupted by a signal\n");
		return 1;
	}

	vpu->signaled = 0;
	return 0;
}

static int h264_dec_vpu_send_msg(struct vdec_h264_inst *inst, void *msg)
{
	int err;
	unsigned int wait = 1;
	struct vdec_h264_vpu_inst *vpu = &inst->vpu;

	H264_DEC_LOGD(inst, "%s(): msg=%X\n", __func__, *(unsigned int *)msg);

	err = vpu_ipi_send(vpu->dev, IPI_VDEC_H264, msg, VPU_IPI_MSG_LEN, wait);
	if (err != 0) {
		H264_DEC_LOGE(inst, "vpu_ipi_send fail status=%d\n", err);
		return -EBUSY;
	}

	if (h264_dec_vpu_wait_ack(inst, VDEC_H264_WAIT_VPU_TIMOUT_MS))
		return -EBUSY;

	return 0;
}

int vdec_h264_vpu_init(void *vdec_inst, unsigned int bs_pa,
		       unsigned int bs_sz)
{
	struct vdec_h264_ipi_init msg;
	struct vdec_h264_inst *inst = (struct vdec_h264_inst *)vdec_inst;
	int err;

	H264_DEC_LOGD(inst, "%s()+\n", __func__);

	init_waitqueue_head(&inst->vpu.wq);
	inst->vpu.signaled = 0;
	inst->vpu.failure = 0;
	inst->vpu.dev = inst->dev;

	err = vpu_ipi_registration(inst->vpu.dev, IPI_VDEC_H264,
				   h264_dec_vpu_ipi_handler, "vdec_h264",
				   NULL);
	if (err != 0) {
		H264_DEC_LOGE(inst, "vpu_ipi_register fail status=%d\n", err);
		return -EBUSY;
	}

	msg.msg_id	= AP_IPIMSG_H264_DEC_INIT;
	msg.ctx_id	= inst->ctx_id;
	msg.vdec_inst   = (unsigned long)inst;
	msg.bs_pa	= bs_pa;
	msg.bs_sz       = bs_sz;

	H264_DEC_LOGD(inst, "vdec_inst=%p bs_sz=0x%x\n", inst, bs_sz);

	err = h264_dec_vpu_send_msg(inst, (void *)&msg);

	if (!err && inst->vpu.failure != VDEC_IPI_MSG_STATUS_OK)
		err = inst->vpu.failure;

	H264_DEC_LOGD(inst, "%s()-: ret=%d\n", __func__, err);
	return err;
}

int vdec_h264_vpu_dec_start(void *vdec_inst, unsigned int bs_pa,
			    unsigned int bs_sz, unsigned long vdec_fb_addr,
			    unsigned int fb_pa, unsigned int nal_start,
			    unsigned int *res_chg)
{
	struct vdec_h264_ipi_dec_start msg;
	struct vdec_h264_inst *inst = (struct vdec_h264_inst *)vdec_inst;
	int err = 0;

	H264_DEC_LOGD(inst, "%s()+ type=%d sz=%d\n", __func__,
		      NAL_TYPE(nal_start), bs_sz);

	msg.msg_id	 = AP_IPIMSG_H264_DEC_START;
	msg.inst_id	 = inst->vpu.id;
	msg.bs_pa	 = bs_pa;
	msg.bs_sz	 = bs_sz;
	msg.nal_start    = nal_start;
	msg.vdec_fb_addr = vdec_fb_addr;
	msg.fb_pa	 = fb_pa;

	err = h264_dec_vpu_send_msg(inst, (void *)&msg);
	if (!err && inst->vpu.failure != VDEC_IPI_MSG_STATUS_OK)
		err = inst->vpu.failure;

	*res_chg = inst->vpu.param[0];

	H264_DEC_LOGD(inst, "%s()-: ret=%d res_chg=%d\n", __func__, err,
		      *res_chg);
	return err;
}

int vdec_h264_vpu_dec_end(void *vdec_inst)
{
	struct vdec_h264_ipi_dec_end msg;
	struct vdec_h264_inst *inst = (struct vdec_h264_inst *)vdec_inst;
	int err = 0;

	H264_DEC_LOGD(inst, "%s()+\n", __func__);

	msg.msg_id	= AP_IPIMSG_H264_DEC_END;
	msg.inst_id	= inst->vpu.id;

	err = h264_dec_vpu_send_msg(inst, (void *)&msg);

	if (!err && inst->vpu.failure != VDEC_IPI_MSG_STATUS_OK)
		err = inst->vpu.failure;

	H264_DEC_LOGD(inst, "%s()-: ret=%d\n", __func__, err);
	return err;
}

static void get_seq_info(struct vdec_h264_inst *inst,
			 struct vdec_seq_info *seq)
{
	seq->pic_w = inst->vpu.param[0];
	seq->pic_h = inst->vpu.param[1];
	seq->width = inst->vpu.param[2];
	seq->height = inst->vpu.param[3];
	seq->ref_f_num = inst->vpu.param[4];
	H264_DEC_LOGD(inst, "%s() buf wxh=%dx%d, pic wxh=%dx%d\n", __func__,
		      seq->width, seq->height, seq->pic_w, seq->pic_h);
}

static void get_pic_info(struct vdec_h264_inst *inst,
			 struct vdec_pic_info *pic)
{
	pic->pic_w = inst->vpu.param[0];
	pic->pic_h = inst->vpu.param[1];
	pic->buf_w = inst->vpu.param[2];
	pic->buf_h = inst->vpu.param[3];
	pic->pic_st = inst->vpu.param[4];
	H264_DEC_LOGD(inst, "%s() buf wxh=%dx%d, pic wxh=%dx%d\n", __func__,
		      pic->buf_w, pic->buf_h, pic->pic_w, pic->pic_h);
}

static void get_crop_info(struct vdec_h264_inst *inst,
			  struct vdec_crop_info *crop)
{
	crop->left = inst->vpu.param[0];
	crop->right = inst->vpu.param[1];
	crop->top = inst->vpu.param[2];
	crop->bot = inst->vpu.param[3];
	H264_DEC_LOGD(inst, "%s() (%d,%d,%d,%d)\n", __func__, crop->left,
		      crop->right, crop->top, crop->bot);
}

int vdec_h264_vpu_get_param(void *vdec_inst, unsigned int param_id,
			    void *out)
{
	struct vdec_h264_ipi_get_param msg;
	struct vdec_h264_inst *inst = (struct vdec_h264_inst *)vdec_inst;
	int err = 0;

	H264_DEC_LOGD(inst, "%s()+\n", __func__);

	msg.msg_id	= AP_IPIMSG_H264_DEC_GET_PARAM;
	msg.inst_id	= inst->vpu.id;
	msg.param_id	= param_id;

	err = h264_dec_vpu_send_msg(inst, (void *)&msg);

	if (!err && inst->vpu.failure != VDEC_IPI_MSG_STATUS_OK)
		err = inst->vpu.failure;

	if (!err) {
		switch (param_id) {
		case VDEC_H264_GET_SEQ_INFO:
			get_seq_info(inst, out);
			break;

		case VDEC_H264_GET_PIC_INFO:
			get_pic_info(inst, out);
			break;

		case VDEC_H264_GET_DPB_SIZE:
			*(unsigned int *)out = inst->vpu.param[0];
			break;

		case VDEC_H264_GET_CROP_INFO:
			get_crop_info(inst, out);
			break;

		default:
			break;
		}
	}

	H264_DEC_LOGD(inst, "%s()-: ret=%d\n", __func__, err);
	return err;
}

int vdec_h264_vpu_deinit(void *vdec_inst)
{
	struct vdec_h264_ipi_deinit msg;
	struct vdec_h264_inst *inst = (struct vdec_h264_inst *)vdec_inst;
	int err = 0;

	H264_DEC_LOGD(inst, "%s()+\n", __func__);

	msg.msg_id	= AP_IPIMSG_H264_DEC_DEINIT;
	msg.inst_id	= inst->vpu.id;

	err = h264_dec_vpu_send_msg(inst, (void *)&msg);

	if (!err && inst->vpu.failure != VDEC_IPI_MSG_STATUS_OK)
		err = inst->vpu.failure;

	H264_DEC_LOGD(inst, "%s()-: ret=%d\n", __func__, err);
	return err;
}
