/*
* Copyright (C) Fuzhou Rockchip Electronics Co.Ltd
*
* This program is free software; you can redistribute it and/or modify it
* under the terms of the GNU General Public License as published by the
* Free Software Foundation; either version 2 of the License, or (at your
* option) any later version.
*/

#include <linux/err.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/ratelimit.h>
#include <linux/platform_device.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/mfd/syscon.h>

#include <asm/cacheflush.h>
#include <asm/tlbflush.h>
#include <linux/cpu.h>

#include <linux/delay.h>
#include <linux/err.h>

#include <linux/clk-provider.h>
#include <linux/clk.h>
#include <linux/of_address.h>
#include <linux/string.h>
#include <linux/debugfs.h>
#include <linux/clkdev.h>

#include <drm/drm_notifier.h>
#include "rk3288-dmc-sram.h"

#define dmc_io_and(and_data, addr)	\
	__raw_writel(__raw_readl(addr) & (and_data), addr)

#define dmc_io_or(or_data, addr)	\
	__raw_writel(__raw_readl(addr) | (or_data), addr)

#define CH_MAX	(2)

/*PMU Registers Define*/
#define PMU_WAKEUP_CFG0	0x0000
#define PMU_IDLE_ST	0x0014
#define PMU_PWRDN_ST 0x000c
#define PMU_IDLE_REQ	0x0010

/*PMU_PWRDN_ST*/
#define PD_HEVC_PWR_ST		(1<<10)
#define PD_GPU_PWR_ST		(1<<9)
#define PD_VIDEO_PWR_ST		(1<<8)
#define PD_VIO_PWR_ST		(1<<7)
#define PD_PERI_PWR_ST		(1<<6)

/*PMU_IDLE_REQ*/
#define IDLE_REQ_HEVC_CFG	(1<<9)
#define IDLE_REQ_DMA_CFG	(1<<7)
#define IDLE_REQ_CORE_CFG	(1<<5)
#define IDLE_REQ_VIO_CFG	(1<<4)
#define IDLE_REQ_VIDEO_CFG	(1<<3)
#define IDLE_REQ_GPU_CFG	(1<<2)
#define IDLE_REQ_PERI_CFG	(1<<1)

/*PMU_IDLE_ST*/
#define IDLE_CORE		(1<<5)

/*CRU Registers Define*/
#define CRU_PLL_CON(x, y)		(x * 0x10 + y * 0x4)
#define CRU_MODE_CON	0x0040
#define CRU_CLKSEL_CON(x)	(x * 0x4 + 0x60)
#define CRU_CLKGATE_CON(x)	(x * 0x4 + 0x160)

/*CRU_PLL_CON*/
#define PLL_RESET	(((0x1<<5)<<16) | (0x1<<5))
#define PLL_DE_RESET	(((0x1<<5)<<16) | (0x0<<5))
#define NR(n)	((0x3F<<(8+16)) | (((n)-1)<<8))
#define NO(n)	((0xF<<16) | ((n)-1))
#define NF(n)	((0x1FFF<<16) | ((n)-1))
#define NB(n)	((0xFFF<<16) | ((n)-1))

/*REG FILE Registers Define*/
 #define GRF_SOC_CON0	0x0244
 #define GRF_SOC_STATUS1	0x0284

/*GRF_SOC_CON0*/
#define UPCTL_C_ACTIVE_IN(en, ch)	\
	((1 << (16 + 5 + ch)) | (en << (5 + ch)))

/*DDR Controller Registers Define*/
#define DDR_PCTL_SCFG	0x0000
#define DDR_PCTL_SCTL	0x0004
#define DDR_PCTL_STAT	0x0008
#define DDR_PCTL_INTRSTA	0x000C

#define DDR_PCTL_MCMD	0x0040
#define DDR_PCTL_POWCTL	0x0044
#define DDR_PCTL_POWSTAT	0x0048
#define DDR_PCTL_CMDTSTAT	0x004c
#define DDR_PCTL_CMDTSTATEN	0x0050

#define DDR_PCTL_MRRCFG0	0x0060
#define DDR_PCTL_MRRSTAT0	0x0064
#define DDR_PCTL_MRRSTAT1	0x0068
#define DDR_PCTL_MCFG1	0x007c
#define DDR_PCTL_MCFG	0x0080
#define DDR_PCTL_PPCFG	0x0084
#define DDR_PCTL_MSTAT	0x0088
#define DDR_PCTL_LPDDR2ZQCFG	0x008c
#define DDR_PCTL_DTUPDES	0x0094
#define DDR_PCTL_DTUNA	0x0098
#define DDR_PCTL_DTUNE	0x009c
#define DDR_PCTL_DTUPRD0	0x00a0
#define DDR_PCTL_DTUPRD1	0x00a4
#define DDR_PCTL_DTUPRD2	0x00a8
#define DDR_PCTL_DTUPRD3	0x00ac
#define DDR_PCTL_DTUAWDT	0x00b0
#define DDR_PCTL_TOGCNT1U	0x00c0
#define DDR_PCTL_TINIT	0x00c4
#define DDR_PCTL_TRSTH	0x00c8
#define DDR_PCTL_TOGCNT100N	0x00cc
#define DDR_PCTL_TREFI	0x00d0
#define DDR_PCTL_TMRD	0x00d4
#define DDR_PCTL_TRFC	0x00d8
#define DDR_PCTL_TRP	0x00dc
#define DDR_PCTL_TRTW	0x00e0
#define DDR_PCTL_TAL	0x00e4
#define DDR_PCTL_TCL	0x00e8
#define DDR_PCTL_TCWL	0x00ec
#define DDR_PCTL_TRAS	0x00f0
#define DDR_PCTL_TRC	0x00f4
#define DDR_PCTL_TRCD	0x00f8
#define DDR_PCTL_TRRD	0x00fc
#define DDR_PCTL_TRTP	0x0100
#define DDR_PCTL_TWR	0x0104
#define DDR_PCTL_TWTR	0x0108
#define DDR_PCTL_TEXSR	0x010c
#define DDR_PCTL_TXP	0x0110
#define DDR_PCTL_TXPDLL	0x0114
#define DDR_PCTL_TZQCS	0x0118
#define DDR_PCTL_TZQCSI	0x011c
#define DDR_PCTL_TDQS	0x0120
#define DDR_PCTL_TCKSRE	0x0124
#define DDR_PCTL_TCKSRX	0x0128
#define DDR_PCTL_TCKE	0x012c
#define DDR_PCTL_TMOD	0x0130
#define DDR_PCTL_TRSTL	0x0134
#define DDR_PCTL_TZQCL	0x0138
#define DDR_PCTL_TMRR	0x013c
#define DDR_PCTL_TCKESR	0x0140
#define DDR_PCTL_TDPD	0x0144

#define DDR_PCTL_ECCCFG	0x0180
#define DDR_PCTL_ECCTST	0x0184
#define DDR_PCTL_ECCCLR	0x0188
#define DDR_PCTL_ECCLOG	0x018c
#define DDR_PCTL_DTUWACTL	0x0200
#define DDR_PCTL_DTURACTL	0x0204
#define DDR_PCTL_DTUCFG	0x0208
#define DDR_PCTL_DTUECTL	0x020c
#define DDR_PCTL_DTUWD0	0x0210
#define DDR_PCTL_DTUWD1	0x0214
#define DDR_PCTL_DTUWD2	0x0218
#define DDR_PCTL_DTUWD3	0x021c
#define DDR_PCTL_DTUWDM	0x0220
#define DDR_PCTL_DTURD0	0x0224
#define DDR_PCTL_DTURD1	0x0228
#define DDR_PCTL_DTURD2	0x022c
#define DDR_PCTL_DTURD3	0x0230
#define DDR_PCTL_DTULFSRWD	0x0234
#define DDR_PCTL_DTULFSRRD	0x0238
#define DDR_PCTL_DTUEAF	0x023c
/*DFI Control Registers*/
#define DDR_PCTL_DFITCTRLDELAY	0x0240
#define DDR_PCTL_DFIODTCFG	0x0244
#define DDR_PCTL_DFIODTCFG1	0x0248
#define DDR_PCTL_DFIODTRANKMAP	0x024c
#define DDR_PCTL_DFITPHYWRDATA	0x0250
#define DDR_PCTL_DFITPHYWRLAT	0x0254

