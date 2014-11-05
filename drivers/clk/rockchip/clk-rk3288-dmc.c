/*
* Copyright (C) Fuzhou Rockchip Electronics Co.Ltd
*
* This program is free software; you can redistribute it and/or modify it
* under the terms of the GNU General Public License as published by the
* Free Software Foundation; either version 2 of the License, or (at your
* option) any later version.
*/

#include <asm/cacheflush.h>
#include <asm/tlbflush.h>

#include <linux/completion.h>
#include <linux/cpu.h>
#include <linux/cpufreq.h>

#include <linux/delay.h>
#include <linux/err.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/io.h>

#include <linux/clk.h>
#include <linux/clkdev.h>
#include <linux/clk-provider.h>
#include <linux/debugfs.h>
#include <linux/of_address.h>

#include <drm/drm_notifier.h>

#include <linux/platform_data/memory.h>
#include <dt-bindings/clock/rk3288-cru.h>
#include <linux/platform_data/rk3288-dmc-sram.h>
#include "clk.h"

static int dmc_cpufreq_policy_notifier(struct notifier_block *nb,
				       unsigned long event, void *data)
{
	struct rk3288_dmc *dmc =
		container_of(nb, struct rk3288_dmc,
			     cpufreq_policy_notifier_block);
	struct cpufreq_policy *policy = data;
	unsigned long min_freq = 0;

	if ((event != CPUFREQ_ADJUST) ||
	    (dmc->cpufreq_notify_device->flag == false))
		return 0;

	min_freq = dmc->cpufreq_notify_device->cpufreq_val;

	/* Never exceed user_policy.max */
	if (min_freq < policy->user_policy.min)
		min_freq = policy->user_policy.min;

	if (policy->min != min_freq)
		cpufreq_verify_within_limits(policy, min_freq, policy->max);

	return 0;
}

static int dmc_cpufreq_apply_set_min(struct rk3288_dmc *dmc)
{
	struct cpufreq_policy policy;

	dmc->cpufreq_notify_device->flag = true;
	if (!cpufreq_get_policy(&policy, 0))
		cpufreq_update_policy(0);

	dmc->cpufreq_notify_device->flag = false;
	return 0;
}

static int dmc_cpufreq_apply_get_limit(unsigned long *cpufreq_min,
				   unsigned long *cpufreq_max)
{
	struct cpufreq_policy policy;

	cpufreq_get_policy(&policy, 0);
	*cpufreq_min = policy.min;
	*cpufreq_max = policy.max;

	return 0;
}

/*mr0 for ddr3*/
#define DDR3_BL8	(0)
#define DDR3_BC4_8	(1)
#define DDR3_BC4	(2)
#define DDR3_CL(n)	(((((n)-4)&0x7)<<4)|((((n)-4)&0x8)>>1))
#define DDR3_WR(n)	(((n)&0x7)<<9)
#define DDR3_DLL_DERESET	(0<<8)

/*mr1 for ddr3*/
#define DDR3_DLL_ENABLE (0)
#define DDR3_MR1_AL(n)	(((n)&0x3)<<3)

#define DDR3_DS_40	(0)
#define DDR3_DS_34	(1<<1)
#define DDR3_RTT_NOM_DIS	(0)
#define DDR3_RTT_NOM_60 (1<<2)
#define DDR3_RTT_NOM_120	(1<<6)
#define DDR3_RTT_NOM_40 ((1<<2)|(1<<6))

/*mr2 for ddr3*/
#define DDR3_MR2_CWL(n) ((((n)-5)&0x7)<<3)
#define DDR3_RTT_WR_DIS (0)
#define DDR3_RTT_WR_60	(1<<9)
#define DDR3_RTT_WR_120 (2<<9)

static const uint8_t ddr3_cl_cwl[][7] = {
	/*speed 0~330 331~400 401~533 534~666 667~800 801~933 934~1066
	 * tCK	>3 2.5~3 1.875~2.5 1.5~1.875 1.25~1.5 1.07~1.25 0.938~1.07
	 * cl<<4, cwl  cl<<4, cwl  cl<<4, cwl*/
	/*DDR3_800D (5-5-5)*/
	{((5 << 4) | 5), ((5 << 4) | 5), 0, 0, 0, 0, 0},
	/*DDR3_800E (6-6-6)*/
	{((5 << 4) | 5), ((6 << 4) | 5), 0, 0, 0, 0, 0},
	/*DDR3_1066E (6-6-6)*/
	{((5 << 4) | 5), ((5 << 4) | 5), ((6 << 4) | 6), 0, 0, 0, 0},
	/*DDR3_1066F (7-7-7)*/
	{((5 << 4) | 5), ((6 << 4) | 5), ((7 << 4) | 6), 0, 0, 0, 0},
	/*DDR3_1066G (8-8-8)*/
	{((5 << 4) | 5), ((6 << 4) | 5), ((8 << 4) | 6), 0, 0, 0, 0},
	/*DDR3_1333F (7-7-7)*/
	{((5 << 4) | 5), ((5 << 4) | 5), ((6 << 4) | 6), ((7 << 4) | 7),
	 0, 0, 0},
	/*DDR3_1333G (8-8-8)*/
	{((5 << 4) | 5), ((5 << 4) | 5), ((7 << 4) | 6), ((8 << 4) | 7),
	 0, 0, 0},
	/*DDR3_1333H (9-9-9)*/
	{((5 << 4) | 5), ((6 << 4) | 5), ((8 << 4) | 6), ((9 << 4) | 7),
	 0, 0, 0},
	/*DDR3_1333J (10-10-10)*/
	{((5 << 4) | 5), ((6 << 4) | 5), ((8 << 4) | 6), ((10 << 4) | 7),
	 0, 0, 0},
	/*DDR3_1600G (8-8-8)*/
	{((5 << 4) | 5), ((5 << 4) | 5), ((6 << 4) | 6), ((7 << 4) | 7),
	 ((8 << 4) | 8), 0, 0},
	/*DDR3_1600H (9-9-9)*/
	{((5 << 4) | 5), ((5 << 4) | 5), ((6 << 4) | 6), ((8 << 4) | 7),
	 ((9 << 4) | 8), 0, 0},
	/*DDR3_1600J (10-10-10)*/
	{((5 << 4) | 5), ((5 << 4) | 5), ((7 << 4) | 6), ((9 << 4) | 7),
	 ((10 << 4) | 8), 0, 0},
	/*DDR3_1600K (11-11-11)*/
	{((5 << 4) | 5), ((6 << 4) | 5), ((8 << 4) | 6), ((10 << 4) | 7),
	 ((11 << 4) | 8), 0, 0},
	/*DDR3_1866J (10-10-10)*/
	{((5 << 4) | 5), ((5 << 4) | 5), ((6 << 4) | 6), ((8 << 4) | 7),
	 ((9 << 4) | 8), ((11 << 4) | 9), 0},
	/*DDR3_1866K (11-11-11)*/
	{((5 << 4) | 5), ((5 << 4) | 5), ((7 << 4) | 6), ((8 << 4) | 7),
	 ((10 << 4) | 8), ((11 << 4) | 9), 0},
	/*DDR3_1866L (12-12-12)*/
	{((6 << 4) | 5), ((6 << 4) | 5), ((7 << 4) | 6), ((9 << 4) | 7),
	 ((11 << 4) | 8), ((12 << 4) | 9), 0},
	/*DDR3_1866M (13-13-13)*/
	{((6 << 4) | 5), ((6 << 4) | 5), ((8 << 4) | 6), ((10 << 4) | 7),
	 ((11 << 4) | 8), ((13 << 4) | 9), 0},
	/*DDR3_2133K (11-11-11)*/
	{((5 << 4) | 5), ((5 << 4) | 5), ((6 << 4) | 6), ((7 << 4) | 7),
	 ((9 << 4) | 8), ((10 << 4) | 9), ((11 << 4) | 10)},
	/*DDR3_2133L (12-12-12)*/
	{((5 << 4) | 5), ((5 << 4) | 5), ((6 << 4) | 6), ((8 << 4) | 7),
	 ((9 << 4) | 8), ((11 << 4) | 9), ((12 << 4) | 10)},
	/*DDR3_2133M (13-13-13)*/
	{((5 << 4) | 5), ((5 << 4) | 5), ((7 << 4) | 6), ((9 << 4) | 7),
	 ((10 << 4) | 8), ((12 << 4) | 9), ((13 << 4) | 10)},
	/*DDR3_2133N (14-14-14)*/
	{((6 << 4) | 5), ((6 << 4) | 5), ((7 << 4) | 6), ((9 << 4) | 7),
	 ((11 << 4) | 8), ((13 << 4) | 9), ((14 << 4) | 10)},
	/*DDR3_DEFAULT*/
	{((6 << 4) | 5), ((6 << 4) | 5), ((8 << 4) | 6), ((10 << 4) | 7),
	 ((11 << 4) | 8), ((13 << 4) | 9), ((14 << 4) | 10)}
};

static const uint16_t ddr3_trc_tfaw[] = {
	/*	  tRC	 tFAW	*/
	((50 << 8) | 50),	/*DDR3_800D (5-5-5)*/
	((53 << 8) | 50),	/*DDR3_800E (6-6-6)*/

	((49 << 8) | 50),	/*DDR3_1066E (6-6-6)*/
	((51 << 8) | 50),	/*DDR3_1066F (7-7-7)*/
	((53 << 8) | 50),	/*DDR3_1066G (8-8-8)*/

	((47 << 8) | 45),	/*DDR3_1333F (7-7-7)*/
	((48 << 8) | 45),	/*DDR3_1333G (8-8-8)*/
	((50 << 8) | 45),	/*DDR3_1333H (9-9-9)*/
	((51 << 8) | 45),	/*DDR3_1333J (10-10-10)*/

	((45 << 8) | 40),	/*DDR3_1600G (8-8-8)*/
	((47 << 8) | 40),	/*DDR3_1600H (9-9-9)*/
	((48 << 8) | 40),	/*DDR3_1600J (10-10-10)*/
	((49 << 8) | 40),	/*DDR3_1600K (11-11-11)*/

	((45 << 8) | 35),	/*DDR3_1866J (10-10-10)*/
	((46 << 8) | 35),	/*DDR3_1866K (11-11-11)*/
	((47 << 8) | 35),	/*DDR3_1866L (12-12-12)*/
	((48 << 8) | 35),	/*DDR3_1866M (13-13-13)*/

	((44 << 8) | 35),	/*DDR3_2133K (11-11-11)*/
	((45 << 8) | 35),	/*DDR3_2133L (12-12-12)*/
	((46 << 8) | 35),	/*DDR3_2133M (13-13-13)*/
	((47 << 8) | 35),	/*DDR3_2133N (14-14-14)*/

	((53 << 8) | 50)	/*DDR3_DEFAULT*/
};

/***********************************
 * LPDDR2 define
 ***********************************/
/*MR0 (Device Information)*/
#define LPDDR2_DAI	(0x1) /* 0:DAI complete, 1:DAI still in progress */
#define LPDDR2_DI	(0x1<<1) /* 0:S2 or S4 SDRAM, 1:NVM */
#define LPDDR2_DNVI (0x1<<2) /* 0:DNV not supported, 1:DNV supported */
#define LPDDR2_RZQI (0x3<<3)
/* 00:RZQ self test not supported,
 * 01:ZQ-pin may connect to VDDCA or float
 * 10:ZQ-pin may short to GND.
 * 11:ZQ-pin self test completed, no error condition detected.
 */

