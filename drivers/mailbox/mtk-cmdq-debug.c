// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2018 MediaTek Inc.

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mailbox/mtk-cmdq-mailbox.h>
#include <linux/workqueue.h>
#include "mtk-cmdq-debug.h"
#if CONFIG_MTK_CMDQ_DEBUG_SOC == 8173
#include <dt-bindings/gce/mt8173-gce.h>
#elif CONFIG_MTK_CMDQ_DEBUG_SOC == 8183
#include <dt-bindings/gce/mt8183-gce.h>
#else
static int __error__[-1]; /* Complle error if SOC is not set. */
#endif

#define CMDQ_OP_CODE_MASK			(0xff << CMDQ_OP_CODE_SHIFT)
#define CMDQ_NUM_CMD(t)				(t->cmd_buf_size / CMDQ_INST_SIZE)
#define CMDQ_REG_IDX_PREFIX(type)		((type) ? "" : "Reg Index ")

struct cmdq_instruction {
        union {
                u32 value;
                u32 mask;
        };
        union {
                u16 offset;
                u16 event;
        };
        u8 subsys;
        u8 op;
};

void cmdq_buf_print_write(struct device *dev, u32 offset,
			  struct cmdq_instruction *cmdq_inst)
{
	u32 addr = ((u32)(cmdq_inst->offset |
		    (cmdq_inst->op << CMDQ_SUBSYS_SHIFT)));

	dev_err(dev, "0x%08x [Write] Subsys Reg 0x%08x = 0x%08x\n",
		offset, addr, cmdq_inst->value);
}

static void cmdq_buf_print_wfe(struct device *dev, u32 offset,
			       struct cmdq_instruction *cmdq_inst)
{
	const char *event_str;

