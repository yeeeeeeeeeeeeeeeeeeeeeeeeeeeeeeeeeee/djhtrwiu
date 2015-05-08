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

#ifndef __VDEC_H264_IPI_H__
#define __VDEC_H264_IPI_H__

#define VPU_IPI_MSG_LEN				(48)

enum vdec_h264_ipi_msgid {
	AP_IPIMSG_H264_DEC_INIT			= 0xA000,
	AP_IPIMSG_H264_DEC_START		= 0xA001,
	AP_IPIMSG_H264_DEC_END			= 0xA002,
	AP_IPIMSG_H264_DEC_GET_PARAM		= 0xA003,
	AP_IPIMSG_H264_DEC_SET_PARAM		= 0xA004,
	AP_IPIMSG_H264_DEC_DEINIT		= 0xA005,

	VPU_IPIMSG_H264_DEC_INIT_ACK		= 0xB000,
	VPU_IPIMSG_H264_DEC_START_ACK		= 0xB001,
	VPU_IPIMSG_H264_DEC_END_ACK		= 0xB002,
	VPU_IPIMSG_H264_DEC_GET_PARAM_ACK	= 0xB003,
	VPU_IPIMSG_H264_DEC_SET_PARAM_ACK	= 0xB004,
	VPU_IPIMSG_H264_DEC_DEINIT_ACK		= 0xB005,
};

enum vdec_h264_ipi_msg_status {
	VDEC_IPI_MSG_STATUS_OK		= 0,
	VDEC_IPI_MSG_STATUS_FAIL	= -1,
	VDEC_IPI_MSG_STATUS_MAX_INST    = -2,
	VDEC_IPI_MSG_STATUS_ILSEQ	= -3,
	VDEC_IPI_MSG_STATUS_INVALID_ID  = -4,
	VDEC_IPI_MSG_STATUS_DMA_FAIL    = -5,
};

enum vdec_h264_ipi_msg_param_id {
	VDEC_H264_GET_SEQ_INFO = 0,
	VDEC_H264_GET_PIC_INFO,
	VDEC_H264_GET_DPB_SIZE,
	VDEC_H264_GET_CROP_INFO,
};

enum vdec_h264_shmem {
	VDEC_SHMEM_HDR_BS		= 0,
	VDEC_SHMEM_VSI			= 1,
	VDEC_SHMEM_MAX			= 2
};

/**
 * struct vdec_h264_ipi_init - for AP_IPIMSG_H264_DEC_INIT
 * @msg_id   : AP_IPIMSG_H264_DEC_INIT
 * @ctx_id   : V4L2 ctx id
 * @vdec_inst: AP vdec_h264_inst address
 * @bs_pa    : Input bit-stream buffer physical address
 * @bs_sz    : Bit-stream buffer size
 */
struct vdec_h264_ipi_init {
	unsigned int msg_id;
	unsigned int ctx_id;
	unsigned long vdec_inst;
	unsigned int bs_pa;
	unsigned int bs_sz;
	unsigned int reserved[6];
};

/**
 * struct vdec_h264_ipi_init_ack - for VPU_IPIMSG_H264_DEC_INIT_ACK
 * @msg_id      : VPU_IPIMSG_H264_DEC_INIT_ACK
 * @status      : VPU exeuction result
 * @vdec_inst   : AP vdec_h264_inst address
 * @inst_id     : VPU decoder instance id
 * @shmem_addr  : VPU shared memory address
 */
struct vdec_h264_ipi_init_ack {
	unsigned int msg_id;
	int status;
	unsigned long vdec_inst;
	unsigned int inst_id;
	unsigned int shmem_addr[VDEC_SHMEM_MAX];
	unsigned int reserved[5];
};

/**
 * struct vdec_h264_ipi_dec_start - for AP_IPIMSG_H264_DEC_START
 * @msg_id  : AP_IPIMSG_H264_DEC_START
 * @inst_id : VPU decoder instance id
 * @bs_pa   : Input bit-stream buffer physical address
 * @bs_sz   : Bit-stream buffer size
 * @nal_start: NALU first byte
 * @vdec_fb_addr : VDEC frame buffer struct address
 * @fb_pa   : Frame buffer physical address
 */