/*MR1 (Device Feature)*/
#define LPDDR2_BL4	(0x2)
#define LPDDR2_BL8	(0x3)
#define LPDDR2_BL16 (0x4)
#define LPDDR2_N_WR(n)	(((n)-2)<<5)

/*MR2 (Device Feature 2)*/
#define LPDDR2_RL3_WL1	(0x1)
#define LPDDR2_RL4_WL2	(0x2)
#define LPDDR2_RL5_WL2	(0x3)
#define LPDDR2_RL6_WL3	(0x4)
#define LPDDR2_RL7_WL4	(0x5)
#define LPDDR2_RL8_WL4	(0x6)

/*MR3 (IO Configuration 1)*/
#define LPDDR2_DS_34	(0x1)
#define LPDDR2_DS_40	(0x2)
#define LPDDR2_DS_48	(0x3)
#define LPDDR2_DS_60	(0x4)
#define LPDDR2_DS_80	(0x6)
#define LPDDR2_DS_120	(0x7)	/*optional */

/*MR4 (Device Temperature)*/
#define LPDDR2_TREF_MASK	(0x7)
#define LPDDR2_4_TREF	(0x1)
#define LPDDR2_2_TREF	(0x2)
#define LPDDR2_1_TREF	(0x3)
#define LPDDR2_025_TREF (0x5)
#define LPDDR2_025_TREF_DERATE	(0x6)

#define LPDDR2_TUF	(0x1<<7)

/*MR8 (Basic configuration 4)*/
#define LPDDR2_S4	(0x0)
#define LPDDR2_S2	(0x1)
#define LPDDR2_N	(0x2)
#define LPDDR2_DENSITY(mr8) (8<<(((mr8)>>2)&0xf))	/* Unit:MB */
#define LPDDR2_IO_WIDTH(mr8)	(32>>(((mr8)>>6)&0x3))

/*MR10 (Calibration)*/
#define LPDDR2_ZQINIT	(0xFF)
#define LPDDR2_ZQCL (0xAB)
#define LPDDR2_ZQCS (0x56)
#define LPDDR2_ZQRESET	(0xC3)

/*MR16 (PASR Bank Mask)*/
/* S2 SDRAM Only*/
#define LPDDR2_PASR_FULL	(0x0)
#define LPDDR2_PASR_1_2 (0x1)
#define LPDDR2_PASR_1_4 (0x2)
#define LPDDR2_PASR_1_8 (0x3)

/*MR17 (PASR Segment Mask) 1Gb-8Gb S4 SDRAM only*/

/*MR32 (DQ Calibration Pattern A)*/

/*MR40 (DQ Calibration Pattern B)*/

/***********************************
 * LPDDR3 define
 ***********************************/
/*MR0 (Device Information)*/
/* 0:DAI complete,
 * 1:DAI still in progress */
#define LPDDR3_DAI	(0x1)
/* 00:RZQ self test not supported,
 * 01:ZQ-pin may connect to VDDCA or float
 * 10:ZQ-pin may short to GND.
 * 11:ZQ-pin self test completed, no error condition detected. */
#define LPDDR3_RZQI (0x3<<3)
/* 0:DRAM does not support WL(Set B),
 * 1:DRAM support WL(Set B) */
#define LPDDR3_WL_SUPOT (1<<6)
/* 0:DRAM does not support RL=3,nWR=3,WL=1;
 * 1:DRAM supports RL=3,nWR=3,WL=1 for frequencies <=166 */
#define LPDDR3_RL3_SUPOT	(1<<7)

/*MR1 (Device Feature)*/
#define LPDDR3_BL8	(0x3)
#define LPDDR3_N_WR(n)	((n)<<5)

/*MR2 (Device Feature 2)*/
/*WL Set A,default*/
#define LPDDR3_RL3_WL1	(0x1)	/* <=166MHz,optional*/
#define LPDDR3_RL6_WL3	(0x4)	/* <=400MHz*/
#define LPDDR3_RL8_WL4	(0x6)	/* <=533MHz*/
#define LPDDR3_RL9_WL5	(0x7)	/* <=600MHz*/
#define LPDDR3_RL10_WL6 (0x8)	/* <=667MHz,default*/
#define LPDDR3_RL11_WL6 (0x9)	/* <=733MHz*/
#define LPDDR3_RL12_WL6 (0xa)	/* <=800MHz*/
#define LPDDR3_RL14_WL8 (0xc)	/* <=933MHz*/
#define LPDDR3_RL16_WL8 (0xe)	/* <=1066MHz*/
/*WL Set B, optional*/
#define LPDDR3_RL10_WL8  (0x8)	/* <=667MHz,default*/
#define LPDDR3_RL11_WL9  (0x9)	/* <=733MHz*/
#define LPDDR3_RL12_WL9  (0xa)	/* <=800MHz*/
#define LPDDR3_RL14_WL11 (0xc)	/* <=933MHz*/
#define LPDDR3_RL16_WL13 (0xe)	/* <=1066MHz*/

#define LPDDR3_N_WRE	 (1<<4) /* 1:enable nWR programming > 9(defualt)*/
#define LPDDR3_WL_S  (1<<6) /* 1:Select WL Set B*/
#define LPDDR3_WR_LEVEL  (1<<7) /* 1:enable*/

/*MR3 (IO Configuration 1)*/
#define LPDDR3_DS_34	(0x1)
#define LPDDR3_DS_40	(0x2)
#define LPDDR3_DS_48	(0x3)
#define LPDDR3_DS_60	(0x4)
#define LPDDR3_DS_80	(0x6)
#define LPDDR3_DS_34D_40U	(0x9)
#define LPDDR3_DS_40D_48U	(0xa)
#define LPDDR3_DS_34D_48U	(0xb)

/*MR4 (Device Temperature)*/
#define LPDDR3_TREF_MASK	(0x7)
/* SDRAM Low temperature operating limit exceeded */
#define LPDDR3_LT_EXED	(0x0)
#define LPDDR3_4_TREF	(0x1)
#define LPDDR3_2_TREF	(0x2)
#define LPDDR3_1_TREF	(0x3)
#define LPDDR3_05_TREF	(0x4)
#define LPDDR3_025_TREF (0x5)
#define LPDDR3_025_TREF_DERATE	(0x6)
/* SDRAM High temperature operating limit exceeded */
#define LPDDR3_HT_EXED	(0x7)

/* 1:value has changed since last read of MR4 */
#define LPDDR3_TUF	(0x1<<7)

/*MR8 (Basic configuration 4)*/
#define LPDDR3_S8	(0x3)
#define LPDDR3_DENSITY(mr8)  (8<<((mr8>>2)&0xf))
#define LPDDR3_IO_WIDTH(mr8) (32>>((mr8>>6)&0x3))

/*MR10 (Calibration)*/
#define LPDDR3_ZQINIT	(0xFF)
#define LPDDR3_ZQCL (0xAB)
#define LPDDR3_ZQCS (0x56)
#define LPDDR3_ZQRESET	(0xC3)

/*MR11 (ODT Control)*/
#define LPDDR3_ODT_60	(1)
#define LPDDR3_ODT_120	(2)
#define LPDDR3_ODT_240	(3)
#define LPDDR3_ODT_DIS	(0)