#define DDR_PCTL_DFITRDDATAEN	0x0260
#define DDR_PCTL_DFITPHYRDLAT	0x0264
#define DDR_PCTL_DFITPHYUPDTYPE0	0x0270
#define DDR_PCTL_DFITPHYUPDTYPE1	0x0274
#define DDR_PCTL_DFITPHYUPDTYPE2	0x0278
#define DDR_PCTL_DFITPHYUPDTYPE3	0x027c
#define DDR_PCTL_DFITCTRLUPDMIN	0x0280
#define DDR_PCTL_DFITCTRLUPDMAX	0x0284
#define DDR_PCTL_DFITCTRLUPDDLY	0x0288
#define DDR_PCTL_DFIUPDCFG	0x0290
#define DDR_PCTL_DFITREFMSKI	0x0294
#define DDR_PCTL_DFITCTRLUPDI	0x0298
#define DDR_PCTL_DFITRCFG0	0x02ac
#define DDR_PCTL_DFITRSTAT0	0x02b0
#define DDR_PCTL_DFITRWRLVLEN	0x02b4
#define DDR_PCTL_DFITRRDLVLEN	0x02b8
#define DDR_PCTL_DFITRRDLVLGATEEN	0x02bc
/*DFI Status Registers*/
#define DDR_PCTL_DFISTSTAT0	0x02c0
#define DDR_PCTL_DFISTCFG0	0x02c4
#define DDR_PCTL_DFISTCFG1	0x02c8

#define DDR_PCTL_DFITDRAMCLKEN	0x02d0
#define DDR_PCTL_DFITDRAMCLKDIS	0x02d4
#define DDR_PCTL_DFISTCFG2	0x02d8
#define DDR_PCTL_DFISTPARCLR	0x02dc
#define DDR_PCTL_DFISTPARLOG	0x02e0
/*DFI Low Power Registers*/
#define DDR_PCTL_DFILPCFG0	0x02f0
/*DFI Training 2 Registers*/
#define DDR_PCTL_DFITRWRLVLRESP0	0x0300
#define DDR_PCTL_DFITRWRLVLRESP1	0x0304
#define DDR_PCTL_DFITRWRLVLRESP2	0x0308
#define DDR_PCTL_DFITRRDLVLRESP0	0x030c
#define DDR_PCTL_DFITRRDLVLRESP1	0x0310
#define DDR_PCTL_DFITRRDLVLRESP2	0x0314
#define DDR_PCTL_DFITRWRLVLDELAY0	0x0318
#define DDR_PCTL_DFITRWRLVLDELAY1	0x031c
#define DDR_PCTL_DFITRWRLVLDELAY2	0x0320
#define DDR_PCTL_DFITRRDLVLDELAY0	0x0324
#define DDR_PCTL_DFITRRDLVLDELAY1	0x0328
#define DDR_PCTL_DFITRRDLVLDELAY2	0x032c
#define DDR_PCTL_DFITRRDLVLGATEDELAY0	0x0330
#define DDR_PCTL_DFITRRDLVLGATEDELAY1	0x0334
#define DDR_PCTL_DFITRRDLVLGATEDELAY2	0x0338
#define DDR_PCTL_DFITRCMD	0x033c
/*IP Status Registers*/
#define DDR_PCTL_IPVR	0x03f8
#define DDR_PCTL_IPTR	0x03fc

/*DDR_PCTL_SCTL*/
#define SCTL_INIT_STATE	(0)
#define SCTL_CFG_STATE	(1)
#define SCTL_GO_STATE	(2)
#define SCTL_SLEEP_STATE (3)
#define SCTL_WAKEUP_STATE	(4)

/*DDR_PCTL_STAT*/
#define STAT_INIT_MEN	(0)
#define STAT_CONFIG	(1)
#define STAT_ACCESS	(3)
#define STAT_LOW_POWER	(5)

#define GET_CTL_STAT(x) (((x) >> 0) & 0x7)
#define GET_LP_TRIG(x) (((x) >> 4) & 0x7)

/*DDR_PCTL_MCFG*/
#define MDDR_LPDDR2_BL_4	(1<<20)
#define MDDR_LPDDR2_BL_8	(2<<20)
#define MDDR_LPDDR2_BL_16	(3<<20)
#define DDR2_DDR3_BL_4	(0)
#define DDR2_DDR3_BL_8	(1)

#define tfaw_cfg(n) (((n)-4)<<18)
#define PD_EXIT_SLOW	(0<<17)
#define PD_EXIT_FAST	(1<<17)
#define pd_type(n)	((n)<<16)

/*MCMD*/
#define DESELECT_CMD	(0)
#define PREA_CMD	(1)
#define REF_CMD (2)
#define MRS_CMD (3)
#define ZQCS_CMD	(4)
#define ZQCL_CMD	(5)
#define RSTL_CMD	(6)
#define MRR_CMD (8)
#define DPDE_CMD	(9)

#define lpddr2_op(n)	((n)<<12)
#define lpddr2_ma(n)	((n)<<4)
#define bank_addr(n)	((n)<<17)
#define cmd_addr(n) ((n)<<4)

#define START_CMD	(1u<<31)

/*DDR_PCTL_SCFG*/
#define HW_LOW_POWER_EN(x)	(((x) & 0x1) << 0)

#define DDR_PUBL_RIDR	0x0000
#define DDR_PUBL_PIR	0x0004
#define DDR_PUBL_PGCR	0x0008
#define DDR_PUBL_PGSR	0x000c
#define DDR_PUBL_DLLGCR	0x0010
#define DDR_PUBL_ACDLLCR	0x0014
#define DDR_PUBL_PTR0	0x0018
#define DDR_PUBL_PTR1	0x001c
#define DDR_PUBL_PTR2	0x0020
#define DDR_PUBL_ACIOCR	0x0024
#define DDR_PUBL_DXCCR	0x0028
#define DDR_PUBL_DSGCR	0x002c
#define DDR_PUBL_DCR	0x0030
#define DDR_PUBL_DTPR0	0x0034
#define DDR_PUBL_DTPR1	0x0038
#define DDR_PUBL_DTPR2	0x003c
#define DDR_PUBL_MR0	0x0040
#define DDR_PUBL_MR1	0x0044
#define DDR_PUBL_MR2	0x0048
#define DDR_PUBL_MR3	0x004c
#define DDR_PUBL_ODTCR	0x0050
#define DDR_PUBL_DTAR	0x0054
#define DDR_PUBL_DTDR0	0x0058
#define DDR_PUBL_DTDR1	0x005c
#define DDR_PUBL_DCUAR	0x00c0
#define DDR_PUBL_DCUDR	0x00c4
#define DDR_PUBL_DCURR	0x00c8
#define DDR_PUBL_DCULR	0x00cc
#define DDR_PUBL_DCUGCR	0x00d0
#define DDR_PUBL_DCUTPR	0x00d4
#define DDR_PUBL_DCUSR0	0x00d8
#define DDR_PUBL_DCUSR1	0x00dc
#define DDR_PUBL_BISTRR	0x0100
#define DDR_PUBL_BISTMSKR0	0x0104
#define DDR_PUBL_BISTMSKR1	0x0108
#define DDR_PUBL_BISTWCR	0x010c
#define DDR_PUBL_BISTLSR	0x0110
#define DDR_PUBL_BISTAR0	0x0114
#define DDR_PUBL_BISTAR1	0x0118
#define DDR_PUBL_BISTAR2	0x011c
#define DDR_PUBL_BISTUDPR	0x0120
#define DDR_PUBL_BISTGSR	0x0124
#define DDR_PUBL_BISTWER	0x0128
#define DDR_PUBL_BISTBER0	0x012c
#define DDR_PUBL_BISTBER1	0x0130
#define DDR_PUBL_BISTBER2	0x0134
#define DDR_PUBL_BISTWCSR	0x0138
#define DDR_PUBL_BISTFWR0	0x013c
#define DDR_PUBL_BISTFWR1	0x0140
#define DDR_PUBL_ZQ0CR0	0x0180
#define DDR_PUBL_ZQ0CR1	0x0184
#define DDR_PUBL_ZQ0SR0	0x0188
#define DDR_PUBL_ZQ0SR1	0x018c
#define DDR_PUBL_ZQ1CR0	0x0190
#define DDR_PUBL_ZQ1CR1	0x0194
#define DDR_PUBL_ZQ1SR0	0x0198
#define DDR_PUBL_ZQ1SR1	0x019c
#define DDR_PUBL_ZQ2CR0	0x01a0
#define DDR_PUBL_ZQ2CR1	0x01a4
#define DDR_PUBL_ZQ2SR0	0x01a8
#define DDR_PUBL_ZQ2SR1	0x01ac
#define DDR_PUBL_ZQ3CR0	0x01b0
#define DDR_PUBL_ZQ3CR1	0x01b4
#define DDR_PUBL_ZQ3SR0	0x01b8
#define DDR_PUBL_ZQ3SR1	0x01bc
#define DDR_PUBL_DX0GCR	0x01c0
#define DDR_PUBL_DX0GSR0	0x01c4
#define DDR_PUBL_DX0GSR1	0x01c8
#define DDR_PUBL_DX0DLLCR	0x01cc
#define DDR_PUBL_DX0DQTR	0x01d0
#define DDR_PUBL_DX0DQSTR	0x01d4
#define DDR_PUBL_DX1GCR	0x0200
#define DDR_PUBL_DX1GSR0	0x0204
#define DDR_PUBL_DX1GSR1	0x0208
#define DDR_PUBL_DX1DLLCR	0x020c
#define DDR_PUBL_DX1DQTR	0x0210
#define DDR_PUBL_DX1DQSTR	0x0214
#define DDR_PUBL_DX2GCR	0x0240
#define DDR_PUBL_DX2GSR0	0x0244
#define DDR_PUBL_DX2GSR1	0x0248
#define DDR_PUBL_DX2DLLCR	0x024c
#define DDR_PUBL_DX2DQTR	0x0250
#define DDR_PUBL_DX2DQSTR	0x0254
#define DDR_PUBL_DX3GCR	0x0280
#define DDR_PUBL_DX3GSR0	0x0284
#define DDR_PUBL_DX3GSR1	0x0288
#define DDR_PUBL_DX3DLLCR	0x028c
#define DDR_PUBL_DX3DQTR	0x0290
#define DDR_PUBL_DX3DQSTR	0x0294

