/*
 * Rockchip RK3288 VPU codec decoder driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Herman Chen <herman.chen@rock-chips.com>
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef _RK3288_VPU_HW_H264D_
#define _RK3288_VPU_HW_H264D_

#include <linux/types.h>
#include <linux/v4l2-controls.h>
/* v4l2-controls.h */
#define V4L2_H264_SPS_CONSTRAINT_SET0_FLAG			0x01
#define V4L2_H264_SPS_CONSTRAINT_SET1_FLAG			0x02
#define V4L2_H264_SPS_CONSTRAINT_SET2_FLAG			0x04
#define V4L2_H264_SPS_CONSTRAINT_SET3_FLAG			0x08
#define V4L2_H264_SPS_CONSTRAINT_SET4_FLAG			0x10
#define V4L2_H264_SPS_CONSTRAINT_SET5_FLAG			0x20

#define V4L2_H264_SPS_FLAG_SEPARATE_COLOUR_PLANE		0x01
#define V4L2_H264_SPS_FLAG_QPPRIME_Y_ZERO_TRANSFORM_BYPASS		0x02
#define V4L2_H264_SPS_FLAG_DELTA_PIC_ORDER_ALWAYS_ZERO		0x04
#define V4L2_H264_SPS_FLAG_GAPS_IN_FRAME_NUM_VALUE_ALLOWED		0x08
#define V4L2_H264_SPS_FLAG_FRAME_MBS_ONLY		0x10
#define V4L2_H264_SPS_FLAG_MB_ADAPTIVE_FRAME_FIELD		0x20
#define V4L2_H264_SPS_FLAG_DIRECT_8X8_INFERENCE		0x40
struct rk_v4l2_ctrl_h264_sps {
	uint8_t profile_idc;
	uint8_t constraint_set_flags;
	uint8_t level_idc;
	uint8_t seq_parameter_set_id;
	uint8_t chroma_format_idc;
	uint8_t bit_depth_luma_minus8;
	uint8_t bit_depth_chroma_minus8;
	uint16_t max_frame_num;
	uint8_t pic_order_cnt_type;
	uint16_t max_pic_order_cnt;
	int32_t offset_for_non_ref_pic;
	int32_t offset_for_top_to_bottom_field;
	uint8_t num_ref_frames_in_pic_order_cnt_cycle;
	int32_t offset_for_ref_frame[255];
	uint8_t max_num_ref_frames;
	uint16_t pic_width_in_mbs;
	uint16_t pic_height_in_map_units;
	uint8_t flags;
};

#define V4L2_H264_PPS_FLAG_ENTROPY_CODING_MODE				0x0001
#define V4L2_H264_PPS_FLAG_BOTTOM_FIELD_PIC_ORDER_IN_FRAME_PRESENT	0x0002
#define V4L2_H264_PPS_FLAG_NUM_SLICE_GROUPS_MINUS_1			0x0004
#define V4L2_H264_PPS_FLAG_WEIGHTED_PRED				0x0008
#define V4L2_H264_PPS_FLAG_DEBLOCKING_FILTER_CONTROL_PRESENT		0x0010
#define V4L2_H264_PPS_FLAG_CONSTRAINED_INTRA_PRED			0x0020
#define V4L2_H264_PPS_FLAG_REDUNDANT_PIC_CNT_PRESENT			0x0040
#define V4L2_H264_PPS_FLAG_TRANSFORM_8X8_MODE				0x0080
#define V4L2_H264_PPS_FLAG_PIC_SCALING_MATRIX_PRESENT			0x0100
struct rk_v4l2_ctrl_h264_pps {
	uint8_t pic_parameter_set_id;
	uint8_t seq_parameter_set_id;
	uint8_t num_ref_idx_l0_default_active_minus1;
	uint8_t num_ref_idx_l1_default_active_minus1;
	uint8_t weighted_bipred_idc;
	int8_t pic_init_qp_minus26;
	int8_t pic_init_qs_minus26;
	int8_t chroma_qp_index_offset;
	int8_t second_chroma_qp_index_offset;
	uint16_t pps_flags;
};

struct rk_v4l2_ctrl_h264_scaling_matrix {
	uint8_t scaling_list_4x4[6][16];
	uint8_t scaling_list_8x8[6][64];
};

struct rk_v4l2_h264_weight_factors {
	int8_t luma_weight[32];
	int8_t luma_offset[32];
	int8_t chroma_weight[32][2];
	int8_t chroma_offset[32][2];
};

struct rk_v4l2_h264_pred_weight_table {
	uint8_t luma_log2_weight_denom;
	uint8_t chroma_log2_weight_denom;
	struct rk_v4l2_h264_weight_factors weight_factors[2];
};

#define V4L2_SLICE_FLAG_FIELD_PIC			0x01
#define V4L2_SLICE_FLAG_BOTTOM_FIELD		0x02
#define V4L2_SLICE_FLAG_DIRECT_SPATIAL_MV_PRED	0x04
#define V4L2_SLICE_FLAG_SP_FOR_SWITCH		0x08
struct rk_v4l2_ctrl_h264_slice_param {
	/* Offset in bytes to slice_data() from the beginning of this slice. */
	uint32_t slice_data_offset;

