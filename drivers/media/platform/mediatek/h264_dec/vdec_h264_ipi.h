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

#ifndef _VDEC_H264_IPI_H_
#define _VDEC_H264_IPI_H_

#define VPU_GET_PARAM_NUMS                      (7)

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

enum vdec_h264_ipi_msg_param_id {
	VDEC_H264_GET_PIC_INFO = 1,
	VDEC_H264_GET_DPB_SIZE,
	VDEC_H264_GET_CROP_INFO,
};

/**
 * enum vdec_h264_shmem - share memory between Host and VPU.
 * @VDEC_SHMEM_HDR_BS :	Bit-stream buffer for header NAL
 * @VDEC_SHMEM_VSI    :	Shared decoding information (struct vdec_h264_vsi)
 */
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
	uint32_t msg_id;
	uint32_t ctx_id;
	uint64_t vdec_inst;
	uint32_t bs_pa;
	uint32_t bs_sz;
};

/**
 * struct vdec_h264_ipi_init_ack - for VPU_IPIMSG_H264_DEC_INIT_ACK
 * @msg_id      : VPU_IPIMSG_H264_DEC_INIT_ACK
 * @status      : VPU exeuction result
 * @vdec_inst   : AP vdec_h264_inst address
 * @inst_id     : VPU decoder instance id
 * @shmem_addr  : VPU shared memory address (VPU is 32-bit)
 */
struct vdec_h264_ipi_init_ack {
	uint32_t msg_id;
	int32_t status;
	uint64_t vdec_inst;
	uint32_t inst_id;
	uint32_t shmem_addr[VDEC_SHMEM_MAX];
};

/**
 * struct vdec_h264_ipi_dec_start - for AP_IPIMSG_H264_DEC_START
 * @msg_id       : AP_IPIMSG_H264_DEC_START
 * @inst_id      : VPU decoder instance id
 * @bs_pa        : Input bit-stream buffer physical address
 * @bs_sz        : Bit-stream buffer size
 * @nal_start    : NALU first byte
 * @fb_pa        : Frame buffer physical address
 * @vdec_fb_addr : VDEC frame buffer struct address
 */
struct vdec_h264_ipi_dec_start {
	uint32_t msg_id;
	uint32_t inst_id;
	uint32_t bs_pa;
	uint32_t bs_sz;
	uint32_t nal_start;
	uint32_t fb_pa;
	uint64_t vdec_fb_addr;
};

/**
 * struct vdec_h264_ipi_dec_start_ack - for VPU_IPIMSG_H264_DEC_START_ACK
 * @msg_id      : VPU_IPIMSG_H264_DEC_START_ACK
 * @status      : VPU exeuction result
 * @vdec_inst   : AP vdec_h264_inst address
 * @res_chg     : Resolution change flag
 *                1 - resoltuon has changed, 0 - resolution is the same
 */
struct vdec_h264_ipi_dec_start_ack {
	uint32_t msg_id;
	int32_t status;
	uint64_t vdec_inst;
	uint32_t res_chg;
};

/**
 * struct vdec_h264_ipi_dec_end - for AP_IPIMSG_H264_DEC_END
 * @msg_id  : AP_IPIMSG_H264_DEC_END
 * @inst_id : VPU decoder instance id
 */
struct vdec_h264_ipi_dec_end {
	uint32_t msg_id;
	uint32_t inst_id;
};

/**
 * struct vdec_h264_ipi_dec_end_ack - for VPU_IPIMSG_H264_DEC_END_ACK
 * @msg_id      : VPU_IPIMSG_H264_DEC_END_ACK
 * @status      : VPU exeuction result
 * @vdec_inst   : AP vdec_h264_inst address
 */
struct vdec_h264_ipi_dec_end_ack {
	uint32_t msg_id;
	int32_t status;
	uint64_t vdec_inst;
};

/**
 * struct vdec_h264_ipi_get_param - for AP_IPIMSG_H264_DEC_GET_PARAM
 * @msg_id  : AP_IPIMSG_H264_DEC_GET_PARAM
 * @inst_id : VPU decoder instance id
 * @param_id: vdec_h264_ipi_msg_param_id
 */
struct vdec_h264_ipi_get_param {
	uint32_t msg_id;
	uint32_t inst_id;
	uint32_t param_id;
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
	uint32_t msg_id;
	int32_t status;
	uint64_t vdec_inst;
	uint32_t param_id;
	uint32_t param_value[VPU_GET_PARAM_NUMS];
};

/**
 * struct vdec_h264_ipi_deinit - for AP_IPIMSG_H264_DEC_DEINIT
 * @msg_id  : AP_IPIMSG_H264_DEC_DEINIT
 * @inst_id : VPU decoder instance id
 */
struct vdec_h264_ipi_deinit {
	uint32_t msg_id;
	uint32_t inst_id;
};

/**
 * struct vdec_h264_ipi_deinit_ack - for VPU_IPIMSG_H264_DEC_DEINIT_ACK
 * @msg_id      : VPU_IPIMSG_H264_DEC_DEINIT_ACK
 * @status      : VPU exeuction result
 * @vdec_inst   : AP vdec_h264_inst address
 */
struct vdec_h264_ipi_deinit_ack {
	uint32_t msg_id;
	int32_t status;
	uint64_t vdec_inst;
};

/**
 * struct vdec_h264_ipi_comm_ack - for common ack message
 * @msg_id      : ack message id
 * @status      : VPU exeuction result
 * @vdec_inst   : AP vdec_h264_inst address
 */
struct vdec_h264_ipi_comm_ack {
	uint32_t msg_id;
	int32_t status;
	uint64_t vdec_inst;
};

#endif