/*DDR_PUBL_PIR*/
#define INIT	(1<<0)
#define QSTRN	(1<<7)
#define ICPC	(1<<16)
#define DLLBYP	(1<<17)
#define CLRSR	(1<<28)
#define LOCKBYP (1<<29)
#define ZCALBYP (1<<30)

/*DDR_PUBL_PGSR*/
#define DLDONE	(1<<1)
#define DTERR	(1<<5)

/*DDR_PUBL_MR0*/
#define DDR3_DLL_RESET		(1<<8)
#define DDR3_BL8		(0)

/*DDR_PUBL_MR1*/
#define DDR3_DLL_DISABLE	(0x1)
#define LPDDR2_BL4		(0x2)
#define LPDDR2_BL8		(0x3)

/*MSCH Register Define*/
#define MSCH_DDRCONFIG	0x0008
#define MSCH_DDRTIMING 0x000c
#define MSCH_ACTIVATE 0x0038

/*MSCH_DDRTIMING*/
#define GET_MSCH_BWRATION(x)	((x) & (0x1 << 31))

#define GET_DDR3_DS_ODT()	((0x1<<28) | (0x2<<15) | (0x2<<10) | \
		(0x19<<5) | 0x19)
#define GET_LPDDR2_DS_ODT()	((0x1<<28) | (0x2<<15) | (0x2<<10) | \
		(0x19<<5) | 0x19)
#define GET_LPDDR3_DS_ODT()	((0x1<<28) | (0x2<<15) | (0x2<<10) | \
		(0x19<<5) | 0x19)
#define READ_GRF_REG()	__raw_readl(p_grf_reg + GRF_SOC_CON0)
#define GET_DPLL_LOCK_STATUS()	__raw_readl(p_grf_reg + GRF_SOC_STATUS1)

__sramdata struct dmc_regtiming g_ddr_timing;

struct channel_info_tag {
	void __iomem *p_ddr_reg;
	void __iomem *p_phy_reg;
	void __iomem *p_msch_reg;
	enum dram_type_tag mem_type;
};

struct dmc_sram {
	u32 cur_freq;
	u32 target_freq;
	u32 freq_slew;
	u32 dqstr_value;
	u32 arm_freq;

	u32 channel_num;
	u32 dtar[NUM_MC_CHANNEL_MAX];

	void __iomem *sram;

	u32 ddr_type;
	u32 odt_disable_freq;
	u32 dll_disable_freq;
	u32 sr_enable_freq;
	u32 pd_enable_freq;
	u32 sr_cnt;
	u32 pd_cnt;

	struct dmc_regtiming *regtiming;
};

__sramdata void __iomem *p_cru_reg;
__sramdata void __iomem *p_grf_reg;
__sramdata void __iomem *p_pmu_reg;
__sramdata struct channel_info_tag ddr_ch[2];

__sramdata struct dmc_sram g_dmc_sram;
static __sramdata u32 clkr;
static __sramdata u32 clkf;
static __sramdata u32 clkod;

__sramdata volatile u32 loops_per_us;

#define LPJ_100MHZ  999456UL

void __sramfunc ddr_delayus(u32 us)
{
	do {
		volatile unsigned int i = (loops_per_us * us);
		if (i < 7)
			i = 7;
		barrier();
		asm volatile (".align 4; 1: subs %0, %0, #1; bne 1b;" :
			"+r" (i));
	} while (0);
}

void __sramfunc ddr_copy(uint64_t *p_dest, uint64_t *p_src, u32 w_word)
{
	u32 i;

	for (i = 0; i < w_word; i++)
		p_dest[i] = p_src[i];
}

u32 __sramfunc rk3288_dmc_get_pll_freq(u32 pll_id)
{
	uint32_t con0, con1, ret = 0;

	/* when DPLL Normal mode: freq = (Fin/NR)*NF/OD
	 * NF = 2*(CLKF+1)  NR = CLKR+1  OD = 2^CLKOD
	 */
	con0 = __raw_readl(p_cru_reg + CRU_PLL_CON(0, 0));
	con1 = __raw_readl(p_cru_reg + CRU_PLL_CON(0, 1));
	if (((__raw_readl(p_cru_reg + CRU_MODE_CON) >> (0 * 4)) & 3) == 1)
		ret = 24 * ((con1 & 0xffff) + 1) /
		      ((((con0 >> 8) & 0x3f) + 1) * ((con0 & 0x3F) + 1));
	else
		ret = 24;

	return ret;
}

u32 __sramfunc rk3288_dmc_set_dpll(u32 nmhz, u32 set)
{
	u32 val, ret = 0;
	int delay;

	if (nmhz == 24) {
		ret = 24;
		goto out;
	}

	if (set == 0) {
		if (nmhz <= 150)
			clkod = 8;
		else if (nmhz <= 200)
			clkod = 6;
		else if (nmhz <= 300)
			clkod = 4;
		else if (nmhz <= 600)
			clkod = 2;
		else
			clkod = 1;

		clkr = 1;
		clkf = (nmhz * clkr * clkod) / 24;
		ret = (24 * clkf) / (clkr * clkod);
	} else {
		/*PLL slow-mode*/
		val = (0 << ((1) * 4)) | (0x3 << (16 + (1) * 4));
		__raw_writel(val, p_cru_reg + CRU_MODE_CON);
		dsb();

		__raw_writel(PLL_RESET, p_cru_reg + CRU_PLL_CON(1, 3));
		ddr_delayus(1);
		__raw_writel(NR(clkr) | NO(clkod),
			     p_cru_reg + CRU_PLL_CON(1, 0));
		__raw_writel(NF(clkf), p_cru_reg + CRU_PLL_CON(1, 1));
		__raw_writel(NB(clkf >> 1), p_cru_reg + CRU_PLL_CON(1, 2));
		ddr_delayus(1);
		__raw_writel(PLL_DE_RESET, p_cru_reg + CRU_PLL_CON(1, 3));
		dsb();

		delay = 1000;
		while (delay > 0) {
			if (GET_DPLL_LOCK_STATUS())
				break;
			ddr_delayus(1);
			delay--;
		}

		/*clk_ddr_src = DDR PLL,clk_ddr_src:clk_ddrphy = 1:1*/
		val = ((0x3 | (0x1 << 2)) << 16) | (0 << 2) | 0;
		__raw_writel(val, p_cru_reg + CRU_CLKSEL_CON(26));
		dsb();
		/*PLL normal*/
		val = (1 << ((1) * 4)) | (0x3 << (16 + (1) * 4));
		__raw_writel(val, p_cru_reg + CRU_MODE_CON);
		dsb();
	}

out:
	return ret;
}