	uint16_t first_mb_in_slice;
	uint8_t slice_type;
	uint8_t pic_parameter_set_id;
	uint8_t colour_plane_id;
	uint16_t frame_num;
	uint16_t idr_pic_id;
	uint16_t pic_order_cnt_lsb;
	int32_t delta_pic_order_cnt_bottom;
	int32_t delta_pic_order_cnt0;
	int32_t delta_pic_order_cnt1;
	uint8_t redundant_pic_cnt;

	struct rk_v4l2_h264_pred_weight_table pred_weight_table;

	uint8_t cabac_init_idc;
	int8_t slice_qp_delta;
	int8_t slice_qs_delta;
	uint8_t disable_deblocking_filter_idc;
	int8_t slice_alpha_c0_offset_div2;
	int8_t slice_beta_offset_div2;
	uint32_t slice_group_change_cycle;

	uint8_t num_ref_idx_l0_active_minus1;
	uint8_t num_ref_idx_l1_active_minus1;

	/*	#define V4L2_SLICE_FLAG_FIELD_PIC	0x01
		#define V4L2_SLICE_FLAG_BOTTOM_FIELD	0x02
		#define V4L2_SLICE_FLAG_DIRECT_SPATIAL_MV_PRED	0x04
		#define V4L2_SLICE_FLAG_SP_FOR_SWITCH	0x08
	*/
	uint8_t flags;

	/* Size in bits of dec_ref_pic_marking() syntax element. */
	uint32_t dec_ref_pic_marking_bitsize;
	/* Size in bits of poc() syntax element. */
	uint32_t dec_poc_bitsize;
	uint8_t dec_have_start_code_flag;
};

/* picture type */
enum DPB_PIC_TYPE {
	PIC_TOP 		= 0,
	PIC_BOT 		= 1,
	PIC_FRAME		= 2,
};

/* picture status */
enum DPB_PIC_STATUS {
	/* valid but unreferenced status */
	PIC_UNUSED		= 0x0,
	/* valid but in frame gap, can not display */
	PIC_NON_EXISTING	= 0x1,
	/* valid and used as short term referenced */
	PIC_SHORT_TERM		= 0x2,
	/* valid and used as long  term referenced */
	PIC_LONG_TERM		= 0x3,
	/* invalid or undecoded status */
	PIC_EMPTY		= 0x0,

};
/* in one dpb entry it may contains two fields */
struct rk_v4l2_h264_dpb_entry {
    	/*
	 * v4l2-control.h is not enough
	 * status must be need for calculating lists
	 */
	enum DPB_PIC_STATUS status[2];
	/*
	 * Note that field is indicated by v4l2_buffer.field,
	 * timestamp by v4l2_buffer.timestamp
	 */
	u32 timestamp;
	u32 buf_index; /* v4l2_buffer index */
	u8  bottom_field_flag;
	u8  field_pic_flag;
	u16 frame_num;
	u16 pic_num;
	u32 top_field_order_cnt;
	u32 bottom_field_order_cnt;
};

#define CABAC_INIT_BUFFER_SIZE		(460*2)
#define POC_BUFFER_SIZE			(34)
#define SCALING_LIST_SIZE			((6*16+2*64)/4)
/* data struct for private buffer data */
struct rk3288_vpu_h264d_priv_tbl {
	u32 cabac_table[CABAC_INIT_BUFFER_SIZE];
	u32 poc[POC_BUFFER_SIZE];
	u32 scaling_list[SCALING_LIST_SIZE];
};

/* for debug, TO REMOVE */
#define DUMP_VPU_REGS
#define VPU_VERIFY_REGS

#ifdef VPU_VERIFY_REGS
/* #define REG_NUM_9190_DEC (60) */
struct rk3288_verify_regs {
	uint32_t in_regs[60];
	uint32_t out_regs[60];
};
#endif
struct rk_v4l2_ctrl_h264_decode_param {
	u32 num_slices;
	u8 idr_pic_flag;
	u8 nal_ref_idc;


	/*  Entries on each list are indices
	 *  into rk_v4l2_ctrl_h264_decode_param.dpb[]. */
	uint8_t ref_pic_listP[16];
	uint8_t ref_pic_list0[16];
	uint8_t ref_pic_list1[16];

	struct rk_v4l2_h264_dpb_entry dpb[16];
	uint32_t longTermflags;
	uint32_t valid_flags;
	/* all tables are provided by userspace */
	struct rk3288_vpu_h264d_priv_tbl pri_tbls;
#ifdef VPU_VERIFY_REGS
	struct rk3288_verify_regs verify_regs;
#endif
};

#if 0
struct rk3288_vpu_h264d_run_data {
	struct rk_v4l2_ctrl_h264_sps *sps;
	struct rk_v4l2_ctrl_h264_pps *pps;
	struct rk_v4l2_ctrl_h264_scaling_matrix *scaling_matrix;
	struct rk_v4l2_ctrl_h264_slice_param *slice_param;

	/* source stream buffer */

	/*
	   destination picture buffer, it contains three parts:
	   luma           - size: width * height
	   chroma         - size: width * height / 2
	   mv information - size: width * height / 2
	   total size will be width * height * 2
	*/

	struct rk_v4l2_ctrl_h264_decode_param *dec_param;

	dma_addr_t dpb_buf[16];
};
#endif

int rk3288_vpu_h264d_init(struct rk3288_vpu_ctx *ctx);
void rk3288_vpu_h264d_exit(struct rk3288_vpu_ctx *ctx);
void rk3288_vpu_h264d_run(struct rk3288_vpu_ctx *ctx);

#endif /*_RK3288_VDPU_HW_*/