struct vdec_h264_ipi_dec_start {
	unsigned int msg_id;
	unsigned int inst_id;
	unsigned int bs_pa;
	unsigned int bs_sz;
	unsigned int nal_start;
	unsigned int fb_pa;
	unsigned long long vdec_fb_addr;
	unsigned int reserved[4];
};

/**
 * struct vdec_h264_ipi_dec_start_ack - for VPU_IPIMSG_H264_DEC_START_ACK
 * @msg_id      : VPU_IPIMSG_H264_DEC_START_ACK
 * @status      : VPU exeuction result
 * @vdec_inst   : AP vdec_h264_inst address
 * @res_chg     : Resolution change flag
 */
struct vdec_h264_ipi_dec_start_ack {
	unsigned int msg_id;
	int status;
	unsigned long vdec_inst;
	unsigned int res_chg;
	unsigned int reserved[7];
};

/**
 * struct vdec_h264_ipi_dec_end - for AP_IPIMSG_H264_DEC_END
 * @msg_id  : AP_IPIMSG_H264_DEC_END
 * @inst_id : VPU decoder instance id
 */
struct vdec_h264_ipi_dec_end {
	unsigned int msg_id;
	unsigned int inst_id;
	unsigned int reserved[10];
};

/**
 * struct vdec_h264_ipi_dec_end_ack - for VPU_IPIMSG_H264_DEC_END_ACK
 * @msg_id      : VPU_IPIMSG_H264_DEC_END_ACK
 * @status      : VPU exeuction result
 * @vdec_inst   : AP vdec_h264_inst address
 */
struct vdec_h264_ipi_dec_end_ack {
	unsigned int msg_id;
	int status;
	unsigned long vdec_inst;
	unsigned int reserved[8];
};

/**
 * struct vdec_h264_ipi_get_param - for AP_IPIMSG_H264_DEC_GET_PARAM
 * @msg_id  : AP_IPIMSG_H264_DEC_GET_PARAM
 * @inst_id : VPU decoder instance id
 * @param_id: vdec_h264_ipi_msg_param_id
 */
struct vdec_h264_ipi_get_param {
	unsigned int msg_id;
	unsigned int inst_id;
	unsigned int param_id;
	unsigned int reserved[9];
};

/**
 * struct vdec_h264_ipi_get_param_ack - for VPU_IPIMSG_H264_DEC_GET_PARAM_ACK
 * @msg_id      : VPU_IPIMSG_H264_DEC_GET_PARAM_ACK
 * @status      : VPU exeuction result
 * @vdec_inst   : AP vdec_h264_inst address
 * @param_id    : vdec_h264_ipi_msg_param_id
 * @param_value : Parameters value
 */
struct vdec_h264_ipi_get_param_ack {
	unsigned int msg_id;
	int status;
	unsigned long vdec_inst;
	unsigned int param_id;
	unsigned int param_value[7];
};

/**
 * struct vdec_h264_ipi_deinit - for AP_IPIMSG_H264_DEC_DEINIT
 * @msg_id  : AP_IPIMSG_H264_DEC_DEINIT
 * @inst_id : VPU decoder instance id
 */
struct vdec_h264_ipi_deinit {
	unsigned int msg_id;
	unsigned int inst_id;
	unsigned int reserved[10];
};

/**
 * struct vdec_h264_ipi_deinit_ack - for VPU_IPIMSG_H264_DEC_DEINIT_ACK
 * @msg_id      : VPU_IPIMSG_H264_DEC_DEINIT_ACK
 * @status      : VPU exeuction result
 * @vdec_inst   : AP vdec_h264_inst address
 */
struct vdec_h264_ipi_deinit_ack {
	unsigned int msg_id;
	int status;
	unsigned long vdec_inst;
	unsigned int reserved[8];
};

struct vdec_h264_ipi_comm_ack {
	unsigned int msg_id;
	int status;
	unsigned long vdec_inst;
	unsigned int reserved[8];
};

#endif
