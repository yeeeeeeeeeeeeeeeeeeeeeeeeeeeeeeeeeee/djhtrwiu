/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __MDP_RDMA_REGS_H__
#define __MDP_RDMA_REGS_H__

#define REG_FLD(width, shift) \
	((unsigned int)((((width) & 0xff) << 16) | ((shift) & 0xff)))

#define REG_FLD_WIDTH(field) ((unsigned int)(((field) >> 16) & 0xff))

#define REG_FLD_SHIFT(field) ((unsigned int)((field) & 0xff))

#define REG_FLD_MASK(field) \
	((unsigned int)((1ULL << REG_FLD_WIDTH(field)) - 1) \
	 << REG_FLD_SHIFT(field))

#define REG_FLD_VAL(field, val) \
	(((val) << REG_FLD_SHIFT(field)) & REG_FLD_MASK(field))

#define MDP_RDMA_EN                                            0x000
#define FLD_ROT_ENABLE                            REG_FLD(1, 0)

#define MDP_RDMA_RESET                                         0x008

#define MDP_RDMA_INTERRUPT_ENABLE                              0x010
#define FLD_UNDERRUN_INT_EN                       REG_FLD(1, 2)
#define FLD_REG_UPDATE_INT_EN                     REG_FLD(1, 1)
#define FLD_FRAME_COMPLETE_INT_EN                 REG_FLD(1, 0)

#define MDP_RDMA_INTERRUPT_STATUS                              0x018

#define MDP_RDMA_CON                                           0x020
#define FLD_OUTPUT_10B                            REG_FLD(1, 5)
#define FLD_SIMPLE_MODE                           REG_FLD(1, 4)

#define MDP_RDMA_GMCIF_CON                                     0x028
#define FLD_EXT_ULTRA_EN                          REG_FLD(1, 18)
#define PRE_ULTRA_EN                              REG_FLD(2, 16)
#define FLD_ULTRA_EN                              REG_FLD(2, 12)
#define FLD_RD_REQ_TYPE                           REG_FLD(4, 4)
#define FLD_EXT_PREULTRA_EN                       REG_FLD(1, 3)
#define FLD_COMMAND_DIV                           REG_FLD(1, 0)

#define MDP_RDMA_SRC_CON                                       0x030
#define FLD_OUTPUT_ARGB                           REG_FLD(1, 25)
#define FLD_BIT_NUMBER                            REG_FLD(2, 18)
#define FLD_UNIFORM_CONFIG                        REG_FLD(1, 17)
#define FLD_SWAP                                  REG_FLD(1, 14)
#define FLD_SRC_FORMAT                            REG_FLD(4, 0)

#define MDP_RDMA_COMP_CON                                      0x038
#define FLD_AFBC_EN                               REG_FLD(1, 22)
#define FLD_AFBC_YUV_TRANSFORM                    REG_FLD(1, 21)
#define FLD_UFBDC_EN                              REG_FLD(1, 12)

#define MDP_RDMA_MF_BKGD_SIZE_IN_BYTE                          0x060
#define FLD_MF_BKGD_WB                            REG_FLD(23, 0)

#define MDP_RDMA_MF_BKGD_SIZE_IN_PIXEL                         0x068
#define FLD_MF_BKGD_WP                            REG_FLD(23, 0)

#define MDP_RDMA_MF_SRC_SIZE                                   0x070
#define FLD_MF_SRC_H                              REG_FLD(15, 16)
#define FLD_MF_SRC_W                              REG_FLD(15, 0)

#define MDP_RDMA_MF_CLIP_SIZE                                  0x078
#define FLD_MF_CLIP_H                             REG_FLD(15, 16)
#define FLD_MF_CLIP_W                             REG_FLD(15, 0)

#define MDP_RDMA_MF_OFFSET_1                                   0x080
#define FLD_MF_OFFSET_H_1                         REG_FLD(6, 16)
#define FLD_MF_OFFSET_W_1                         REG_FLD(5, 0)

#define MDP_RDMA_SF_BKGD_SIZE_IN_BYTE                          0x090
#define FLD_SF_BKGD_WB                            REG_FLD(23, 0)

#define MDP_RDMA_MF_BKGD_H_SIZE_IN_PIXEL                       0x098
#define FLD_BKGD_HP                               REG_FLD(23, 0)

