/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 */

#ifndef _CAM_REGS_H
#define _CAM_REGS_H

/* TG Bit Mask */
#define VFDATA_EN_BIT	BIT(0)
#define CMOS_EN_BIT	BIT(0)

/* normal signal bit */
#define VS_INT_ST	BIT(0)
#define HW_PASS1_DON_ST	BIT(11)
#define SOF_INT_ST	BIT(12)
#define SW_PASS1_DON_ST	BIT(30)

/* err status bit */
#define TG_ERR_ST	BIT(4)
#define TG_GBERR_ST	BIT(5)
#define CQ_CODE_ERR_ST	BIT(6)
#define CQ_APB_ERR_ST	BIT(7)
#define CQ_VS_ERR_ST	BIT(8)
#define AMX_ERR_ST	BIT(15)
#define RMX_ERR_ST	BIT(16)
#define BMX_ERR_ST	BIT(17)
#define RRZO_ERR_ST	BIT(18)
#define AFO_ERR_ST	BIT(19)
#define IMGO_ERR_ST	BIT(20)
#define AAO_ERR_ST	BIT(21)
#define PSO_ERR_ST	BIT(22)
#define LCSO_ERR_ST	BIT(23)
#define BNR_ERR_ST	BIT(24)
#define LSCI_ERR_ST	BIT(25)
#define DMA_ERR_ST	BIT(29)

/* CAM DMA done status */
#define FLKO_DONE_ST	BIT(4)
#define AFO_DONE_ST	BIT(5)
#define AAO_DONE_ST	BIT(7)
#define PSO_DONE_ST	BIT(14)

/* IRQ signal mask */
#define INT_ST_MASK_CAM	( \
			VS_INT_ST |\
			SOF_INT_ST |\
			HW_PASS1_DON_ST |\
			SW_PASS1_DON_ST)

/* IRQ Warning Mask */
#define INT_ST_MASK_CAM_WARN	(\
				RRZO_ERR_ST |\
				AFO_ERR_ST |\
				IMGO_ERR_ST |\
				AAO_ERR_ST |\
				PSO_ERR_ST | \
				LCSO_ERR_ST |\
				BNR_ERR_ST |\
				LSCI_ERR_ST)

/* IRQ Error Mask */
#define INT_ST_MASK_CAM_ERR	(\
				TG_ERR_ST |\
				TG_GBERR_ST |\
				CQ_CODE_ERR_ST |\
				CQ_APB_ERR_ST |\
				CQ_VS_ERR_ST |\
				BNR_ERR_ST |\
				RMX_ERR_ST |\
				BMX_ERR_ST |\
				BNR_ERR_ST |\
				LSCI_ERR_ST |\
				DMA_ERR_ST)

/* IRQ Signal Log Mask */
#define INT_ST_LOG_MASK_CAM	(\
				SOF_INT_ST |\
				SW_PASS1_DON_ST |\
				VS_INT_ST |\
				TG_ERR_ST |\
				TG_GBERR_ST |\
				RRZO_ERR_ST |\
				AFO_ERR_ST |\
				IMGO_ERR_ST |\
				AAO_ERR_ST |\
				DMA_ERR_ST)

/* DMA Event Notification Mask */
#define DMA_ST_MASK_CAM	(\
			AFO_DONE_ST |\
			AAO_DONE_ST |\
			PSO_DONE_ST |\
			FLKO_DONE_ST)

/* Status check */
#define REG_CTL_EN		0x0004
#define REG_CTL_DMA_EN		0x0008
#define REG_CTL_FMT_SEL		0x0010
#define REG_CTL_EN2		0x0018
#define REG_CTL_RAW_INT_EN	0x0020
#define REG_CTL_RAW_INT_STAT	0x0024
#define REG_CTL_RAW_INT2_STAT	0x0034
#define REG_CTL_RAW_INT3_STAT	0x00c4
#define REG_CTL_TWIN_STAT	0x0050

#define REG_TG_SEN_MODE		0x0230
#define REG_TG_SEN_GRAB_PIX	0x0238
#define REG_TG_SEN_GRAB_LIN	0x023c
#define REG_TG_VF_CON		0x0234
#define REG_TG_SUB_PERIOD	0x02a4

#define REG_IMGO_BASE_ADDR	0x1020
#define REG_RRZO_BASE_ADDR	0x1050

/* Error status log */
#define REG_IMGO_ERR_STAT	0x1360
#define REG_RRZO_ERR_STAT	0x1364
#define REG_AAO_ERR_STAT	0x1368
#define REG_AFO_ERR_STAT	0x136c
#define REG_LCSO_ERR_STAT	0x1370
#define REG_UFEO_ERR_STAT	0x1374
#define REG_PDO_ERR_STAT	0x1378
#define REG_BPCI_ERR_STAT	0x137c
#define REG_LSCI_ERR_STAT	0x1384
#define REG_PDI_ERR_STAT	0x138c
#define REG_LMVO_ERR_STAT	0x1390
#define REG_FLKO_ERR_STAT	0x1394
#define REG_PSO_ERR_STAT	0x13a0

/* ISP command */
#define REG_CQ_THR0_BASEADDR	0x0198
#define REG_HW_FRAME_NUM	0x13b8

/* META */
#define REG_META0_VB2_INDEX	0x14dc
#define REG_META1_VB2_INDEX	0x151c

#endif	/* _CAM_REGS_H */