static void __sramfunc idle_port(void)
{
	u32 i, pwrdn_st, idle_req, val, clk_gate[19];

	dmc_io_or(IDLE_REQ_CORE_CFG, p_pmu_reg + PMU_IDLE_REQ);
	dsb();
	while ((__raw_readl(p_pmu_reg + PMU_IDLE_ST) & IDLE_CORE) == 0)
		;

	/*save clock gate status and enable all clock gate for request idle*/
	for (i = 0; i < 19; i++) {
		clk_gate[i] = __raw_readl(p_cru_reg + CRU_CLKGATE_CON(i));
		__raw_writel(0xffff0000, p_cru_reg + CRU_CLKGATE_CON(i));
	}

	pwrdn_st = __raw_readl(p_pmu_reg + PMU_PWRDN_ST);
	idle_req = IDLE_REQ_DMA_CFG;

	if ((pwrdn_st & PD_PERI_PWR_ST) == 0)
		idle_req |= IDLE_REQ_PERI_CFG;

	if ((pwrdn_st & PD_VIDEO_PWR_ST) == 0)
		idle_req |= IDLE_REQ_VIDEO_CFG;

	if ((pwrdn_st & PD_GPU_PWR_ST) == 0)
		idle_req |= IDLE_REQ_GPU_CFG;

	if ((pwrdn_st & PD_HEVC_PWR_ST) == 0)
		idle_req |= IDLE_REQ_HEVC_CFG;

	if ((pwrdn_st & PD_VIO_PWR_ST) == 0)
		idle_req |= IDLE_REQ_VIO_CFG;

	dmc_io_or(idle_req, p_pmu_reg + PMU_IDLE_REQ);
	dsb();

	while ((__raw_readl(p_pmu_reg + PMU_IDLE_ST) & idle_req) != idle_req)
		;
	/*restore clock gate status*/
	for (i = 0; i < 19; i++) {
		val = clk_gate[i] | 0xffff0000;
		__raw_writel(val, p_cru_reg + CRU_CLKGATE_CON(i));
	}
}

static void __sramfunc deidle_port(void)
{
	u32 i, pwrdn_st, idle_req, val, clk_gate[19];

	/*save clock gate status and enable all clock gate for request idle*/
	for (i = 0; i < 19; i++) {
		clk_gate[i] = __raw_readl(p_cru_reg + CRU_CLKGATE_CON(i));
		__raw_writel(0xffff0000, p_cru_reg + CRU_CLKGATE_CON(i));
	}

	pwrdn_st = __raw_readl(p_pmu_reg + PMU_PWRDN_ST);
	idle_req = IDLE_REQ_DMA_CFG;

	if ((pwrdn_st & PD_PERI_PWR_ST) == 0)
		idle_req |= IDLE_REQ_PERI_CFG;

	if ((pwrdn_st & PD_VIDEO_PWR_ST) == 0)
		idle_req |= IDLE_REQ_VIDEO_CFG;

	if ((pwrdn_st & PD_GPU_PWR_ST) == 0)
		idle_req |= IDLE_REQ_GPU_CFG;

	if ((pwrdn_st & PD_HEVC_PWR_ST) == 0)
		idle_req |= IDLE_REQ_HEVC_CFG;

	if ((pwrdn_st & PD_VIO_PWR_ST) == 0)
		idle_req |= IDLE_REQ_VIO_CFG;

	dmc_io_and(~idle_req, p_pmu_reg + PMU_IDLE_REQ);
	dsb();
	while ((__raw_readl(p_pmu_reg + PMU_IDLE_ST) & idle_req) != 0)
		;

	dmc_io_and(~IDLE_REQ_CORE_CFG, p_pmu_reg + PMU_IDLE_REQ);
	dsb();
	while ((__raw_readl(p_pmu_reg + PMU_IDLE_ST) & IDLE_CORE) != 0)
		;

	/*restore clock gate status*/
	for (i = 0; i < 19; i++) {
		val = clk_gate[i] | 0xffff0000;
		__raw_writel(val, p_cru_reg + CRU_CLKGATE_CON(i));
	}
}

static void __sramfunc ddr_reset_dll(u32 ch)
{
	void __iomem *p_ddr_reg = ddr_ch[ch].p_ddr_reg;
	void __iomem *p_phy_reg = ddr_ch[ch].p_phy_reg;

	dmc_io_and(~0x40000000, p_phy_reg + DDR_PUBL_ACDLLCR);
	dmc_io_and(~0x40000000, p_phy_reg + DDR_PUBL_DX0DLLCR);
	dmc_io_and(~0x40000000, p_phy_reg + DDR_PUBL_DX1DLLCR);
	if (!(__raw_readl(p_ddr_reg + DDR_PCTL_PPCFG) & 1)) {
		dmc_io_and(~0x40000000, p_phy_reg + DDR_PUBL_DX2DLLCR);
		dmc_io_and(~0x40000000, p_phy_reg + DDR_PUBL_DX3DLLCR);
	}
	ddr_delayus(1);
	dmc_io_or(0x40000000, p_phy_reg + DDR_PUBL_ACDLLCR);
	dmc_io_or(0x40000000, p_phy_reg + DDR_PUBL_DX0DLLCR);
	dmc_io_or(0x40000000, p_phy_reg + DDR_PUBL_DX1DLLCR);
	if (!(__raw_readl(p_ddr_reg + DDR_PCTL_PPCFG) & 1)) {
		dmc_io_or(0x40000000, p_phy_reg + DDR_PUBL_DX2DLLCR);
		dmc_io_or(0x40000000, p_phy_reg + DDR_PUBL_DX3DLLCR);
	}
	ddr_delayus(1);
}

static __sramfunc void ddr_move_to_lowpower_state(u32 ch)
{
	register u32 value;
	void __iomem *p_ddr_reg = ddr_ch[ch].p_ddr_reg;

	while (1) {
		value = GET_CTL_STAT(__raw_readl(p_ddr_reg + DDR_PCTL_STAT));
		if (value == STAT_LOW_POWER)
			break;

		switch (value) {
		case STAT_INIT_MEN:
			/*INIT_MEN->Config->ACCESS->LOW_POWER*/
			__raw_writel(SCTL_CFG_STATE, p_ddr_reg + DDR_PCTL_SCTL);
			dsb();
			while (GET_CTL_STAT(__raw_readl(p_ddr_reg +
			       DDR_PCTL_STAT)) != STAT_CONFIG)
				;
			__raw_writel(SCTL_GO_STATE, p_ddr_reg + DDR_PCTL_SCTL);
			dsb();
			while (GET_CTL_STAT(__raw_readl(p_ddr_reg +
			       DDR_PCTL_STAT)) != STAT_ACCESS)
				;
			__raw_writel(SCTL_SLEEP_STATE,
				     p_ddr_reg + DDR_PCTL_SCTL);
			dsb();
			while (GET_CTL_STAT(__raw_readl(p_ddr_reg +
			       DDR_PCTL_STAT)) != STAT_LOW_POWER)
				;
			break;
		case STAT_CONFIG:
			/*CONFIG->ACCESS->LOW_POWER*/
			__raw_writel(SCTL_GO_STATE, p_ddr_reg + DDR_PCTL_SCTL);
			dsb();
			while (GET_CTL_STAT(__raw_readl(p_ddr_reg +
			       DDR_PCTL_STAT)) != STAT_ACCESS)
				;
			__raw_writel(SCTL_SLEEP_STATE,
				     p_ddr_reg + DDR_PCTL_SCTL);
			dsb();
			while (GET_CTL_STAT(__raw_readl(p_ddr_reg +
			       DDR_PCTL_STAT)) != STAT_LOW_POWER)
				;
			break;
		case STAT_ACCESS:
			__raw_writel(SCTL_SLEEP_STATE,
				     p_ddr_reg + DDR_PCTL_SCTL);
			dsb();
			while (GET_CTL_STAT(__raw_readl(p_ddr_reg +
			       DDR_PCTL_STAT)) != STAT_LOW_POWER)
				;
			break;
		default:
			break;
		}
	}
}

