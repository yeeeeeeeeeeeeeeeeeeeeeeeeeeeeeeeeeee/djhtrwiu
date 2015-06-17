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

#include "vdec_drv_vp8.h"
#include "vdec_drv_vp8_utility.h"
#include "vdec_drv_vp8_vpu.h"
#include "mtk_vpu_core.h"

/* ipi messages */
struct vdec_vp8_ap_ipi_msg_common {
	unsigned int magic; /* vp8 decoder magic number */
	unsigned int msg_id; /* vp8 decoder init message id */
};

struct vdec_vp8_ap_ipi_msg_init {
	unsigned int magic; /* vp8 decoder magic number */
	unsigned int msg_id; /* vp8 decoder init message id */
	unsigned long long drv_id; /* handle to AP driver */
	unsigned int data; /* bit stream data */
};

struct vdec_vp8_ap_ipi_msg_start {
	unsigned int magic; /* vp8 decoder magic number */
	unsigned int msg_id; /* vp8 decoder start message id */
	unsigned int drv_id; /* handle to MD32 driver */
	unsigned int job_id; /* job id */
};

struct vdec_vp8_ap_ipi_msg_end {
	unsigned int magic; /* vp8 decoder magic number */
	unsigned int msg_id; /* vp8 decoder end message id */
	unsigned int drv_id; /* handle to MD32 driver */
	unsigned int job_id; /* job id */
};

struct vdec_vp8_ap_ipi_msg_deinit {
	unsigned int magic; /* vp8 decoder magic number */
	unsigned int msg_id; /* vp8 decoder deinit message id */
	unsigned int drv_id; /* handle to MD32 driver */
};

enum vdec_vp8_ipi_msg_status {
	VDEC_VP8_IPI_MSG_STATUS_OK, /* message processed successfully */
	VDEC_VP8_IPI_MSG_STATUS_FAIL, /* message processed failed */
};

struct vdec_vp8_vpu_ipi_msg_init {
	unsigned int magic; /* vp8 decoder magic number */
	unsigned int msg_id; /* vp8 decoder init ack */
	unsigned long long drv_id; /* handle to AP driver */
	unsigned int status; /* vdec_vp8_ipi_msg_status */
	unsigned int vpu_id; /* handle to MD32 driver, point to share memory */
};

struct vdec_vp8_vpu_ipi_msg_start {
	unsigned int magic; /* vp8 decoder magic number */
	unsigned int msg_id; /* vp8 decoder start ack */
	unsigned long long drv_id; /* handle to AP driver */
	unsigned int status; /* vdec_vp8_ipi_msg_status */
	unsigned int job_id; /* job id */
};

struct vdec_vp8_vpu_ipi_msg_end {
	unsigned int magic; /* vp8 decoder magic number */
	unsigned int msg_id; /* vp8 decoder end ack */
	unsigned long long drv_id; /* handle to AP driver */
	unsigned int status; /* vdec_vp8_ipi_msg_status */
	unsigned int job_id; /* job id */
};

struct vdec_vp8_vpu_ipi_msg_deinit {
	unsigned int magic; /* vp8 decoder magic number */
	unsigned int msg_id; /* vp8 decoder deinit ack */
	unsigned long long drv_id; /* handle to AP driver */
	unsigned int status; /* vdec_vp8_ipi_msg_status */
};

struct vdec_vp8_vpu_ipi_msg_common {
	unsigned int magic; /* vp8 decoder magic number */
	unsigned int msg_id; /* vp8 decoder ack */
	unsigned long long drv_id; /* handle to AP driver */
	unsigned int status; /* vdec_vp8_ipi_msg_status */
};

#define VP8_DEC_IPIMSG_MAGIC    (0x13579BDF)

enum vdec_vp8_ipi_msgid {
	AP_IPIMSG_DEC_INIT  = 0xC000,
	AP_IPIMSG_DEC_START = 0xC001,
	AP_IPIMSG_DEC_END = 0xC002,
	AP_IPIMSG_DEC_DEINIT = 0xC003,

	VPU_IPIMSG_DEC_INIT_ACK  = 0xD000,
	VPU_IPIMSG_DEC_START_ACK = 0xD001,
	VPU_IPIMSG_DEC_END_ACK = 0xD002,
	VPU_IPIMSG_DEC_DEINIT_ACK = 0xD003,
};