	switch (cmdq_inst->event) {
#if CONFIG_MTK_CMDQ_DEBUG_SOC == 8173
	case CMDQ_EVENT_DISP_OVL0_SOF:
		event_str = "CMDQ_EVENT_DISP_OVL0_SOF";
		break;
	case CMDQ_EVENT_DISP_OVL1_SOF:
		event_str = "CMDQ_EVENT_DISP_OVL1_SOF";
		break;
	case CMDQ_EVENT_DISP_RDMA0_SOF:
		event_str = "CMDQ_EVENT_DISP_RDMA0_SOF";
		break;
	case CMDQ_EVENT_DISP_RDMA1_SOF:
		event_str = "CMDQ_EVENT_DISP_RDMA1_SOF";
		break;
	case CMDQ_EVENT_DISP_RDMA2_SOF:
		event_str = "CMDQ_EVENT_DISP_RDMA2_SOF";
		break;
	case CMDQ_EVENT_DISP_WDMA0_SOF:
		event_str = "CMDQ_EVENT_DISP_WDMA0_SOF";
		break;
	case CMDQ_EVENT_DISP_WDMA1_SOF:
		event_str = "CMDQ_EVENT_DISP_WDMA1_SOF";
		break;
	case CMDQ_EVENT_DISP_OVL0_EOF:
		event_str = "CMDQ_EVENT_DISP_OVL0_EOF";
		break;
	case CMDQ_EVENT_DISP_OVL1_EOF:
		event_str = "CMDQ_EVENT_DISP_OVL1_EOF";
		break;
	case CMDQ_EVENT_DISP_RDMA0_EOF:
		event_str = "CMDQ_EVENT_DISP_RDMA0_EOF";
		break;
	case CMDQ_EVENT_DISP_RDMA1_EOF:
		event_str = "CMDQ_EVENT_DISP_RDMA1_EOF";
		break;
	case CMDQ_EVENT_DISP_RDMA2_EOF:
		event_str = "CMDQ_EVENT_DISP_RDMA2_EOF";
		break;
	case CMDQ_EVENT_DISP_WDMA0_EOF:
		event_str = "CMDQ_EVENT_DISP_WDMA0_EOF";
		break;
	case CMDQ_EVENT_DISP_WDMA1_EOF:
		event_str = "CMDQ_EVENT_DISP_WDMA1_EOF";
		break;
	case CMDQ_EVENT_MUTEX0_STREAM_EOF:
		event_str = "CMDQ_EVENT_MUTEX0_STREAM_EOF";
		break;
	case CMDQ_EVENT_MUTEX1_STREAM_EOF:
		event_str = "CMDQ_EVENT_MUTEX1_STREAM_EOF";
		break;
	case CMDQ_EVENT_MUTEX2_STREAM_EOF:
		event_str = "CMDQ_EVENT_MUTEX2_STREAM_EOF";
		break;
	case CMDQ_EVENT_MUTEX3_STREAM_EOF:
		event_str = "CMDQ_EVENT_MUTEX3_STREAM_EOF";
		break;
	case CMDQ_EVENT_MUTEX4_STREAM_EOF:
		event_str = "CMDQ_EVENT_MUTEX4_STREAM_EOF";
		break;
	case CMDQ_EVENT_DISP_RDMA0_UNDERRUN:
		event_str = "CMDQ_EVENT_DISP_RDMA0_UNDERRUN";
		break;
	case CMDQ_EVENT_DISP_RDMA1_UNDERRUN:
		event_str = "CMDQ_EVENT_DISP_RDMA1_UNDERRUN";
		break;
	case CMDQ_EVENT_DISP_RDMA2_UNDERRUN:
		event_str = "CMDQ_EVENT_DISP_RDMA2_UNDERRUN";
		break;
#elif CONFIG_MTK_CMDQ_DEBUG_SOC == 8183
	case CMDQ_EVENT_DISP_RDMA0_SOF:
		event_str = "CMDQ_EVENT_DISP_RDMA0_SOF";
		break;
	case CMDQ_EVENT_DISP_RDMA1_SOF:
		event_str = "CMDQ_EVENT_DISP_RDMA1_SOF";
		break;
	case CMDQ_EVENT_MDP_RDMA0_SOF:
		event_str = "CMDQ_EVENT_MDP_RDMA0_SOF";
		break;
	case CMDQ_EVENT_MDP_RSZ0_SOF:
		event_str = "CMDQ_EVENT_MDP_RSZ0_SOF";
		break;
	case CMDQ_EVENT_MDP_RSZ1_SOF:
		event_str = "CMDQ_EVENT_MDP_RSZ1_SOF";
		break;
	case CMDQ_EVENT_MDP_TDSHP_SOF:
		event_str = "CMDQ_EVENT_MDP_TDSHP_SOF";
		break;
	case CMDQ_EVENT_MDP_WROT0_SOF:
		event_str = "CMDQ_EVENT_MDP_WROT0_SOF";
		break;
	case CMDQ_EVENT_MDP_WDMA0_SOF:
		event_str = "CMDQ_EVENT_MDP_WDMA0_SOF";
		break;
	case CMDQ_EVENT_DISP_OVL0_SOF:
		event_str = "CMDQ_EVENT_DISP_OVL0_SOF";
		break;
	case CMDQ_EVENT_DISP_OVL0_2L_SOF:
		event_str = "CMDQ_EVENT_DISP_OVL0_2L_SOF";
		break;
	case CMDQ_EVENT_DISP_OVL1_2L_SOF:
		event_str = "CMDQ_EVENT_DISP_OVL1_2L_SOF";
		break;
	case CMDQ_EVENT_DISP_WDMA0_SOF:
		event_str = "CMDQ_EVENT_DISP_WDMA0_SOF";
		break;
	case CMDQ_EVENT_DISP_COLOR0_SOF:
		event_str = "CMDQ_EVENT_DISP_COLOR0_SOF";
		break;
	case CMDQ_EVENT_DISP_CCORR0_SOF:
		event_str = "CMDQ_EVENT_DISP_CCORR0_SOF";
		break;
	case CMDQ_EVENT_DISP_AAL0_SOF:
		event_str = "CMDQ_EVENT_DISP_AAL0_SOF";
		break;
	case CMDQ_EVENT_DISP_GAMMA0_SOF:
		event_str = "CMDQ_EVENT_DISP_GAMMA0_SOF";
		break;
	case CMDQ_EVENT_DISP_DITHER0_SOF:
		event_str = "CMDQ_EVENT_DISP_DITHER0_SOF";
		break;
	case CMDQ_EVENT_DISP_PWM0_SOF:
		event_str = "CMDQ_EVENT_DISP_PWM0_SOF";
		break;
	case CMDQ_EVENT_DISP_DSI0_SOF:
		event_str = "CMDQ_EVENT_DISP_DSI0_SOF";
		break;
	case CMDQ_EVENT_DISP_DPI0_SOF:
		event_str = "CMDQ_EVENT_DISP_DPI0_SOF";
		break;
	case CMDQ_EVENT_DISP_RSZ_SOF:
		event_str = "CMDQ_EVENT_DISP_RSZ_SOF";
		break;
	case CMDQ_EVENT_MDP_AAL_SOF:
		event_str = "CMDQ_EVENT_MDP_AAL_SOF";
		break;
	case CMDQ_EVENT_MDP_CCORR_SOF:
		event_str = "CMDQ_EVENT_MDP_CCORR_SOF";
		break;
	case CMDQ_EVENT_DISP_DBI_SOF:
		event_str = "CMDQ_EVENT_DISP_DBI_SOF";
		break;
	case CMDQ_EVENT_DISP_RDMA0_EOF:
		event_str = "CMDQ_EVENT_DISP_RDMA0_EOF";
		break;
	case CMDQ_EVENT_DISP_RDMA1_EOF:
		event_str = "CMDQ_EVENT_DISP_RDMA1_EOF";
		break;
	case CMDQ_EVENT_MDP_RDMA0_EOF:
		event_str = "CMDQ_EVENT_MDP_RDMA0_EOF";
		break;
	case CMDQ_EVENT_MDP_RSZ0_EOF:
		event_str = "CMDQ_EVENT_MDP_RSZ0_EOF";
		break;
	case CMDQ_EVENT_MDP_RSZ1_EOF:
		event_str = "CMDQ_EVENT_MDP_RSZ1_EOF";
		break;
	case CMDQ_EVENT_MDP_TDSHP_EOF:
		event_str = "CMDQ_EVENT_MDP_TDSHP_EOF";
		break;
	case CMDQ_EVENT_MDP_WROT0_EOF:
		event_str = "CMDQ_EVENT_MDP_WROT0_EOF";
		break;
	case CMDQ_EVENT_MDP_WDMA0_EOF:
		event_str = "CMDQ_EVENT_MDP_WDMA0_EOF";
		break;
	case CMDQ_EVENT_DISP_OVL0_EOF:
		event_str = "CMDQ_EVENT_DISP_OVL0_EOF";
		break;
	case CMDQ_EVENT_DISP_OVL0_2L_EOF:
		event_str = "CMDQ_EVENT_DISP_OVL0_2L_EOF";
		break;
	case CMDQ_EVENT_DISP_OVL1_2L_EOF:
		event_str = "CMDQ_EVENT_DISP_OVL1_2L_EOF";
		break;
	case CMDQ_EVENT_DISP_WDMA0_EOF:
		event_str = "CMDQ_EVENT_DISP_WDMA0_EOF";
		break;
	case CMDQ_EVENT_DISP_COLOR0_EOF:
		event_str = "CMDQ_EVENT_DISP_COLOR0_EOF";
		break;
	case CMDQ_EVENT_DISP_CCORR0_EOF:
		event_str = "CMDQ_EVENT_DISP_CCORR0_EOF";
		break;
	case CMDQ_EVENT_DISP_AAL0_EOF:
		event_str = "CMDQ_EVENT_DISP_AAL0_EOF";
		break;
	case CMDQ_EVENT_DISP_GAMMA0_EOF:
		event_str = "CMDQ_EVENT_DISP_GAMMA0_EOF";
		break;
	case CMDQ_EVENT_DISP_DITHER0_EOF:
		event_str = "CMDQ_EVENT_DISP_DITHER0_EOF";
		break;
	case CMDQ_EVENT_DSI0_EOF:
		event_str = "CMDQ_EVENT_DSI0_EOF";
		break;
	case CMDQ_EVENT_DPI0_EOF:
		event_str = "CMDQ_EVENT_DPI0_EOF";
		break;
	case CMDQ_EVENT_DISP_RSZ_EOF:
		event_str = "CMDQ_EVENT_DISP_RSZ_EOF";
		break;
	case CMDQ_EVENT_MDP_AAL_EOF:
		event_str = "CMDQ_EVENT_MDP_AAL_EOF";
		break;
	case CMDQ_EVENT_MDP_CCORR_EOF:
		event_str = "CMDQ_EVENT_MDP_CCORR_EOF";
		break;
	case CMDQ_EVENT_DBI_EOF:
		event_str = "CMDQ_EVENT_DBI_EOF";
		break;
	case CMDQ_EVENT_MUTEX_STREAM_DONE0:
		event_str = "CMDQ_EVENT_MUTEX_STREAM_DONE0";
		break;
	case CMDQ_EVENT_MUTEX_STREAM_DONE1:
		event_str = "CMDQ_EVENT_MUTEX_STREAM_DONE1";
		break;
	case CMDQ_EVENT_MUTEX_STREAM_DONE2:
		event_str = "CMDQ_EVENT_MUTEX_STREAM_DONE2";
		break;
	case CMDQ_EVENT_MUTEX_STREAM_DONE3:
		event_str = "CMDQ_EVENT_MUTEX_STREAM_DONE3";
		break;
	case CMDQ_EVENT_MUTEX_STREAM_DONE4:
		event_str = "CMDQ_EVENT_MUTEX_STREAM_DONE4";
		break;
	case CMDQ_EVENT_MUTEX_STREAM_DONE5:
		event_str = "CMDQ_EVENT_MUTEX_STREAM_DONE5";
		break;
	case CMDQ_EVENT_MUTEX_STREAM_DONE6:
		event_str = "CMDQ_EVENT_MUTEX_STREAM_DONE6";
		break;
	case CMDQ_EVENT_MUTEX_STREAM_DONE7:
		event_str = "CMDQ_EVENT_MUTEX_STREAM_DONE7";
		break;
	case CMDQ_EVENT_MUTEX_STREAM_DONE8:
		event_str = "CMDQ_EVENT_MUTEX_STREAM_DONE8";
		break;
	case CMDQ_EVENT_MUTEX_STREAM_DONE9:
		event_str = "CMDQ_EVENT_MUTEX_STREAM_DONE9";
		break;
	case CMDQ_EVENT_MUTEX_STREAM_DONE10:
		event_str = "CMDQ_EVENT_MUTEX_STREAM_DONE10";
		break;
	case CMDQ_EVENT_MUTEX_STREAM_DONE11:
		event_str = "CMDQ_EVENT_MUTEX_STREAM_DONE11";
		break;
	case CMDQ_EVENT_DISP_RDMA0_BUF_UNDERRUN_EVEN:
		event_str = "CMDQ_EVENT_DISP_RDMA0_BUF_UNDERRUN_EVEN";
		break;
	case CMDQ_EVENT_DISP_RDMA1_BUF_UNDERRUN_EVEN:
		event_str = "CMDQ_EVENT_DISP_RDMA1_BUF_UNDERRUN_EVEN";
		break;
	case CMDQ_EVENT_DSI0_TE_EVENT:
		event_str = "CMDQ_EVENT_DSI0_TE_EVENT";
		break;
	case CMDQ_EVENT_DSI0_IRQ_EVENT:
		event_str = "CMDQ_EVENT_DSI0_IRQ_EVENT";
		break;
	case CMDQ_EVENT_DSI0_DONE_EVENT:
		event_str = "CMDQ_EVENT_DSI0_DONE_EVENT";
		break;
	case CMDQ_EVENT_DISP_WDMA0_SW_RST_DONE:
		event_str = "CMDQ_EVENT_DISP_WDMA0_SW_RST_DONE";
		break;
	case CMDQ_EVENT_MDP_WDMA_SW_RST_DONE:
		event_str = "CMDQ_EVENT_MDP_WDMA_SW_RST_DONE";
		break;
	case CMDQ_EVENT_MDP_WROT0_SW_RST_DONE:
		event_str = "CMDQ_EVENT_MDP_WROT0_SW_RST_DONE";
		break;
	case CMDQ_EVENT_MDP_RDMA0_SW_RST_DONE:
		event_str = "CMDQ_EVENT_MDP_RDMA0_SW_RST_DONE";
		break;
	case CMDQ_EVENT_DISP_OVL0_FRAME_RST_DONE_PULE:
		event_str = "CMDQ_EVENT_DISP_OVL0_FRAME_RST_DONE_PULE";
		break;
	case CMDQ_EVENT_DISP_OVL0_2L_FRAME_RST_DONE_ULSE:
		event_str = "CMDQ_EVENT_DISP_OVL0_2L_FRAME_RST_DONE_ULSE";
		break;
	case CMDQ_EVENT_DISP_OVL1_2L_FRAME_RST_DONE_ULSE:
		event_str = "CMDQ_EVENT_DISP_OVL1_2L_FRAME_RST_DONE_ULSE";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_0:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_0";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_1:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_1";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_2:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_2";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_3:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_3";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_4:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_4";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_5:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_5";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_6:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_6";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_7:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_7";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_8:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_8";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_9:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_9";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_10:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_10";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_11:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_11";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_12:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_12";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_13:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_13";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_14:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_14";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_15:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_15";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_16:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_16";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_17:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_17";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_P2_18:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_P2_18";
		break;
	case CMDQ_EVENT_AMD_FRAME_DONE:
		event_str = "CMDQ_EVENT_AMD_FRAME_DONE";
		break;
	case CMDQ_EVENT_DVE_DONE:
		event_str = "CMDQ_EVENT_DVE_DONE";
		break;
	case CMDQ_EVENT_WMFE_DONE:
		event_str = "CMDQ_EVENT_WMFE_DONE";
		break;
	case CMDQ_EVENT_RSC_DONE:
		event_str = "CMDQ_EVENT_RSC_DONE";
		break;
	case CMDQ_EVENT_MFB_DONE:
		event_str = "CMDQ_EVENT_MFB_DONE";
		break;
	case CMDQ_EVENT_WPE_A_DONE:
		event_str = "CMDQ_EVENT_WPE_A_DONE";
		break;
	case CMDQ_EVENT_SPE_B_DONE:
		event_str = "CMDQ_EVENT_SPE_B_DONE";
		break;
	case CMDQ_EVENT_OCC_DONE:
		event_str = "CMDQ_EVENT_OCC_DONE";
		break;
	case CMDQ_EVENT_VENC_CMDQ_FRAME_DONE:
		event_str = "CMDQ_EVENT_VENC_CMDQ_FRAME_DONE";
		break;
	case CMDQ_EVENT_JPG_ENC_CMDQ_DONE:
		event_str = "CMDQ_EVENT_JPG_ENC_CMDQ_DONE";
		break;
	case CMDQ_EVENT_JPG_DEC_CMDQ_DONE:
		event_str = "CMDQ_EVENT_JPG_DEC_CMDQ_DONE";
		break;
	case CMDQ_EVENT_VENC_CMDQ_MB_DONE:
		event_str = "CMDQ_EVENT_VENC_CMDQ_MB_DONE";
		break;
	case CMDQ_EVENT_VENC_CMDQ_128BYTE_DONE:
		event_str = "CMDQ_EVENT_VENC_CMDQ_128BYTE_DONE";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_A:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_A";
		break;
	case CMDQ_EVENT_ISP_FRAME_DONE_B:
		event_str = "CMDQ_EVENT_ISP_FRAME_DONE_B";
		break;
	case CMDQ_EVENT_CAMSV0_PASS1_DONE:
		event_str = "CMDQ_EVENT_CAMSV0_PASS1_DONE";
		break;
	case CMDQ_EVENT_CAMSV1_PASS1_DONE:
		event_str = "CMDQ_EVENT_CAMSV1_PASS1_DONE";
		break;
	case CMDQ_EVENT_CAMSV2_PASS1_DONE:
		event_str = "CMDQ_EVENT_CAMSV2_PASS1_DONE";
		break;
	case CMDQ_EVENT_TSF_DONE:
		event_str = "CMDQ_EVENT_TSF_DONE";
		break;
	case CMDQ_EVENT_SENINF_CAM0_FIFO_FULL:
		event_str = "CMDQ_EVENT_SENINF_CAM0_FIFO_FULL";
		break;
	case CMDQ_EVENT_SENINF_CAM1_FIFO_FULL:
		event_str = "CMDQ_EVENT_SENINF_CAM1_FIFO_FULL";
		break;
	case CMDQ_EVENT_SENINF_CAM2_FIFO_FULL:
		event_str = "CMDQ_EVENT_SENINF_CAM2_FIFO_FULL";
		break;
	case CMDQ_EVENT_SENINF_CAM3_FIFO_FULL:
		event_str = "CMDQ_EVENT_SENINF_CAM3_FIFO_FULL";
		break;
	case CMDQ_EVENT_SENINF_CAM4_FIFO_FULL:
		event_str = "CMDQ_EVENT_SENINF_CAM4_FIFO_FULL";
		break;
	case CMDQ_EVENT_SENINF_CAM5_FIFO_FULL:
		event_str = "CMDQ_EVENT_SENINF_CAM5_FIFO_FULL";
		break;
	case CMDQ_EVENT_SENINF_CAM6_FIFO_FULL:
		event_str = "CMDQ_EVENT_SENINF_CAM6_FIFO_FULL";
		break;
	case CMDQ_EVENT_SENINF_CAM7_FIFO_FULL:
		event_str = "CMDQ_EVENT_SENINF_CAM7_FIFO_FULL";
		break;
	case CMDQ_EVENT_IPU_CORE0_DONE0:
		event_str = "CMDQ_EVENT_IPU_CORE0_DONE0";
		break;
	case CMDQ_EVENT_IPU_CORE0_DONE1:
		event_str = "CMDQ_EVENT_IPU_CORE0_DONE1";
		break;
	case CMDQ_EVENT_IPU_CORE0_DONE2:
		event_str = "CMDQ_EVENT_IPU_CORE0_DONE2";
		break;
	case CMDQ_EVENT_IPU_CORE0_DONE3:
		event_str = "CMDQ_EVENT_IPU_CORE0_DONE3";
		break;
	case CMDQ_EVENT_IPU_CORE1_DONE0:
		event_str = "CMDQ_EVENT_IPU_CORE1_DONE0";
		break;
	case CMDQ_EVENT_IPU_CORE1_DONE1:
		event_str = "CMDQ_EVENT_IPU_CORE1_DONE1";
		break;
	case CMDQ_EVENT_IPU_CORE1_DONE2:
		event_str = "CMDQ_EVENT_IPU_CORE1_DONE2";
		break;
	case CMDQ_EVENT_IPU_CORE1_DONE3:
		event_str = "CMDQ_EVENT_IPU_CORE1_DONE3";
		break;
#endif

	default:
		event_str = "UNKNOWN";
		break;
	}