static __sramfunc void ddr_move_to_access_state(u32 ch)
{
	register u32 value;
	void __iomem *p_ddr_reg = ddr_ch[ch].p_ddr_reg;
	void __iomem *p_phy_reg = ddr_ch[ch].p_phy_reg;

	/*set auto self-refresh idle*/
	value = __raw_readl(p_ddr_reg + DDR_PCTL_MCFG1);
	value = (value & 0xffffff00) | g_dmc_sram.sr_cnt | (1 << 31);
	__raw_writel(value, p_ddr_reg + DDR_PCTL_MCFG1);
	dsb();

	while (1) {
		value = GET_CTL_STAT(__raw_readl(p_ddr_reg + DDR_PCTL_STAT));
		if ((value == STAT_ACCESS) ||
		    ((GET_LP_TRIG(__raw_readl(p_ddr_reg +
		      DDR_PCTL_STAT)) == 1) && (value == STAT_LOW_POWER))) {
			break;
		}
		switch (value) {
		case STAT_LOW_POWER:
			__raw_writel(SCTL_WAKEUP_STATE,
				     p_ddr_reg + DDR_PCTL_SCTL);
			dsb();
			while (GET_CTL_STAT(__raw_readl(p_ddr_reg +
			       DDR_PCTL_STAT)) != STAT_ACCESS)
				;
			while ((__raw_readl(p_phy_reg + DDR_PUBL_PGSR) &
				DLDONE) != DLDONE)
				;
			break;
		case STAT_INIT_MEN:
			/*INIT_MEN->CONFIG->ACCESS*/
			__raw_writel(SCTL_CFG_STATE, p_ddr_reg + DDR_PCTL_SCTL);
			dsb();
			while (GET_CTL_STAT(__raw_readl(p_ddr_reg +
			       DDR_PCTL_STAT)) != STAT_CONFIG)
				;
			__raw_writel(SCTL_GO_STATE, p_ddr_reg + DDR_PCTL_SCTL);
			dsb();
			while (!((GET_CTL_STAT(__raw_readl(p_ddr_reg +
				  DDR_PCTL_STAT)) == STAT_ACCESS) ||
				 ((GET_LP_TRIG(__raw_readl(p_ddr_reg +
				   DDR_PCTL_STAT)) == 1) &&
				  (GET_CTL_STAT(__raw_readl(p_ddr_reg +
				   DDR_PCTL_STAT)) == STAT_LOW_POWER))))
				;
			break;
		case STAT_CONFIG:
			__raw_writel(SCTL_GO_STATE, p_ddr_reg + DDR_PCTL_SCTL);
			dsb();
			while (!((GET_CTL_STAT(__raw_readl(p_ddr_reg +
				  DDR_PCTL_STAT)) == STAT_ACCESS) ||
				 ((GET_LP_TRIG(__raw_readl(p_ddr_reg +
				   DDR_PCTL_STAT)) == 1) &&
				  (GET_CTL_STAT(__raw_readl(p_ddr_reg +
				   DDR_PCTL_STAT)) == STAT_LOW_POWER))))
				;
			break;
		default:
			break;
		}
	}
	/* de_hw_wakeup :enable auto sr if sr_idle != 0 */
	__raw_writel(UPCTL_C_ACTIVE_IN(0, ch), p_grf_reg + GRF_SOC_CON0);
	dsb();
}

static __sramfunc void ddr_move_to_config_state(u32 ch)
{
	register u32 value;
	void __iomem *p_ddr_reg = ddr_ch[ch].p_ddr_reg;
	void __iomem *p_phy_reg = ddr_ch[ch].p_phy_reg;

	/* hw_wakeup :disable auto sr */
	__raw_writel(UPCTL_C_ACTIVE_IN(1, ch), p_grf_reg + GRF_SOC_CON0);
	dsb();

	while (1) {
		value = GET_CTL_STAT(__raw_readl(p_ddr_reg + DDR_PCTL_STAT));
		if (value == STAT_CONFIG)
			break;

		switch (value) {
		case STAT_LOW_POWER:
			/*LOW_POWER->ACCESS->CONFIG*/
			__raw_writel(SCTL_WAKEUP_STATE,
				     p_ddr_reg + DDR_PCTL_SCTL);
			dsb();
			while (GET_CTL_STAT(__raw_readl(p_ddr_reg +
			       DDR_PCTL_STAT)) != STAT_ACCESS)
				;
			while ((__raw_readl(p_phy_reg +
			       DDR_PUBL_PGSR) & DLDONE) != DLDONE)
				;
			__raw_writel(SCTL_CFG_STATE, p_ddr_reg + DDR_PCTL_SCTL);
			dsb();
			while (GET_CTL_STAT(__raw_readl(p_ddr_reg +
			       DDR_PCTL_STAT)) != STAT_CONFIG)
				;
			break;
		case STAT_ACCESS:
		case STAT_INIT_MEN:
			__raw_writel(SCTL_CFG_STATE, p_ddr_reg + DDR_PCTL_SCTL);
			dsb();
			while (GET_CTL_STAT(__raw_readl(p_ddr_reg +
			       DDR_PCTL_STAT)) != STAT_CONFIG)
				;
			break;
		default:
			break;
		}
	}
}

static void __sramfunc ddr_send_command(u32 ch, u32 rank, u32 cmd, u32 arg)
{
	void __iomem *p_ddr_reg = ddr_ch[ch].p_ddr_reg;
	u32 val;

	val = (START_CMD | (rank << 20) | arg | cmd);
	__raw_writel(val, p_ddr_reg + DDR_PCTL_MCMD);
	dsb();
	while (__raw_readl(p_ddr_reg + DDR_PCTL_MCMD) & START_CMD)
		;
}

/*ddr data training trigger
 *0  DTT succeed
 *!0 DTT fail
 */
static u32 __sramfunc ddr_data_training_trigger(u32 ch)
{
	u32 val, cs;
	void __iomem *p_ddr_reg = ddr_ch[ch].p_ddr_reg;
	void __iomem *p_phy_reg = ddr_ch[ch].p_phy_reg;

	/* disable auto refresh*/
	__raw_writel(0x0, p_ddr_reg + DDR_PCTL_TREFI);
	dsb();
	if ((ddr_ch[ch].mem_type != LPDDR2) &&
	    (ddr_ch[ch].mem_type != LPDDR3)) {
		/* passive window*/
		dmc_io_or((1 << 1), p_phy_reg + DDR_PUBL_PGCR);
	}
	/* clear DTDONE status*/
	dmc_io_or(CLRSR, p_phy_reg + DDR_PUBL_PIR);
	cs = ((__raw_readl(p_phy_reg + DDR_PUBL_PGCR) >> 18) & 0xF);
	/*use cs0 dtt*/
	val = __raw_readl(p_phy_reg + DDR_PUBL_PGCR);
	val = (val & (~(0xF << 18))) | (1 << 18);
	__raw_writel(val, p_phy_reg + DDR_PUBL_PGCR);
	/* trigger DTT*/
	val = INIT | QSTRN | LOCKBYP | ZCALBYP | CLRSR | ICPC;
	dmc_io_or(val, p_phy_reg + DDR_PUBL_PIR);
	return cs;
}

/*ddr data training
 *0  DTT succeed
 *!0 DTT fail
 */
static u32 __sramfunc ddr_data_training(u32 ch, u32 cs)
{
	u32 val, i, byte;
	void __iomem *p_ddr_reg = ddr_ch[ch].p_ddr_reg;
	void __iomem *p_phy_reg = ddr_ch[ch].p_phy_reg;

	/* wait echo byte DTDONE*/
	while ((__raw_readl(p_phy_reg + DDR_PUBL_DX0GSR0) & 1) != 1)
		;
	while ((__raw_readl(p_phy_reg + DDR_PUBL_DX1GSR0) & 1) != 1)
		;
	if (!(__raw_readl(p_ddr_reg + DDR_PCTL_PPCFG) & 1)) {
		while ((__raw_readl(p_phy_reg + DDR_PUBL_DX2GSR0) & 1) != 1)
			;
		while ((__raw_readl(p_phy_reg + DDR_PUBL_DX3GSR0) & 1) != 1)
			;
		byte = 4;
	}

	/*restore cs*/
	val = __raw_readl(p_phy_reg + DDR_PUBL_PGCR);
	val = (val & (~(0xF << 18))) | (cs << 18);
	__raw_writel(val, p_phy_reg + DDR_PUBL_PGCR);

	for (i = 0; i < byte; i++) {
		val = __raw_readl(p_phy_reg + DDR_PUBL_DX0DQSTR + i * 0x40);
		val = (val & (~((0x7 << 3) | (0x3 << 14)))) |
			((val & 0x7) << 3) | (((val >> 12) & 0x3) << 14);
		__raw_writel(val, p_phy_reg + DDR_PUBL_DX0DQSTR + i * 0x40);
	}

	/* send some auto refresh to complement the lost while DTT*/
	if (cs > 1) {
		ddr_send_command(ch, cs, REF_CMD, 0);
		ddr_send_command(ch, cs, REF_CMD, 0);
		ddr_send_command(ch, cs, REF_CMD, 0);
		ddr_send_command(ch, cs, REF_CMD, 0);
	} else {
		ddr_send_command(ch, cs, REF_CMD, 0);
		ddr_send_command(ch, cs, REF_CMD, 0);
	}

	if ((ddr_ch[ch].mem_type != LPDDR2) &&
	    (ddr_ch[ch].mem_type != LPDDR3)) {
		/* active window*/
		dmc_io_and(~(1 << 1), p_phy_reg + DDR_PUBL_PGCR);
	}

	/* resume auto refresh*/
	__raw_writel(g_dmc_sram.regtiming->ctl_timing.trefi,
		     p_ddr_reg + DDR_PCTL_TREFI);

	if (__raw_readl(p_phy_reg + DDR_PUBL_PGSR) & DTERR)
		return -1;
	else
		return 0;
}

