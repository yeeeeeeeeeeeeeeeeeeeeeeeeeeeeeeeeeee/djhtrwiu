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

#ifndef _VENC_IPI_MSG_H_
#define _VENC_IPI_MSG_H_

#define IPIMSG_H264_ENC_ID 0x100
#define IPIMSG_VP8_ENC_ID 0x200

#define AP_IPIMSG_VENC_BASE 0x20000
#define VPU_IPIMSG_VENC_BASE 0x30000

/**
 * enum venc_ipi_msg_id - message id between AP and VPU
 * @AP_IPIMSG_XXX:		AP to VPU cmd message id
 * @VPU_IPIMSG_XXX_DONE:	VPU ack AP cmd message id
 */
enum venc_ipi_msg_id {
	AP_IPIMSG_H264_ENC_INIT = AP_IPIMSG_VENC_BASE +
				  IPIMSG_H264_ENC_ID,
	AP_IPIMSG_H264_ENC_SET_PARAM,
	AP_IPIMSG_H264_ENC_ENCODE,
	AP_IPIMSG_H264_ENC_DEINIT,

	AP_IPIMSG_VP8_ENC_INIT = AP_IPIMSG_VENC_BASE +
				 IPIMSG_VP8_ENC_ID,
	AP_IPIMSG_VP8_ENC_SET_PARAM,
	AP_IPIMSG_VP8_ENC_ENCODE,
	AP_IPIMSG_VP8_ENC_DEINIT,

	VPU_IPIMSG_H264_ENC_INIT_DONE = VPU_IPIMSG_VENC_BASE +
					IPIMSG_H264_ENC_ID,
	VPU_IPIMSG_H264_ENC_SET_PARAM_DONE,
	VPU_IPIMSG_H264_ENC_ENCODE_DONE,
	VPU_IPIMSG_H264_ENC_DEINIT_DONE,

	VPU_IPIMSG_VP8_ENC_INIT_DONE = VPU_IPIMSG_VENC_BASE +
				       IPIMSG_VP8_ENC_ID,
	VPU_IPIMSG_VP8_ENC_SET_PARAM_DONE,
	VPU_IPIMSG_VP8_ENC_ENCODE_DONE,
	VPU_IPIMSG_VP8_ENC_DEINIT_DONE,
};

/**
 * struct venc_ap_ipi_msg_init - AP to VPU init cmd structure
 * @msg_id:	message id (AP_IPIMSG_XXX_ENC_INIT)
 * @chip_id:	driver chip id
 * @drv_id:	handle to AP driver
 */
struct venc_ap_ipi_msg_init {
	unsigned int msg_id;
	unsigned int chip_id;
	unsigned long drv_id;
};

/**
 * enum venc_ipi_msg_param_id - Type of set parameter
 * @VENC_IPI_MSG_SET_TYPE_FORCE_INTRA: set force intra frame
 * @VENC_IPI_MSG_SET_TYPE_ADJUST_BITRATE: set to adjust bitrate
 * @VENC_IPI_MSG_SET_TYPE_ADJUST_FRAMERATE: set frame rate
 * @VENC_IPI_MSG_SET_TYPE_I_FRAME_INTERVAL:	set I frame interval
 * @VENC_IPI_MSG_SET_TYPE_WFD_MODE: set H264 wifi-display mode
 * @VENC_IPI_MSG_SET_TYPE_SKIP_FRAME: set H264 skip one frame
 * @VENC_IPI_MSG_SET_TYPE_NONREFP: set H264 non reference P frame mode
 * @VENC_IPI_MSG_SET_TYPE_PARAM_ENC: set encoder parameters
 */
enum venc_ipi_msg_param_id {
	VENC_IPI_MSG_SET_TYPE_FORCE_INTRA,
	VENC_IPI_MSG_SET_TYPE_ADJUST_BITRATE,
	VENC_IPI_MSG_SET_TYPE_ADJUST_FRAMERATE,
	VENC_IPI_MSG_SET_TYPE_I_FRAME_INTERVAL,
	VENC_IPI_MSG_SET_TYPE_WFD_MODE,
	VENC_IPI_MSG_SET_TYPE_SKIP_FRAME,
	VENC_IPI_MSG_SET_TYPE_NONREFP,
	VENC_IPI_MSG_SET_TYPE_PARAM_ENC,
};

/**
 * struct venc_ap_ipi_msg_set_param - AP to VPU set_param cmd structure
 * @msg_id:	message id (AP_IPIMSG_XXX_ENC_SET_PARAM)
 * @drv_id:	handle to VPU driver
 * @param_id:	parameter id (venc_ipi_msg_param_id)
 * @data_item:	number of items in the data array
 * @data[8]:	data array to store the set parameters
 */
struct venc_ap_ipi_msg_set_param {
	unsigned int msg_id;
	unsigned int drv_id;
	unsigned int param_id;
	unsigned int data_item;
	unsigned int data[8];
};