	dev_err(dev, "0x%08x %s event %s\n", offset,
		(cmdq_inst->value & CMDQ_WFE_WAIT) ? "wait for" : "clear",
		event_str);
}

void cmdq_buf_print_mask(struct device *dev, u32 offset,
			 struct cmdq_instruction *cmdq_inst)
{
	dev_err(dev, "0x%08x mask 0x%08x\n", offset, ~(cmdq_inst->value));
}

void cmdq_buf_print_misc(struct device *dev, u32 offset,
			 struct cmdq_instruction *cmdq_inst)
{
	char *cmd_str;

	switch (cmdq_inst->op) {
	case CMDQ_CODE_JUMP:
		cmd_str = "jump";
		break;
	case CMDQ_CODE_EOC:
		cmd_str = "eoc";
		break;
	case CMDQ_CODE_POLL:
		cmd_str = "polling";
		break;
	default:
		cmd_str = "unknown";
		break;
	}

	dev_err(dev, "0x%08x %s\n", offset, cmd_str);
}

void cmdq_debug_buf_dump_work(struct work_struct *work_item)
{
	struct cmdq_buf_dump *buf_dump = container_of(work_item,
			struct cmdq_buf_dump, dump_work);
	struct device *dev = buf_dump->dev;
	struct cmdq_instruction *cmdq_inst =
		(struct cmdq_instruction *)buf_dump->cmd_buf;
	u32 i, offset = 0;

	dev_err(dev, "dump %s task start ----------\n",
		buf_dump->timeout ? "timeout" : "error");
	for (i = 0; i < CMDQ_NUM_CMD(buf_dump); i++) {
		if (offset == buf_dump->pa_offset)
			dev_err(dev,
				"\e[1;31;40m==========ERROR==========\e[0m\n");
		switch (cmdq_inst[i].op) {
		case CMDQ_CODE_WRITE:
			cmdq_buf_print_write(dev, offset, &cmdq_inst[i]);
			break;
		case CMDQ_CODE_WFE:
			cmdq_buf_print_wfe(dev, offset, &cmdq_inst[i]);
			break;
		case CMDQ_CODE_MASK:
			cmdq_buf_print_mask(dev, offset, &cmdq_inst[i]);
			break;
		default:
			cmdq_buf_print_misc(dev, offset, &cmdq_inst[i]);
			break;
		}
		if (offset == buf_dump->pa_offset)
			dev_err(dev,
				"\e[1;31;40m==========ERROR==========\e[0m\n");
		offset += CMDQ_INST_SIZE;
	}
	dev_err(dev, "dump %s task end   ----------\n",
		buf_dump->timeout ? "timeout" : "error");

	kfree(buf_dump->cmd_buf);
	kfree(buf_dump);
}
EXPORT_SYMBOL(cmdq_debug_buf_dump_work);