static void __sramfunc ddr_set_dll_bypass(u32 ch, u32 freq)
{
	void __iomem *p_ddr_reg = ddr_ch[ch].p_ddr_reg;
	void __iomem *p_phy_reg = ddr_ch[ch].p_phy_reg;

	if (freq <= 150) {
		dmc_io_and(~(1 << 23), p_phy_reg + DDR_PUBL_DLLGCR);
		dmc_io_or(0x80000000, p_phy_reg + DDR_PUBL_ACDLLCR);
		dmc_io_or(0x80000000, p_phy_reg + DDR_PUBL_DX0DLLCR);
		dmc_io_or(0x80000000, p_phy_reg + DDR_PUBL_DX1DLLCR);
		dmc_io_or(0x80000000, p_phy_reg + DDR_PUBL_DX2DLLCR);
		dmc_io_or(0x80000000, p_phy_reg + DDR_PUBL_DX3DLLCR);
		dmc_io_or(DLLBYP, p_phy_reg + DDR_PUBL_PIR);
	} else if (freq <= 250) {
		dmc_io_or((1 << 23), p_phy_reg + DDR_PUBL_DLLGCR);
		dmc_io_or(0x80000000, p_phy_reg + DDR_PUBL_ACDLLCR);
		dmc_io_or(0x80000000, p_phy_reg + DDR_PUBL_DX0DLLCR);
		dmc_io_or(0x80000000, p_phy_reg + DDR_PUBL_DX1DLLCR);
		dmc_io_or(0x80000000, p_phy_reg + DDR_PUBL_DX2DLLCR);
		dmc_io_or(0x80000000, p_phy_reg + DDR_PUBL_DX3DLLCR);
		dmc_io_or(DLLBYP, p_phy_reg + DDR_PUBL_PIR);
	} else {
		dmc_io_and(~(1 << 23), p_phy_reg + DDR_PUBL_DLLGCR);
		dmc_io_and(~0x80000000, p_phy_reg + DDR_PUBL_ACDLLCR);
		dmc_io_and(~0x80000000, p_phy_reg + DDR_PUBL_DX0DLLCR);
		dmc_io_and(~0x80000000, p_phy_reg + DDR_PUBL_DX1DLLCR);
		if (!(__raw_readl(p_ddr_reg + DDR_PCTL_PPCFG) & 1)) {
			dmc_io_and(~0x80000000,  p_phy_reg + DDR_PUBL_DX2DLLCR);
			dmc_io_and(~0x80000000,  p_phy_reg + DDR_PUBL_DX3DLLCR);
		}
		dmc_io_and(~DLLBYP,  p_phy_reg + DDR_PUBL_PIR);
	}
}

static u32 __sramfunc ddr_update_timing(u32 ch)
{
	u32 val, i, bl_tmp = 0;
	struct ctl_timing_tag *p_ctl_timing =
		&(g_dmc_sram.regtiming->ctl_timing);
	struct phy_timing_tag *p_phy_timing =
		&(g_dmc_sram.regtiming->phy_timing);
	union noc_timing_tag *p_noc_timing =
	    &(g_dmc_sram.regtiming->noc_timing);
	union noc_activate_tag *p_noc_activate =
	    &(g_dmc_sram.regtiming->noc_activate);

	void __iomem *p_ddr_reg = ddr_ch[ch].p_ddr_reg;
	void __iomem *p_phy_reg = ddr_ch[ch].p_phy_reg;
	void __iomem *p_msch_reg = ddr_ch[ch].p_msch_reg;

	ddr_copy((uint64_t *)(p_ddr_reg + DDR_PCTL_TOGCNT1U),
		 (uint64_t *)&(p_ctl_timing->togcnt1u), 17);
	__raw_writel(p_phy_timing->dtpr0.d32, p_phy_reg + DDR_PUBL_DTPR0);
	__raw_writel(p_phy_timing->dtpr1.d32, p_phy_reg + DDR_PUBL_DTPR1);
	__raw_writel(p_phy_timing->dtpr2.d32, p_phy_reg + DDR_PUBL_DTPR2);

	val = __raw_readl(p_msch_reg + MSCH_DDRTIMING);
	val = GET_MSCH_BWRATION(val) | p_noc_timing->d32;
	__raw_writel(val, p_msch_reg + MSCH_DDRTIMING);
	__raw_writel(p_noc_activate->d32, p_msch_reg + MSCH_ACTIVATE);
	/* Update PCTL BL*/
	if (ddr_ch[ch].mem_type == DDR3) {
		bl_tmp =
		    ((p_phy_timing->mr[0] & 0x3) ==
		     DDR3_BL8) ? DDR2_DDR3_BL_8 : DDR2_DDR3_BL_4;
		val = __raw_readl(p_ddr_reg + DDR_PCTL_MCFG);
		val = (val & (~(0x1 | (0x3 << 18) | (0x1 << 17) |
		       (0x1 << 16)))) | bl_tmp | tfaw_cfg(5) |
		      PD_EXIT_SLOW | pd_type(1);
		__raw_writel(val, p_ddr_reg + DDR_PCTL_MCFG);

		if (g_dmc_sram.target_freq <= g_dmc_sram.dll_disable_freq) {
			val = __raw_readl(p_ddr_reg + DDR_PCTL_TCL)  - 3;
			__raw_writel(val, p_ddr_reg + DDR_PCTL_DFITRDDATAEN);
		} else {
			val = __raw_readl(p_ddr_reg + DDR_PCTL_TCL)  - 2;
			__raw_writel(val, p_ddr_reg + DDR_PCTL_DFITRDDATAEN);
		}
		val = __raw_readl(p_ddr_reg + DDR_PCTL_TCWL)  - 1;
		__raw_writel(val, p_ddr_reg + DDR_PCTL_DFITPHYWRLAT);
	} else if ((ddr_ch[ch].mem_type == LPDDR2) ||
		   (ddr_ch[ch].mem_type == LPDDR3)) {
		if (((p_phy_timing->mr[1]) & 0x7) == LPDDR2_BL8)
			bl_tmp = MDDR_LPDDR2_BL_8;
		else if (((p_phy_timing->mr[1]) & 0x7) == LPDDR2_BL4)
			bl_tmp = MDDR_LPDDR2_BL_4;
		else
			bl_tmp = MDDR_LPDDR2_BL_16;

		if ((g_dmc_sram.target_freq >= 200) ||
		    (ddr_ch[ch].mem_type == LPDDR3)) {
			val = __raw_readl(p_ddr_reg + DDR_PCTL_MCFG);
			val = (val & (~((0x3 << 20) | (0x3 << 18) |
			       (0x1 << 17) | (0x1 << 16)))) | bl_tmp |
			      tfaw_cfg(5) | PD_EXIT_FAST | pd_type(1);
			__raw_writel(val, p_ddr_reg + DDR_PCTL_MCFG);
		} else {
			val = __raw_readl(p_ddr_reg + DDR_PCTL_MCFG);
			val = (val & (~((0x3 << 20) | (0x3 << 18) |
			       (0x1 << 17) | (0x1 << 16)))) | bl_tmp |
			      tfaw_cfg(6) | PD_EXIT_FAST | pd_type(1);
			__raw_writel(val, p_ddr_reg + DDR_PCTL_MCFG);
		}

		i = ((__raw_readl(p_phy_reg + DDR_PUBL_DTPR1) >> 27) & 0x7) -
		    ((__raw_readl(p_phy_reg + DDR_PUBL_DTPR1) >> 24) & 0x7);
		/*tDQSCKmax-tDQSCK*/
		val = __raw_readl(p_phy_reg + DDR_PUBL_DSGCR);
		val = (val & (~(0x3F << 5))) | (i << 5) | (i << 8);
		__raw_writel(val, p_phy_reg + DDR_PUBL_DSGCR);
		val = __raw_readl(p_ddr_reg + DDR_PCTL_TCL)  - 1;
		__raw_writel(val, p_ddr_reg + DDR_PCTL_DFITRDDATAEN);
		val = __raw_readl(p_ddr_reg + DDR_PCTL_TCWL);
		__raw_writel(val, p_ddr_reg + DDR_PCTL_DFITPHYWRLAT);
	}

	return 0;
}

