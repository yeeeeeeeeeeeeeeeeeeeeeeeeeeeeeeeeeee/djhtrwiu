/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Ping-Hsun Wu <ping-hsun.wu@mediatek.com>
 */

#ifndef __MDP_PLATFORM_H__
#define __MDP_PLATFORM_H__

#include "mtk-mdp3-comp.h"

/* CAM */
#define MDP_WPEI           MDP_COMP_WPEI
#define MDP_WPEO           MDP_COMP_WPEO
#define MDP_WPEI2          MDP_COMP_WPEI2
#define MDP_WPEO2          MDP_COMP_WPEO2
#define MDP_IMGI           MDP_COMP_NONE
#define MDP_IMG2O          MDP_COMP_NONE

/* IPU */
#define MDP_IPUI           MDP_COMP_NONE
#define MDP_IPUO           MDP_COMP_NONE

/* MDP */
#define MDP_CAMIN          MDP_COMP_CAMIN
#define MDP_CAMIN2         MDP_COMP_CAMIN2
#define MDP_SPLIT          MDP_COMP_SPLIT
#define MDP_SPLIT2         MDP_COMP_SPLIT2
#define MDP_RDMA0          MDP_COMP_RDMA0
#define MDP_RDMA1          MDP_COMP_RDMA1
#define MDP_RDMA2          MDP_COMP_RDMA2
#define MDP_RDMA3          MDP_COMP_RDMA3
#define MDP_STITCH         MDP_COMP_STITCH
#define MDP_FG0            MDP_COMP_FG0
#define MDP_FG1            MDP_COMP_FG1
#define MDP_FG2            MDP_COMP_FG2
#define MDP_FG3            MDP_COMP_FG3
#define MDP_HDR0           MDP_COMP_HDR0
#define MDP_HDR1           MDP_COMP_HDR1
#define MDP_HDR2           MDP_COMP_HDR2
#define MDP_HDR3           MDP_COMP_HDR3
#define MDP_AAL0           MDP_COMP_AAL0
#define MDP_AAL1           MDP_COMP_AAL1
#define MDP_AAL2           MDP_COMP_AAL2
#define MDP_AAL3           MDP_COMP_AAL3
#define MDP_SCL0           MDP_COMP_RSZ0
#define MDP_SCL1           MDP_COMP_RSZ1
#define MDP_SCL2           MDP_COMP_RSZ2
#define MDP_SCL3           MDP_COMP_RSZ3
#define MDP_TDSHP0         MDP_COMP_TDSHP0
#define MDP_TDSHP1         MDP_COMP_TDSHP1
#define MDP_TDSHP2         MDP_COMP_TDSHP2
#define MDP_TDSHP3         MDP_COMP_TDSHP3
#define MDP_COLOR0         MDP_COMP_COLOR0
#define MDP_COLOR1         MDP_COMP_COLOR1
#define MDP_COLOR2         MDP_COMP_COLOR2
#define MDP_COLOR3         MDP_COMP_COLOR3
#define MDP_OVL0           MDP_COMP_OVL0
#define MDP_OVL1           MDP_COMP_OVL1
#define MDP_PAD0           MDP_COMP_PAD0
#define MDP_PAD1           MDP_COMP_PAD1
#define MDP_PAD2           MDP_COMP_PAD2
#define MDP_PAD3           MDP_COMP_PAD3
#define MDP_TCC0           MDP_COMP_TCC0
#define MDP_TCC1           MDP_COMP_TCC1
#define MDP_WROT0          MDP_COMP_WROT0
#define MDP_WROT1          MDP_COMP_WROT1
#define MDP_WROT2          MDP_COMP_WROT2
#define MDP_WROT3          MDP_COMP_WROT3

/* Dummy Engines */
#define MDP_CCORR0         MDP_COMP_NONE
#define MDP_PATH0_SOUT     MDP_COMP_NONE
#define MDP_PATH1_SOUT     MDP_COMP_NONE
#define MDP_WDMA           MDP_COMP_WDMA

/* Cross sys directlink engines */
#define MDP_VPP0_SOUT      MDP_COMP_VPP0_SOUT
#define MDP_VPP1_SOUT      MDP_COMP_VPP1_SOUT
#define MDP_VDO0DL0        MDP_COMP_VDO0DL0
#define MDP_VDO1DL0        MDP_COMP_VDO1DL0
#define MDP_VDO0DL1        MDP_COMP_VDO0DL1
#define MDP_VDO1DL1        MDP_COMP_VDO1DL1

#define MDP_TOTAL          (MDP_VDO1DL1 + 1)

/* Platform options */
#define ESL_SETTING			            1
#define RDMA_SUPPORT_10BIT		        1
#define RDMA0_RSZ1_SRAM_SHARING		    0
#define RDMA_UPSAMPLE_REPEAT_ONLY	    0
#define HW_SUPPORT_EXTEND_UFO_FORMAT    1
#define HW_SUPPORT_10BIT_PATH           1
#define DMA_SUPPORT_AFBC                1
#define DMA_SUPPORT_HYFBC               1
#define RSZ_DISABLE_DCM_SMALL_TILE	    1
#define WROT_FILTER_CONSTRAINT		    0
#define WROT0_DISP_SRAM_SHARING		    0

#define MM_MUTEX_MOD_OFFSET	0x30
#define MM_MUTEX_SOF_OFFSET	0x2c

#endif  /* __MDP_PLATFORM_H__ */

