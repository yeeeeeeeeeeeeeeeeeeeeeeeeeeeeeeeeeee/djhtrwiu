/* Copyright 2014 The Chromium OS Authors. All rights reserved.
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#include "rk3288_vpu_hw.h"
#include "rk3288_vpu_hw_h264d.h"
#include <linux/types.h>
#include <linux/sort.h>
#include "rk3288_vpu_regs.h"

#include "rk3288_vpu_common.h"
#include "vpu/rk_deccfg.h"
#include "vpu/rk_vdpu_regs.h"
#define REG_NUM_9190_DEC                        (60)
#define REG_NUM_9190_PP                         (41)
#define REG_NUM_9190_DEC_PP                     (REG_NUM_9190_DEC \
                                                +REG_NUM_9190_PP)



#define REGS_VALUES(pre, post) \
	{pre##post##_BASE, pre##post##_MASK, pre##post##_LSB}


#define REGS_ARRAY16_DEFINITION(name) \
	REGS_##name##_VALUES(0), REGS_##name##_VALUES(1),	\
	REGS_##name##_VALUES(2), REGS_##name##_VALUES(3),	\
	REGS_##name##_VALUES(4), REGS_##name##_VALUES(5),	\
	REGS_##name##_VALUES(6), REGS_##name##_VALUES(7),	\
	REGS_##name##_VALUES(8), REGS_##name##_VALUES(9),	\
	REGS_##name##_VALUES(10), REGS_##name##_VALUES(11),	\
	REGS_##name##_VALUES(12), REGS_##name##_VALUES(13),	\
	REGS_##name##_VALUES(14), REGS_##name##_VALUES(15)

#define REGS_LIST0_VALUES(index) \
	REGS_VALUES(HWIF_BINIT_RLIST_F, index)

#define REGS_LIST1_VALUES(index) \
	REGS_VALUES(HWIF_BINIT_RLIST_B, index)

#define REGS_LISTP_VALUES(index) \
	REGS_VALUES(HWIF_PINIT_RLIST_F, index)



static const u32 regs_list0[16][3] = {
	REGS_ARRAY16_DEFINITION(LIST0)
};

static const u32 regs_list1[16][3] = {
	REGS_ARRAY16_DEFINITION(LIST1)
};

static const u32 regs_listP[16][3] = {
	REGS_ARRAY16_DEFINITION(LISTP)
};

static void regs_write_lists(u32 *regs, uint8_t *listP,
		uint8_t *list0, uint8_t *list1)
{
	int i = 0;
	for(; i < 16; i++) {
		RK3288_REGS_WR(regs, regs_listP[i][0], regs_listP[i][1],
				regs_listP[i][2], listP[i]);
		RK3288_REGS_WR(regs, regs_list0[i][0], regs_list0[i][1],
				regs_list0[i][2], list0[i]);
		RK3288_REGS_WR(regs, regs_list1[i][0], regs_list1[i][1],
				regs_list1[i][2], list1[i]);
	}
}

#define REGS_REF_BASE_VALUES(index) \
	REGS_VALUES(HWIF_REFER, index##_BASE)

#define REGS_PIC_NUM_VALUES(index) \
	REGS_VALUES(HWIF_REFER, index##_NBR)

static const u32 regs_ref_base[16][3] = {
	REGS_ARRAY16_DEFINITION(REF_BASE)
};

static const u32 regs_pic_num[16][3] = {
	REGS_ARRAY16_DEFINITION(PIC_NUM)
};

#define H264D_TBL_SIZE sizeof(struct rk3288_vpu_h264d_priv_tbl)

int rk3288_vpu_h264d_init(struct rk3288_vpu_ctx *ctx)
{
	struct rk3288_vpu_dev *vpu = ctx->dev;
	ctx->hw.h264d.priv_tbl_buf = dma_alloc_coherent(vpu->dev,
		H264D_TBL_SIZE, &ctx->hw.h264d.priv_tbl_buf_dma, GFP_KERNEL);
	if (!ctx->hw.h264d.priv_tbl_buf) {
		vpu_err("allocate h264 priv_tbl_buf failed\n");
		return -ENOMEM;
	}
	return 0;
}
void rk3288_vpu_h264d_exit(struct rk3288_vpu_ctx *ctx)
{
	dma_free_coherent(ctx->dev->dev, H264D_TBL_SIZE,
		ctx->hw.h264d.priv_tbl_buf, ctx->hw.h264d.priv_tbl_buf_dma);
}
#include "rk3288_vpu_debug.h"
void rk3288_vpu_h264d_run(struct rk3288_vpu_ctx *ctx)
{
	u32 need_mvs	= 0;
	u32 mono_chrome	= 0;
	u32 i;

	struct rk_v4l2_ctrl_h264_sps *sps = ctx->run.h264d.sps;
	struct rk_v4l2_ctrl_h264_pps *pps = ctx->run.h264d.pps;
	struct rk_v4l2_ctrl_h264_slice_param *slice = ctx->run.h264d.slice_param;
	struct rk_v4l2_ctrl_h264_decode_param *dec_param = ctx->run.h264d.decode_param;
	struct rk_v4l2_h264_dpb_entry *dpb = dec_param->dpb;

	u32 regs[REG_NUM_9190_DEC_PP];
//	u8 delta_pic_order_always_zero_flag = (sps->flags >> 2) & 1;
//	u8 gaps_in_frame_num_value_allowed_flag = (sps->flags >> 3) & 1;
	u8 frame_mbs_only_flag = (sps->flags >> 4) & 1;
	u8 mb_adaptive_frame_field_flag = (sps->flags >> 5) & 1;
	u8 direct_8x8_inference_flag = (sps->flags >> 6) & 1;
	u8 entropyCodingModeFlag = (pps->pps_flags >> 0) & 1;
//	u8 picOrderPresentFlag = (pps->pps_flags >> 1) & 1;
	u8 weightedPredFlag = (pps->pps_flags >> 3) & 1;
	u8 deblockingFilterControlPresentFlag = (pps->pps_flags >> 4) & 1;
	u8 constrainedIntraPredFlag = (pps->pps_flags >> 5) & 1;
	u8 redundantPicCntPresentFlag = (pps->pps_flags >> 6) & 1;
	u8 transform8x8Flag = (pps->pps_flags >> 7) & 1;
	u8 scalingMatrixPresentFlag = (pps->pps_flags >> 8) & 1;
	u8 field_pic_flag = (slice->flags & V4L2_SLICE_FLAG_FIELD_PIC);
	u8 bottom_field_flag = (slice->flags & V4L2_SLICE_FLAG_BOTTOM_FIELD)>>1;
//	u8 direct_spatial_mv_pred_flag = (slice->flags & V4L2_SLICE_FLAG_DIRECT_SPATIAL_MV_PRED)>>2;
//	u8 sp_for_switch = (slice->flags & V4L2_SLICE_FLAG_SP_FOR_SWITCH)>>3;
	memset(regs, 0, sizeof(regs));
	dumpSps(ctx);
	dumpPps(ctx);
	/* hardware basic info init */
	RK3288_REGS_WRITE(regs, HWIF_DEC_OUT_ENDIAN, 		DEC_X170_OUTPUT_PICTURE_ENDIAN);
	RK3288_REGS_WRITE(regs, HWIF_DEC_STRENDIAN_E,		DEC_X170_INPUT_STREAM_ENDIAN);
	RK3288_REGS_WRITE(regs, HWIF_DEC_MAX_BURST,			DEC_X170_BUS_BURST_LENGTH);


	RK3288_REGS_WRITE(regs, HWIF_DEC_OUTSWAP32_E,		DEC_X170_OUTPUT_SWAP_32_ENABLE);
	RK3288_REGS_WRITE(regs, HWIF_DEC_INSWAP32_E,		DEC_X170_INPUT_DATA_SWAP_32_ENABLE);
	RK3288_REGS_WRITE(regs, HWIF_DEC_STRSWAP32_E,		DEC_X170_INPUT_STREAM_SWAP_32_ENABLE);
