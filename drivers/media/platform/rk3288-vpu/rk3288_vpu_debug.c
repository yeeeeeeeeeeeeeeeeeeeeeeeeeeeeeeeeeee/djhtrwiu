#include "rk3288_vpu_common.h"
#include "rk3288_vpu_debug.h"
#ifdef DUMP_VPU_REGS
#define DEBUG_PR(type, param)	\
	do {	\
		if (sizeof(type)==1){	\
			vpu_debug(6, "*_*"#param": 0x%02x\n", param);	\
		} else if (sizeof(type)==2) {	\
			vpu_debug(6, "*_*"#param": 0x%04x\n", param);	\
		} else if (sizeof(type)==4) { \
			vpu_debug(6, "*_*"#param": 0x%08x\n", param); \
		}	\
	} while(0)
#define DEBUG_PR_S(type, param)	\
	do {	\
		int i = 0;u8 *data=(u8*)param;	\
		int j = 16;	\
		vpu_debug(6, "*_*"#param":\n");	\
		for(;i<sizeof(type);i++){	\
			vpu_debug(6, "%08x  ", data[i]);	\
			if(j--<=0) {	\
				vpu_debug(6, "\n");	\
				j = 16;	\
			}	\
		}	\
		vpu_debug(6, "\n");	\
	} while(0)
void dumpSps(struct rk3288_vpu_ctx *ctx)
{
	struct rk_v4l2_ctrl_h264_sps *sps = ctx->run.h264d.sps;
	//printk("%x", sps->profile_idc);
	DEBUG_PR(u8, sps->profile_idc);
	DEBUG_PR(u8, sps->constraint_set_flags);
	DEBUG_PR(u8, sps->level_idc);
	DEBUG_PR(u8, sps->seq_parameter_set_id);
	DEBUG_PR(u8, sps->chroma_format_idc);
	DEBUG_PR(u8, sps->bit_depth_luma_minus8);
	DEBUG_PR(u8, sps->bit_depth_chroma_minus8);
	DEBUG_PR(u16, sps->max_frame_num);
	DEBUG_PR(u8, sps->pic_order_cnt_type);
	DEBUG_PR(u16, sps->max_pic_order_cnt);
	DEBUG_PR(s32, sps->offset_for_non_ref_pic);
	DEBUG_PR(s32, sps->offset_for_top_to_bottom_field);
	DEBUG_PR(u8, sps->num_ref_frames_in_pic_order_cnt_cycle);
	DEBUG_PR(u8, sps->max_num_ref_frames);
	DEBUG_PR(u16, sps->pic_width_in_mbs);
	DEBUG_PR(u16, sps->pic_height_in_map_units);
	DEBUG_PR(u8, sps->flags);
	DEBUG_PR_S(sps->offset_for_ref_frame, sps->offset_for_ref_frame);
}

void dumpPps(struct rk3288_vpu_ctx *ctx){
	struct rk_v4l2_ctrl_h264_pps *pps = ctx->run.h264d.pps;
	DEBUG_PR(uint8_t, pps->pic_parameter_set_id);
	DEBUG_PR(uint8_t, pps->seq_parameter_set_id);
	DEBUG_PR(uint8_t, pps->num_ref_idx_l0_default_active_minus1);
	DEBUG_PR(uint8_t, pps->num_ref_idx_l1_default_active_minus1);
	DEBUG_PR(uint8_t, pps->weighted_bipred_idc);
	DEBUG_PR(int8_t, pps->pic_init_qp_minus26);
	DEBUG_PR(int8_t, pps->pic_init_qs_minus26);
	DEBUG_PR(int8_t, pps->chroma_qp_index_offset);
	DEBUG_PR(int8_t, pps->second_chroma_qp_index_offset);
	DEBUG_PR(uint16_t, pps->pps_flags);
}

void compare_regs(u32 *regs, u32 *v_regs, int num){
	int i = 0;
	for(;i<num;i++) {
		if(regs[i]==v_regs[i]) {
			vpu_debug(4, "- -same, set reg[0%d]: %08x\n", i, regs[i]);
		} else {
			vpu_debug(4, "-V- different, set reg[0%d]: %08x,"
				"however verify reg[0%d]: %08x\n",
				i, regs[i], i, v_regs[i]);
		}
	}
}
#endif /* DUMP_VPU_REGS */