/**
 * struct venc_ap_ipi_msg_enc - AP to VPU enc cmd structure
 * @msg_id:	message id (AP_IPIMSG_XXX_ENC_ENCODE)
 * @drv_id:	handle to VPU driver
 * @enc_id:	encode job id
 * @bs_mode:	bitstream mode
 * @input_addr:	pointer to input image buffer plane
 * @bs_addr:	pointer to output bit stream buffer
 * @bs_size:	bit stream buffer size
 */
struct venc_ap_ipi_msg_enc {
	unsigned int msg_id;
	unsigned int drv_id;
	unsigned int enc_id;
	unsigned int bs_mode;
	unsigned int input_addr[3];
	unsigned int bs_addr;
	unsigned int bs_size;
};

/**
 * struct venc_ap_ipi_msg_deinit - AP to VPU deinit cmd structure
 * @msg_id:	message id (AP_IPIMSG_XXX_ENC_DEINIT)
 * @drv_id:	handle to VPU driver
 */
struct venc_ap_ipi_msg_deinit {
	unsigned int msg_id;
	unsigned int drv_id;
};

/**
 * enum venc_ipi_msg_status - VPU ack AP cmd status
 */
enum venc_ipi_msg_status {
	VENC_IPI_MSG_STATUS_OK,
	VENC_IPI_MSG_STATUS_FAIL,
};

/**
 * struct venc_vpu_ipi_msg_common - VPU ack AP cmd common structure
 * @msg_id:	message id (VPU_IPIMSG_XXX_DONE)
 * @status:	cmd status (venc_ipi_msg_status)
 * @drv_id:	handle to AP driver
 */
struct venc_vpu_ipi_msg_common {
	unsigned int msg_id;
	unsigned int status;
	unsigned long drv_id;
};

/**
 * struct venc_vpu_ipi_msg_init - VPU ack AP init cmd structure
 * @msg_id:	message id (VPU_IPIMSG_XXX_ENC_SET_PARAM_DONE)
 * @status:	cmd status (venc_ipi_msg_status)
 * @drv_id:	handle to AP driver
 * @vpu_id:	handle to VPU driver, point to share memory
 */
struct venc_vpu_ipi_msg_init {
	unsigned int msg_id;
	unsigned int status;
	unsigned long drv_id;
	unsigned int vpu_id;
};

/**
 * struct venc_vpu_ipi_msg_set_param - VPU ack AP set_param cmd structure
 * @msg_id:	message id (VPU_IPIMSG_XXX_ENC_SET_PARAM_DONE)
 * @status:	cmd status (venc_ipi_msg_status)
 * @drv_id:	handle to AP driver
 * @param_id:	parameter id (venc_ipi_msg_param_id)
 * @data_item:	number of items in the data array
 * @data[6]:	data array to store the return result
 */
struct venc_vpu_ipi_msg_set_param {
	unsigned int msg_id;
	unsigned int status;
	unsigned long drv_id;
	unsigned int param_id;
	unsigned int data_item;
	unsigned int data[6];
};

/**
 * enum venc_ipi_msg_enc_state - Type of encode state
 * VEN_IPI_MSG_ENC_STATE_FRAME:	one frame being encoded
 * VEN_IPI_MSG_ENC_STATE_PART:	bit stream buffer full
 * VEN_IPI_MSG_ENC_STATE_SKIP:	encoded skip frame
 * VEN_IPI_MSG_ENC_STATE_ERROR:	encounter error
 */
enum venc_ipi_msg_enc_state {
	VEN_IPI_MSG_ENC_STATE_FRAME,
	VEN_IPI_MSG_ENC_STATE_PART,
	VEN_IPI_MSG_ENC_STATE_SKIP,
	VEN_IPI_MSG_ENC_STATE_ERROR,
};

/**
 * struct venc_vpu_ipi_msg_enc - VPU ack AP enc cmd structure
 * @msg_id:	message id (VPU_IPIMSG_XXX_ENC_ENCODE_DONE)
 * @status:	cmd status (venc_ipi_msg_status)
 * @drv_id:	handle to AP driver
 * @enc_id:	encode job id
 * @state:	encode state (venc_ipi_msg_enc_state)
 * @key_frame:	whether the encoded frame is key frame
 * @bs_size:	encoded bitstream size
 */
struct venc_vpu_ipi_msg_enc {
	unsigned int msg_id;
	unsigned int status;
	unsigned long drv_id;
	unsigned int enc_id;
	unsigned int state;
	unsigned int key_frame;
	unsigned int bs_size;
};

/**
 * struct venc_vpu_ipi_msg_deinit - VPU ack AP deinit cmd structure
 * @msg_id:   message id (VPU_IPIMSG_XXX_ENC_DEINIT_DONE)
 * @status:   cmd status (venc_ipi_msg_status)
 * @drv_id:   handle to AP driver
 */
struct venc_vpu_ipi_msg_deinit {
	unsigned int msg_id;
	unsigned int status;
	unsigned long drv_id;
};

#endif /* _VENC_IPI_MSG_H_ */