static void handle_vp8_dec_init_msg(struct vdec_vp8_handle *hndl, void *data)
{
	struct vdec_vp8_vpu_ipi_msg_init *msg = data;

	hndl->vpu.drv_id = msg->vpu_id;
	hndl->vpu.drv = (struct vdec_vp8_vpu_drv *)vpu_mapping_dm_addr(
				hndl->dev,
				(uintptr_t *)(unsigned long)msg->vpu_id);
	VP8_DEC_LOGI(hndl->log, "vpu_id %x map to drv %p\n", hndl->vpu.drv_id,
		     hndl->vpu.drv);
}

static void vp8_dec_vpu_ipi_handler(void *data, unsigned int len, void *priv)
{
	struct vdec_vp8_vpu_ipi_msg_common *msg = data;
	struct vdec_vp8_handle *hndl = (struct vdec_vp8_handle *)msg->drv_id;

	VP8_DEC_LOGD(hndl->log, "vp8_dec_vpu_ipi_handler +\n");

	VP8_DEC_LOGD(hndl->log, "msg_id %x hndl %p status %d\n", msg->msg_id,
		     hndl, msg->status);

	switch (msg->msg_id) {
	case VPU_IPIMSG_DEC_INIT_ACK:
		handle_vp8_dec_init_msg(hndl, data);
		break;
	case VPU_IPIMSG_DEC_START_ACK:
	case VPU_IPIMSG_DEC_END_ACK:
	case VPU_IPIMSG_DEC_DEINIT_ACK:
		break;
	default:
		VP8_DEC_LOGE(hndl->log, "unknown msg id %x\n", msg->msg_id);
		break;
	}

	hndl->vpu.signaled = 1;
	hndl->vpu.failure = (msg->status != VDEC_VP8_IPI_MSG_STATUS_OK);
	wake_up_interruptible(&hndl->vpu.wq_hd);

	VP8_DEC_LOGD(hndl->log, "vp8_dec_vpu_ipi_handler -\n");
}

static int vp8_dec_vpu_wait_ack(struct vdec_vp8_handle *hndl,
				unsigned int timeout_ms)
{
	int ret;

	VP8_DEC_LOGD(hndl->log, "vp8_dec_vpu_wait_ack +\n");

	ret = wait_event_interruptible_timeout(hndl->vpu.wq_hd,
					       hndl->vpu.signaled == 1,
					       msecs_to_jiffies(timeout_ms));
	if (0 == ret) {
		VP8_DEC_LOGE(hndl->log, "wait vpu ack time out !\n");
		return -EINVAL;
	} else if (-ERESTARTSYS == ret) {
		VP8_DEC_LOGE(hndl->log, "wait vpu ack interrupted by signal\n");
		return -EINVAL;
	}
	VP8_DEC_LOGI(hndl->log, "wait vpu ack success !\n");

	hndl->vpu.signaled = 0;

	VP8_DEC_LOGD(hndl->log, "-\n");

	return 0;
}

static int vp8_dec_vpu_send_msg(struct vdec_vp8_handle *hndl, void *msg,
				int len, int wait_ack)
{
	int status;
	int wait = 1;

	VP8_DEC_LOGD(hndl->log, "vp8_dec_vpu_send_msg +\n");

	status = vpu_ipi_send(hndl->dev, IPI_VDEC_VP8, msg, len, wait);
	if (0 != status) {
		VP8_DEC_LOGE(hndl->log, "vpu_ipi_send msg %x len %d fail %d\n",
			     ((struct vdec_vp8_ap_ipi_msg_common *)msg)->msg_id,
			     len, status);
		return -EINVAL;
	}

	VP8_DEC_LOGI(hndl->log, "vpu_ipi_send msg %x success\n",
		     ((struct vdec_vp8_ap_ipi_msg_common *)msg)->msg_id);

	if (wait_ack && (0 != vp8_dec_vpu_wait_ack(hndl, 2000)))
		return -EINVAL;

	VP8_DEC_LOGD(hndl->log, "vp8_dec_vpu_send_msg -\n");

	return 0;
}