static u32 __sramfunc ddr_update_mr(u32 ch)
{
	struct phy_timing_tag *p_phy_timing =
				&(g_dmc_sram.regtiming->phy_timing);
	u32 val, cs, dll_off;
	void __iomem *p_phy_reg = ddr_ch[ch].p_phy_reg;

	val = __raw_readl(p_phy_reg + DDR_PUBL_PGCR);
	cs = ((val >> 18) & 0xF);
	val = __raw_readl(p_phy_reg + DDR_PUBL_MR1);
	dll_off = (val & DDR3_DLL_DISABLE) ? 1 : 0;
	ddr_copy((uint64_t *)(p_phy_reg + DDR_PUBL_MR0),
		 (uint64_t *)&(p_phy_timing->mr[0]), 2);
	if (ddr_ch[ch].mem_type == DDR3) {
		ddr_send_command(ch, cs, MRS_CMD,
				 bank_addr(0x2) |
				 cmd_addr((p_phy_timing->mr[2])));
		if (g_dmc_sram.target_freq > g_dmc_sram.dll_disable_freq) {
			if (dll_off) {
				/* off -> on*/
				/*DLL enable*/
				ddr_send_command(ch, cs, MRS_CMD,
						 bank_addr(0x1) |
					cmd_addr((p_phy_timing->mr[1])));
				/*DLL reset*/
				ddr_send_command(ch, cs, MRS_CMD,
						 bank_addr(0x0) |
					cmd_addr(((p_phy_timing->mr[0])) |
					DDR3_DLL_RESET));
				/*at least 200 DDR cycle*/
				ddr_delayus(1);
				ddr_send_command(ch, cs, MRS_CMD,
						 bank_addr(0x0) |
					cmd_addr((p_phy_timing->mr[0])));
			} else {
				/*on -> on*/
				ddr_send_command(ch, cs, MRS_CMD,
						 bank_addr(0x1) |
						 cmd_addr((p_phy_timing->
							   mr[1])));
				ddr_send_command(ch, cs, MRS_CMD,
						 bank_addr(0x0) |
						 cmd_addr((p_phy_timing->
							   mr[0])));
			}
		} else {
			val = ((p_phy_timing->mr[1])) | DDR3_DLL_DISABLE;
			__raw_writel(val, p_phy_reg + DDR_PUBL_MR1);
			/*DLL disable*/
			ddr_send_command(ch, cs, MRS_CMD, bank_addr(0x1) |
					 cmd_addr(((p_phy_timing->mr[1])) |
					 DDR3_DLL_DISABLE));
			ddr_send_command(ch, cs, MRS_CMD,
					 bank_addr(0x0) |
					 cmd_addr((p_phy_timing->mr[0])));
		}
	} else if ((ddr_ch[ch].mem_type == LPDDR2) ||
		   (ddr_ch[ch].mem_type == LPDDR3)) {
		ddr_send_command(ch, cs, MRS_CMD,
				 lpddr2_ma(0x1) |
				 lpddr2_op((p_phy_timing->mr[1])));
		ddr_send_command(ch, cs, MRS_CMD,
				 lpddr2_ma(0x2) |
				 lpddr2_op((p_phy_timing->mr[2])));
		ddr_send_command(ch, cs, MRS_CMD,
				 lpddr2_ma(0x3) |
				 lpddr2_op((p_phy_timing->mr[3])));
		if (ddr_ch[ch].mem_type == LPDDR3) {
			ddr_send_command(ch, cs, MRS_CMD,
					 lpddr2_ma(11) |
					 lpddr2_op((p_phy_timing->mr11)));
		}
	} else {
		/*mDDR*/
		ddr_send_command(ch, cs, MRS_CMD,
				 bank_addr(0x0) |
				 cmd_addr((p_phy_timing->mr[0])));
		ddr_send_command(ch, cs, MRS_CMD, bank_addr(0x1) |
				 cmd_addr((p_phy_timing->mr[2])));
	}
	return 0;
}

static void __sramfunc ddr_update_odt(u32 ch)
{
	u32 cs, tmp;
	void __iomem *p_ddr_reg = ddr_ch[ch].p_ddr_reg;
	void __iomem *p_phy_reg = ddr_ch[ch].p_phy_reg;

	/*adjust DRV and ODT*/
	if ((ddr_ch[ch].mem_type == DDR3) || (ddr_ch[ch].mem_type == LPDDR3)) {
		if (g_dmc_sram.target_freq <= g_dmc_sram.odt_disable_freq) {
			/*dynamic RTT disable*/
			dmc_io_and(~(0x3 << 9), p_phy_reg + DDR_PUBL_DX0GCR);
			dmc_io_and(~(0x3 << 9), p_phy_reg + DDR_PUBL_DX1GCR);
			if (!(__raw_readl(p_ddr_reg + DDR_PCTL_PPCFG) & 1)) {
				dmc_io_and(~(0x3 << 9),
					   p_phy_reg + DDR_PUBL_DX2GCR);
				dmc_io_and(~(0x3 << 9),
					   p_phy_reg + DDR_PUBL_DX3GCR);
			}
		} else {
			/*dynamic RTT enable*/
			dmc_io_or((0x3 << 9), p_phy_reg + DDR_PUBL_DX0GCR);
			dmc_io_or((0x3 << 9), p_phy_reg + DDR_PUBL_DX1GCR);
			if (!(__raw_readl(p_ddr_reg + DDR_PCTL_PPCFG) & 1)) {
				dmc_io_or((0x3 << 9),
					  p_phy_reg + DDR_PUBL_DX2GCR);
				dmc_io_or((0x3 << 9),
					  p_phy_reg + DDR_PUBL_DX3GCR);
			}
		}
	} else {
		/*dynamic RTT disable*/
		dmc_io_and(~(0x3 << 9), p_phy_reg + DDR_PUBL_DX0GCR);
		dmc_io_and(~(0x3 << 9), p_phy_reg + DDR_PUBL_DX1GCR);
		if (!(__raw_readl(p_ddr_reg + DDR_PCTL_PPCFG) & 1)) {
			dmc_io_and(~(0x3 << 9), p_phy_reg + DDR_PUBL_DX2GCR);
			dmc_io_and(~(0x3 << 9), p_phy_reg + DDR_PUBL_DX3GCR);
		}
	}

	if (ddr_ch[ch].mem_type == LPDDR2)
		tmp = GET_LPDDR2_DS_ODT();
	else if (ddr_ch[ch].mem_type == LPDDR3)
		tmp = GET_LPDDR3_DS_ODT();
	else
		tmp = GET_DDR3_DS_ODT();

	cs = ((__raw_readl(p_phy_reg + DDR_PUBL_PGCR) >> 18) & 0xF);
	if (cs > 1) {
		__raw_writel(tmp, p_phy_reg + DDR_PUBL_ZQ1CR0);
		dsb();
	}
	__raw_writel(tmp, p_phy_reg + DDR_PUBL_ZQ0CR0);
	dsb();
}

static void __sramfunc ddr_selfrefresh_enter(u32 nmhz)
{
	u32 ch;
	void __iomem *p_ddr_reg;

	for (ch = 0; ch < CH_MAX; ch++) {
		p_ddr_reg = ddr_ch[ch].p_ddr_reg;

		if (ddr_ch[ch].mem_type != DRAM_MAX) {
			ddr_move_to_lowpower_state(ch);
			__raw_writel(0x0, p_ddr_reg + DDR_PCTL_TZQCSI);
		}
	}
}

volatile bool __sramdata cpu_pause[NR_CPUS];
volatile u32 __sramdata major_cpu;
static inline bool is_cpu0_paused(unsigned int cpu)
{
	/*make sure cpu_pause[major_cpu]*/
	smp_rmb();
	return cpu_pause[major_cpu];
}

static inline void set_cpuX_paused(unsigned int cpu, bool pause)
{
	cpu_pause[cpu] = pause;
	/* Make sure cpu_pause[cpu] is written before next time use.*/
	smp_wmb();
}

bool __sramfunc is_cpuX_paused(unsigned int cpu)
{
	/*make sure cpu_pause[cpu]*/
	smp_rmb();
	return cpu_pause[cpu];
}

void __sramfunc set_major_cpu_paused(unsigned int cpu, bool pause)
{
	cpu_pause[cpu] = pause;
	major_cpu = cpu;
	/* Make sure major_cpu and cpu_pause[cpu] is written
	 *before next time use.
	 */
	smp_wmb();
}

void __sramfunc pause_cpu_in_sram(void *arg)
{
	unsigned int cpu = (unsigned int)arg;

	set_cpuX_paused(cpu, true);
	while (is_cpu0_paused(cpu))
		;
	set_cpuX_paused(cpu, false);
}

