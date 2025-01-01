/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#ifndef __MTK_VCP_REG_H
#define __MTK_VCP_REG_H

#define VCP_R_CORE0_SW_RSTN_SET			(vcpcfg.cfg_core + 0x0004)
#define VCP_R_CORE1_SW_RSTN_SET			(vcpcfg.cfg_core + 0x000C)
#define R_GIPC_IN_SET                   (vcpcfg.cfg_core + 0x0028)
#define R_GIPC_IN_CLR                   (vcpcfg.cfg_core + 0x002C)
	#define B_GIPC2_SETCLR_2            (1 << 10)
	#define GIPC_MMUP_SHUT              B_GIPC2_SETCLR_2
	#define B_GIPC3_SETCLR_2            (1 << 14)
	#define GIPC_VCP_HART0_SHUT         B_GIPC3_SETCLR_2
	#define B_GIPC4_SETCLR_3            (1 << 19)
#define R_CORE0_WDT_IRQ                 (vcpcfg.cfg_core + 0x0050)
#define R_CORE1_WDT_IRQ                 (vcpcfg.cfg_core + 0x0054)
	#define B_WDT_IRQ                   (1 << 0)
#define AP_R_GPR2                       (vcpcfg.cfg_core + 0x0068)
	#define B_CORE0_SUSPEND             (1 << 0)
	#define B_CORE0_RESUME              (1 << 1)
#define AP_R_GPR3                       (vcpcfg.cfg_core + 0x006C)
	#define B_CORE1_SUSPEND             (1 << 0)
	#define B_CORE1_RESUME              (1 << 1)

#define VCP_GPR_DEBUG_HINT              (vcpcfg.cfg + 0x6140)
	#define B_SERR                      (1 << 0)

#define R_CORE0_STATUS                  (vcpcfg.cfg + 0x6070)
	#define B_CORE_GATED                (1 << 0)
	#define B_HART0_HALT                (1 << 1)
	#define B_HART1_HALT                (1 << 2)
	#define B_CORE_AXIS_BUSY            (1 << 4)
#define R_CORE1_STATUS                  (vcpcfg.cfg + 0x9070)
#define R_CORE0_GENERAL_REG0            (vcpcfg.cfg + 0x6040)
#define R_CORE0_GENERAL_REG1            (vcpcfg.cfg + 0x6044)
	#define DRAM_RESV_ADDR_REG_VCP        R_CORE0_GENERAL_REG1
#define R_CORE0_GENERAL_REG2            (vcpcfg.cfg + 0x6048)
	#define DRAM_RESV_SIZE_REG_VCP        R_CORE0_GENERAL_REG2
#define R_CORE0_GENERAL_REG3            (vcpcfg.cfg + 0x604C)
	#define DRAM_RESV_LOGGER_REG_VCP    R_CORE0_GENERAL_REG3
#define R_CORE0_GENERAL_REG5            (vcpcfg.cfg + 0x6054)
	#define VCP_GPR_C0_H0_REBOOT        R_CORE0_GENERAL_REG5
	#define CORE_RDY_TO_REBOOT          0x34
#define R_CORE0_GENERAL_REG6            (vcpcfg.cfg + 0x6058)
	#define VCP_GPR_C0_H1_REBOOT        R_CORE0_GENERAL_REG6
#define R_CORE1_GENERAL_REG0            (vcpcfg.cfg + 0x9040)
#define R_CORE1_GENERAL_REG1            (vcpcfg.cfg + 0x9044)
	#define DRAM_RESV_ADDR_REG_MMUP        R_CORE1_GENERAL_REG1
#define R_CORE1_GENERAL_REG2            (vcpcfg.cfg + 0x9048)
	#define DRAM_RESV_SIZE_REG_MMUP        R_CORE1_GENERAL_REG2
#define R_CORE1_GENERAL_REG3            (vcpcfg.cfg + 0x904C)
	#define DRAM_RESV_LOGGER_REG_MMUP   R_CORE1_GENERAL_REG3
#define R_CORE1_GENERAL_REG5            (vcpcfg.cfg + 0x9054)
	#define VCP_GPR_C1_H0_REBOOT        R_CORE1_GENERAL_REG5
#define R_CORE1_GENERAL_REG6            (vcpcfg.cfg + 0x9058)
	#define VCP_GPR_C1_H1_REBOOT        R_CORE1_GENERAL_REG6

/* sec GPR */
#define R_GPR2_CFGREG_SEC               (vcpcfg.mbox_init + 0x0028)
	#define MMUP_AP_SUSPEND             (1U << 0)
#define R_GPR3_CFGREG_SEC               (vcpcfg.mbox_init + 0x002C)
	#define VCP_AP_SUSPEND              (1U << 0)

/* vcp rdy */
#define VLP_AO_RSVD7                    (vcpcfg.vcp_vlp_ao_rsvd7)
	#define READY_BIT                   (1U << 1)

#endif