int vp8_dec_vpu_init(void *handle, unsigned int data)
{
	struct vdec_vp8_handle *hndl = handle;
	int status;
	struct vdec_vp8_ap_ipi_msg_init out;

	VP8_DEC_LOGD(hndl->log, "vp8_dec_vpu_init +\n");

	init_waitqueue_head(&hndl->vpu.wq_hd);
	hndl->vpu.signaled = 0;
	hndl->vpu.failure = 0;

	status = vpu_ipi_registration(hndl->dev, IPI_VDEC_VP8,
				      vp8_dec_vpu_ipi_handler, "vp8_dec", NULL);
	if (0 != status) {
		VP8_DEC_LOGE(hndl->log, "vpu_ipi_registration fail %d\n",
			     status);
		return -EINVAL;
	}
	VP8_DEC_LOGI(hndl->log, "vpu_ipi_registration success\n");

	out.magic = VP8_DEC_IPIMSG_MAGIC;
	out.msg_id = AP_IPIMSG_DEC_INIT;
	out.drv_id = (unsigned long)hndl;
	out.data = data;
	if (0 != vp8_dec_vpu_send_msg(hndl, &out, sizeof(out), 1) ||
	    hndl->vpu.failure) {
		VP8_DEC_LOGE(hndl->log, "AP_IPIMSG_DEC_INIT failed\n");
		return -EINVAL;
	}

	VP8_DEC_LOGD(hndl->log, "vp8_dec_vpu_init -\n");

	return 0;
}

int vp8_dec_vpu_start(void *handle)
{
	struct vdec_vp8_handle *hndl = handle;
	struct vdec_vp8_ap_ipi_msg_start out;

	VP8_DEC_LOGD(hndl->log, "vp8_dec_vpu_start +\n");

	out.magic = VP8_DEC_IPIMSG_MAGIC;
	out.msg_id = AP_IPIMSG_DEC_START;
	out.drv_id = hndl->vpu.drv_id;
	out.job_id = 0;
	if (0 != vp8_dec_vpu_send_msg(hndl, &out, sizeof(out), 1) ||
	    hndl->vpu.failure) {
		VP8_DEC_LOGE(hndl->log, "AP_IPIMSG_DEC_START failed\n");
		return -EINVAL;
	}

	VP8_DEC_LOGD(hndl->log, "vp8_dec_vpu_start -\n");

	return 0;
}

int vp8_dec_vpu_end(void *handle)
{
	struct vdec_vp8_handle *hndl = handle;
	struct vdec_vp8_ap_ipi_msg_end out;

	VP8_DEC_LOGD(hndl->log, "vp8_dec_vpu_end +\n");

	out.magic = VP8_DEC_IPIMSG_MAGIC;
	out.msg_id = AP_IPIMSG_DEC_END;
	out.drv_id = hndl->vpu.drv_id;
	out.job_id = 0;
	if (0 != vp8_dec_vpu_send_msg(hndl, &out, sizeof(out), 1) ||
	    hndl->vpu.failure) {
		VP8_DEC_LOGE(hndl->log, "AP_IPIMSG_DEC_END failed\n");
		return -EINVAL;
	}

	VP8_DEC_LOGD(hndl->log, "vp8_dec_vpu_end -\n");

	return 0;
}

int vp8_dec_vpu_deinit(void *handle)
{
	struct vdec_vp8_handle *hndl = handle;
	struct vdec_vp8_ap_ipi_msg_deinit out;

	VP8_DEC_LOGD(hndl->log, "vp8_dec_vpu_deinit +\n");

	out.magic = VP8_DEC_IPIMSG_MAGIC;
	out.msg_id = AP_IPIMSG_DEC_DEINIT;
	out.drv_id = hndl->vpu.drv_id;
	if (0 != vp8_dec_vpu_send_msg(hndl, &out, sizeof(out), 1) ||
	    hndl->vpu.failure) {
		VP8_DEC_LOGE(hndl->log, "AP_IPIMSG_DEC_DEINIT failed\n");
		return -EINVAL;
	}

	VP8_DEC_LOGD(hndl->log, "vp8_dec_vpu_deinit -\n");

	return 0;
}
