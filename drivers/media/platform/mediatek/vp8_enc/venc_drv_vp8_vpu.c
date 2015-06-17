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

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/genalloc.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/irq.h>
#include <linux/kfifo.h>
#include <linux/module.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/videodev2.h>
#include <linux/of.h>
#include <linux/kernel.h>
#include <linux/kthread.h>
#include <linux/sched.h>
#include <linux/time.h>
#include <linux/timer.h>
#include <linux/delay.h>

#include "mtk_vcodec_util.h"
#include "mtk_vcodec_intr.h"
#include "mtk_vcodec_drv.h"
#include "venc_drv_vp8.h"
#include "venc_drv_vp8_vpu.h"
#include "venc_ipi_msg.h"
#include "mtk_vpu_core.h"

static void handle_vp8_enc_init_msg(struct venc_vp8_handle *hndl, void *data)
{
	struct venc_vpu_ipi_msg_init *msg = data;

	hndl->vpu_inst.drv_id = msg->vpu_id;
	hndl->vpu_inst.drv = (struct venc_vp8_vpu_drv *)
		vpu_mapping_dm_addr(hndl->dev,
				    (uintptr_t *)((unsigned long)msg->vpu_id));
}

static void vp8_enc_vpu_ipi_handler(void *data, unsigned int len, void *priv)
{
	struct venc_vpu_ipi_msg_common *msg = data;
	struct venc_vp8_handle *hndl = (struct venc_vp8_handle *)msg->drv_id;

	VP8_ENC_LOGD(hndl, "->msg_id=%x status=%d\n",
		     msg->msg_id, msg->status);

	switch (msg->msg_id) {
	case VPU_IPIMSG_VP8_ENC_INIT_DONE:
		handle_vp8_enc_init_msg(hndl, data);
		break;
	case VPU_IPIMSG_VP8_ENC_SET_PARAM_DONE:
	case VPU_IPIMSG_VP8_ENC_ENCODE_DONE:
	case VPU_IPIMSG_VP8_ENC_DEINIT_DONE:
		break;
	default:
		VP8_ENC_LOGE(hndl, "unknown msg id=%x\n", msg->msg_id);
		break;
	}

	hndl->vpu_inst.signaled = 1;
	hndl->vpu_inst.failure = (msg->status != VENC_IPI_MSG_STATUS_OK);
	wake_up_interruptible(&hndl->vpu_inst.wq_hd);

	VP8_ENC_LOGD(hndl, "<-\n");
}

static int vp8_enc_vpu_wait_ack(struct venc_vp8_handle *hndl,
				unsigned int timeout_ms)
{
	int ret;

	VP8_ENC_LOGD(hndl, "->\n");
	ret = wait_event_interruptible_timeout(hndl->vpu_inst.wq_hd,
					       (hndl->vpu_inst.signaled == 1),
					       msecs_to_jiffies(timeout_ms));
	if (0 == ret) {
		VP8_ENC_LOGE(hndl, "wait vpu ack time out\n");
		return -EINVAL;
	}
	if (-ERESTARTSYS == ret) {
		VP8_ENC_LOGE(hndl, "wait vpu ack interrupted by a signal\n");
		return -EINVAL;
	}

	hndl->vpu_inst.signaled = 0;

	VP8_ENC_LOGD(hndl, "<-\n");
	return 0;
}

static int vp8_enc_vpu_send_msg(struct venc_vp8_handle *hndl, void *msg,
				int len, int wait_ack)
{
	int status;

	VP8_ENC_LOGD(hndl, "->\n");
	status = vpu_ipi_send(hndl->dev, IPI_VENC_VP8, (void *)msg, len, 1);
	if (status) {
		VP8_ENC_LOGE(hndl,
			     "vpu_ipi_send msg_id=%x len=%d failed status=%d\n",
			     *(unsigned int *)msg, len, status);
		return -EINVAL;
	}

	if (wait_ack && vp8_enc_vpu_wait_ack(hndl, 2000)) {
		VP8_ENC_LOGE(hndl, "vp8_enc_vpu_wait_ack failed\n");
		return -EINVAL;
	}

	VP8_ENC_LOGD(hndl, "<-\n");
	return 0;
}

int vp8_enc_vpu_init(struct venc_vp8_handle *hndl)
{
	int status;
	struct venc_ap_ipi_msg_init out;

	VP8_ENC_LOGD(hndl, "->\n");
	init_waitqueue_head(&hndl->vpu_inst.wq_hd);
	hndl->vpu_inst.signaled = 0;
	hndl->vpu_inst.failure = 0;

	status = vpu_ipi_registration(hndl->dev, IPI_VENC_VP8,
				      vp8_enc_vpu_ipi_handler,
				      "vp8_enc", NULL);
	if (status) {
		VP8_ENC_LOGE(hndl,
			     "vpu_ipi_registration failed status=%d\n", status);
		return -EINVAL;
	}

	out.msg_id = AP_IPIMSG_VP8_ENC_INIT;
	out.drv_id = (unsigned long)hndl;
	if (vp8_enc_vpu_send_msg(hndl, &out, sizeof(out), 1) ||
	    hndl->vpu_inst.failure) {
		VP8_ENC_LOGE(hndl, "failed\n");
		return -EINVAL;
	}

	VP8_ENC_LOGD(hndl, "<-\n");
	return 0;
}