#if( DEC_X170_HW_TIMEOUT_INT_ENA  != 0)
	RK3288_REGS_WRITE(regs, HWIF_DEC_TIMEOUT_E,			( DEC_X170_HW_TIMEOUT_INT_ENA  != 0));
#else
	RK3288_REGS_WRITE(regs, HWIF_DEC_TIMEOUT_E, 		0);
#endif
#if( DEC_X170_INTERNAL_CLOCK_GATING != 0)
	RK3288_REGS_WRITE(regs, HWIF_DEC_CLK_GATE_E,		1);
#else
	RK3288_REGS_WRITE(regs, HWIF_DEC_CLK_GATE_E,		0);
#endif

	RK3288_REGS_WRITE(regs, HWIF_DEC_E,					1);

	/* set AXI RW IDs */
	RK3288_REGS_WRITE(regs, HWIF_DEC_AXI_RD_ID,			(DEC_X170_AXI_ID_R & 0xFFU));
	RK3288_REGS_WRITE(regs, HWIF_DEC_AXI_WR_ID,			(DEC_X170_AXI_ID_W & 0xFFU));

	/* global define */
	RK3288_REGS_WRITE(regs, HWIF_PRED_BC_TAP_0_0,		1);
	RK3288_REGS_WRITE(regs, HWIF_PRED_BC_TAP_0_1,		(u32) (-5));
	RK3288_REGS_WRITE(regs, HWIF_PRED_BC_TAP_0_2,		20);

	/* sps info */
	need_mvs	= (sps->profile_idc > 66 && sps->constraint_set_flags)?(1):(0);
	mono_chrome	= (sps->chroma_format_idc == 0);
	RK3288_REGS_WRITE(regs, HWIF_BLACKWHITE_E,
		sps->profile_idc >= 100 && sps->chroma_format_idc == 0);
	RK3288_REGS_WRITE(regs, HWIF_FIELDPIC_FLAG_E, !frame_mbs_only_flag);
	RK3288_REGS_WRITE(regs, HWIF_SEQ_MBAFF_E,mb_adaptive_frame_field_flag);
	RK3288_REGS_WRITE(regs, HWIF_REF_FRAMES,
		sps->max_num_ref_frames);/* jmj  don't care */
	{
		u32 max_frame_num = sps->max_frame_num;
		u32 frame_num_len = 0;
		while (max_frame_num >> frame_num_len)
		    frame_num_len++;
		frame_num_len--;
		RK3288_REGS_WRITE(regs, HWIF_FRAMENUM_LEN,
			frame_num_len);
		vpu_debug(7, "reg%02d bit %02d HWIF_FRAMENUM_LEN %d\n",
			HWIF_FRAMENUM_LEN_BASE,HWIF_FRAMENUM_LEN_LSB,frame_num_len);
	}
	RK3288_REGS_WRITE(regs, HWIF_PIC_MB_WIDTH,
		sps->pic_width_in_mbs);
	RK3288_REGS_WRITE(regs, HWIF_PIC_MB_HEIGHT_P,
		sps->pic_height_in_map_units);
	RK3288_REGS_WRITE(regs, HWIF_DIR_8X8_INFER_E,direct_8x8_inference_flag);
	RK3288_REGS_WRITE(regs, HWIF_PICORD_COUNT_E,
		need_mvs);

	/* pps info */
	RK3288_REGS_WRITE(regs, HWIF_CABAC_E, entropyCodingModeFlag);
	RK3288_REGS_WRITE(regs, HWIF_REFIDX0_ACTIVE,
		pps->num_ref_idx_l0_default_active_minus1 + 1);
	RK3288_REGS_WRITE(regs, HWIF_REFIDX1_ACTIVE,
		pps->num_ref_idx_l1_default_active_minus1 + 1);
	RK3288_REGS_WRITE(regs, HWIF_WEIGHT_PRED_E, weightedPredFlag);
	RK3288_REGS_WRITE(regs, HWIF_WEIGHT_BIPR_IDC,pps->weighted_bipred_idc);
	RK3288_REGS_WRITE(regs, HWIF_INIT_QP, pps->pic_init_qp_minus26 + 26);
	RK3288_REGS_WRITE(regs, HWIF_CH_QP_OFFSET,
		pps->chroma_qp_index_offset);
	RK3288_REGS_WRITE(regs, HWIF_CH_QP_OFFSET2,	pps->second_chroma_qp_index_offset);


  	RK3288_REGS_WRITE(regs, HWIF_FILT_CTRL_PRES, deblockingFilterControlPresentFlag);
	RK3288_REGS_WRITE(regs, HWIF_CONST_INTRA_E, constrainedIntraPredFlag);
	RK3288_REGS_WRITE(regs, HWIF_RDPIC_CNT_PRES, redundantPicCntPresentFlag);
	RK3288_REGS_WRITE(regs, HWIF_8X8TRANS_FLAG_E, transform8x8Flag);
	RK3288_REGS_WRITE(regs, HWIF_TYPE1_QUANT_E, scalingMatrixPresentFlag);

	if (scalingMatrixPresentFlag) {
		(*(struct rk3288_vpu_h264d_priv_tbl*)
			ctx->hw.h264d.priv_tbl_buf) = dec_param->pri_tbls;
	}

	/* init list for both P slice and B slice */
	regs_write_lists(regs, dec_param->ref_pic_listP,
		dec_param->ref_pic_list0, dec_param->ref_pic_list1);
	RK3288_REGS_WRITE(regs, HWIF_REFER_LTERM_E, dec_param->longTermflags);
	RK3288_REGS_WRITE(regs, HWIF_REFER_VALID_E, dec_param->valid_flags);

	/* setup pic_num for st and lt_idx for lt */
	for(i = 0; i < 16; i++) {
		if((1)&&(
		  ((dpb->status[0] > PIC_NON_EXISTING) &&
  		  (dpb->status[0] != PIC_EMPTY)) &&
  		  !((dpb->status[1] > PIC_NON_EXISTING) &&
  		  (dpb->status[1] != PIC_EMPTY))))
		{
	      	if (dpb[i]->status[0] == PIC_LONG_TERM || dpb[i]->status[1] == PIC_LONG_TERM) {
	      	  RK3288_REGS_WR(regs,
	      	    regs_pic_num[i][0],
	      	    regs_pic_num[i][1],
	      	    regs_pic_num[i][2],
	      	    dpb[i].pic_num);
	      	}
	      	else
	      	{
	      	  RK3288_REGS_WR(regs,
	      	    regs_pic_num[i][0],
	      	    regs_pic_num[i][1],
	      	    regs_pic_num[i][2],
	      	    dpb[i].frame_num);
	      	}
		}
	}

	/* slice header info */
	RK3288_REGS_WRITE(regs, HWIF_PPS_ID,
		slice->pic_parameter_set_id);
	RK3288_REGS_WRITE(regs, HWIF_FRAMENUM,
		slice->frame_num);


	RK3288_REGS_WRITE(regs, HWIF_PIC_INTERLACE_E,!frame_mbs_only_flag &&
		(mb_adaptive_frame_field_flag|| field_pic_flag));
	RK3288_REGS_WRITE(regs, HWIF_PIC_FIELDMODE_E,
		field_pic_flag);
	vpu_debug(7, "reg%02d bit %02d HWIF_PIC_FIELDMODE_E %d\n",
		HWIF_PIC_FIELDMODE_E_BASE,HWIF_PIC_FIELDMODE_E_LSB,field_pic_flag);

	RK3288_REGS_WRITE(regs, HWIF_PIC_TOPFIELD_E,
		!bottom_field_flag);
	RK3288_REGS_WRITE(regs, HWIF_IDR_PIC_E,
		dec_param->idr_pic_flag);
	RK3288_REGS_WRITE(regs, HWIF_IDR_PIC_ID,
		slice->idr_pic_id);
	RK3288_REGS_WRITE(regs, HWIF_REFPIC_MK_LEN,
		slice->dec_ref_pic_marking_bitsize);/*jmj*/
	RK3288_REGS_WRITE(regs, HWIF_POC_LENGTH,
		slice->dec_poc_bitsize);

	/* memory info */
	RK3288_REGS_WRITE(regs, HWIF_START_CODE_E,
		slice->dec_have_start_code_flag);/*jmj*/

    RK3288_REGS_WRITE(regs, HWIF_CH_8PIX_ILEAV_E, 0);
	RK3288_REGS_WRITE(regs, HWIF_STRM_START_BIT,
		slice->slice_data_offset);
	RK3288_REGS_WRITE(regs, HWIF_RLC_VLC_BASE,
		ctx->src_buf[0]);
	RK3288_REGS_WRITE(regs, HWIF_DEC_OUT_BASE,
		ctx->dst_buf);
	if (need_mvs) {
		int pic_size_in_mbs = sps->pic_width_in_mbs 
			* sps->pic_height_in_map_units;
		u32 mv_offset = pic_size_in_mbs * 16 * 3 / 2
			+(bottom_field_flag ? (pic_size_in_mbs * 32) : 0);
		RK3288_REGS_WRITE(regs, HWIF_DIR_MV_BASE,
			ctx->dst_buf + mv_offset);
		RK3288_REGS_WRITE(regs, HWIF_WRITE_MVS_E, 
			(dec_param->nal_ref_idc != 0));
	}

	/* fill dpb buffer address */
	for (i = 0; i < 16; i++) {
		uint32_t phy_addr = 0;
		if ((1)&&(
		  ((dpb->status[0] > PIC_NON_EXISTING) &&
  		  (dpb->status[0] != PIC_EMPTY)) &&
  		  !((dpb->status[1] > PIC_NON_EXISTING) &&
  		  (dpb->status[1] != PIC_EMPTY)))) {/*<dpb size jmj*/
			phy_addr = ctx->run.h264d.dpb_buf[i];
		} else {
			phy_addr = ctx->dst_buf;
		}
		RK3288_REGS_WR(regs,
			regs_ref_base[i][0],
			regs_ref_base[i][1],
			regs_ref_base[i][2],
			phy_addr);
	}

	RK3288_REGS_WRITE(regs, HWIF_STREAM_LEN,  ctx->src_size[0]);
	RK3288_REGS_WRITE(regs, HWIF_QTABLE_BASE,
		ctx->hw.h264d.priv_tbl_buf_dma);

	compare_regs(regs, dec_param->verify_regs.in_regs, REG_NUM_9190_DEC);
	if(ctx->src_size[0] <= 0){
		printk("error, stream len is 0\n");
		return 0;
	}
	/* Start the hardware. */
	rk3288_vpu_decode(ctx->dev, regs);
}