void cmdq_buf_cmd_parse(struct cmdq_buf_dump *buf_dump)
{
        struct device *dev = buf_dump->dev;
        struct cmdq_instruction *cmdq_inst =
                (struct cmdq_instruction *)buf_dump->cmd_buf;
        u32 i, offset = 0;

        dev_err(dev, "dump %s task start ----------\n",
                buf_dump->timeout ? "timeout" : "error");
        for (i = 0; i < CMDQ_NUM_CMD(buf_dump); i++) {
                if (offset == buf_dump->pa_offset)
                        dev_err(dev,
                                "\e[1;31;40m==========ERROR==========\e[0m\n");
		dev_err(dev, "cmd = 0x%016lx\n", cmdq_inst[i]);
                switch (cmdq_inst[i].op) {
                case CMDQ_CODE_WRITE:
                        cmdq_buf_print_write(dev, offset, &cmdq_inst[i]);
                        break;
                case CMDQ_CODE_WFE:
                        cmdq_buf_print_wfe(dev, offset, &cmdq_inst[i]);
                        break;
                case CMDQ_CODE_MASK:
                        cmdq_buf_print_mask(dev, offset, &cmdq_inst[i]);
                        break;
                default:
                        cmdq_buf_print_misc(dev, offset, &cmdq_inst[i]);
                        break;
                }
                if (offset == buf_dump->pa_offset)
                        dev_err(dev,
                                "\e[1;31;40m==========ERROR==========\e[0m\n");
                offset += CMDQ_INST_SIZE;
        }
        dev_err(dev, "dump %s task end   ----------\n",
                buf_dump->timeout ? "timeout" : "error");

        kfree(buf_dump->cmd_buf);
        kfree(buf_dump);
}
EXPORT_SYMBOL(cmdq_buf_cmd_parse);

MODULE_LICENSE("GPL v2");