#define MDP_RDMA_TARGET_LINE                                   0x0a0
#define FLD_LINE_THRESHOLD                        REG_FLD(15, 17)
#define FLD_TARGET_LINE_EN                        REG_FLD(1, 16)

#define MDP_RDMA_SRC_OFFSET_0                                  0x118
#define FLD_SRC_OFFSET_0                          REG_FLD(32, 0)

#define MDP_RDMA_SRC_OFFSET_1                                  0x120
#define FLD_SRC_OFFSET_1                          REG_FLD(32, 0)

#define MDP_RDMA_SRC_OFFSET_2                                  0x128
#define FLD_SRC_OFFSET_2                          REG_FLD(32, 0)

#define MDP_RDMA_SRC_OFFSET_WP                                 0x148
#define FLD_SRC_OFFSET_WP                         REG_FLD(32, 0)

#define MDP_RDMA_SRC_OFFSET_HP                                 0x150
#define FLD_SRC_OFFSET_HP                         REG_FLD(32, 0)

#define MDP_RDMA_TRANSFORM_0                                   0x200
#define FLD_INT_MATRIX_SEL                        REG_FLD(5, 23)
#define FLD_TRANS_EN                              REG_FLD(1, 16)

#define MDP_RDMA_DMA_CON_0                                     0x240
#define FLD_EXTRD_ARB_MAX                         REG_FLD(4, 24)
#define FLD_BUF_RESV_SIZE                         REG_FLD(8, 16)
#define FLD_ISSUE_REQ_TH                          REG_FLD(8, 0)

#define MDP_RDMA_UTRA_H_CON_0                                  0x248
#define FLD_PREUTRA_H_OFS_0                       REG_FLD(10, 10)

#define MDP_RDMA_UTRA_L_CON_0                                  0x250
#define FLD_PREUTRA_L_OFS_0                       REG_FLD(10, 10)

#define MDP_RDMA_DMABUF_CON_1                                  0x258
#define FLD_EXTRD_ARB_MAX_1                       REG_FLD(4, 24)
#define FLD_BUF_RESV_SIZE_1                       REG_FLD(7, 16)
#define FLD_ISSUE_REQ_TH_1                        REG_FLD(7, 0)

#define MDP_RDMA_ULTRA_TH_HIGH_CON_1                           0x260
#define FLD_PRE_ULTRA_TH_HIGH_OFS_1               REG_FLD(10, 10)

#define MDP_RDMA_ULTRA_TH_LOW_CON_1                            0x268
#define FLD_PRE_ULTRA_TH_LOW_OFS_1                REG_FLD(10, 10)

#define MDP_RDMA_DMABUF_CON_2                                  0x270
#define FLD_EXTRD_ARB_MAX_2                       REG_FLD(4, 24)
#define FLD_BUF_RESV_SIZE_2                       REG_FLD(6, 16)
#define FLD_ISSUE_REQ_TH_2                        REG_FLD(6, 0)

#define MDP_RDMA_UTRA_H_CON_2                                  0x278
#define FLD_PRE_ULTRA_TH_HIGH_OFS_2               REG_FLD(10, 10)

#define MDP_RDMA_ULTRA_TH_LOW_CON_2                            0x280
#define FLD_PRE_ULTRA_TH_LOW_OFS_2                REG_FLD(10, 10)

#define MDP_RDMA_DMABUF_CON_3                                  0x288
#define FLD_EXTRD_ARB_MAX_3                       REG_FLD(4, 24)
#define FLD_BUF_RESV_SIZE_3                       REG_FLD(6, 16)
#define FLD_ISSUE_REQ_TH_3                        REG_FLD(6, 0)

#define MDP_RDMA_UTRA_H_CON_3                                  0x290
#define FLD_PRE_ULTRA_TH_HIGH_OFS_3               REG_FLD(10, 10)

#define MDP_RDMA_ULTRA_TH_LOW_CON_3                            0x298
#define FLD_PRE_ULTRA_TH_LOW_OFS_3                REG_FLD(10, 10)

#define MDP_RDMA_SRC_BASE_0                                    0xf00
#define FLD_SRC_BASE_0                            REG_FLD(32, 0)

#define MDP_RDMA_SRC_BASE_1                                    0xf08
#define FLD_SRC_BASE_1                            REG_FLD(32, 0)

#define MDP_RDMA_SRC_BASE_2                                    0xf10
#define FLD_SRC_BASE_2                            REG_FLD(32, 0)

#endif /* __MDP_RDMA_REGS_H__ */