int vp8_enc_vpu_set_param(struct venc_vp8_handle *hndl, unsigned int id,
			  void *param)
{
	struct venc_ap_ipi_msg_set_param out;

	VP8_ENC_LOGD(hndl, "->\n");
	out.msg_id = AP_IPIMSG_VP8_ENC_SET_PARAM;
	out.drv_id = hndl->vpu_inst.drv_id;
	switch (id) {
	case VENC_DRV_SET_TYPE_PARAM_ENC: {
		struct venc_enc_prm *enc_param = (struct venc_enc_prm *)param;

		hndl->vpu_inst.drv->config.yuv_fmt = enc_param->yuv_fmt;
		hndl->vpu_inst.drv->config.bitrate = enc_param->bitrate;
		hndl->vpu_inst.drv->config.pic_w = enc_param->width;
		hndl->vpu_inst.drv->config.pic_h = enc_param->height;
		hndl->vpu_inst.drv->config.buf_w = enc_param->buf_width;
		hndl->vpu_inst.drv->config.buf_h = enc_param->buf_height;
		hndl->vpu_inst.drv->config.intra_period =
			enc_param->intra_period;
		hndl->vpu_inst.drv->config.framerate = enc_param->frm_rate;
		hndl->vpu_inst.drv->config.ts_mode = hndl->ts_mode;
		out.param_id = VENC_IPI_MSG_SET_TYPE_PARAM_ENC;
		out.data_item = 0;
		break;
	}
	case VENC_DRV_SET_TYPE_FORCE_INTRA:
		out.param_id = VENC_IPI_MSG_SET_TYPE_FORCE_INTRA;
		out.data_item = 0;
		break;
	case VENC_DRV_SET_TYPE_ADJUST_BITRATE:
		out.param_id = VENC_IPI_MSG_SET_TYPE_ADJUST_BITRATE;
		out.data_item = 1;
		out.data[0] = *(unsigned int *)param;
		break;
	case VENC_DRV_SET_TYPE_ADJUST_FRAMERATE:
		out.param_id = VENC_IPI_MSG_SET_TYPE_ADJUST_FRAMERATE;
		out.data_item = 1;
		out.data[0] = *(unsigned int *)param;
		break;
	case VENC_DRV_SET_TYPE_I_FRAME_INTERVAL:
		out.param_id = VENC_IPI_MSG_SET_TYPE_I_FRAME_INTERVAL;
		out.data_item = 1;
		out.data[0] = *(unsigned int *)param;
		break;
	}
	if (vp8_enc_vpu_send_msg(hndl, &out, sizeof(out), 1) ||
	    hndl->vpu_inst.failure) {
		VP8_ENC_LOGE(hndl, "failed\n");
		return -EINVAL;
	}

	VP8_ENC_LOGD(hndl, "<-\n");
	return 0;
}

int vp8_enc_vpu_encode(struct venc_vp8_handle *hndl,
		       struct venc_frm_buf *frm_buf,
		       struct venc_bs_buf *bs_buf)
{
	struct venc_ap_ipi_msg_enc out;

	VP8_ENC_LOGD(hndl, "->\n");
	out.msg_id = AP_IPIMSG_VP8_ENC_ENCODE;
	out.drv_id = hndl->vpu_inst.drv_id;
	out.enc_id = 0;
	if (frm_buf) {
		out.input_addr[0] = frm_buf->fb_addr.pa;
		out.input_addr[1] = frm_buf->fb_addr1.pa;
		out.input_addr[2] = frm_buf->fb_addr2.pa;
	} else {
		out.input_addr[0] = 0;
		out.input_addr[1] = 0;
		out.input_addr[2] = 0;
	}
	if (bs_buf) {
		out.bs_addr = bs_buf->bs_addr.pa;
		out.bs_size = bs_buf->bs_addr.size;
	} else {
		out.bs_addr = 0;
		out.bs_size = 0;
	}

	if (vp8_enc_vpu_send_msg(hndl, &out, sizeof(out), 1) ||
	    hndl->vpu_inst.failure) {
		VP8_ENC_LOGE(hndl, "failed\n");
		return -EINVAL;
	}

	VP8_ENC_LOGD(hndl, "<-\n");
	return 0;
}

int vp8_enc_vpu_deinit(struct venc_vp8_handle *hndl)
{
	struct venc_ap_ipi_msg_deinit out;

	VP8_ENC_LOGD(hndl, "->\n");
	out.msg_id = AP_IPIMSG_VP8_ENC_DEINIT;
	out.drv_id = hndl->vpu_inst.drv_id;
	if (vp8_enc_vpu_send_msg(hndl, &out, sizeof(out), 1) ||
	    hndl->vpu_inst.failure) {
		VP8_ENC_LOGE(hndl, "failed\n");
		return -EINVAL;
	}

	VP8_ENC_LOGD(hndl, "<-\n");
	return 0;
}