#define DDR3_TREFI_7_8_US	(78)	/*unit 100ns*/
#define DDR3_TMRD		(4)	/*tMRD, 4 tCK*/
#define DDR3_TRFC_512MBIT		(90)	/*ns*/
#define DDR3_TRFC_1GBIT		(110)	/*ns*/
#define DDR3_TRFC_2GBIT		(160)	/*ns*/
#define DDR3_TRFC_4GBIT		(300)	/*ns*/
#define DDR3_TRFC_8GBIT		(350)	/*ns*/
#define DDR3_TRTW		(2)	/*register min valid value*/
#define DDR3_TRAS		(37)	/*tRAS, 37.5ns(400MHz) 37.5ns(533MHz)*/
#define DDR3_TRRD		(10)	/*tRRD = max(4nCK, 10ns)*/
#define DDR3_TRTP		(7)	/*tRTP, max(4 tCK,7.5ns)*/
#define DDR3_TWR		(15)	/*tWR, 15ns*/
#define DDR3_TWTR		(7)	/*tWTR, max(4 tCK,7.5ns)*/
#define DDR3_TXP		(7)	/*tXP, max(3 tCK, 7.5ns)(<933MHz)*/
#define DDR3_TXPDLL		(24)	/*tXPDLL, max(10 tCK,24ns)*/
#define DDR3_TZQCS		(80)	/*tZQCS, max(64 tCK, 80ns)*/
#define DDR3_TZQCSI		(0)	/*ns*/
#define DDR3_TDQS		(1)	/*tCK*/
#define DDR3_TCKSRE		(10)	/*tCKSRX, max(5 tCK, 10ns)*/
#define DDR3_TCKE_400MHZ	(7)	/*tCKE, max(3 tCK,7.5ns)(400MHz)*/
#define DDR3_TCKE_533MHZ	(6)	/*tCKE, max(3 tCK,5.625ns)(533MHz)*/
#define DDR3_TMOD		(15)	/*tMOD, max(12 tCK,15ns)*/
#define DDR3_TRSTL		(100)	/*tRSTL, 100ns*/
#define DDR3_TZQCL		(320)	/*tZQCL, max(256 tCK, 320ns) */
#define DDR3_TDLLK		(512)	/*tXSR, =tDLLK=512 tCK*/
static noinline u32 ddr3_get_parameter(struct rk3288_dmc *dmc)
{
	u32 tmp, al, bl, bl_tmp, cl, cwl, ch;
	u32 ret = 0;
	u32 nmhz = dmc->target_freq;
	u32 ddr_speed_bin = 21;
	u32 ddr_capability_per_die = dmc->ddr_capability_per_die;

	for (ch = 0; ch < dmc->channel_num; ch++) {
		if (ddr_speed_bin == 21) {
			ddr_speed_bin = dmc->oftimings->ddr_speed_bin;
		} else {
			ddr_speed_bin =
				(ddr_speed_bin > dmc->oftimings->ddr_speed_bin)
				? ddr_speed_bin : dmc->oftimings->ddr_speed_bin;
		}
	}

	if (ddr_speed_bin > 21) {
			ret = -1;
			goto out;
	}

	dmc->p_ctl_timing->togcnt1u = nmhz;
	dmc->p_ctl_timing->togcnt100n = nmhz / 10;
	dmc->p_ctl_timing->tinit = 200;
	dmc->p_ctl_timing->trsth = 500;

	al = 0;
	bl = 8;

	if (nmhz <= 330)
		tmp = 0;
	else if (nmhz <= 400)
		tmp = 1;
	else if (nmhz <= 533)
		tmp = 2;
	else if (nmhz <= 666)
		tmp = 3;
	else if (nmhz <= 800)
		tmp = 4;
	else if (nmhz <= 933)
		tmp = 5;
	else
		tmp = 6;

	/* when dll bypss cl = cwl = 6 */
	if (nmhz < 300) {
		cl = 6;
		cwl = 6;
	} else {
		cl = (ddr3_cl_cwl[ddr_speed_bin][tmp] >> 4) & 0xf;
		cwl = ddr3_cl_cwl[ddr_speed_bin][tmp] & 0xf;
	}

	if (cl == 0)
		ret = -4;

	if (nmhz <= dmc->oftimings->odt_disable_freq)
		dmc->p_phy_timing->mr[1] = DDR3_DS_40 | DDR3_RTT_NOM_DIS;
	else
		dmc->p_phy_timing->mr[1] = DDR3_DS_40 | DDR3_RTT_NOM_120;

	dmc->p_phy_timing->mr[2] = DDR3_MR2_CWL(cwl);
	dmc->p_phy_timing->mr[3] = 0;

	/* tREFI, average periodic refresh interval, 7.8us */
	dmc->p_ctl_timing->trefi = DDR3_TREFI_7_8_US;
	dmc->p_ctl_timing->tmrd = DDR3_TMRD & 0x7;
	dmc->p_phy_timing->dtpr0.b.tmrd = DDR3_TMRD - 4;
	/* tRFC, 90ns(512Mb),110ns(1Gb),160ns(2Gb),300ns(4Gb),350ns(8Gb) */
	if (ddr_capability_per_die <= 0x4000000)
		tmp = DDR3_TRFC_512MBIT;
	else if (ddr_capability_per_die <= 0x8000000)
		tmp = DDR3_TRFC_1GBIT;
	else if (ddr_capability_per_die <= 0x10000000)
		tmp = DDR3_TRFC_2GBIT;
	else if (ddr_capability_per_die <= 0x20000000)
		tmp = DDR3_TRFC_4GBIT;
	else
		tmp = DDR3_TRFC_8GBIT;

	dmc->p_ctl_timing->trfc = (tmp * nmhz + 999) / 1000;
	dmc->p_phy_timing->dtpr1.b.trfc = ((tmp * nmhz + 999) / 1000);
	dmc->p_ctl_timing->texsr = DDR3_TDLLK;
	dmc->p_phy_timing->dtpr2.b.txs = DDR3_TDLLK;
	dmc->p_ctl_timing->trp = cl;
	dmc->p_phy_timing->dtpr0.b.trp = cl;
	dmc->p_noc_timing->b.wr_to_miss =
		(cwl + ((DDR3_TWR * nmhz + 999) / 1000) + cl + cl);
	dmc->p_ctl_timing->trc =
		((((ddr3_trc_tfaw[ddr_speed_bin] >> 8) * nmhz +
		   999) / 1000) & 0x3F);
	dmc->p_noc_timing->b.act_to_act =
		(((ddr3_trc_tfaw[ddr_speed_bin] >> 8) * nmhz + 999) / 1000);
	dmc->p_phy_timing->dtpr0.b.trc =
		(((ddr3_trc_tfaw[ddr_speed_bin] >> 8)
		  * nmhz + 999) / 1000);

	dmc->p_ctl_timing->trtw = (cl + 2 - cwl);
	dmc->p_phy_timing->dtpr1.b.trtw = 0;
	dmc->p_noc_timing->b.rd_to_wr = (cl + 2 - cwl);
	dmc->p_ctl_timing->tal = al;
	dmc->p_ctl_timing->tcl = cl;
	dmc->p_ctl_timing->tcwl = cwl;
	dmc->p_ctl_timing->tras = (((DDR3_TRAS * nmhz + (nmhz >> 1) + 999)
		/ 1000) & 0x3F);
	dmc->p_phy_timing->dtpr0.b.tras =
		((DDR3_TRAS * nmhz + (nmhz >> 1) + 999)
		 / 1000);

	dmc->p_ctl_timing->trcd = cl;
	dmc->p_phy_timing->dtpr0.b.trcd = cl;
	tmp = ((DDR3_TRRD * nmhz + 999) / 1000);
	if (tmp < 4)
		tmp = 4;
	dmc->p_ctl_timing->trrd = (tmp & 0xF);
	dmc->p_phy_timing->dtpr0.b.trrd = tmp;
	dmc->p_noc_activate->b.rrd = tmp;

	tmp = ((DDR3_TRTP * nmhz + (nmhz >> 1) + 999) / 1000);
	tmp = max_t(u32, tmp, 4);
	dmc->p_ctl_timing->trtp = tmp & 0xF;
	dmc->p_phy_timing->dtpr0.b.trtp = tmp;
	dmc->p_noc_timing->b.rd_to_miss = (tmp + cl + cl - (bl >> 1));

	tmp = ((DDR3_TWR * nmhz + 999) / 1000);
	dmc->p_ctl_timing->twr = tmp & 0x1F;
	if (tmp < 9) {
		tmp = tmp - 4;
	} else {
		tmp += (tmp & 0x1) ? 1 : 0;
		tmp = tmp >> 1;
	}
	bl_tmp = DDR3_BL8;
	dmc->p_phy_timing->mr[0] = bl_tmp | DDR3_CL(cl) | DDR3_WR(tmp);

	tmp = ((DDR3_TWTR * nmhz + (nmhz >> 1) + 999) / 1000);
	tmp = max_t(u32, tmp, (u32)4);
	dmc->p_ctl_timing->twtr = tmp & 0xF;
	dmc->p_phy_timing->dtpr0.b.twtr = tmp;
	dmc->p_noc_timing->b.wr_to_rd = (tmp + cwl);

	tmp = ((DDR3_TXP * nmhz + (nmhz >> 1) + 999) / 1000);
	tmp = max_t(u32, tmp, 3);
	dmc->p_ctl_timing->txp = tmp & 0x7;

	tmp = ((DDR3_TXPDLL * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 10);
	dmc->p_ctl_timing->txpdll = tmp & 0x3F;
	dmc->p_phy_timing->dtpr2.b.txp = tmp;

	tmp = ((DDR3_TZQCS * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 64);
	dmc->p_ctl_timing->tzqcs = tmp & 0x7F;
	dmc->p_ctl_timing->tzqcsi = DDR3_TZQCSI;
	dmc->p_ctl_timing->tdqs = DDR3_TDQS;

	tmp = ((DDR3_TCKSRE * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 5);
	dmc->p_ctl_timing->tcksre = tmp & 0x1F;
	dmc->p_ctl_timing->tcksrx = tmp & 0x1F;
	if (nmhz >= 533)
		tmp = ((DDR3_TCKE_533MHZ * nmhz + 999) / 1000);
	else
		tmp =
			((DDR3_TCKE_400MHZ * nmhz + (nmhz >> 1) +
			  999) / 1000);
	tmp = max_t(u32, tmp, 3);
	dmc->p_ctl_timing->tcke = tmp & 0x7;
	dmc->p_ctl_timing->tckesr = (tmp + 1) & 0xF;
	dmc->p_phy_timing->dtpr2.b.tcke = tmp + 1;

	tmp = ((DDR3_TMOD * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 12);
	dmc->p_ctl_timing->tmod = tmp & 0x1F;
	dmc->p_phy_timing->dtpr1.b.tmod = (tmp - 12);
	dmc->p_ctl_timing->trstl =
		((DDR3_TRSTL * nmhz + 999) / 1000) & 0x7F;

	tmp = ((DDR3_TZQCL * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 256);
	dmc->p_ctl_timing->tzqcl = tmp & 0x3FF;
	dmc->p_ctl_timing->tmrr = 0;
	dmc->p_ctl_timing->tdpd = 0;

	dmc->p_phy_timing->dtpr0.b.tccd = 0;
	dmc->p_phy_timing->dtpr1.b.tdqsck_max = 0;
	/*
	 * tRTODT, 0:ODT may be turned on immediately
	 * after read post-amble
	 * 1:ODT may not be turned on until one clock
	 * after the read post-amble
	 */
	dmc->p_phy_timing->dtpr1.b.trtodt = 1;

	/*
	 * tFAW, 40ns(400MHz 1KB page)
	 * 37.5ns(533MHz 1KB page)
	 * 50ns(400MHz 2KB page)
	 * 50ns(533MHz 2KB page)
	 */
	tmp = (((ddr3_trc_tfaw[ddr_speed_bin] & 0x0ff) * nmhz +
		  999) / 1000);
	dmc->p_phy_timing->dtpr1.b.tfaw = tmp;
	dmc->p_noc_activate->b.faw_bank = 1;
	dmc->p_noc_activate->b.faw = tmp;
	dmc->p_phy_timing->dtpr1.b.taond = 0;
	dmc->p_phy_timing->dtpr2.b.tdllk = DDR3_TDLLK;
	dmc->p_noc_timing->b.burst_len = (bl >> 1);

out:
	return ret;
}

#define LPDDR2_TREFI_3_9_US	(39)	/*unit 100ns*/
#define LPDDR2_TREFI_7_8_US	(78)	/*unit 100ns*/
#define LPDDR2_TMRD		(5)	/*tMRD, (=tMRW), 5 tCK*/
#define LPDDR2_TRFC_8GBIT		(210)	/*ns*/
#define LPDDR2_TRFC_4GBIT		(130)	/*ns*/
#define LPDDR2_TRP_PB_4_BANK	(24)	/*ns*/
#define LPDDR2_TRP_AB_SUB_TRP_PB_4_BANK	(0)	/*ns*/
#define LPDDR2_TRP_PB_8_BANK	(24)	/*ns*/
#define LPDDR2_TRP_AB_SUB_TRP_PB_8_BANK	(3)	/*ns*/
#define LPDDR2_TRTW		(1)	/*tCK register min valid value*/
#define LPDDR2_TRAS		(42)	/*tRAS, max(3tCK,42ns)*/
#define LPDDR2_TRCD		(24)	/*tRCD,15ns(Fast)18ns(Typ)24ns(Slow)*/
#define LPDDR2_TRRD		(10)	/*tRRD, max(2tCK,10ns)*/
#define LPDDR2_TRTP		(7)	/*tRTP, max(2tCK, 7.5ns)*/
#define LPDDR2_TWR		(15)	/*tWR, max(3tCK,15ns)*/
#define LPDDR2_TWTR_GREAT_200MHZ	(7)	/*ns*/
#define LPDDR2_TWTR_LITTLE_200MHZ	(10)	/*ns*/
#define LPDDR2_TXP		(7)	/*tXP, max(2tCK,7.5ns)*/
#define LPDDR2_TXPDLL		(0)
#define LPDDR2_TZQCS		(90)	/*tZQCS, 90ns*/
#define LPDDR2_TZQCSI		(0)
#define LPDDR2_TDQS		(1)
#define LPDDR2_TCKSRE		(1)	/*tCK*/
#define LPDDR2_TCKSRX		(2)	/*tCK*/
#define LPDDR2_TCKE		(3)	/*tCK*/
#define LPDDR2_TMOD		(0)
#define LPDDR2_TRSTL		(0)
#define LPDDR2_TZQCL		(360)	/*tZQCL, 360ns*/
#define LPDDR2_TMRR		(2)	/*tCK*/
#define LPDDR2_TCKESR		(15)	/*tCKESR, max(3tCK,15ns)*/
#define LPDDR2_TDPD_US		(500)	/*us*/
#define LPDDR2_TFAW_GREAT_200MHZ	(50)	/*ns*/
#define LPDDR2_TFAW_LITTLE_200MHZ	(60)	/*ns*/
#define LPDDR2_TDLLK		(2)	/*tCK*/
#define LPDDR2_TDQSCK_MAX	(3)	/*tDQSCKmax,5.5ns*/
#define LPDDR2_TDQSCK_MIN	(0)	/*tDQSCKmin,2.5ns*/
#define LPDDR2_TDQSS		(1)	/*tCK*/
static noinline u32 lpddr2_get_parameter(struct rk3288_dmc *dmc)
{
	u32 tmp, al, bl, bl_tmp, cl, cwl, trp_tmp, trcd_tmp, tras_tmp,
		trtp_tmp, twr_tmp;
	u32 nmhz = dmc->target_freq;
	u32 ddr_capability_per_die = dmc->ddr_capability_per_die;

	dmc->p_ctl_timing->togcnt1u = nmhz;
	dmc->p_ctl_timing->togcnt100n = nmhz / 10;
	dmc->p_ctl_timing->tinit = 200;
	dmc->p_ctl_timing->trsth = 500;

	al = 0;
	bl = 8;

	/*     1066 933 800 667 533 400 333
	 * RL,   8   7   6   5   4   3   3
	 * WL,   4   4   3   2   2   1   1
	 */
	if (nmhz <= 200) {
		cl = 3;
		cwl = 1;
		dmc->p_phy_timing->mr[2] = LPDDR2_RL3_WL1;
	} else if (nmhz <= 266) {
		cl = 4;
		cwl = 2;
		dmc->p_phy_timing->mr[2] = LPDDR2_RL4_WL2;
	} else if (nmhz <= 333) {
		cl = 5;
		cwl = 2;
		dmc->p_phy_timing->mr[2] = LPDDR2_RL5_WL2;
	} else if (nmhz <= 400) {
		cl = 6;
		cwl = 3;
		dmc->p_phy_timing->mr[2] = LPDDR2_RL6_WL3;
	} else if (nmhz <= 466) {
		cl = 7;
		cwl = 4;
		dmc->p_phy_timing->mr[2] = LPDDR2_RL7_WL4;
	} else {
		cl = 8;
		cwl = 4;
		dmc->p_phy_timing->mr[2] = LPDDR2_RL8_WL4;
	}
	dmc->p_phy_timing->mr[3] = LPDDR2_DS_34;
	dmc->p_phy_timing->mr[0] = 0;

	/*
	 * tREFI, average periodic refresh interval,
	 * 15.6us(<256Mb) 7.8us(256Mb-1Gb) 3.9us(2Gb-8Gb)
	 */
	if (ddr_capability_per_die >= 0x10000000)
		dmc->p_ctl_timing->trefi = LPDDR2_TREFI_3_9_US;
	else
		dmc->p_ctl_timing->trefi = LPDDR2_TREFI_7_8_US;
	dmc->p_ctl_timing->tmrd = LPDDR2_TMRD & 0x7;
	dmc->p_phy_timing->dtpr0.b.tmrd = 3;
	/* tRFC, 90ns(<=512Mb) 130ns(1Gb-4Gb) 210ns(8Gb) */
	if (ddr_capability_per_die >= 0x40000000) {
		dmc->p_ctl_timing->trfc =
			(LPDDR2_TRFC_8GBIT * nmhz + 999) / 1000;
		dmc->p_phy_timing->dtpr1.b.trfc =
			((LPDDR2_TRFC_8GBIT * nmhz + 999) / 1000);
		tmp = (((LPDDR2_TRFC_8GBIT + 10) * nmhz + 999) / 1000);
	} else {
		dmc->p_ctl_timing->trfc =
			(LPDDR2_TRFC_4GBIT * nmhz + 999) / 1000;
		dmc->p_phy_timing->dtpr1.b.trfc =
			((LPDDR2_TRFC_4GBIT * nmhz + 999) / 1000);
		tmp = (((LPDDR2_TRFC_4GBIT + 10) * nmhz + 999) / 1000);
	}
	tmp = max_t(u32, tmp, 2);
	dmc->p_ctl_timing->texsr = tmp & 0x3FF;
	dmc->p_phy_timing->dtpr2.b.txs = tmp;

	/*
	 * tRP, max(3tCK, 4-bank:15ns(Fast) 18ns(Typ) 24ns(Slow),
	 *  8-bank:18ns(Fast) 21ns(Typ) 27ns(Slow))
	 */
	trp_tmp = ((LPDDR2_TRP_PB_8_BANK * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 3);
	dmc->p_ctl_timing->trp =
		((((LPDDR2_TRP_AB_SUB_TRP_PB_8_BANK * nmhz +
		999) / 1000) & 0x3) << 16) | (trp_tmp & 0xF);
	dmc->p_phy_timing->dtpr0.b.trp = trp_tmp;

	tras_tmp = ((LPDDR2_TRAS * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 3);
	dmc->p_ctl_timing->tras = (tras_tmp & 0x3F);
	dmc->p_phy_timing->dtpr0.b.tras = tras_tmp;

	trcd_tmp = ((LPDDR2_TRCD * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 3);
	dmc->p_ctl_timing->trcd = (trcd_tmp & 0xF);
	dmc->p_phy_timing->dtpr0.b.trcd = trcd_tmp;

	trtp_tmp = ((LPDDR2_TRTP * nmhz + (nmhz >> 1) + 999) / 1000);
	tmp = max_t(u32, tmp, 2);
	dmc->p_ctl_timing->trtp = trtp_tmp & 0xF;
	dmc->p_phy_timing->dtpr0.b.trtp = trtp_tmp;

	twr_tmp = ((LPDDR2_TWR * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 3);
	dmc->p_ctl_timing->twr = twr_tmp & 0x1F;
	bl_tmp = (bl == 16) ? LPDDR2_BL16 :
				((bl == 8) ? LPDDR2_BL8 : LPDDR2_BL4);
	dmc->p_phy_timing->mr[1] = bl_tmp | LPDDR2_N_WR(twr_tmp);

	dmc->p_noc_timing->b.wr_to_miss = (cwl + twr_tmp + trp_tmp + trcd_tmp);
	dmc->p_noc_timing->b.rd_to_miss =
		(trtp_tmp + trp_tmp + trcd_tmp - (bl >> 1));
	dmc->p_ctl_timing->trc = ((tras_tmp + trp_tmp) & 0x3F);
	dmc->p_noc_timing->b.act_to_act = (tras_tmp + trp_tmp);
	dmc->p_phy_timing->dtpr0.b.trc = (tras_tmp + trp_tmp);

	dmc->p_ctl_timing->trtw = (cl + 2 - cwl);
	dmc->p_phy_timing->dtpr1.b.trtw = 0;
	dmc->p_noc_timing->b.rd_to_wr = (cl + 2 - cwl);
	dmc->p_ctl_timing->tal = al;
	dmc->p_ctl_timing->tcl = cl;
	dmc->p_ctl_timing->tcwl = cwl;

	tmp = ((LPDDR2_TRRD * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 2);
	dmc->p_ctl_timing->trrd = (tmp & 0xF);
	dmc->p_phy_timing->dtpr0.b.trrd = tmp;
	dmc->p_noc_activate->b.rrd = tmp;

	/* tWTR, max(2tCK, 7.5ns(533-266MHz)  10ns(200-166MHz)) */
	if (nmhz > 200)
		tmp = ((LPDDR2_TWTR_GREAT_200MHZ * nmhz + (nmhz >> 1) +
			  999) / 1000);
	else
		tmp = ((LPDDR2_TWTR_LITTLE_200MHZ * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 2);
	dmc->p_ctl_timing->twtr = tmp & 0xF;
	dmc->p_phy_timing->dtpr0.b.twtr = tmp;
	dmc->p_noc_timing->b.wr_to_rd = (cwl + tmp);

	tmp = ((LPDDR2_TXP * nmhz + (nmhz >> 1) + 999) / 1000);
	tmp = max_t(u32, tmp, 2);
	dmc->p_ctl_timing->txp = tmp & 0x7;
	dmc->p_phy_timing->dtpr2.b.txp = tmp;
	dmc->p_ctl_timing->txpdll = LPDDR2_TXPDLL;
	dmc->p_ctl_timing->tzqcs =
		((LPDDR2_TZQCS * nmhz + 999) / 1000) & 0x7F;
	dmc->p_ctl_timing->tzqcsi = LPDDR2_TZQCSI;
	dmc->p_ctl_timing->tdqs = LPDDR2_TDQS;
	dmc->p_ctl_timing->tcksre = LPDDR2_TCKSRE;
	dmc->p_ctl_timing->tcksrx = LPDDR2_TCKSRX;
	dmc->p_ctl_timing->tcke = LPDDR2_TCKE;
	dmc->p_phy_timing->dtpr2.b.tcke = LPDDR2_TCKE;
	dmc->p_ctl_timing->tmod = LPDDR2_TMOD;
	dmc->p_phy_timing->dtpr1.b.tmod = LPDDR2_TMOD;
	dmc->p_ctl_timing->trstl = LPDDR2_TRSTL;
	dmc->p_ctl_timing->tzqcl =
		((LPDDR2_TZQCL * nmhz + 999) / 1000) & 0x3FF;
	dmc->p_ctl_timing->tmrr = LPDDR2_TMRR;

	tmp = ((LPDDR2_TCKESR * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 3);
	dmc->p_ctl_timing->tckesr = tmp & 0xF;
	dmc->p_ctl_timing->tdpd = LPDDR2_TDPD_US;
	dmc->p_phy_timing->dtpr0.b.tccd = 0;
	dmc->p_phy_timing->dtpr1.b.tdqsck_max = LPDDR2_TDQSCK_MAX;
	dmc->p_phy_timing->dtpr1.b.tdqsck = LPDDR2_TDQSCK_MIN;
	/*
	 * tRTODT, 0:ODT may be turned on immediately after
	 *		read post-amble
	 *	1:ODT may not be turned on until one clock after
	 *		the read post-amble
	*/
	dmc->p_phy_timing->dtpr1.b.trtodt = 1;
	/* tFAW,max(8tCK, 50ns(200-533MHz)	60ns(166MHz)) */
	if (nmhz >= 200)
		tmp = ((LPDDR2_TFAW_GREAT_200MHZ * nmhz + 999) / 1000);
	else
		tmp = ((LPDDR2_TFAW_LITTLE_200MHZ * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 8);
	dmc->p_phy_timing->dtpr1.b.tfaw = tmp;
	dmc->p_noc_activate->b.faw_bank = 1;
	dmc->p_noc_activate->b.faw = tmp;
	dmc->p_phy_timing->dtpr1.b.taond = 0;
	dmc->p_phy_timing->dtpr2.b.tdllk = LPDDR2_TDLLK;
	dmc->p_noc_timing->b.burst_len = (bl >> 1);

	return 0;
}

#define LPDDR3_TREFI_3_9_US	(39) /*unit 100ns*/
#define LPDDR3_TMRD		(10) /*tMRD, (=tMRW), 10 tCK*/
#define LPDDR3_TRFC_8GBIT		(210)	/*tRFC, 130ns(4Gb) 210ns(>4Gb)*/
#define LPDDR3_TRFC_4GBIT		(130)	/*ns*/
#define LPDDR3_TRP_PB_8_BANK	(24)	/*tRP, 18ns(Fast) 21ns(Typ) 27ns(Slow)*/
#define LPDDR3_TRP_AB_SUB_TRP_PB_8_BANK	(3) /*ns*/
#define LPDDR3_TRTW		(1)	/*tCK register min valid value*/
#define LPDDR3_TRAS		(42)	/*tRAS, max(3tCK,42ns)*/
#define LPDDR3_TRCD		(24)	/*tRCD,15ns(Fast)18ns(Typ)24ns(Slow)*/
#define LPDDR3_TRRD		(10)	/*tRRD, max(2tCK,10ns)*/
#define LPDDR3_TRTP		(7)	/*tRTP, max(4tCK, 7.5ns)*/
#define LPDDR3_TWR		(15)	/*tWR, max(4tCK,15ns)*/
#define LPDDR3_TWTR		(7)	/*tWTR, max(4tCK, 7.5ns)*/
#define LPDDR3_TXP		(7)	/*tXP, max(3tCK,7.5ns)*/
#define LPDDR3_TXPDLL		(0)
#define LPDDR3_TZQCS		(90)	/*tZQCS, 90ns*/
#define LPDDR3_TZQCSI		(0)
#define LPDDR3_TDQS		(1)
#define LPDDR3_TCKSRE		(2)	/*tCKSRE=tCPDED, 2 tCK*/
#define LPDDR3_TCKSRX		(2)	/*tCKSRX, 2 tCK*/
#define LPDDR3_TCKE		(3)	/*tCKE, (max 7.5ns,3 tCK)*/
#define LPDDR3_TMOD		(0)
#define LPDDR3_TRSTL		(0)
#define LPDDR3_TZQCL		(360)	/*tZQCL, 360ns*/
#define LPDDR3_TMRR		(4)	/*tMRR, 4 tCK*/
#define LPDDR3_TCKESR		(15)	/*tCKESR, max(3tCK,15ns)*/
#define LPDDR3_TDPD_US		(500)	/*tDPD, 500us*/
#define LPDDR3_TFAW		(50)	/*tFAW,max(8tCK, 50ns)*/
#define LPDDR3_TDLLK		(2)	/*tCK*/
#define LPDDR3_TDQSCK_MAX	(3)	/*tDQSCKmax,5.5ns*/
#define LPDDR3_TDQSCK_MIN	(0)	/*tDQSCKmin,2.5ns*/
#define LPDDR3_TDQSS		(1)	/*tCK*/
static noinline u32 lpddr3_get_parameter(struct rk3288_dmc *dmc)
{
	u32 tmp, al, bl, bl_tmp, cl, cwl, trp_tmp, trcd_tmp, tras_tmp,
		trtp_tmp, twr_tmp;
	u32 nmhz = dmc->target_freq;
	u32 ddr_capability_per_die = dmc->ddr_capability_per_die;

	dmc->p_ctl_timing->togcnt1u = nmhz;
	dmc->p_ctl_timing->togcnt100n = nmhz / 10;
	dmc->p_ctl_timing->tinit = 200;
	dmc->p_ctl_timing->trsth = 500;

	al = 0;
	bl = 8;

	/* Only support Write Latency Set A here
	 *     1066 933 800 733 667 600 533 400 166
	 * RL,	16  14  12  11  10  9	 8   6   3
	 * WL,	 8  8   6    6   6  5    4   3   1
	 */
	if (nmhz <= 166) {
		cl = 3;
		cwl = 1;
		dmc->p_phy_timing->mr[2] = LPDDR3_RL3_WL1;
	} else if (nmhz <= 400) {
		cl = 6;
		cwl = 3;
		dmc->p_phy_timing->mr[2] = LPDDR3_RL6_WL3;
	} else if (nmhz <= 533) {
		cl = 8;
		cwl = 4;
		dmc->p_phy_timing->mr[2] = LPDDR3_RL8_WL4;
	} else if (nmhz <= 600) {
		cl = 9;
		cwl = 5;
		dmc->p_phy_timing->mr[2] = LPDDR3_RL9_WL5;
	} else if (nmhz <= 667) {
		cl = 10;
		cwl = 6;
		dmc->p_phy_timing->mr[2] = LPDDR3_RL10_WL6;
	} else if (nmhz <= 733) {
		cl = 11;
		cwl = 6;
		dmc->p_phy_timing->mr[2] = LPDDR3_RL11_WL6;
	} else if (nmhz <= 800) {
		cl = 12;
		cwl = 6;
		dmc->p_phy_timing->mr[2] = LPDDR3_RL12_WL6;
	} else if (nmhz <= 933) {
		cl = 14;
		cwl = 8;
		dmc->p_phy_timing->mr[2] = LPDDR3_RL14_WL8;
	} else {
		cl = 16;
		cwl = 8;
		dmc->p_phy_timing->mr[2] = LPDDR3_RL16_WL8;
	}

	dmc->p_phy_timing->mr[3] = LPDDR3_DS_34;

	if (nmhz <= dmc->oftimings->odt_disable_freq)
		dmc->p_phy_timing->mr11 = LPDDR3_ODT_DIS;
	else
		dmc->p_phy_timing->mr11 = LPDDR3_ODT_240;

	dmc->p_phy_timing->mr[0] = 0;

	/* tREFI, average periodic refresh interval, 3.9us(4Gb-16Gb) */
	dmc->p_ctl_timing->trefi = LPDDR3_TREFI_3_9_US;
	dmc->p_ctl_timing->tmrd = LPDDR3_TMRD & 0x7;
	dmc->p_phy_timing->dtpr0.b.tmrd = 3;
	if (ddr_capability_per_die > 0x20000000) {
		dmc->p_ctl_timing->trfc =
			(LPDDR3_TRFC_8GBIT * nmhz + 999) / 1000;
		dmc->p_phy_timing->dtpr1.b.trfc =
			((LPDDR3_TRFC_8GBIT * nmhz + 999) / 1000);
		tmp = (((LPDDR3_TRFC_8GBIT + 10) * nmhz + 999) / 1000);
	} else {
		dmc->p_ctl_timing->trfc =
			(LPDDR3_TRFC_4GBIT * nmhz + 999) / 1000;
		dmc->p_phy_timing->dtpr1.b.trfc =
			((LPDDR3_TRFC_4GBIT * nmhz + 999) / 1000);
		tmp = (((LPDDR3_TRFC_4GBIT + 10) * nmhz + 999) / 1000);
	}
	tmp = max_t(u32, tmp, 2);
	dmc->p_ctl_timing->texsr = tmp & 0x3FF;
	dmc->p_phy_timing->dtpr2.b.txs = tmp;

	trp_tmp = ((LPDDR3_TRP_PB_8_BANK * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 3);
	dmc->p_ctl_timing->trp =
		((((LPDDR3_TRP_AB_SUB_TRP_PB_8_BANK * nmhz +
		999) / 1000) & 0x3) << 16) | (trp_tmp & 0xF);
	dmc->p_phy_timing->dtpr0.b.trp = trp_tmp;

	tras_tmp = ((LPDDR3_TRAS * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 3);
	dmc->p_ctl_timing->tras = (tras_tmp & 0x3F);
	dmc->p_phy_timing->dtpr0.b.tras = tras_tmp;

	trcd_tmp = ((LPDDR3_TRCD * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 3);
	dmc->p_ctl_timing->trcd = (trcd_tmp & 0xF);
	dmc->p_phy_timing->dtpr0.b.trcd = trcd_tmp;

	trtp_tmp = ((LPDDR3_TRTP * nmhz + (nmhz >> 1) + 999) / 1000);
	tmp = max_t(u32, tmp, 4);
	dmc->p_ctl_timing->trtp = trtp_tmp & 0xF;
	dmc->p_phy_timing->dtpr0.b.trtp = trtp_tmp;

	twr_tmp = ((LPDDR3_TWR * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 4);
	dmc->p_ctl_timing->twr = twr_tmp & 0x1F;

	bl_tmp = LPDDR3_BL8;
	dmc->p_phy_timing->mr[1] = bl_tmp | LPDDR2_N_WR(twr_tmp);
	dmc->p_noc_timing->b.wr_to_miss = (cwl + twr_tmp + trp_tmp + trcd_tmp);
	dmc->p_noc_timing->b.rd_to_miss =
		(trtp_tmp + trp_tmp + trcd_tmp - (bl >> 1));
	dmc->p_ctl_timing->trc = ((tras_tmp + trp_tmp) & 0x3F);
	dmc->p_noc_timing->b.act_to_act = (tras_tmp + trp_tmp);
	dmc->p_phy_timing->dtpr0.b.trc = (tras_tmp + trp_tmp);
	dmc->p_ctl_timing->trtw = (cl + 2 - cwl);
	dmc->p_phy_timing->dtpr1.b.trtw = 0;
	dmc->p_noc_timing->b.rd_to_wr = (cl + 2 - cwl);
	dmc->p_ctl_timing->tal = al;
	dmc->p_ctl_timing->tcl = cl;
	dmc->p_ctl_timing->tcwl = cwl;

	tmp = ((LPDDR3_TRRD * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 2);
	dmc->p_ctl_timing->trrd = (tmp & 0xF);
	dmc->p_phy_timing->dtpr0.b.trrd = tmp;
	dmc->p_noc_activate->b.rrd = tmp;

	tmp = ((LPDDR3_TWTR * nmhz + (nmhz >> 1) + 999) / 1000);
	tmp = max_t(u32, tmp, 4);
	dmc->p_ctl_timing->twtr = tmp & 0xF;
	dmc->p_phy_timing->dtpr0.b.twtr = tmp;
	dmc->p_noc_timing->b.wr_to_rd = (cwl + tmp);

	tmp = ((LPDDR3_TXP * nmhz + (nmhz >> 1) + 999) / 1000);
	tmp = max_t(u32, tmp, 3);
	dmc->p_ctl_timing->txp = tmp & 0x7;
	dmc->p_phy_timing->dtpr2.b.txp = tmp;
	dmc->p_ctl_timing->txpdll = LPDDR3_TXPDLL;
	dmc->p_ctl_timing->tzqcs =
		((LPDDR3_TZQCS * nmhz + 999) / 1000) & 0x7F;
	dmc->p_ctl_timing->tzqcsi = LPDDR3_TZQCSI;
	dmc->p_ctl_timing->tdqs = LPDDR3_TDQS;
	dmc->p_ctl_timing->tcksre = LPDDR3_TCKSRE;
	dmc->p_ctl_timing->tcksrx = LPDDR3_TCKSRX;

	tmp = ((7 * nmhz + (nmhz >> 1) + 999) / 1000);
	tmp = max_t(u32, tmp, LPDDR3_TCKE);
	dmc->p_ctl_timing->tcke = tmp;
	dmc->p_phy_timing->dtpr2.b.tcke = tmp;
	dmc->p_ctl_timing->tmod = LPDDR3_TMOD;
	dmc->p_phy_timing->dtpr1.b.tmod = LPDDR3_TMOD;
	dmc->p_ctl_timing->trstl = LPDDR3_TRSTL;
	dmc->p_ctl_timing->tzqcl =
		((LPDDR3_TZQCL * nmhz + 999) / 1000) & 0x3FF;
	dmc->p_ctl_timing->tmrr = LPDDR3_TMRR;

	tmp = ((LPDDR3_TCKESR * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 3);
	dmc->p_ctl_timing->tckesr = tmp & 0xF;
	dmc->p_ctl_timing->tdpd = LPDDR3_TDPD_US;

	dmc->p_phy_timing->dtpr0.b.tccd = 0;
	dmc->p_phy_timing->dtpr1.b.tdqsck_max = LPDDR3_TDQSCK_MAX;
	dmc->p_phy_timing->dtpr1.b.tdqsck = LPDDR3_TDQSCK_MIN;
	/*
	 * tRTODT, 0:ODT may be turned on immediately after
	 *			 read post-amble
	 *		   1:ODT may not be turned on until one clock
	 *			 after the read post-amble
	 */
	dmc->p_phy_timing->dtpr1.b.trtodt = 1;

	tmp = ((LPDDR3_TFAW * nmhz + 999) / 1000);
	tmp = max_t(u32, tmp, 8);
	dmc->p_phy_timing->dtpr1.b.tfaw = tmp;
	dmc->p_noc_activate->b.faw_bank = 1;
	dmc->p_noc_activate->b.faw = tmp;
	dmc->p_phy_timing->dtpr1.b.taond = 0;
	dmc->p_phy_timing->dtpr2.b.tdllk = LPDDR3_TDLLK;
	dmc->p_noc_timing->b.burst_len = (bl >> 1);

	return 0;
}

static int rk3288_dmc_load_timings_from_dt(struct rk3288_dmc *dmc,
					   struct device_node *node)
{
	int ret = 0;
	u32 tmp;

	dmc->oftimings =
	    devm_kzalloc(&dmc->pdev->dev, sizeof(struct dmc_oftiming),
			 GFP_KERNEL);
	if (!dmc->oftimings)
		return -ENOMEM;

	ret |=
	    of_property_read_u32(node, "rockchip,odt-disable-freq", &tmp);
	dmc->oftimings->odt_disable_freq = tmp / 1000000;
	ret |=
	    of_property_read_u32(node, "rockchip,dll-disable-freq", &tmp);
	dmc->oftimings->dll_disable_freq = tmp / 1000000;
	ret |= of_property_read_u32(node, "rockchip,sr-enable-freq", &tmp);
	dmc->oftimings->sr_enable_freq = tmp / 1000000;
	ret |= of_property_read_u32(node, "rockchip,pd-enable-freq", &tmp);
	dmc->oftimings->pd_enable_freq = tmp / 1000000;
	ret |=
	    of_property_read_u32(node, "rockchip,auto-self-refresh-cnt", &tmp);
	dmc->oftimings->sr_cnt = tmp;
	ret |= of_property_read_u32(node, "rockchip,auto-power-down-cnt", &tmp);
	dmc->oftimings->pd_cnt = tmp;
	ret |= of_property_read_u32(node, "rockchip,ddr-speed-bin", &tmp);
	dmc->oftimings->ddr_speed_bin = tmp;
	ret |= of_property_read_u32(node, "rockchip,trcd", &tmp);
	dmc->oftimings->trcd = tmp;
	ret |= of_property_read_u32(node, "rockchip,trp", &tmp);
	dmc->oftimings->trp = tmp;
	if (ret) {
		devm_kfree(&dmc->pdev->dev, dmc->oftimings);
		dev_err(&dmc->pdev->dev, "%s:load timings from dts fail %d\n",
			__func__, ret);
	}

	return 0;
}

#define CLKSEL_DDR_CLK_PLL_SRC_SHIFT 0x2
#define CLKSEL_DDR_CLK_PLL_SRC_MASK 0x3
#define CLKSEL_DDR_CLK_PLL_DIV_SHIFT 0x0
#define CLKSEL_DDR_CLK_PLL_DIV_MASK 0x3

#define PAUSE_CPU_STACK_SIZE  (64)

static const u32 cpu_stack_idx[4][4] = {
	{3, 0, 1, 2},
	{2, 3, 0, 1},
	{2, 1, 3, 0},
	{0, 1, 2, 3},
};

static void pause_cpu(void *info)
{
	struct rk3288_dmc *dmc = (struct rk3288_dmc *)info;
	unsigned int cpu = raw_smp_processor_id();
	struct rockchip_dmc_sram_params *params =
		(struct rockchip_dmc_sram_params *)(dmc->sram);

	call_with_stack(params->pause_cpu_in_sram,
			(void *)cpu,
			(void *)(dmc->sram_stack -
				 cpu_stack_idx[params->get_major_cpu()][cpu] *
				 PAUSE_CPU_STACK_SIZE));
}

static void dmc_set_rate(struct rk3288_dmc *dmc)
{
	struct rockchip_dmc_sram_params *params =
		(struct rockchip_dmc_sram_params *)(dmc->sram);

	flush_tlb_all();
	isb();
	call_with_stack(params->dmc_set_rate_in_sram,
			(void *)dmc,
			(void *)(dmc->sram_stack - (3 * PAUSE_CPU_STACK_SIZE)));
}

static int rk3288_dmc_vblank_notifier(struct notifier_block *nb,
					  unsigned long event, void *data)
{
	struct rk3288_dmc *dmc =
	    container_of(nb, struct rk3288_dmc, vblank_notifier_block);
	unsigned long flags;

	spin_lock_irqsave(&dmc->set_rate_lock, flags);
	if (dmc->vblank_completion) {
		complete(dmc->vblank_completion);
		dmc->vblank_completion = NULL;
	}
	spin_unlock_irqrestore(&dmc->set_rate_lock, flags);

	return NOTIFY_DONE;
}

#define LPJ_100MHZ  999456UL

static u32 dmc_set_rate_single_cpu(struct rk3288_dmc *dmc)
{
	DECLARE_COMPLETION_ONSTACK(done);
	int timeout = 0;
	u64 timeout_ns, now_ns;
	unsigned int this_cpu;
	unsigned int cpu;
	struct rockchip_dmc_sram_params *params =
		(struct rockchip_dmc_sram_params *)(dmc->sram);

	/*We get arm frequency in single cpu mode,
	 *to avoid another cpu from change arm frequency after or at the point
	 */
	dmc->loops_per_us = LPJ_100MHZ * (clk_get_rate(dmc->armclk)/1000000) /
			    1000000;

	cpu_maps_update_begin();
	spin_lock_irq(&dmc->set_rate_lock);
	dmc->vblank_completion = &done;
	spin_unlock_irq(&dmc->set_rate_lock);
	/* We're on one cpu and we need to guard against a
	 *hardware interrupt. */
	if (!wait_for_completion_timeout(&done, msecs_to_jiffies(50))) {
		/* XXX: test only, change this to actually sync with display
		 * state.*/
		spin_lock_irq(&dmc->set_rate_lock);
		if (dmc->vblank_completion)
			dmc->vblank_completion = NULL;
		spin_unlock_irq(&dmc->set_rate_lock);
	}

	local_bh_disable();
	this_cpu = smp_processor_id();
	params->set_major_cpu(this_cpu);
	params->set_major_cpu_paused(this_cpu, true);
	smp_call_function((smp_call_func_t)pause_cpu, (void *)dmc, 0);

	timeout_ns = ktime_to_ns(ktime_add_ns(ktime_get(), NSEC_PER_SEC));
	for_each_online_cpu(cpu) {
		if (cpu == this_cpu)
			continue;
		now_ns = ktime_to_ns(ktime_get());
		while (!params->is_cpuX_paused(cpu) && (now_ns < timeout_ns))
			;
		if (now_ns >= timeout_ns)
			timeout = 1;
		if (timeout) {
			dev_err(dmc->dev, "pause cpu %d timeout\n", cpu);
			params->set_major_cpu_paused(this_cpu, false);
			local_bh_enable();
			cpu_maps_update_done();
			return -EPERM;
		}
	}

	spin_lock_irq(&dmc->set_rate_lock);
	dmc_set_rate(dmc);
	spin_unlock_irq(&dmc->set_rate_lock);
	params->set_major_cpu_paused(this_cpu, false);
	local_bh_enable();
	cpu_maps_update_done();

	return 0;
}

static int ddr_change_freq(struct rk3288_dmc *dmc)
{
	int ret;
	unsigned long cpufreq_min_val, cpufreq_max_val;

	/*ddr get parameter*/
	if (dmc->ddr_type == DDR3) {
		ddr3_get_parameter(dmc);
	} else if (dmc->ddr_type == LPDDR2) {
		lpddr2_get_parameter(dmc);
	} else if (dmc->ddr_type == LPDDR3) {
		lpddr3_get_parameter(dmc);
	} else {
		ret = dmc->cur_freq;
		goto out;
	}

	/*set cpu frequency to maximum*/
	dmc_cpufreq_apply_get_limit(&cpufreq_min_val, &cpufreq_max_val);
	dmc->cpufreq_notify_device->cpufreq_val = cpufreq_max_val;
	dmc_cpufreq_apply_set_min(dmc);

	ret = dmc_set_rate_single_cpu(dmc);

	/*retore cpu frequency apply minimum*/
	dmc->cpufreq_notify_device->cpufreq_val = cpufreq_min_val;
	dmc_cpufreq_apply_set_min(dmc);

out:
	return ret;
}

/* * * * * * * * * * * * * * * * * * * * * * * * * *
 * Common clock framework callback implementations *
 * * * * * * * * * * * * * * * * * * * * * * * * * */
unsigned long rk3288_dmc_dpllddr_recalc_rate(struct clk_hw *hw,
					     unsigned long parent_rate)
{
	struct rk3288_dmc *dmc =
	    container_of(hw, struct rk3288_dmc, dpllddr_hw);
	u32 val;
	u32 div;
	/* dpllddr_set_rate have change DPLL,need recalc parent rate */
	u32 dpll_con0, dpll_con1;
	u32 nf24, nrod, ret;

	dpll_con1 = readl(dmc->cru + 0x0014);
	dpll_con0 = readl(dmc->cru + 0x0010);

	nf24 = 24 * ((dpll_con1 & 0xffff) + 1);
	nrod = (((dpll_con0 >> 8) & 0x3f) + 1) * ((dpll_con0 & 0x3f) + 1);
	ret = nf24;
	do_div(ret, nrod);
	parent_rate = ret * 1000000;

	val = readl(dmc->cru + 0xC8);
	ret =
	    (val >> CLKSEL_DDR_CLK_PLL_SRC_SHIFT) & CLKSEL_DDR_CLK_PLL_SRC_MASK;

	if (ret == 0)
		div = 1;
	else if (ret == 1)
		div = 2;
	else if (ret == 3)
		div = 4;
	else
		return -EPERM;

	return parent_rate / div;
}

long rk3288_dmc_dpllddr_round_rate(struct clk_hw *hw, unsigned long rate,
				   unsigned long *parent_rate)
{
	u32 clkod;
	u32 clkr;
	u32 clkf;
	struct rk3288_dmc *dmc =
	    container_of(hw, struct rk3288_dmc, dpllddr_hw);

	if ((rate / 1000000) <= 150)
		clkod = 8;
	else if ((rate / 1000000) <= 200)
		clkod = 6;
	else if ((rate / 1000000) <= 300)
		clkod = 4;
	else if ((rate / 1000000) <= 600)
		clkod = 2;
	else
		clkod = 1;

	clkr = 1;
	clkf = ((rate / 1000000) * clkr * clkod) / 24;

	dmc->clkod = clkod;
	dmc->clkr = clkr;
	dmc->clkf = clkf;
	return (24 * clkf * 1000000) / (clkr * clkod);
}

int rk3288_dmc_dpllddr_set_rate(struct clk_hw *hw, unsigned long rate,
				unsigned long parent_rate)
{
	struct rk3288_dmc *dmc =
	    container_of(hw, struct rk3288_dmc, dpllddr_hw);
	u32 ret;

	dmc->target_freq =
		rk3288_dmc_dpllddr_round_rate(hw, rate, &parent_rate)/1000000;

	ret = ddr_change_freq(dmc);
	if (ret) {
		dev_err(dmc->dev, "%s: failed to ddr_change_freq\n", __func__);
		return ret;
	}

	return 0;
}

u8 rk3288_dmc_dpllddr_get_parent(struct clk_hw *hw)
{
	struct rk3288_dmc *dmc =
	    container_of(hw, struct rk3288_dmc, dpllddr_hw);
	u32 val;

	val = readl(dmc->cru + 0xC8);

	return (val >> CLKSEL_DDR_CLK_PLL_DIV_SHIFT) &
	    CLKSEL_DDR_CLK_PLL_DIV_MASK;
}

const char *dmc_parent_clk_names[] = {
	"dpll",
	"gpll"
};

const struct clk_ops rk3288_dmc_dpllddr_ops = {
	.recalc_rate = rk3288_dmc_dpllddr_recalc_rate,
	.round_rate = rk3288_dmc_dpllddr_round_rate,
	.set_rate = rk3288_dmc_dpllddr_set_rate,
	.get_parent = rk3288_dmc_dpllddr_get_parent,
};

static int rk3288_dmc_dpllddr_notifier_cb(struct notifier_block *nb,
					  unsigned long event, void *data)
{
	u32 ret = 0;

	return notifier_from_errno(ret);
}

/*data in two channel even use max stride*/
static __attribute__((aligned(4096)))
u32 dmc_data_training_buf[32 + 8192 / 4];
struct stride_info_tag {
	u32 size;
	u32 half_cap;
};

static const struct stride_info_tag stride_info[] = {
	{0x10000000, 0x10000000},	/* 256MB */
	{0x20000000, 0x20000000},	/* 512MB */
	{0x40000000, 0x40000000},	/* 1GB */
	{0x80000000, 0x80000000},	/* 2GB */

	{128, 0x20000000},
	{256, 0x20000000},
	{512, 0x20000000},
	{4096, 0x20000000},

	{128, 0x40000000},
	{256, 0x40000000},
	{512, 0x40000000},
	{4096, 0x40000000},

	{128, 0x80000000},
	{256, 0x80000000},
	{512, 0x80000000},
	{4096, 0x80000000},

	{128, 0x60000000},
	{256, 0x60000000},
	{512, 0x60000000},
	{4096, 0x60000000},

	{0, 0x20000000},
	{0, 0x40000000},
	{0, 0x80000000},
	{0, 0x80000000},	/* 4GB */

	{0, 0},			/*reserved */
	{0, 0},			/*reserved */

	{0, 0},
	{128, 0},
};

static const uint16_t ddr_cfg_2_rbc[] = {
	/****************************
	* [8:7]  bank(n:n bit bank)
	* [6:4]  row(12+n)
	* [3:2]  bank(n:n bit bank)
	* [1:0]  col(9+n)
	****************************/
	/*all config have (13col,3bank,16row,1cs)*/
	/*bank,  row,   bank, col          col bank row(32bit)*/
	((3 << 7) | (3 << 4) | (0 << 2) | 2),	/* 0     11   8   15*/
	((0 << 7) | (1 << 4) | (3 << 2) | 1),	/* 1     10   8   13*/
	((0 << 7) | (2 << 4) | (3 << 2) | 1),	/* 2     10   8   14*/
	((0 << 7) | (3 << 4) | (3 << 2) | 1),	/* 3     10   8   15*/
	((0 << 7) | (4 << 4) | (3 << 2) | 1),	/* 4     10   8   16*/
	((0 << 7) | (1 << 4) | (3 << 2) | 2),	/* 5     11   8   13*/
	((0 << 7) | (2 << 4) | (3 << 2) | 2),	/* 6     11   8   14*/
	((0 << 7) | (3 << 4) | (3 << 2) | 2),	/* 7     11   8   15*/
	((0 << 7) | (1 << 4) | (3 << 2) | 0),	/* 8     9    8   13*/
	((0 << 7) | (2 << 4) | (3 << 2) | 0),	/* 9     9    8   14*/
	((0 << 7) | (3 << 4) | (3 << 2) | 0),	/* 10    9    8   15*/
	((0 << 7) | (2 << 4) | (2 << 2) | 0),	/* 11    9    4   14*/
	((0 << 7) | (1 << 4) | (2 << 2) | 1),	/* 12    10   4   13*/
	((0 << 7) | (0 << 4) | (2 << 2) | 2),	/* 13    11   4   12*/
	((3 << 7) | (4 << 4) | (0 << 2) | 1),	/* 14    10   8   16*/
	((0 << 7) | (4 << 4) | (3 << 2) | 2),	/* 15    11   8   16*/
};

void dmc_get_buf_channel_addr(struct rk3288_dmc *dmc, u32 *p_ch_addr)
{
	u32 addr;
	u32 stride;
	u32 stride_size;
	u32 stride_half_cap;
	u32 soc_addr[2];

	/*caculate aglined physical address */
	addr = __pa((unsigned long)dmc_data_training_buf);
	if (addr & 0x3F) {
		/*64byte align need */
		addr += (64 - (addr & 0x3F));
	}

	/*addr -= DRAM_PHYS;*/
	if (dmc->channel_num == 1) {
		p_ch_addr[0] = addr;
		p_ch_addr[1] = addr;
		return;
	}

	/*find stride info */
	stride = readl_relaxed(dmc->sgrf + 0x8) & 0x1F;
	stride_size = stride_info[stride].size;
	stride_half_cap = stride_info[stride].half_cap;
	dev_info(&dmc->pdev->dev, "stride=%d, size=%d, stride_half_cap=%x\n",
		 stride, stride_size, stride_half_cap);
	/*get soc addr */
	if (addr & stride_size) {
		/*odd stride size */
		soc_addr[0] = addr + stride_size;
		soc_addr[1] = addr;
	} else {
		soc_addr[0] = addr;
		soc_addr[1] = addr + stride_size;
	}
	dev_info(&dmc->pdev->dev, "socAddr[0]=0x%x, soc_addr[1]=0x%x\n",
		 soc_addr[0], soc_addr[1]);
	/*3GB stride */
	if ((stride >= 0x10) && (stride <= 0x13)) {
		/*conver to ch addr */
		if (addr < 0x40000000) {
			p_ch_addr[0] = soc_addr[0];
			p_ch_addr[1] = soc_addr[1] - stride_size;
		} else if (addr < 0x80000000) {
			p_ch_addr[0] = soc_addr[0] - 0x40000000 + stride_size;
			p_ch_addr[1] = soc_addr[1] - 0x40000000;
		} else if (addr < 0xA0000000) {
			p_ch_addr[0] = soc_addr[0] - 0x40000000;
			p_ch_addr[1] = soc_addr[1] - 0x40000000 - stride_size;
		} else {
			p_ch_addr[0] = soc_addr[0] - 0x60000000 + stride_size;
			p_ch_addr[1] = soc_addr[1] - 0x60000000;
		}
	} else {
		/*conver to ch addr */
		if (addr < stride_half_cap) {
			p_ch_addr[0] = soc_addr[0];
			p_ch_addr[1] = soc_addr[1] - stride_size;
		} else {
			p_ch_addr[0] = soc_addr[0] -
			    stride_half_cap + stride_size;
			p_ch_addr[1] = soc_addr[1] - stride_half_cap;
		}
	}
}

static void dmc_init_dtar(struct rk3288_dmc *dmc)
{
	u32 ch_addr[2], ch, col, row, bank, bw, conf;

	dmc_get_buf_channel_addr(dmc, ch_addr);
	dev_info(&dmc->pdev->dev, "ch_addr[0]=0x%x, ch_addr[1]=0x%x\n",
		 ch_addr[0], ch_addr[1]);

	for (ch = 0; ch < dmc->channel_num; ch++) {
		row =
		    (13 + ((readl(dmc->pmu + 0x9c) >> (6 + (ch) * 16)) & 0x3));
		bank =
		    (3 - ((readl(dmc->pmu + 0x9c) >> (8 + (ch) * 16)) & 0x1));
		col = (9 + ((readl(dmc->pmu + 0x9c) >> (9 + (ch) * 16)) & 0x3));
		bw = (2 >> ((readl(dmc->pmu + 0x9c) >> (2 + (ch) * 16)) & 0x3));
		conf = readl(dmc->noc + (ch ? 0x80 : 0) + 0x8);
		/*according different address mapping,
		caculate DTAR register value */
		dmc->dtar[ch] = 0;
		dmc->dtar[ch] |= ((ch_addr[ch]) >> bw) & ((0x1 << col) - 1);
		dmc->dtar[ch] |=
		    (((ch_addr[ch]) >>
		      (bw + col + ((ddr_cfg_2_rbc[conf] >> 2) & 0x3)))
		     & ((0x1 << row) - 1)) << 12;
		if (((ddr_cfg_2_rbc[conf] >> 7) & 0x3) == 3) {
			dmc->dtar[ch] |= ((((ch_addr[ch]) >> (bw + col + row))
					   & ((0x1 << bank) - 1)) << 28);
		} else {
			dmc->dtar[ch] |= ((((ch_addr[ch]) >>
					 (bw + col)) & 0x7) << 28);
		}
	}
	dev_info(&dmc->pdev->dev, "dtar[0]=0x%x, dtar[1]=0x%x\n", dmc->dtar[0],
		 dmc->dtar[1]);
}

void dmc_init_ddr_info(struct rk3288_dmc *dmc, u32 ch)
{
	u32 tmp;
	u32 die_cnt;
	u32 channel_bw;
	u32 die_bw;
	u32 cs0_row;
	u32 cs1_row;
	u32 col;
	u32 bank;
	u32 cs_cnt;

	if (ch)
		dev_info(&dmc->pdev->dev, "Channel b:\n");
	else
		dev_info(&dmc->pdev->dev, "Channel a:\n");

	tmp = readl(dmc->phy_regs[ch] + 0x30) & 0x7;
	if ((tmp == LPDDR2) &&
	    (((readl(dmc->pmu + 0x9c) >> 13) & 0x7) == 6))
		tmp = LPDDR3;
	switch (tmp) {
	case DDR3:
		dev_info(&dmc->pdev->dev, "DDR3 Device\n");
		break;
	case LPDDR3:
		dev_info(&dmc->pdev->dev, "LPDDR3 Device\n");
		break;
	case LPDDR2:
		dev_info(&dmc->pdev->dev, "LPDDR2 Device\n");
		break;
	default:
		dev_info(&dmc->pdev->dev, "Unkown Device\n");
		tmp = DRAM_MAX;
		break;
	}
	dmc->ddr_type = tmp;

	/*get capability per chip, not total size, used for calculate tRFC */
	channel_bw = (2 >> ((readl(dmc->pmu + 0x9c) >> (2 + (ch) * 16)) & 0x3));
	die_bw = (2 >> ((readl(dmc->pmu + 0x9c) >> ((ch) * 16)) & 0x3));
	cs0_row = (13 + ((readl(dmc->pmu + 0x9c) >> (6 + (ch) * 16)) & 0x3));
	cs1_row = (13 + ((readl(dmc->pmu + 0x9c) >> (4 + (ch) * 16)) & 0x3));
	col = (9 + ((readl(dmc->pmu + 0x9c) >> (9 + (ch) * 16)) & 0x3));
	bank = (3 - ((readl(dmc->pmu + 0x9c) >> (8 + (ch) * 16)) & 0x1));
	cs_cnt = (((readl(dmc->pmu + 0x9c) >> (11 + (ch) * 16)) & 0x1) + 1);

	die_cnt = (8 << channel_bw) / (8 << die_bw);
	tmp = (1 << (cs0_row + col + bank + channel_bw));
	if ((tmp / die_cnt) > dmc->ddr_capability_per_die)
		dmc->ddr_capability_per_die = tmp / die_cnt;

	if (cs_cnt > 1)
		tmp += tmp >> (cs0_row - cs1_row);
	if (((readl(dmc->pmu + 0x9c) >> (30 + (ch))) & 0x1))
		tmp = tmp * 3 / 4;

	dev_info(&dmc->pdev->dev,
		 "Bus Width=%d Col=%d Bank=%d Row=%d CS=%d Total Capability=%dMB\n",
		 channel_bw * 16, col, (0x1 << bank), cs0_row, cs_cnt,
		 (tmp >> 20));

	dmc->cur_freq = readl(dmc->ddr_regs[0] + 0xC0);
	dev_info(&dmc->pdev->dev, "freq = %dMHz\n", dmc->cur_freq);
}

/* SRAM section definitions from the linker */
int rk3288_sram_init(struct rk3288_dmc *dmc)
{
	extern char _binary_arch_arm_mach_rockchip_embedded_rk3288_sram_bin_start;
	extern char _binary_arch_arm_mach_rockchip_embedded_rk3288_sram_bin_end;

	u32 size = &_binary_arch_arm_mach_rockchip_embedded_rk3288_sram_bin_end -
		   &_binary_arch_arm_mach_rockchip_embedded_rk3288_sram_bin_start;

	/*
	 * Normally devicemaps_init() would flush caches and tlb after
	 * mdesc->map_io(), but since we're called from map_io(), we
	 * must do it here.
	 */
	local_flush_tlb_all();
	flush_cache_all();

	memset(dmc->sram, 0x0, size);
	/* move resume code and data to PMU sram */
	memcpy(dmc->sram,
	       &_binary_arch_arm_mach_rockchip_embedded_rk3288_sram_bin_start,
	       size);
	if (0 == memcmp(dmc->sram,
			&_binary_arch_arm_mach_rockchip_embedded_rk3288_sram_bin_start,
			size))
		pr_info("CPU SRAM: checked sram data from %p to %p - %d\n",
			dmc->sram,
			&_binary_arch_arm_mach_rockchip_embedded_rk3288_sram_bin_start,
			size);
	return 0;
}

struct clk *rk3288_dmc_register_dpllddr_clk(struct rk3288_dmc *dmc)
{
	struct clk_init_data init;
	struct clk *clk;

	/*register ddr clock */
	init.name = "ddr_test";
	init.ops = &rk3288_dmc_dpllddr_ops;
	init.flags = 0;
	init.parent_names = dmc_parent_clk_names;
	init.num_parents = ARRAY_SIZE(dmc_parent_clk_names);

	dmc->dpllddr_hw.init = &init;

	clk = clk_register(NULL, &dmc->dpllddr_hw);
	if (IS_ERR(clk)) {
		dev_err(dmc->dev, "%s: could not register ddr_test %s\n",
			__func__, init.name);
		return clk;
	}

	/*rockchip_clk_add_lookup(clk, DPLL_DDR); */
	clk_register_clkdev(clk, "ddr_test", NULL);

	return clk;
}

static int rk3288_dmc_probe(struct platform_device *pdev)
{
	struct rk3288_dmc *dmc;
	int i, ret = 0;
	struct device_node *node;
	struct resource res;
	struct rockchip_dmc_sram_params *params;

	dev_info(&pdev->dev, "rk3288_dmc_probe entry\n");
	dmc = devm_kzalloc(&pdev->dev, sizeof(struct rk3288_dmc), GFP_KERNEL);
	if (!dmc) {
		dev_err(&pdev->dev, "no memory for state\n");
		return -ENOMEM;
	}

	dmc->pdev = pdev;
	platform_set_drvdata(pdev, dmc);

	dmc->armclk = devm_clk_get(&pdev->dev, "arm_clk");
	if (IS_ERR(dmc->armclk)) {
		dev_err(&pdev->dev, "cannot get arm_clk\n");
		return PTR_ERR(dmc->armclk);
	}

	/*get cru,grf,sgrf,pmu base regs we can't use regmap API without DDR*/
	node = of_parse_phandle(pdev->dev.of_node, "rockchip,cru", 0);
	ret = of_address_to_resource(node, 0, &res);
	if (ret)
		dev_err(&pdev->dev, "failed to get CRU registers\n");

	dmc->cru = devm_ioremap(&pdev->dev, res.start, resource_size(&res));
	if (!dmc->cru) {
		dev_err(&pdev->dev, "could not map CRU registers\n");
		return -ENOMEM;
	}

	node = of_parse_phandle(pdev->dev.of_node, "rockchip,grf", 0);
	ret = of_address_to_resource(node, 0, &res);
	if (ret)
		dev_err(&pdev->dev, "failed to get GRF registers\n");

	dmc->grf = devm_ioremap(&pdev->dev, res.start, resource_size(&res));
	if (!dmc->grf) {
		dev_err(&pdev->dev, "could not map GRF registers\n");
		return -ENOMEM;
	}

	node = of_parse_phandle(pdev->dev.of_node, "rockchip,pmu", 0);
	ret = of_address_to_resource(node, 0, &res);
	if (ret)
		dev_err(&pdev->dev, "failed to get PMU registers\n");

	dmc->pmu = devm_ioremap(&pdev->dev, res.start, resource_size(&res));
	if (!dmc->pmu) {
		dev_err(&pdev->dev, "could not map PMU registers\n");
		return -ENOMEM;
	}

	node = of_parse_phandle(pdev->dev.of_node, "rockchip,sgrf", 0);
	ret = of_address_to_resource(node, 0, &res);
	if (ret)
		dev_err(&pdev->dev, "failed to get SGRF registers\n");
	dmc->sgrf = devm_ioremap(&pdev->dev, res.start, resource_size(&res));
	if (!dmc->sgrf) {
		dev_err(&pdev->dev, "could not map SGRF registers\n");
		return -ENOMEM;
	}

	node = of_parse_phandle(pdev->dev.of_node, "rockchip,noc", 0);
	ret = of_address_to_resource(node, 0, &res);
	if (ret)
		dev_err(&pdev->dev, "failed to get NOC registers\n");

	dmc->noc = devm_ioremap(&pdev->dev, res.start, resource_size(&res));
	if (!dmc->noc) {
		dev_err(&pdev->dev, "could not map NOC registers\n");
		return -ENOMEM;
	}

	/*sram ioremap and initialize sram*/
	dev_info(&pdev->dev, "sram ioremap\n");
	dmc->sram = RK3288_SRAM_BASE;
	dmc->sram_stack = SRAM_DATA_END;

	if (RK3288_SRAM_BASE != dmc->sram) {
		dev_err(&pdev->dev, "IORAMP:ioremap address != SRAM_BASE\n");
		while (1)
			;
	}

	ret = rk3288_sram_init(dmc);
	if (ret) {
		dev_err(&pdev->dev, "%s: fail to init sram\n", __func__);
		return ret;
	}

	/* get memory controller channel number */
	dmc->channel_num = (1 + ((readl(dmc->pmu + 0x9c) >> 12) & 0x1));
	dmc->ddr_capability_per_die = 0;

	/* get memory controller base regs */
	for (i = 0; i < dmc->channel_num; i++) {
		struct resource *res;

		res = platform_get_resource(pdev, IORESOURCE_MEM, i * 2);
		dmc->ddr_regs[i] = devm_ioremap_resource(&pdev->dev, res);
		if (IS_ERR(dmc->ddr_regs[i]))
			return PTR_ERR(dmc->ddr_regs[i]);

		res = platform_get_resource(pdev, IORESOURCE_MEM, i * 2 + 1);
		dmc->phy_regs[i] = devm_ioremap_resource(&pdev->dev, res);
		if (IS_ERR(dmc->phy_regs[i]))
			return PTR_ERR(dmc->phy_regs[i]);

		dmc_init_ddr_info(dmc, i);
	}

	/* load timings from dts */
	node = of_get_child_by_name(pdev->dev.of_node, "timings");
	if (node) {
		ret = rk3288_dmc_load_timings_from_dt(dmc, node);
		if (ret)
			return ret;
	} else {
		dev_err(&pdev->dev, "needs timings property\n");
	}

	params = (struct rockchip_dmc_sram_params *)(dmc->sram);

	dmc->regtiming =
		(struct dmc_regtiming *)params->dmc_get_regtiming_addr();
	if (!dmc->regtiming) {
		dev_err(&pdev->dev, "no memory for state\n");
		return -ENOMEM;
	}
	dmc->p_ctl_timing = &(dmc->regtiming->ctl_timing);
	dmc->p_phy_timing = &(dmc->regtiming->phy_timing);
	dmc->p_noc_timing = &(dmc->regtiming->noc_timing);
	dmc->p_noc_activate = &(dmc->regtiming->noc_activate);

	/*transform data training buf to DTAR register */
	dmc_init_dtar(dmc);

	/*register dpllddr clock */
	dmc->dpllddr_clk = rk3288_dmc_register_dpllddr_clk(dmc);
	if (IS_ERR(dmc->dpllddr_clk)) {
		dev_err(&pdev->dev, "failed to register clock ddr_test %ld\n",
			PTR_ERR(dmc->dpllddr_clk));
		return IS_ERR(dmc->dpllddr_clk);
	}

	dmc->dpllddr_nb.notifier_call = rk3288_dmc_dpllddr_notifier_cb;
	ret = clk_notifier_register(dmc->dpllddr_clk, &dmc->dpllddr_nb);
	if (ret) {
		dev_err(&pdev->dev,
			"%s: failed to register clock notifier for dmc dpllddr clock\n",
			__func__);
		return ret;
	}

	dmc->cpufreq_notify_device =
		kzalloc(sizeof(struct cpufreq_dmc_device), GFP_KERNEL);

	if (!dmc->cpufreq_notify_device)
		return -ENOMEM;

	/* Register the notifier for first cpufreq cooling device */
	dmc->cpufreq_policy_notifier_block.notifier_call =
		dmc_cpufreq_policy_notifier;
	cpufreq_register_notifier(&dmc->cpufreq_policy_notifier_block,
				  CPUFREQ_POLICY_NOTIFIER);

	spin_lock_init(&dmc->set_rate_lock);
	dmc->vblank_notifier_block.notifier_call = rk3288_dmc_vblank_notifier;
	drm_vblank_register_notifier(&dmc->vblank_notifier_block);

	dev_info(&pdev->dev, "rk3288_dmc_probe end\n");

	return 0;
}

static int rk3288_dmc_remove(struct platform_device *pdev)
{
	struct rk3288_dmc *dmc = platform_get_drvdata(pdev);

	drm_vblank_unregister_notifier(&dmc->vblank_notifier_block);
	cpufreq_unregister_notifier(&dmc->cpufreq_policy_notifier_block,
				    CPUFREQ_POLICY_NOTIFIER);
	clk_notifier_unregister(dmc->dpllddr_clk, &dmc->dpllddr_nb);

	clk_unregister(dmc->dpllddr_clk);

	kfree(dmc->cpufreq_notify_device);
	kfree(dmc);

	return 0;
}

static const struct of_device_id rk3288_dmc_of_match[] = {
	{.compatible = "rockchip,rk3288-dmc",},
	{},
};
MODULE_DEVICE_TABLE(of, rk32xx_dmc_of_match);

static struct platform_driver rk3288_dmc_driver = {
	.probe = rk3288_dmc_probe,
	.remove = rk3288_dmc_remove,
	.driver = {
		   .name = "rk3288-dmc",
		   .owner = THIS_MODULE,
		   .of_match_table = rk3288_dmc_of_match,
		   },
};
module_platform_driver(rk3288_dmc_driver);

MODULE_DESCRIPTION("rockchip rk3288 CLK DMC driver");
MODULE_LICENSE("GPL v2");
MODULE_ALIAS("platform:" "rk3288-dmc");