void __sramfunc ddr_adjust_config(u32 ch)
{
	void __iomem *p_ddr_reg = ddr_ch[ch].p_ddr_reg;
	void __iomem *p_phy_reg = ddr_ch[ch].p_phy_reg;
	u32 val;
	/*set data training address*/
	__raw_writel(g_dmc_sram.dtar[ch], p_phy_reg + DDR_PUBL_DTAR);
	/*set auto power down idle*/
	val = __raw_readl(p_ddr_reg + DDR_PCTL_MCFG);
	val = (val & 0xffff00ff) | (g_dmc_sram.pd_cnt << 8);
	__raw_writel(val, p_ddr_reg + DDR_PCTL_MCFG);
	/*CKDV=00*/
	dmc_io_and(~(0x3 << 12), p_phy_reg + DDR_PUBL_PGCR);
	/*enable the hardware low-power interface*/
	dmc_io_or(HW_LOW_POWER_EN(1), p_ddr_reg + DDR_PCTL_SCFG);

	if (__raw_readl(p_ddr_reg + DDR_PCTL_PPCFG) & 1) {
		dmc_io_and(~(1), p_phy_reg + DDR_PUBL_DX2GCR);
		dmc_io_and(~(1), p_phy_reg + DDR_PUBL_DX3GCR);
		dmc_io_or(0x80000000, p_phy_reg + DDR_PUBL_DX2DLLCR);
		dmc_io_or(0x80000000, p_phy_reg + DDR_PUBL_DX3DLLCR);
	}
}

void dump_dmc_sram_var(struct dmc_sram *dmc)
{
	pr_info("cur_freq=%d\n", dmc->cur_freq);
	pr_info("target_freq=%d\n", dmc->target_freq);
	pr_info("freq_slew=%d\n", dmc->freq_slew);
	pr_info("dqstr_value=%x\n", dmc->dqstr_value);
	pr_info("arm_freq=%d\n", dmc->arm_freq);
	pr_info("channel_num=%d\n", dmc->channel_num);
	pr_info("dtar[0]=%x\n", dmc->dtar[0]);
	pr_info("dtar[1]=%x\n", dmc->dtar[1]);
	pr_info("sram=%x\n", (u32) dmc->sram);
	pr_info("ddr_type=%d\n", dmc->ddr_type);
	pr_info("odt_disable_freq=%d\n", dmc->odt_disable_freq);
	pr_info("dll_disable_freq=%d\n", dmc->dll_disable_freq);
	pr_info("sr_enable_freq=%d\n", dmc->sr_enable_freq);
	pr_info("pd_enable_freq=%d\n", dmc->pd_enable_freq);
	pr_info("sr_cnt=%d\n", dmc->sr_cnt);
	pr_info("pd_cnt=%d\n", dmc->pd_cnt);
	pr_info("regtiming=%x\n", (u32) dmc->regtiming);

	pr_info("p_cru_reg=%x\n", (u32) p_cru_reg);
	pr_info("p_grf_reg=%x\n", (u32) p_grf_reg);
	pr_info("p_pmu_reg=%x\n", (u32) p_pmu_reg);
	pr_info("ddr_ch[0].p_ddr_reg=%x\n", (u32) ddr_ch[0].p_ddr_reg);
	pr_info("ddr_ch[1].p_ddr_reg=%x\n", (u32) ddr_ch[1].p_ddr_reg);
	pr_info("ddr_ch[0].p_phy_reg=%x\n", (u32) ddr_ch[0].p_phy_reg);
	pr_info("ddr_ch[1].p_phy_reg=%x\n", (u32) ddr_ch[1].p_phy_reg);
	pr_info("ddr_ch[0].p_msch_reg=%x\n", (u32) ddr_ch[0].p_msch_reg);
	pr_info("ddr_ch[0].p_msch_reg=%x\n", (u32) ddr_ch[1].p_msch_reg);
	pr_info("ddr_ch[0].mem_type=%d\n", ddr_ch[0].mem_type);
	pr_info("ddr_ch[1].mem_type=%d\n", ddr_ch[1].mem_type);
}

void __sramfunc dmc_sram_init(struct rk3288_dmc *dmc)
{
	g_dmc_sram.cur_freq = dmc->cur_freq;
	g_dmc_sram.target_freq = dmc->target_freq;
	g_dmc_sram.freq_slew = dmc->freq_slew;
	g_dmc_sram.dqstr_value = dmc->dqstr_value;
	g_dmc_sram.arm_freq = dmc->arm_freq;

	g_dmc_sram.channel_num = dmc->channel_num;
	g_dmc_sram.dtar[0] = dmc->dtar[0];
	g_dmc_sram.dtar[1] = dmc->dtar[1];
	g_dmc_sram.sram = dmc->sram;
	g_dmc_sram.ddr_type = dmc->ddr_type;
	g_dmc_sram.odt_disable_freq = dmc->oftimings->odt_disable_freq;
	g_dmc_sram.dll_disable_freq = dmc->oftimings->dll_disable_freq;

	if (dmc->target_freq <= dmc->oftimings->sr_enable_freq)
		g_dmc_sram.sr_cnt = dmc->oftimings->sr_cnt;
	else
		g_dmc_sram.sr_cnt = 0;

	if (dmc->target_freq <= dmc->oftimings->pd_enable_freq)
		g_dmc_sram.pd_cnt = dmc->oftimings->pd_cnt;
	else
		g_dmc_sram.pd_cnt = 0;

	g_dmc_sram.regtiming = dmc->regtiming;

	p_cru_reg = dmc->cru;
	p_grf_reg = dmc->grf;
	p_pmu_reg = dmc->pmu;
	ddr_ch[0].p_ddr_reg = dmc->ddr_regs[0];
	ddr_ch[1].p_ddr_reg = dmc->ddr_regs[1];
	ddr_ch[0].p_phy_reg = dmc->phy_regs[0];
	ddr_ch[1].p_phy_reg = dmc->phy_regs[1];
	ddr_ch[0].p_msch_reg = dmc->noc;
	ddr_ch[1].p_msch_reg = dmc->noc + 0x80;
	if (dmc->channel_num > 1) {
		ddr_ch[0].mem_type = dmc->ddr_type;
		ddr_ch[1].mem_type = dmc->ddr_type;
	} else {
		ddr_ch[0].mem_type = dmc->ddr_type;
		ddr_ch[1].mem_type = DRAM_MAX;
	}

	/*dump_dmc_sram_var(&g_dmc_sram);*/
}

void __sramfunc dmc_set_rate_in_sram(void *arg)
{
	struct rk3288_dmc *dmc = (struct rk3288_dmc *)arg;
	u32 tmp;
	u32 n;
	u32 cs[2];
	u32 ch;

	dmc_sram_init(dmc);
	dmc->arm_freq = rk3288_dmc_get_pll_freq(0);
	loops_per_us = LPJ_100MHZ * dmc->arm_freq / 1000000;
	/*dump_dmc_sram_var(&g_dmc_sram);*/

	for (n = 0; n < (64 * 1024) / 4096; n++) {
		n = readl(g_dmc_sram.sram + n * 4096);
		barrier();
	}
	for (n = 0; n < g_dmc_sram.channel_num; n++) {
		tmp = __raw_readl(ddr_ch[n].p_ddr_reg + DDR_PCTL_SCFG);
		tmp = __raw_readl(ddr_ch[n].p_ddr_reg + DDR_PUBL_RIDR);
		tmp = __raw_readl(ddr_ch[n].p_msch_reg + MSCH_DDRCONFIG);
	}
	n = __raw_readl(p_cru_reg + CRU_PLL_CON(0, 0));
	n = __raw_readl(p_pmu_reg + PMU_WAKEUP_CFG0);
	n = __raw_readl(p_grf_reg + GRF_SOC_CON0);
	dsb();

	/*ddr enter self-refresh mode or precharge power-down mode */
	idle_port();
	ddr_selfrefresh_enter(g_dmc_sram.target_freq);

	/*change frequence*/
	rk3288_dmc_set_dpll(g_dmc_sram.target_freq, 1);
	g_dmc_sram.cur_freq = g_dmc_sram.target_freq;

	/*Issues a Mode Exit command*/
	for (ch = 0; ch < CH_MAX; ch++) {
		if (ddr_ch[ch].mem_type != DRAM_MAX) {
			ddr_set_dll_bypass(ch, g_dmc_sram.target_freq);
			ddr_reset_dll(ch);
			ddr_move_to_config_state(ch);
			ddr_update_timing(ch);
			ddr_update_mr(ch);
			ddr_update_odt(ch);
			ddr_adjust_config(ch);
			cs[ch] = ddr_data_training_trigger(ch);
		}
	}

	for (ch = 0; ch < CH_MAX; ch++) {
		if (ddr_ch[ch].mem_type != DRAM_MAX) {
			n = ddr_data_training(ch, cs[ch]);
			ddr_move_to_access_state(ch);
			if (n != 0)
				return;
		}
	}

	dmc->cur_freq = g_dmc_sram.cur_freq;
	deidle_port();
	dsb();
}

u32 __sramfunc dmc_get_regtiming_addr(void)
{
	return (u32) &g_ddr_timing;
}

MODULE_DESCRIPTION("rockchip rk3288 DMC driver");
MODULE_LICENSE("GPL v2");
