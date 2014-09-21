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

#include <linux/kthread.h>
#include <linux/freezer.h>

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
#include <linux/platform_data/memory.h>
#include "rk3288-dmc-sram.h"

#define DMCFREQ_SET_CPUFREQ_ENABLE
#define RK3288_CLK_DMC_POLL_VOP_VBANK
#define RK3288_CLK_DMC_DEV_ATTR_DEBUG

#define DMC_DEBUG

#if defined DMC_DEBUG
#define dmc_print(x...) printk( "DMC DEBUG: " x )
#else
#define dmc_print(x...)
#endif

#if defined DMCFREQ_SET_CPUFREQ_ENABLE
#include <linux/cpufreq.h>
#include <linux/cpu.h>

struct cpufreq_dmc_device {
	bool flag;
	unsigned long cpufreq_val;
};

/* notify_table passes value to the CPUFREQ_ADJUST callback function. */
static struct cpufreq_dmc_device *notify_device;

static int cpufreq_dmc_policy_notifier(struct notifier_block *nb,
					unsigned long event, void *data)
{
	struct cpufreq_policy *policy = data;
	unsigned long min_freq = 0;
	printk("%s\n",__func__);
	if (event != CPUFREQ_ADJUST || notify_device->flag == false)
		return 0;

	min_freq = notify_device->cpufreq_val;

	/* Never exceed user_policy.max */
	if (min_freq < policy->user_policy.min)
		min_freq = policy->user_policy.min;
	
	if (policy->min != min_freq)
		cpufreq_verify_within_limits(policy, min_freq, policy->max);

	dmc_print("-cym->%s-%d: policy->min=%u policy->max=%u\n",__func__,__LINE__,policy->min,policy->max);
	return 0;
}

static int cpufreq_apply_set_min(unsigned long cpufreq_val)
{
	struct cpufreq_policy policy;

	notify_device->cpufreq_val = cpufreq_val;

	notify_device->flag = true;
	if (!cpufreq_get_policy(&policy, 0))
		cpufreq_update_policy(0);

	notify_device->flag = false;
	return 0;
}

static int cpufreq_apply_get_limit(unsigned long *cpufreq_min,unsigned long *cpufreq_max)
{
	struct cpufreq_policy policy;
	
	cpufreq_get_policy(&policy, 0);
	*cpufreq_min = policy.min;
	*cpufreq_max = policy.max;

	return 0;
}

/* Notifier for cpufreq policy change */
static struct notifier_block dmc_cpufreq_policy_notifier_block = {
	.notifier_call = cpufreq_dmc_policy_notifier,
};
#endif

static struct platform_device *dmc_pdev;
static DECLARE_COMPLETION(ddrfreq_vbank_completion);
volatile static int ddrfreq_begin_flag = 0;
volatile static int ddrfreq_start_flag = 0;

#ifdef RK3288_CLK_DMC_POLL_VOP_VBANK
 /**rk fb events**/
#define RK_LF_STATUS_FC 				 0xef
#define RK_LF_STATUS_FR 				 0xee
#define RK_LF_STATUS_NC 				 0xfe
#define RK_LF_MAX_TIMEOUT			 (1600000UL << 6)	//>0.64s
#endif

 /***********************************
  * LPDDR2 define
  ***********************************/
 //MR0 (Device Information)
#define  LPDDR2_DAI    (0x1)	    // 0:DAI complete, 1:DAI still in progress
#define  LPDDR2_DI     (0x1<<1)     // 0:S2 or S4 SDRAM, 1:NVM
#define  LPDDR2_DNVI   (0x1<<2)     // 0:DNV not supported, 1:DNV supported
#define  LPDDR2_RZQI   (0x3<<3)     // 00:RZQ self test not supported, 01:ZQ-pin may connect to VDDCA or float
				     // 10:ZQ-pin may short to GND.	11:ZQ-pin self test completed, no error condition detected.
 
 //MR1 (Device Feature)
#define LPDDR2_BL4     (0x2)
#define LPDDR2_BL8     (0x3)
#define LPDDR2_BL16    (0x4)
#define LPDDR2_nWR(n)  (((n)-2)<<5)
 
 //MR2 (Device Feature 2)
#define LPDDR2_RL3_WL1	(0x1)
#define LPDDR2_RL4_WL2	(0x2)
#define LPDDR2_RL5_WL2	(0x3)
#define LPDDR2_RL6_WL3	(0x4)
#define LPDDR2_RL7_WL4	(0x5)
#define LPDDR2_RL8_WL4	(0x6)
 
 //MR3 (IO Configuration 1)
#define LPDDR2_DS_34	(0x1)
#define LPDDR2_DS_40	(0x2)
#define LPDDR2_DS_48	(0x3)
#define LPDDR2_DS_60	(0x4)
#define LPDDR2_DS_80	(0x6)
#define LPDDR2_DS_120	(0x7)	//optional
 
 //MR4 (Device Temperature)
#define LPDDR2_tREF_MASK (0x7)
#define LPDDR2_4_tREF	 (0x1)
#define LPDDR2_2_tREF	 (0x2)
#define LPDDR2_1_tREF	 (0x3)
#define LPDDR2_025_tREF  (0x5)
#define LPDDR2_025_tREF_DERATE	  (0x6)
 
#define LPDDR2_TUF	 (0x1<<7)
 
 //MR8 (Basic configuration 4)
#define LPDDR2_S4	 (0x0)
#define LPDDR2_S2	 (0x1)
#define LPDDR2_N	 (0x2)
#define LPDDR2_Density(mr8)  (8<<(((mr8)>>2)&0xf))   // Unit:MB
#define LPDDR2_IO_Width(mr8) (32>>(((mr8)>>6)&0x3))
 
 //MR10 (Calibration)
#define LPDDR2_ZQINIT	(0xFF)
#define LPDDR2_ZQCL	(0xAB)
#define LPDDR2_ZQCS	(0x56)
#define LPDDR2_ZQRESET	(0xC3)
 
 //MR16 (PASR Bank Mask)
 // S2 SDRAM Only
#define LPDDR2_PASR_Full (0x0)
#define LPDDR2_PASR_1_2  (0x1)
#define LPDDR2_PASR_1_4  (0x2)
#define LPDDR2_PASR_1_8  (0x3)
 
 //MR17 (PASR Segment Mask) 1Gb-8Gb S4 SDRAM only
 
 //MR32 (DQ Calibration Pattern A)
 
 //MR40 (DQ Calibration Pattern B)
 
 /***********************************
  * LPDDR3 define
  ***********************************/
 //MR0 (Device Information)
#define  LPDDR3_DAI    (0x1)	    // 0:DAI complete, 1:DAI still in progress
#define  LPDDR3_RZQI   (0x3<<3)     // 00:RZQ self test not supported, 01:ZQ-pin may connect to VDDCA or float
				     // 10:ZQ-pin may short to GND.	11:ZQ-pin self test completed, no error condition detected.
#define  LPDDR3_WL_SUPOT (1<<6)     // 0:DRAM does not support WL(Set B), 1:DRAM support WL(Set B)
#define  LPDDR3_RL3_SUPOT (1<<7)    // 0:DRAM does not support RL=3,nWR=3,WL=1; 1:DRAM supports RL=3,nWR=3,WL=1 for frequencies <=166
 
 //MR1 (Device Feature)
#define LPDDR3_BL8     (0x3)
#define LPDDR3_nWR(n)  ((n)<<5)
 
 //MR2 (Device Feature 2)
 //WL Set A,default
#define LPDDR3_RL3_WL1	 (0x1)	     // <=166MHz,optional
#define LPDDR3_RL6_WL3	 (0x4)	     // <=400MHz
#define LPDDR3_RL8_WL4	 (0x6)	     // <=533MHz
#define LPDDR3_RL9_WL5	 (0x7)	     // <=600MHz
#define LPDDR3_RL10_WL6  (0x8)	     // <=667MHz,default
#define LPDDR3_RL11_WL6  (0x9)	     // <=733MHz
#define LPDDR3_RL12_WL6  (0xa)	     // <=800MHz
#define LPDDR3_RL14_WL8  (0xc)	     // <=933MHz
#define LPDDR3_RL16_WL8  (0xe)	     // <=1066MHz
 //WL Set B, optional
 //#define LPDDR3_RL3_WL1   (0x1)	// <=166MHz,optional
 //#define LPDDR3_RL6_WL3   (0x4)	// <=400MHz
 //#define LPDDR3_RL8_WL4   (0x6)	// <=533MHz
 //#define LPDDR3_RL9_WL5   (0x7)	// <=600MHz
#define LPDDR3_RL10_WL8  (0x8)	     // <=667MHz,default
#define LPDDR3_RL11_WL9  (0x9)	     // <=733MHz
#define LPDDR3_RL12_WL9  (0xa)	     // <=800MHz
#define LPDDR3_RL14_WL11 (0xc)	     // <=933MHz
#define LPDDR3_RL16_WL13 (0xe)	     // <=1066MHz
 
#define LPDDR3_nWRE	 (1<<4)      // 1:enable nWR programming > 9(defualt)
#define LPDDR3_WL_S	 (1<<6)      // 1:Select WL Set B
#define LPDDR3_WR_LEVEL  (1<<7)      // 1:enable
 
 //MR3 (IO Configuration 1)
#define LPDDR3_DS_34	(0x1)
#define LPDDR3_DS_40	(0x2)
#define LPDDR3_DS_48	(0x3)
#define LPDDR3_DS_60	(0x4)	     //reserved
#define LPDDR3_DS_80	(0x6)	     //reserved
#define LPDDR3_DS_34D_40U   (0x9)  
#define LPDDR3_DS_40D_48U   (0xa)
#define LPDDR3_DS_34D_48U   (0xb)
 
 //MR4 (Device Temperature)
#define LPDDR3_tREF_MASK (0x7)
#define LPDDR3_LT_EXED	 (0x0)	     // SDRAM Low temperature operating limit exceeded
#define LPDDR3_4_tREF	 (0x1)
#define LPDDR3_2_tREF	 (0x2)
#define LPDDR3_1_tREF	 (0x3)
#define LPDDR3_05_tREF	 (0x4)
#define LPDDR3_025_tREF  (0x5)
#define LPDDR3_025_tREF_DERATE	  (0x6)
#define LPDDR3_HT_EXED	 (0x7)	     // SDRAM High temperature operating limit exceeded
 
#define LPDDR3_TUF	 (0x1<<7)    // 1:value has changed since last read of MR4
 
 //MR8 (Basic configuration 4)
#define LPDDR3_S8	 (0x3)
#define LPDDR3_Density(mr8)  (8<<((mr8>>2)&0xf))   // Unit:MB
#define LPDDR3_IO_Width(mr8) (32>>((mr8>>6)&0x3))
 
 //MR10 (Calibration)
#define LPDDR3_ZQINIT	(0xFF)
#define LPDDR3_ZQCL	(0xAB)
#define LPDDR3_ZQCS	(0x56)
#define LPDDR3_ZQRESET	(0xC3)
 
 //MR11 (ODT Control)
#define LPDDR3_ODT_60	(1)	      //optional for 1333 and 1600
#define LPDDR3_ODT_120	(2)
#define LPDDR3_ODT_240	(3)
#define LPDDR3_ODT_DIS	(0)
 
 //MR16 (PASR Bank Mask)
 
 //MR17 (PASR Segment Mask) 1Gb-8Gb S4 SDRAM only
 
 //MR32 (DQ Calibration Pattern A)
 
 //MR40 (DQ Calibration Pattern B)
 
 /***********************************
  * DDR3 define
  ***********************************/
 //mr0 for ddr3
#define DDR3_BL8	  (0)
#define DDR3_BC4_8	  (1)
#define DDR3_BC4	  (2)
#define DDR3_CL(n)	  (((((n)-4)&0x7)<<4)|((((n)-4)&0x8)>>1))
#define DDR3_WR(n)	  (((n)&0x7)<<9)
#define DDR3_DLL_DeRESET  (0<<8)
 
 //mr1 for ddr3
#define DDR3_DLL_ENABLE    (0)
#define DDR3_MR1_AL(n)	(((n)&0x3)<<3)
 
#define DDR3_DS_40	      (0)
#define DDR3_DS_34	      (1<<1)
#define DDR3_Rtt_Nom_DIS      (0)
#define DDR3_Rtt_Nom_60       (1<<2)
#define DDR3_Rtt_Nom_120      (1<<6)
#define DDR3_Rtt_Nom_40       ((1<<2)|(1<<6))
 
     //mr2 for ddr3
#define DDR3_MR2_CWL(n) ((((n)-5)&0x7)<<3)
#define DDR3_Rtt_WR_DIS       (0)
#define DDR3_Rtt_WR_60	      (1<<9)
#define DDR3_Rtt_WR_120       (2<<9)

 /*
  * PMU
  */
 //PMU_PWRDN_ST
#define pd_scu_pwr_st		(1<<11)
#define pd_hevc_pwr_st		(1<<10)
#define pd_gpu_pwr_st		(1<<9)
#define pd_video_pwr_st 	(1<<8)
#define pd_vio_pwr_st		(1<<7)
#define pd_peri_pwr_st		(1<<6)
#define pd_bus_pwr_st	   (1<<5)
 //PMU_IDLE_REQ
#define idle_req_hevc_cfg	(1<<9)
#define idle_req_cpup_cfg	(1<<8)
#define idle_req_dma_cfg	(1<<7)
#define idle_req_alive_cfg	(1<<6)
#define idle_req_core_cfg	(1<<5)
#define idle_req_vio_cfg	(1<<4)
#define idle_req_video_cfg	(1<<3)
#define idle_req_gpu_cfg	(1<<2)
#define idle_req_peri_cfg	(1<<1)
#define idle_req_bus_cfg	(1<<0)

 //PMU_IDLE_ST
#define idle_ack_hevc	  (1<<25)
#define idle_ack_cpup	  (1<<24)
#define idle_ack_dma	  (1<<23)
#define idle_ack_alive	  (1<<22)
#define idle_ack_core	  (1<<21)
#define idle_ack_vio	  (1<<20)
#define idle_ack_video	  (1<<19)
#define idle_ack_gpu	  (1<<18)
#define idle_ack_peir	  (1<<17)
#define idle_ack_bus	  (1<<16)

#define idle_hevc	(1<<9)
#define idle_cpup	(1<<8)
#define idle_dma	(1<<7)
#define idle_alive	(1<<6)
#define idle_core	(1<<5)
#define idle_vio	(1<<4)
#define idle_video	(1<<3)
#define idle_gpu	(1<<2)
#define idle_peri	(1<<1)
#define idle_bus	(1<<0)

 //PMU_PWRMODE_CON
 /* ch=0, channel a
	ch=1, channel b
  */
#define ddrio_ret_de_req(ch)  (1<<(21+(ch)))
#define ddrc_gating_en(ch)	  (1<<(19+(ch)))
#define ddrio_ret_en(ch)	  (1<<(17+(ch)))
#define sref_enter_en(ch)	  (1<<(15+(ch)))

 //PMU_PWR_STATE
#define SREF_EXIT			  (1<<26)
#define DDR_IO_PWRUP		  (1<<25)

volatile bool g_vbak_flag;


enum DRAM_TYPE_Tag
{
    LPDDR = 0,
    DDR,
    DDR2,
    DDR3,
    LPDDR2,
    LPDDR3,

    DRAM_MAX
};


volatile bool g_vbak_flag;

static const uint8_t ddr3_cl_cwl[22][7]={
/*speed   0~330 	331~400       401~533	     534~666	   667~800	  801~933      934~1066
 * tCK	  >3		2.5~3	      1.875~2.5      1.5~1.875	   1.25~1.5	  1.07~1.25    0.938~1.07
 *	  cl<<4, cwl	cl<<4, cwl    cl<<4, cwl	      */
	 {((5<<4)|5),	((5<<4)|5),   0 	,    0, 	   0,		  0,		0}, //DDR3_800D (5-5-5)
	 {((5<<4)|5),	((6<<4)|5),   0 	,    0, 	   0,		  0,		0}, //DDR3_800E (6-6-6)

	 {((5<<4)|5),	((5<<4)|5),   ((6<<4)|6),    0, 	   0,		  0,		0}, //DDR3_1066E (6-6-6)
	 {((5<<4)|5),	((6<<4)|5),   ((7<<4)|6),    0, 	   0,		  0,		0}, //DDR3_1066F (7-7-7)
	 {((5<<4)|5),	((6<<4)|5),   ((8<<4)|6),    0, 	   0,		  0,		0}, //DDR3_1066G (8-8-8)

	 {((5<<4)|5),	((5<<4)|5),   ((6<<4)|6),    ((7<<4)|7),   0,		  0,		0}, //DDR3_1333F (7-7-7)
	 {((5<<4)|5),	((5<<4)|5),   ((7<<4)|6),    ((8<<4)|7),   0,		  0,		0}, //DDR3_1333G (8-8-8)
	 {((5<<4)|5),	((6<<4)|5),   ((8<<4)|6),    ((9<<4)|7),   0,		  0,		0}, //DDR3_1333H (9-9-9)
	 {((5<<4)|5),	((6<<4)|5),   ((8<<4)|6),    ((10<<4)|7),  0,		  0,		0}, //DDR3_1333J (10-10-10)

	 {((5<<4)|5),	((5<<4)|5),   ((6<<4)|6),    ((7<<4)|7),   ((8<<4)|8),	  0,		0}, //DDR3_1600G (8-8-8)
	 {((5<<4)|5),	((5<<4)|5),   ((6<<4)|6),    ((8<<4)|7),   ((9<<4)|8),	  0,		0}, //DDR3_1600H (9-9-9)
	 {((5<<4)|5),	((5<<4)|5),   ((7<<4)|6),    ((9<<4)|7),   ((10<<4)|8),   0,		0}, //DDR3_1600J (10-10-10)
	 {((5<<4)|5),	((6<<4)|5),   ((8<<4)|6),    ((10<<4)|7),  ((11<<4)|8),   0,		0}, //DDR3_1600K (11-11-11)

	 {((5<<4)|5),	((5<<4)|5),   ((6<<4)|6),    ((8<<4)|7),   ((9<<4)|8),	  ((11<<4)|9),	0}, //DDR3_1866J (10-10-10)
	 {((5<<4)|5),	((5<<4)|5),   ((7<<4)|6),    ((8<<4)|7),   ((10<<4)|8),   ((11<<4)|9),	0}, //DDR3_1866K (11-11-11)
	 {((6<<4)|5),	((6<<4)|5),   ((7<<4)|6),    ((9<<4)|7),   ((11<<4)|8),   ((12<<4)|9),	0}, //DDR3_1866L (12-12-12)
	 {((6<<4)|5),	((6<<4)|5),   ((8<<4)|6),    ((10<<4)|7),  ((11<<4)|8),   ((13<<4)|9),	0}, //DDR3_1866M (13-13-13)

	 {((5<<4)|5),	((5<<4)|5),   ((6<<4)|6),    ((7<<4)|7),   ((9<<4)|8),	  ((10<<4)|9),	((11<<4)|10)}, //DDR3_2133K (11-11-11)
	 {((5<<4)|5),	((5<<4)|5),   ((6<<4)|6),    ((8<<4)|7),   ((9<<4)|8),	  ((11<<4)|9),	((12<<4)|10)}, //DDR3_2133L (12-12-12)
	 {((5<<4)|5),	((5<<4)|5),   ((7<<4)|6),    ((9<<4)|7),   ((10<<4)|8),   ((12<<4)|9),	((13<<4)|10)}, //DDR3_2133M (13-13-13)
	 {((6<<4)|5),	((6<<4)|5),   ((7<<4)|6),    ((9<<4)|7),   ((11<<4)|8),   ((13<<4)|9),	((14<<4)|10)},	//DDR3_2133N (14-14-14)

	 {((6<<4)|5),	((6<<4)|5),   ((8<<4)|6),    ((10<<4)|7),  ((11<<4)|8),   ((13<<4)|9),	((14<<4)|10)} //DDR3_DEFAULT
};

static const uint16_t ddr3_tRC_tFAW[22]={
/**    tRC    tFAW   */
    ((50<<8)|50), //DDR3_800D (5-5-5)
    ((53<<8)|50), //DDR3_800E (6-6-6)

    ((49<<8)|50), //DDR3_1066E (6-6-6)
    ((51<<8)|50), //DDR3_1066F (7-7-7)
    ((53<<8)|50), //DDR3_1066G (8-8-8)

    ((47<<8)|45), //DDR3_1333F (7-7-7)
    ((48<<8)|45), //DDR3_1333G (8-8-8)
    ((50<<8)|45), //DDR3_1333H (9-9-9)
    ((51<<8)|45), //DDR3_1333J (10-10-10)

    ((45<<8)|40), //DDR3_1600G (8-8-8)
    ((47<<8)|40), //DDR3_1600H (9-9-9)
    ((48<<8)|40), //DDR3_1600J (10-10-10)
    ((49<<8)|40), //DDR3_1600K (11-11-11)

    ((45<<8)|35), //DDR3_1866J (10-10-10)
    ((46<<8)|35), //DDR3_1866K (11-11-11)
    ((47<<8)|35), //DDR3_1866L (12-12-12)
    ((48<<8)|35), //DDR3_1866M (13-13-13)

    ((44<<8)|35), //DDR3_2133K (11-11-11)
    ((45<<8)|35), //DDR3_2133L (12-12-12)
    ((46<<8)|35), //DDR3_2133M (13-13-13)
    ((47<<8)|35), //DDR3_2133N (14-14-14)

    ((53<<8)|50)  //DDR3_DEFAULT
};

static noinline u32 ddr_get_parameter(struct rk3288_dmc *dmc)
{
	u32 tmp;
	u32 nMHz = dmc->target_freq;
    u32 ret = 0;
    u32 al;
    u32 bl,bl_tmp;
    u32 cl;
    u32 cwl;
    PCTL_TIMING_T *p_pctl_timing=&(dmc->regtiming->pctl_timing);
    PHY_TIMING_T  *p_publ_timing=&(dmc->regtiming->phy_timing);
    volatile NOC_TIMING_T  *p_noc_timing=&(dmc->regtiming->noc_timing);
    volatile NOC_ACTIVATE_T  *p_noc_activate=&(dmc->regtiming->noc_activate);
    u32 ch;
    u32 mem_type;
    u32 ddr_speed_bin=21;
    u32 ddr_capability_per_die=0;

    for(ch=0;ch<dmc->channel_num;ch++)
    {
	mem_type = dmc->ddr_type;
	if(ddr_speed_bin == 21)
	{
		ddr_speed_bin = dmc->oftimings->ddr_speed_bin;
	}
	else
	{
		ddr_speed_bin = (ddr_speed_bin > dmc->oftimings->ddr_speed_bin) ? ddr_speed_bin : dmc->oftimings->ddr_speed_bin;
	}
    }
    ddr_capability_per_die = dmc->ddr_capability_per_die;

    p_pctl_timing->togcnt1u = nMHz;
    p_pctl_timing->togcnt100n = nMHz/10;
    p_pctl_timing->tinit = 200;
    p_pctl_timing->trsth = 500;

    if(mem_type == DDR3)
    {
	if(ddr_speed_bin > 21){
	    ret = -1;
	    goto out;
	}

	#define DDR3_tREFI_7_8_us    (78)  //unit 100ns
	#define DDR3_tMRD	     (4)   //tCK
	#define DDR3_tRFC_512Mb      (90)  //ns
	#define DDR3_tRFC_1Gb	     (110) //ns
	#define DDR3_tRFC_2Gb	     (160) //ns
	#define DDR3_tRFC_4Gb	     (300) //ns
	#define DDR3_tRFC_8Gb	     (350) //ns
	#define DDR3_tRTW	     (2)   //register min valid value
	#define DDR3_tRAS	     (37)  //ns
	#define DDR3_tRRD	     (10)  //ns
	#define DDR3_tRTP	     (7)   //ns
	#define DDR3_tWR	     (15)  //ns
	#define DDR3_tWTR	     (7)   //ns
	#define DDR3_tXP	     (7)   //ns
	#define DDR3_tXPDLL	     (24)  //ns
	#define DDR3_tZQCS	     (80)  //ns
	#define DDR3_tZQCSI	     (0)   //ns
	#define DDR3_tDQS	     (1)   //tCK
	#define DDR3_tCKSRE	     (10)  //ns
	#define DDR3_tCKE_400MHz     (7)   //ns
	#define DDR3_tCKE_533MHz     (6)   //ns
	#define DDR3_tMOD	     (15)  //ns
	#define DDR3_tRSTL	     (100) //ns
	#define DDR3_tZQCL	     (320) //ns
	#define DDR3_tDLLK	     (512) //tCK

	al = 0;
	bl = 8;
	if(nMHz <= 330)
	{
	    tmp = 0;
	}
	else if(nMHz<=400)
	{
	    tmp = 1;
	}
	else if(nMHz<=533)
	{
	    tmp = 2;
	}
	else if(nMHz<=666)
	{
	    tmp = 3;
	}
	else if(nMHz<=800)
	{
	    tmp = 4;
	}
	else if(nMHz<=933)
	{
	    tmp = 5;
	}
	else
	{
	    tmp = 6;
	}
	
	if(nMHz < 300)	     //when dll bypss cl = cwl = 6;
	{
	    cl = 6;
	    cwl = 6;
	}
	else
	{
	    cl = (ddr3_cl_cwl[ddr_speed_bin][tmp] >> 4)&0xf;
	    cwl = ddr3_cl_cwl[ddr_speed_bin][tmp] & 0xf;
	}
	if(cl == 0)
	    ret = -4;
	if(nMHz <= dmc->oftimings->odt_disable_freq)
	{
	    p_publ_timing->mr[1] = DDR3_DS_40 | DDR3_Rtt_Nom_DIS;
	}
	else
	{
	    p_publ_timing->mr[1] = DDR3_DS_40 | DDR3_Rtt_Nom_120;
	}
	p_publ_timing->mr[2] = DDR3_MR2_CWL(cwl) /* | DDR3_Rtt_WR_60 */;
	p_publ_timing->mr[3] = 0;
	/**************************************************
	 * PCTL Timing
	 **************************************************/
	/*
	 * tREFI, average periodic refresh interval, 7.8us
	 */
	p_pctl_timing->trefi = DDR3_tREFI_7_8_us;
	/*
	 * tMRD, 4 tCK
	 */
	p_pctl_timing->tmrd = DDR3_tMRD & 0x7;
	p_publ_timing->dtpr0.b.tMRD = DDR3_tMRD-4;
	/*
	 * tRFC, 90ns(512Mb),110ns(1Gb),160ns(2Gb),300ns(4Gb),350ns(8Gb)
	 */
	if(ddr_capability_per_die <= 0x4000000) 	// 512Mb 90ns
	{
	    tmp = DDR3_tRFC_512Mb;
	}
	else if(ddr_capability_per_die <= 0x8000000)	// 1Gb 110ns
	{
	    tmp = DDR3_tRFC_1Gb;
	}
	else if(ddr_capability_per_die <= 0x10000000)	// 2Gb 160ns
	{
	    tmp = DDR3_tRFC_2Gb;
	}
	else if(ddr_capability_per_die <= 0x20000000)	// 4Gb 300ns
	{
	    tmp = DDR3_tRFC_4Gb;
	}
	else	// 8Gb	350ns
	{
	    tmp = DDR3_tRFC_8Gb;
	}
	p_pctl_timing->trfc = (tmp*nMHz+999)/1000;
	p_publ_timing->dtpr1.b.tRFC = ((tmp*nMHz+999)/1000);
	/*
	 * tXSR, =tDLLK=512 tCK
	 */
	p_pctl_timing->texsr = DDR3_tDLLK;
	p_publ_timing->dtpr2.b.tXS = DDR3_tDLLK;
	/*
	 * tRP=CL
	 */
	p_pctl_timing->trp = cl;
	p_publ_timing->dtpr0.b.tRP = cl;
	/*
	 * WrToMiss=WL*tCK + tWR + tRP + tRCD
	 */
	p_noc_timing->b.WrToMiss = (cwl+((DDR3_tWR*nMHz+999)/1000)+cl+cl);
	/*
	 * tRC=tRAS+tRP
	 */
	p_pctl_timing->trc = ((((ddr3_tRC_tFAW[ddr_speed_bin]>>8)*nMHz+999)/1000)&0x3F);
	p_noc_timing->b.ActToAct = (((ddr3_tRC_tFAW[ddr_speed_bin]>>8)*nMHz+999)/1000);
	p_publ_timing->dtpr0.b.tRC = (((ddr3_tRC_tFAW[ddr_speed_bin]>>8)*nMHz+999)/1000);

	p_pctl_timing->trtw = (cl+2-cwl);//DDR3_tRTW;
	p_publ_timing->dtpr1.b.tRTW = 0;
	p_noc_timing->b.RdToWr = (cl+2-cwl);
	p_pctl_timing->tal = al;
	p_pctl_timing->tcl = cl;
	p_pctl_timing->tcwl = cwl;
	/*
	 * tRAS, 37.5ns(400MHz)     37.5ns(533MHz)
	 */
	p_pctl_timing->tras = (((DDR3_tRAS*nMHz+(nMHz>>1)+999)/1000)&0x3F);
	p_publ_timing->dtpr0.b.tRAS = ((DDR3_tRAS*nMHz+(nMHz>>1)+999)/1000);
	/*
	 * tRCD=CL
	 */
	p_pctl_timing->trcd = cl;
	p_publ_timing->dtpr0.b.tRCD = cl;
	/*
	 * tRRD = max(4nCK, 7.5ns), DDR3-1066(1K), DDR3-1333(2K), DDR3-1600(2K)
	 *	  max(4nCK, 10ns), DDR3-800(1K,2K), DDR3-1066(2K)
	 *	  max(4nCK, 6ns), DDR3-1333(1K), DDR3-1600(1K)
	 *
	 */
	tmp = ((DDR3_tRRD*nMHz+999)/1000);
	if(tmp < 4)
	{
	    tmp = 4;
	}
	p_pctl_timing->trrd = (tmp&0xF);
	p_publ_timing->dtpr0.b.tRRD = tmp;
	p_noc_activate->b.Rrd = tmp;
	/*
	 * tRTP, max(4 tCK,7.5ns)
	 */
	tmp = ((DDR3_tRTP*nMHz+(nMHz>>1)+999)/1000);
	if(tmp < 4)
	{
	    tmp = 4;
	}
	p_pctl_timing->trtp = tmp&0xF;
	p_publ_timing->dtpr0.b.tRTP = tmp;
	/*
	 * RdToMiss=tRTP+tRP + tRCD - (BL/2 * tCK)
	 */
	p_noc_timing->b.RdToMiss = (tmp+cl+cl-(bl>>1));
	/*
	 * tWR, 15ns
	 */
	tmp = ((DDR3_tWR*nMHz+999)/1000);
	p_pctl_timing->twr = tmp&0x1F;
	if(tmp<9)
	{
	    tmp = tmp - 4;
	}
	else
	{
	    tmp += (tmp&0x1) ? 1:0;
	    tmp = tmp>>1;
	}
	bl_tmp = (bl == 8) ? DDR3_BL8 : DDR3_BC4;
	p_publ_timing->mr[0] = bl_tmp | DDR3_CL(cl) | DDR3_WR(tmp);

	/*
	 * tWTR, max(4 tCK,7.5ns)
	 */
	tmp = ((DDR3_tWTR*nMHz+(nMHz>>1)+999)/1000);
	if(tmp < 4)
	{
	    tmp = 4;
	}
	p_pctl_timing->twtr = tmp&0xF;
	p_publ_timing->dtpr0.b.tWTR = tmp;
	/*
	 * WrToRd=WL+tWTR
	 */
	p_noc_timing->b.WrToRd = (tmp+cwl);
	/*
	 * tXP, max(3 tCK, 7.5ns)(<933MHz)
	 */
	tmp = ((DDR3_tXP*nMHz+(nMHz>>1)+999)/1000);
	if(tmp < 3)
	{
	    tmp = 3;
	}
	p_pctl_timing->txp = tmp&0x7;
	/*
	 * tXPDLL, max(10 tCK,24ns)
	 */
	tmp = ((DDR3_tXPDLL*nMHz+999)/1000);
	if(tmp < 10)
	{
	    tmp = 10;
	}
	p_pctl_timing->txpdll = tmp & 0x3F;
	p_publ_timing->dtpr2.b.tXP = tmp;
	/*
	 * tZQCS, max(64 tCK, 80ns)
	 */
	tmp = ((DDR3_tZQCS*nMHz+999)/1000);
	if(tmp < 64)
	{
	    tmp = 64;
	}
	p_pctl_timing->tzqcs = tmp&0x7F;
	/*
	 * tZQCSI,
	 */
	p_pctl_timing->tzqcsi = DDR3_tZQCSI;
	/*
	 * tDQS,
	 */
	p_pctl_timing->tdqs = DDR3_tDQS;
	/*
	 * tCKSRE, max(5 tCK, 10ns)
	 */
	tmp = ((DDR3_tCKSRE*nMHz+999)/1000);
	if(tmp < 5)
	{
	    tmp = 5;
	}
	p_pctl_timing->tcksre = tmp & 0x1F;
	/*
	 * tCKSRX, max(5 tCK, 10ns)
	 */
	p_pctl_timing->tcksrx = tmp & 0x1F;
	/*
	 * tCKE, max(3 tCK,7.5ns)(400MHz) max(3 tCK,5.625ns)(533MHz)
	 */
	if(nMHz>=533)
	{
	    tmp = ((DDR3_tCKE_533MHz*nMHz+999)/1000);
	}
	else
	{
	    tmp = ((DDR3_tCKE_400MHz*nMHz+(nMHz>>1)+999)/1000);
	}
	if(tmp < 3)
	{
	    tmp = 3;
	}
	p_pctl_timing->tcke = tmp & 0x7;
	/*
	 * tCKESR, =tCKE + 1tCK
	 */
	p_pctl_timing->tckesr = (tmp+1)&0xF;
	p_publ_timing->dtpr2.b.tCKE = tmp+1;
	/*
	 * tMOD, max(12 tCK,15ns)
	 */
	tmp = ((DDR3_tMOD*nMHz+999)/1000);
	if(tmp < 12)
	{
	    tmp = 12;
	}
	p_pctl_timing->tmod = tmp&0x1F;
	p_publ_timing->dtpr1.b.tMOD = (tmp-12);
	/*
	 * tRSTL, 100ns
	 */
	p_pctl_timing->trstl = ((DDR3_tRSTL*nMHz+999)/1000)&0x7F;
	/*
	 * tZQCL, max(256 tCK, 320ns)
	 */
	tmp = ((DDR3_tZQCL*nMHz+999)/1000);
	if(tmp < 256)
	{
	    tmp = 256;
	}
	p_pctl_timing->tzqcl = tmp&0x3FF;
	/*
	 * tMRR, 0 tCK
	 */
	p_pctl_timing->tmrr = 0;
	/*
	 * tDPD, 0
	 */
	p_pctl_timing->tdpd = 0;

	/**************************************************
	 * PHY Timing
	 **************************************************/
	/*
	 * tCCD, BL/2 for DDR2 and 4 for DDR3
	 */
	p_publ_timing->dtpr0.b.tCCD = 0;
	/*
	 * tDQSCKmax,5.5ns
	 */
	p_publ_timing->dtpr1.b.tDQSCKmax = 0;
	/*
	 * tRTODT, 0:ODT may be turned on immediately after read post-amble
	 *	   1:ODT may not be turned on until one clock after the read post-amble
	 */
	p_publ_timing->dtpr1.b.tRTODT = 1;
	/*
	 * tFAW,40ns(400MHz 1KB page) 37.5ns(533MHz 1KB page) 50ns(400MHz 2KB page)   50ns(533MHz 2KB page)
	 */
	tmp = (((ddr3_tRC_tFAW[ddr_speed_bin]&0x0ff)*nMHz+999)/1000);
	p_publ_timing->dtpr1.b.tFAW = tmp;
	p_noc_activate->b.Fawbank = 1;
	p_noc_activate->b.Faw = tmp;
	/*
	 * tAOND_tAOFD
	 */
	p_publ_timing->dtpr1.b.tAOND = 0;
	/*
	 * tDLLK,512 tCK
	 */
	p_publ_timing->dtpr2.b.tDLLK = DDR3_tDLLK;
	/**************************************************
	 * NOC Timing
	 **************************************************/
	p_noc_timing->b.BurstLen = (bl>>1);
    }
    else if(mem_type == LPDDR2)
    {
	#define LPDDR2_tREFI_3_9_us    (39)  //unit 100ns
	#define LPDDR2_tREFI_7_8_us    (78)  //unit 100ns
	#define LPDDR2_tMRD	       (5)   //tCK
	#define LPDDR2_tRFC_8Gb        (210)  //ns
	#define LPDDR2_tRFC_4Gb        (130)  //ns
	#define LPDDR2_tRPpb_4_BANK		(24)  //ns
	#define LPDDR2_tRPab_SUB_tRPpb_4_BANK	(0)   //ns
	#define LPDDR2_tRPpb_8_BANK		(24)  //ns
	#define LPDDR2_tRPab_SUB_tRPpb_8_BANK	(3)   //ns
	#define LPDDR2_tRTW	     (1)   //tCK register min valid value
	#define LPDDR2_tRAS	     (42)  //ns
	#define LPDDR2_tRCD	     (24)  //ns
	#define LPDDR2_tRRD	     (10)  //ns
	#define LPDDR2_tRTP	     (7)   //ns
	#define LPDDR2_tWR	     (15)  //ns
	#define LPDDR2_tWTR_GREAT_200MHz	 (7)  //ns
	#define LPDDR2_tWTR_LITTLE_200MHz	 (10) //ns
	#define LPDDR2_tXP	     (7)  //ns
	#define LPDDR2_tXPDLL	     (0)
	#define LPDDR2_tZQCS	     (90) //ns
	#define LPDDR2_tZQCSI	     (0)
	#define LPDDR2_tDQS	     (1)
	#define LPDDR2_tCKSRE	     (1)  //tCK
	#define LPDDR2_tCKSRX	     (2)  //tCK
	#define LPDDR2_tCKE	     (3)  //tCK
	#define LPDDR2_tMOD	     (0)
	#define LPDDR2_tRSTL	     (0)
	#define LPDDR2_tZQCL	     (360)  //ns
	#define LPDDR2_tMRR	     (2)    //tCK
	#define LPDDR2_tCKESR	     (15)   //ns
	#define LPDDR2_tDPD_US	     (500)  //us
	#define LPDDR2_tFAW_GREAT_200MHz    (50)  //ns
	#define LPDDR2_tFAW_LITTLE_200MHz   (60)  //ns
	#define LPDDR2_tDLLK	     (2)  //tCK
	#define LPDDR2_tDQSCK_MAX    (3)  //tCK
	#define LPDDR2_tDQSCK_MIN    (0)  //tCK
	#define LPDDR2_tDQSS	     (1)  //tCK

	u32 trp_tmp;
	u32 trcd_tmp;
	u32 tras_tmp;
	u32 trtp_tmp;
	u32 twr_tmp;

	al = 0;
	bl = 8;
	/*     1066 933 800 667 533 400 333
	 * RL,	 8   7	 6   5	 4   3	 3
	 * WL,	 4   4	 3   2	 2   1	 1
	 */
	if(nMHz<=200)
	{
	    cl = 3;
	    cwl = 1;
	    p_publ_timing->mr[2] = LPDDR2_RL3_WL1;
	}
	else if(nMHz<=266)
	{
	    cl = 4;
	    cwl = 2;
	    p_publ_timing->mr[2] = LPDDR2_RL4_WL2;
	}
	else if(nMHz<=333)
	{
	    cl = 5;
	    cwl = 2;
	    p_publ_timing->mr[2] = LPDDR2_RL5_WL2;
	}
	else if(nMHz<=400)
	{
	    cl = 6;
	    cwl = 3;
	    p_publ_timing->mr[2] = LPDDR2_RL6_WL3;
	}
	else if(nMHz<=466)
	{
	    cl = 7;
	    cwl = 4;
	    p_publ_timing->mr[2] = LPDDR2_RL7_WL4;
	}
	else //(nMHz<=1066)
	{
	    cl = 8;
	    cwl = 4;
	    p_publ_timing->mr[2] = LPDDR2_RL8_WL4;
	}
	p_publ_timing->mr[3] = LPDDR2_DS_34;
	p_publ_timing->mr[0] = 0;
	/**************************************************
	 * PCTL Timing
	 **************************************************/
	/*
	 * tREFI, average periodic refresh interval, 15.6us(<256Mb) 7.8us(256Mb-1Gb) 3.9us(2Gb-8Gb)
	 */
	if(ddr_capability_per_die >= 0x10000000)   // 2Gb
	{
	    p_pctl_timing->trefi = LPDDR2_tREFI_3_9_us;
	}
	else
	{
	    p_pctl_timing->trefi = LPDDR2_tREFI_7_8_us;
	}

	/*
	 * tMRD, (=tMRW), 5 tCK
	 */
	p_pctl_timing->tmrd = LPDDR2_tMRD & 0x7;
	p_publ_timing->dtpr0.b.tMRD = 3;
	/*
	 * tRFC, 90ns(<=512Mb) 130ns(1Gb-4Gb) 210ns(8Gb)
	 */
	if(ddr_capability_per_die >= 0x40000000)   // 8Gb
	{
	    p_pctl_timing->trfc = (LPDDR2_tRFC_8Gb*nMHz+999)/1000;
	    p_publ_timing->dtpr1.b.tRFC = ((LPDDR2_tRFC_8Gb*nMHz+999)/1000);
	    /*
	     * tXSR, max(2tCK,tRFC+10ns)
	     */
	    tmp=(((LPDDR2_tRFC_8Gb+10)*nMHz+999)/1000);
	}
	else
	{
	    p_pctl_timing->trfc = (LPDDR2_tRFC_4Gb*nMHz+999)/1000;
	    p_publ_timing->dtpr1.b.tRFC = ((LPDDR2_tRFC_4Gb*nMHz+999)/1000);
	    tmp=(((LPDDR2_tRFC_4Gb+10)*nMHz+999)/1000);
	}
	if(tmp<2)
	{
	    tmp=2;
	}
	p_pctl_timing->texsr = tmp&0x3FF;
	p_publ_timing->dtpr2.b.tXS = tmp;

	/*
	 * tRP, max(3tCK, 4-bank:15ns(Fast) 18ns(Typ) 24ns(Slow), 8-bank:18ns(Fast) 21ns(Typ) 27ns(Slow))
	 */
	//if(pPHY_Reg->DCR.b.DDR8BNK)
	if(1)
	{
	    trp_tmp = ((LPDDR2_tRPpb_8_BANK*nMHz+999)/1000);
	    if(trp_tmp<3)
	    {
		trp_tmp=3;
	    }
	    p_pctl_timing->trp = ((((LPDDR2_tRPab_SUB_tRPpb_8_BANK*nMHz+999)/1000) & 0x3)<<16) | (trp_tmp&0xF);
	}
	else
	{
	    trp_tmp = ((LPDDR2_tRPpb_4_BANK*nMHz+999)/1000);
	    if(trp_tmp<3)
	    {
		trp_tmp=3;
	    }
	    p_pctl_timing->trp = (LPDDR2_tRPab_SUB_tRPpb_4_BANK<<16) | (trp_tmp&0xF);
	}
	p_publ_timing->dtpr0.b.tRP = trp_tmp;
	/*
	 * tRAS, max(3tCK,42ns)
	 */
	tras_tmp=((LPDDR2_tRAS*nMHz+999)/1000);
	if(tras_tmp<3)
	{
	    tras_tmp=3;
	}
	p_pctl_timing->tras = (tras_tmp&0x3F);
	p_publ_timing->dtpr0.b.tRAS = tras_tmp;

	/*
	 * tRCD, max(3tCK, 15ns(Fast) 18ns(Typ) 24ns(Slow))
	 */
	trcd_tmp = ((LPDDR2_tRCD*nMHz+999)/1000);
	if(trcd_tmp<3)
	{
	    trcd_tmp=3;
	}
	p_pctl_timing->trcd = (trcd_tmp&0xF);
	p_publ_timing->dtpr0.b.tRCD = trcd_tmp;

	/*
	 * tRTP, max(2tCK, 7.5ns)
	 */
	trtp_tmp = ((LPDDR2_tRTP*nMHz+(nMHz>>1)+999)/1000);
	if(trtp_tmp<2)
	{
	    trtp_tmp = 2;
	}
	p_pctl_timing->trtp = trtp_tmp&0xF;
	p_publ_timing->dtpr0.b.tRTP = trtp_tmp;

	/*
	 * tWR, max(3tCK,15ns)
	 */
	twr_tmp=((LPDDR2_tWR*nMHz+999)/1000);
	if(twr_tmp<3)
	{
	    twr_tmp=3;
	}
	p_pctl_timing->twr = twr_tmp&0x1F;
	bl_tmp = (bl == 16) ? LPDDR2_BL16 : ((bl == 8) ? LPDDR2_BL8 : LPDDR2_BL4);
	p_publ_timing->mr[1] = bl_tmp | LPDDR2_nWR(twr_tmp);

	/*	   
	 * WrToMiss=WL*tCK + tWR + tRP + tRCD	      
	 */
	p_noc_timing->b.WrToMiss = (cwl+twr_tmp+trp_tmp+trcd_tmp);
	/*
	 * RdToMiss=tRTP + tRP + tRCD - (BL/2 * tCK)
	 */
	p_noc_timing->b.RdToMiss = (trtp_tmp+trp_tmp+trcd_tmp-(bl>>1));
	/*
	 * tRC=tRAS+tRP
	 */
	p_pctl_timing->trc = ((tras_tmp+trp_tmp)&0x3F);
	p_noc_timing->b.ActToAct = (tras_tmp+trp_tmp);
	p_publ_timing->dtpr0.b.tRC = (tras_tmp+trp_tmp);

	/*
	 * RdToWr=(cl+2-cwl)
	 */
	p_pctl_timing->trtw = (cl+2-cwl);//LPDDR2_tRTW;   
	p_publ_timing->dtpr1.b.tRTW = 0;
	p_noc_timing->b.RdToWr = (cl+2-cwl);
	p_pctl_timing->tal = al;
	p_pctl_timing->tcl = cl;
	p_pctl_timing->tcwl = cwl;
	/*
	 * tRRD, max(2tCK,10ns)
	 */
	tmp=((LPDDR2_tRRD*nMHz+999)/1000);
	if(tmp<2)
	{
	    tmp=2;
	}
	p_pctl_timing->trrd = (tmp&0xF);
	p_publ_timing->dtpr0.b.tRRD = tmp;
	p_noc_activate->b.Rrd = tmp;
	/*
	 * tWTR, max(2tCK, 7.5ns(533-266MHz)  10ns(200-166MHz))
	 */
	if(nMHz > 200)
	{
	    tmp=((LPDDR2_tWTR_GREAT_200MHz*nMHz+(nMHz>>1)+999)/1000);
	}
	else
	{
	    tmp=((LPDDR2_tWTR_LITTLE_200MHz*nMHz+999)/1000);
	}
	if(tmp<2)
	{
	    tmp=2;
	}
	p_pctl_timing->twtr = tmp&0xF;
	p_publ_timing->dtpr0.b.tWTR = tmp;
	/*
	 * WrToRd=WL+tWTR
	 */
	p_noc_timing->b.WrToRd = (cwl+tmp);
	/*
	 * tXP, max(2tCK,7.5ns)
	 */
	tmp=((LPDDR2_tXP*nMHz+(nMHz>>1)+999)/1000);
	if(tmp<2)
	{
	    tmp=2;
	}
	p_pctl_timing->txp = tmp&0x7;
	p_publ_timing->dtpr2.b.tXP = tmp;
	/*
	 * tXPDLL, 0ns
	 */
	p_pctl_timing->txpdll = LPDDR2_tXPDLL;
	/*
	 * tZQCS, 90ns
	 */
	p_pctl_timing->tzqcs = ((LPDDR2_tZQCS*nMHz+999)/1000)&0x7F;
	/*
	 * tZQCSI,
	 */
	//if(pDDR_Reg->MCFG &= lpddr2_s4)
	if(1)
	{
	    p_pctl_timing->tzqcsi = LPDDR2_tZQCSI;
	}
	else
	{
	    p_pctl_timing->tzqcsi = 0;
	}
	/*
	 * tDQS,
	 */
	p_pctl_timing->tdqs = LPDDR2_tDQS;
	/*
	 * tCKSRE, 1 tCK
	 */
	p_pctl_timing->tcksre = LPDDR2_tCKSRE;
	/*
	 * tCKSRX, 2 tCK
	 */
	p_pctl_timing->tcksrx = LPDDR2_tCKSRX;
	/*
	 * tCKE, 3 tCK
	 */
	p_pctl_timing->tcke = LPDDR2_tCKE;
	p_publ_timing->dtpr2.b.tCKE = LPDDR2_tCKE;
	/*
	 * tMOD, 0 tCK
	 */
	p_pctl_timing->tmod = LPDDR2_tMOD;
	p_publ_timing->dtpr1.b.tMOD = LPDDR2_tMOD;
	/*
	 * tRSTL, 0 tCK
	 */
	p_pctl_timing->trstl = LPDDR2_tRSTL;
	/*
	 * tZQCL, 360ns
	 */
	p_pctl_timing->tzqcl = ((LPDDR2_tZQCL*nMHz+999)/1000)&0x3FF;
	/*
	 * tMRR, 2 tCK
	 */
	p_pctl_timing->tmrr = LPDDR2_tMRR;
	/*
	 * tCKESR, max(3tCK,15ns)
	 */
	tmp = ((LPDDR2_tCKESR*nMHz+999)/1000);
	if(tmp < 3)
	{
	    tmp = 3;
	}
	p_pctl_timing->tckesr = tmp&0xF;
	/*
	 * tDPD, 500us
	 */
	p_pctl_timing->tdpd = LPDDR2_tDPD_US;

	/**************************************************
	 * PHY Timing
	 **************************************************/
	/*
	 * tCCD, BL/2 for DDR2 and 4 for DDR3
	 */
	p_publ_timing->dtpr0.b.tCCD = 0;
	/*
	 * tDQSCKmax,5.5ns
	 */
	p_publ_timing->dtpr1.b.tDQSCKmax = LPDDR2_tDQSCK_MAX;
	/*
	 * tDQSCKmin,2.5ns
	 */
	p_publ_timing->dtpr1.b.tDQSCK = LPDDR2_tDQSCK_MIN;
	/*
	 * tRTODT, 0:ODT may be turned on immediately after read post-amble
	 *	   1:ODT may not be turned on until one clock after the read post-amble
	 */
	p_publ_timing->dtpr1.b.tRTODT = 1;
	/*
	 * tFAW,max(8tCK, 50ns(200-533MHz)  60ns(166MHz))
	 */
	if(nMHz>=200)
	{
	    tmp=((LPDDR2_tFAW_GREAT_200MHz*nMHz+999)/1000);
	}
	else
	{
	    tmp=((LPDDR2_tFAW_LITTLE_200MHz*nMHz+999)/1000);
	}
	if(tmp<8)
	{
	    tmp=8;
	}
	p_publ_timing->dtpr1.b.tFAW = tmp;	  
	p_noc_activate->b.Fawbank = 1;
	p_noc_activate->b.Faw = tmp;
	/*
	 * tAOND_tAOFD
	 */
	p_publ_timing->dtpr1.b.tAOND = 0;
	/*
	 * tDLLK,0
	 */
	p_publ_timing->dtpr2.b.tDLLK = LPDDR2_tDLLK;
	/**************************************************
	 * NOC Timing
	 **************************************************/
	p_noc_timing->b.BurstLen = (bl>>1);
    }
    else if(mem_type == LPDDR3)
    {
	#define LPDDR3_tREFI_3_9_us    (39)  //unit 100ns
	#define LPDDR3_tMRD	       (10)   //tCK
	#define LPDDR3_tRFC_8Gb        (210)  //ns
	#define LPDDR3_tRFC_4Gb        (130)  //ns
	#define LPDDR3_tRPpb_8_BANK		(24)  //ns
	#define LPDDR3_tRPab_SUB_tRPpb_8_BANK	(3)   //ns
	#define LPDDR3_tRTW	     (1)   //tCK register min valid value
	#define LPDDR3_tRAS	     (42)  //ns
	#define LPDDR3_tRCD	     (24)  //ns
	#define LPDDR3_tRRD	     (10)  //ns
	#define LPDDR3_tRTP	     (7)   //ns
	#define LPDDR3_tWR	     (15)  //ns
	#define LPDDR3_tWTR	     (7)  //ns
	#define LPDDR3_tXP	     (7)  //ns
	#define LPDDR3_tXPDLL	     (0)
	#define LPDDR3_tZQCS	     (90) //ns
	#define LPDDR3_tZQCSI	     (0)
	#define LPDDR3_tDQS	     (1)
	#define LPDDR3_tCKSRE	     (2)  //tCK
	#define LPDDR3_tCKSRX	     (2)  //tCK
	#define LPDDR3_tCKE	     (3)  //tCK
	#define LPDDR3_tMOD	     (0)
	#define LPDDR3_tRSTL	     (0)
	#define LPDDR3_tZQCL	     (360)  //ns
	#define LPDDR3_tMRR	     (4)    //tCK
	#define LPDDR3_tCKESR	     (15)   //ns
	#define LPDDR3_tDPD_US	     (500)   //us
	#define LPDDR3_tFAW	     (50)  //ns
	#define LPDDR3_tDLLK	     (2)  //tCK
	#define LPDDR3_tDQSCK_MAX    (3)  //tCK
	#define LPDDR3_tDQSCK_MIN    (0)  //tCK
	#define LPDDR3_tDQSS	     (1)  //tCK

	u32 trp_tmp;
	u32 trcd_tmp;
	u32 tras_tmp;
	u32 trtp_tmp;
	u32 twr_tmp;

	al = 0;
	bl = 8;
	/* Only support Write Latency Set A here
	 *     1066 933 800 733 667 600 533 400 166
	 * RL,	 16  14  12  11  10  9	 8   6	 3
	 * WL,	 8   8	 6   6	 6   5	 4   3	 1
	 */
	if(nMHz<=166)
	{
	    cl = 3;
	    cwl = 1;
	    p_publ_timing->mr[2] = LPDDR3_RL3_WL1;
	}
	else if(nMHz<=400)
	{
	    cl = 6;
	    cwl = 3;
	    p_publ_timing->mr[2] = LPDDR3_RL6_WL3;
	}
	else if(nMHz<=533)
	{
	    cl = 8;
	    cwl = 4;
	    p_publ_timing->mr[2] = LPDDR3_RL8_WL4;
	}
	else if(nMHz<=600)
	{
	    cl = 9;
	    cwl = 5;
	    p_publ_timing->mr[2] = LPDDR3_RL9_WL5;
	}
	else if(nMHz<=667)
	{
	    cl = 10;
	    cwl = 6;
	    p_publ_timing->mr[2] = LPDDR3_RL10_WL6;
	}
	else if(nMHz<=733)
	{
	    cl = 11;
	    cwl = 6;
	    p_publ_timing->mr[2] = LPDDR3_RL11_WL6;
	}
	else if(nMHz<=800)
	{
	    cl = 12;
	    cwl = 6;
	    p_publ_timing->mr[2] = LPDDR3_RL12_WL6;
	}
	else if(nMHz<=933)
	{
	    cl = 14;
	    cwl = 8;
	    p_publ_timing->mr[2] = LPDDR3_RL14_WL8;
	}
	else //(nMHz<=1066)
	{
	    cl = 16;
	    cwl = 8;
	    p_publ_timing->mr[2] = LPDDR3_RL16_WL8;
	}
	p_publ_timing->mr[3] = LPDDR3_DS_34;
	if(nMHz <= dmc->oftimings->odt_disable_freq)
	{
	    p_publ_timing->mr11 = LPDDR3_ODT_DIS;
	}
	else
	{
	    p_publ_timing->mr11 = LPDDR3_ODT_240;
	}
	p_publ_timing->mr[0] = 0;
	/**************************************************
	 * PCTL Timing
	 **************************************************/
	/*
	 * tREFI, average periodic refresh interval, 3.9us(4Gb-16Gb)
	 */
	p_pctl_timing->trefi = LPDDR3_tREFI_3_9_us;

	/*
	 * tMRD, (=tMRW), 10 tCK
	 */
	p_pctl_timing->tmrd = LPDDR3_tMRD & 0x7;
	p_publ_timing->dtpr0.b.tMRD = 3;  //max value
	/*
	 * tRFC, 130ns(4Gb) 210ns(>4Gb)
	 */
	if(ddr_capability_per_die > 0x20000000)   // >4Gb
	{
	    p_pctl_timing->trfc = (LPDDR3_tRFC_8Gb*nMHz+999)/1000;
	    p_publ_timing->dtpr1.b.tRFC = ((LPDDR3_tRFC_8Gb*nMHz+999)/1000);
	    /*
	     * tXSR, max(2tCK,tRFC+10ns)
	     */
	    tmp=(((LPDDR3_tRFC_8Gb+10)*nMHz+999)/1000);
	}
	else
	{
	    p_pctl_timing->trfc = (LPDDR3_tRFC_4Gb*nMHz+999)/1000;
	    p_publ_timing->dtpr1.b.tRFC = ((LPDDR3_tRFC_4Gb*nMHz+999)/1000);
	    tmp=(((LPDDR3_tRFC_4Gb+10)*nMHz+999)/1000);
	}
	if(tmp<2)
	{
	    tmp=2;
	}
	p_pctl_timing->texsr = tmp&0x3FF;
	p_publ_timing->dtpr2.b.tXS = tmp;

	/*
	 * tRP, max(3tCK, 18ns(Fast) 21ns(Typ) 27ns(Slow))
	 */
	//if(pPHY_Reg->DCR.b.DDR8BNK)
	if(1)
	{
	    trp_tmp = ((LPDDR3_tRPpb_8_BANK*nMHz+999)/1000);
	    if(trp_tmp<3)
	    {
		trp_tmp=3;
	    }
	    p_pctl_timing->trp = ((((LPDDR3_tRPab_SUB_tRPpb_8_BANK*nMHz+999)/1000) & 0x3)<<16) | (trp_tmp&0xF);
	}
	p_publ_timing->dtpr0.b.tRP = trp_tmp;
	/*
	 * tRAS, max(3tCK,42ns)
	 */
	tras_tmp=((LPDDR3_tRAS*nMHz+999)/1000);
	if(tras_tmp<3)
	{
	    tras_tmp=3;
	}
	p_pctl_timing->tras = (tras_tmp&0x3F);
	p_publ_timing->dtpr0.b.tRAS = tras_tmp;

	/*
	 * tRCD, max(3tCK, 15ns(Fast) 18ns(Typ) 24ns(Slow))
	 */
	trcd_tmp = ((LPDDR3_tRCD*nMHz+999)/1000);
	if(trcd_tmp<3)
	{
	    trcd_tmp=3;
	}
	p_pctl_timing->trcd = (trcd_tmp&0xF);
	p_publ_timing->dtpr0.b.tRCD = trcd_tmp;

	/*
	 * tRTP, max(4tCK, 7.5ns)
	 */
	trtp_tmp = ((LPDDR3_tRTP*nMHz+(nMHz>>1)+999)/1000);
	if(trtp_tmp<4)
	{
	    trtp_tmp = 4;
	}
	p_pctl_timing->trtp = trtp_tmp&0xF;
	p_publ_timing->dtpr0.b.tRTP = trtp_tmp;

	/*
	 * tWR, max(4tCK,15ns)
	 */
	twr_tmp=((LPDDR3_tWR*nMHz+999)/1000);
	if(twr_tmp<4)
	{
	    twr_tmp=4;
	}
	p_pctl_timing->twr = twr_tmp&0x1F;
	bl_tmp = LPDDR3_BL8;
	p_publ_timing->mr[1] = bl_tmp | LPDDR2_nWR(twr_tmp);

	/*
	 * WrToMiss=WL*tCK + tWR + tRP + tRCD
	 */
	p_noc_timing->b.WrToMiss = (cwl+twr_tmp+trp_tmp+trcd_tmp);
	/*
	 * RdToMiss=tRTP + tRP + tRCD - (BL/2 * tCK)
	 */
	p_noc_timing->b.RdToMiss = (trtp_tmp+trp_tmp+trcd_tmp-(bl>>1));
	/*
	 * tRC=tRAS+tRP
	 */
	p_pctl_timing->trc = ((tras_tmp+trp_tmp)&0x3F);
	p_noc_timing->b.ActToAct = (tras_tmp+trp_tmp);
	p_publ_timing->dtpr0.b.tRC = (tras_tmp+trp_tmp);

	/*
	 * RdToWr=(cl+2-cwl)
	 */
	p_pctl_timing->trtw = (cl+2-cwl);//LPDDR2_tRTW;
	p_publ_timing->dtpr1.b.tRTW = 0;
	p_noc_timing->b.RdToWr = (cl+2-cwl);
	p_pctl_timing->tal = al;
	p_pctl_timing->tcl = cl;
	p_pctl_timing->tcwl = cwl;
	/*
	 * tRRD, max(2tCK,10ns)
	 */
	tmp=((LPDDR3_tRRD*nMHz+999)/1000);
	if(tmp<2)
	{
	    tmp=2;
	}
	p_pctl_timing->trrd = (tmp&0xF);
	p_publ_timing->dtpr0.b.tRRD = tmp;
	p_noc_activate->b.Rrd = tmp;
	/*
	 * tWTR, max(4tCK, 7.5ns)
	 */
	tmp=((LPDDR3_tWTR*nMHz+(nMHz>>1)+999)/1000);
	if(tmp<4)
	{
	    tmp=4;
	}
	p_pctl_timing->twtr = tmp&0xF;
	p_publ_timing->dtpr0.b.tWTR = tmp;
	/*
	 * WrToRd=WL+tWTR
	 */
	p_noc_timing->b.WrToRd = (cwl+tmp);
	/*
	 * tXP, max(3tCK,7.5ns)
	 */
	tmp=((LPDDR3_tXP*nMHz+(nMHz>>1)+999)/1000);
	if(tmp<3)
	{
	    tmp=3;
	}
	p_pctl_timing->txp = tmp&0x7;
	p_publ_timing->dtpr2.b.tXP = tmp;
	/*
	 * tXPDLL, 0ns
	 */
	p_pctl_timing->txpdll = LPDDR3_tXPDLL;
	/*
	 * tZQCS, 90ns
	 */
	p_pctl_timing->tzqcs = ((LPDDR3_tZQCS*nMHz+999)/1000)&0x7F;
	/*
	 * tZQCSI,
	 */
	p_pctl_timing->tzqcsi = LPDDR3_tZQCSI;
	/*
	 * tDQS,
	 */
	p_pctl_timing->tdqs = LPDDR3_tDQS;
	/*
	 * tCKSRE=tCPDED, 2 tCK
	 */
	p_pctl_timing->tcksre = LPDDR3_tCKSRE;
	/*
	 * tCKSRX, 2 tCK
	 */
	p_pctl_timing->tcksrx = LPDDR3_tCKSRX;
	/*
	 * tCKE, (max 7.5ns,3 tCK)
	 */
	tmp=((7*nMHz+(nMHz>>1)+999)/1000);
	if(tmp<LPDDR3_tCKE)
	{
	    tmp=LPDDR3_tCKE;
	}
	p_pctl_timing->tcke = tmp;
	p_publ_timing->dtpr2.b.tCKE = tmp;
	/*
	 * tMOD, 0 tCK
	 */
	p_pctl_timing->tmod = LPDDR3_tMOD;
	p_publ_timing->dtpr1.b.tMOD = LPDDR3_tMOD;
	/*
	 * tRSTL, 0 tCK
	 */
	p_pctl_timing->trstl = LPDDR3_tRSTL;
	/*
	 * tZQCL, 360ns
	 */
	p_pctl_timing->tzqcl = ((LPDDR3_tZQCL*nMHz+999)/1000)&0x3FF;
	/*
	 * tMRR, 4 tCK
	 */
	p_pctl_timing->tmrr = LPDDR3_tMRR;
	/*
	 * tCKESR, max(3tCK,15ns)
	 */
	tmp = ((LPDDR3_tCKESR*nMHz+999)/1000);
	if(tmp < 3)
	{
	    tmp = 3;
	}
	p_pctl_timing->tckesr = tmp&0xF;
	/*
	 * tDPD, 500us
	 */
	p_pctl_timing->tdpd = LPDDR3_tDPD_US;

	/**************************************************
	 * PHY Timing
	 **************************************************/
	/*
	 * tCCD, BL/2 for DDR2 and 4 for DDR3
	 */
	p_publ_timing->dtpr0.b.tCCD = 0;
	/*
	 * tDQSCKmax,5.5ns
	 */
	p_publ_timing->dtpr1.b.tDQSCKmax = LPDDR3_tDQSCK_MAX;
	/*
	 * tDQSCKmin,2.5ns
	 */
	p_publ_timing->dtpr1.b.tDQSCK = LPDDR3_tDQSCK_MIN;
	/*
	 * tRTODT, 0:ODT may be turned on immediately after read post-amble
	 *	   1:ODT may not be turned on until one clock after the read post-amble
	 */
	p_publ_timing->dtpr1.b.tRTODT = 1;
	/*
	 * tFAW,max(8tCK, 50ns)
	 */
	tmp=((LPDDR3_tFAW*nMHz+999)/1000);
	if(tmp<8)
	{
	    tmp=8;
	}
	p_publ_timing->dtpr1.b.tFAW = tmp;
	p_noc_activate->b.Fawbank = 1;
	p_noc_activate->b.Faw = tmp;
	/*
	 * tAOND_tAOFD
	 */
	p_publ_timing->dtpr1.b.tAOND = 0;
	/*
	 * tDLLK,0
	 */
	p_publ_timing->dtpr2.b.tDLLK = LPDDR3_tDLLK;
	/**************************************************
	 * NOC Timing
	 **************************************************/
	p_noc_timing->b.BurstLen = (bl>>1);
    }

out:
    return ret;
}

#if defined RK3288_CLK_DMC_POLL_VOP_VBANK
static int rk3288_dmc_vbank_notifier(struct notifier_block *unused,
					       unsigned long event, void *ptr)
{
	struct rk3288_dmc *dmc = platform_get_drvdata(dmc_pdev);
	unsigned long ft_us;

	dmc->freq_t.framedone_t = cpu_clock(0);

	if(dmc->freq_t.last_framedone_t != 0){
		ft_us = dmc->freq_t.framedone_t - dmc->freq_t.last_framedone_t;
		if(dmc->freq_t.screen_ft_us == 0)
			dmc->freq_t.screen_ft_us = ft_us;
		else
			dmc->freq_t.screen_ft_us = min(ft_us, dmc->freq_t.screen_ft_us);
	}

	dmc->freq_t.last_framedone_t = dmc->freq_t.framedone_t;

	return NOTIFY_DONE;
}

static struct notifier_block vbank_notifier_block = {
		.notifier_call	= rk3288_dmc_vbank_notifier,
};
#endif

static int rk3288_dmc_load_timings_from_dt(struct rk3288_dmc *dmc, struct device_node *node)
{
	int ret = 0;
	u32 tmp;

	dmc->oftimings = devm_kzalloc(&dmc->pdev->dev, sizeof(struct dmc_oftiming), GFP_KERNEL);
	if (!dmc->oftimings)
		return -ENOMEM;

	ret |= of_property_read_u32(node, "rockchip,normal-frequency", &tmp);
	dmc->oftimings->normal_freq = tmp/1000000;
	ret |= of_property_read_u32(node, "rockchip,suspend-frequency", &tmp);
	dmc->oftimings->suspend_freq = tmp/1000000;	
	ret |= of_property_read_u32(node, "rockchip,odt-disable-frequency", &tmp);
	dmc->oftimings->odt_disable_freq = tmp/1000000;
	ret |= of_property_read_u32(node, "rockchip,dll-disable-frequency", &tmp);
	dmc->oftimings->dll_disable_freq = tmp/1000000;
	ret |= of_property_read_u32(node, "rockchip,sr_enable_freq", &tmp);
	dmc->oftimings->sr_enable_freq = tmp/1000000;
	ret |= of_property_read_u32(node, "rockchip,pd_enable_freq", &tmp);
	dmc->oftimings->pd_enable_freq = tmp/1000000;
	ret |= of_property_read_u32(node, "rockchip,auto-self-refresh-cnt", &tmp);
	dmc->oftimings->sr_cnt = tmp;
	ret |= of_property_read_u32(node, "rockchip,auto-power-down-cnt", &tmp);
	dmc->oftimings->pd_cnt = tmp;	
	ret |= of_property_read_u32(node, "rockchip,ddr-speed-bin", &tmp);
	dmc->oftimings->ddr_speed_bin = tmp;
	ret |= of_property_read_u32(node, "rockchip,tRCD", &tmp);
	dmc->oftimings->tRCD = tmp;
	ret |= of_property_read_u32(node, "rockchip,tRP", &tmp);
	dmc->oftimings->tRP = tmp;
	if (ret) {
		devm_kfree(&dmc->pdev->dev, dmc->oftimings);
		dev_err(&dmc->pdev->dev, "%s:load timings from dts fail %d\n", __func__,ret);
	}

	return 0;
}

#ifdef CONFIG_PM
static int rk3288_dmc_suspend(struct device *dev)
{

	return 0;
}

static int rk3288_dmc_resume(struct device *dev)
{

	return 0;
}
#endif

static UNIVERSAL_DEV_PM_OPS(rk3288_dmc_pm,
				rk3288_dmc_suspend,
				rk3288_dmc_resume, NULL);



static const struct of_device_id rk3288_dmc_of_match[] = {
	{ .compatible = "rockchip,rk3288-dmc", },
	{},
};
MODULE_DEVICE_TABLE(of, rk32xx_dmc_of_match);


#define CLKSEL_DDR_DIV_CON_MASK 0x7
#define CLKSEL_DDR_CLK_PLL_SHIFT 0x2
#define CLKSEL_DDR_CLK_PLL_MASK 0x3

/* * * * * * * * * * * * * * * * * * * * * * * * * *
 * Common clock framework callback implementations *
 * * * * * * * * * * * * * * * * * * * * * * * * * */
unsigned long rk3288_dmc_recalc_rate(struct clk_hw *hw, unsigned long parent_rate)
{
	struct rk3288_dmc *dmc = container_of(hw, struct rk3288_dmc, hw);
	//u32 val;
	//u32 div;

	//val = readl(dmc->cru + 0xc8);
	//val = pCRU_Reg->CRU_CLKSEL_CON[26];
	//div = (val & CLKSEL_DDR_DIV_CON_MASK)+1;
	//parent_rate = __clk_get_rate(__clk_get_parent(hw->clk));	
	return dmc->cur_freq*1000000;
}

long rk3288_dmc_round_rate(struct clk_hw *hw, unsigned long rate,
			unsigned long *parent_rate)
{
	rate = rk3288_dmc_set_dpll(rate/1000000,0);

	return rate*1000000;
}

#ifdef RK3288_CLK_DMC_POLL_VOP_VBANK
static int rk3288_dmc_poll_vop_vblank(void)
{
	struct rk3288_dmc *dmc = platform_get_drvdata(dmc_pdev);
	u32 int_reg;
	int ret;
	int_reg = readl(dmc->vop + 0x0020);	
	if (int_reg & (1<<6)){
		if (int_reg & (1<<2)) {
			writel(int_reg | (1<<10),dmc->vop + 0x0020);
			ret = RK_LF_STATUS_FC;
		} else
			ret = RK_LF_STATUS_FR;
	} else {
		ret = RK_LF_STATUS_NC;
	}

	return ret;
}

bool rk3288_dmc_poll_wait_frame_complete(void)
{
	u32 timeout = RK_LF_MAX_TIMEOUT;

	if (rk3288_dmc_poll_vop_vblank() == RK_LF_STATUS_NC) {
		return false;
	}

	while (!(rk3288_dmc_poll_vop_vblank() == RK_LF_STATUS_FR) && --timeout)
		;	

	while (!(rk3288_dmc_poll_vop_vblank() == RK_LF_STATUS_FC) && --timeout)
		;

	return true;
}
#endif

#define PAUSE_CPU_STACK_SIZE  (64)
extern void call_with_stack(void (*fn)(void *), void *arg, void *sp);
char *sram_stack;
static u32 dmc_set_rate_single_cpu(void *arg)
{
	struct rk3288_dmc *dmc = (struct rk3288_dmc *)arg;
	unsigned long flags;
	
	#ifdef RK3288_CLK_DMC_POLL_VOP_VBANK
	rk3288_dmc_poll_wait_frame_complete();
	#endif

	/** 1. Make sure there is no host access */
	local_irq_save(flags);
	local_fiq_disable();
	flush_tlb_all();
	isb();

	call_with_stack(&dmc_set_rate_in_sram,
			(void*)dmc,
			(void*)(sram_stack - (3*PAUSE_CPU_STACK_SIZE)));

	local_fiq_enable();
	local_irq_restore(flags);
	return dmc->cur_freq;
}

u32 cpu_stack_idx[4][4]={
		{3,0,1,2},
		{2,3,0,1},
		{2,1,3,0},
		{0,1,2,3},
};
static void pause_cpu(void *info)
{
	unsigned int cpu = raw_smp_processor_id();
	unsigned long flags;

	local_irq_save(flags);
	local_fiq_disable();
	
	call_with_stack(&pause_cpu_in_sram,
			(void *)cpu,
			(void *)(sram_stack - cpu_stack_idx[major_cpu][cpu]*PAUSE_CPU_STACK_SIZE));

	local_fiq_enable();
	local_irq_restore(flags);
}

static void wait_cpu(void *info)
{
}

static int call_with_single_cpu(u32 (*fn)(void *arg), void *arg)
{
	int timeout = 0;
	u64 timeout_ns, now_ns;
	unsigned int cpu;
	unsigned int this_cpu = smp_processor_id();
	int ret = 0;

	dmc_print("this_cpu=%d\n", this_cpu);
	cpu_maps_update_begin();
	local_bh_disable();
	set_major_cpu_paused(this_cpu,true);
	smp_call_function((smp_call_func_t)pause_cpu, NULL, 0);

	dmc_print("wait anther cpu\n");
	timeout_ns = ktime_to_ns(ktime_add_ns(ktime_get(), NSEC_PER_SEC));
	for_each_online_cpu(cpu) {
		if (cpu == this_cpu)
			continue;
		now_ns = ktime_to_ns(ktime_get());
		while (!is_cpuX_paused(cpu) && (now_ns < timeout_ns))
			;
		if (now_ns >= timeout_ns)
			timeout = 1;
		if (timeout) {
			pr_err("pause cpu %d timeout\n", cpu);
			goto out;
		}
	}

	dmc_print("change freq enter\n");
	ret = fn(arg);
	dmc_print("change freq exit\n");

out:
	set_major_cpu_paused(this_cpu,false);
	local_bh_enable();
	smp_call_function(wait_cpu, NULL, true);
	cpu_maps_update_done();

	return ret;
}

void dump_dmc_var(struct rk3288_dmc *dmc)
{
	u32 i;
	u32 *p;
	
	printk("cur_freq=%d\n", dmc->cur_freq);
	printk("target_freq=%d\n", dmc->target_freq);
	printk("freq_slew=%d\n", dmc->freq_slew);
	printk("dqstr_value=%x\n", dmc->dqstr_value);
	printk("arm_freq=%d\n", dmc->arm_freq);
	printk("channel_num=%d\n", dmc->channel_num);
	printk("dtar[0]=%x\n", dmc->dtar[0]);
	printk("dtar[1]=%x\n", dmc->dtar[1]);
	printk("ddr_regs[0]=%x\n", (u32)dmc->ddr_regs[0]);
	printk("ddr_regs[1]=%x\n", (u32)dmc->ddr_regs[1]);
	printk("phy_regs[0]=%x\n", (u32)dmc->phy_regs[0]);
	printk("phy_regs[1]=%x\n", (u32)dmc->phy_regs[1]);

	printk("cru=%x\n", (u32)dmc->cru);
	printk("grf=%x\n", (u32)dmc->grf);
	printk("pmu=%x\n", (u32)dmc->pmu);
	printk("sgrf=%x\n", (u32)dmc->sgrf);
	printk("noc=%x\n", (u32)dmc->noc);
	printk("sram=%x\n", (u32)dmc->sram);

	printk("ddr_type=%d\n", dmc->ddr_type);
	printk("ddr_capability_per_die=%x\n", dmc->ddr_capability_per_die);

	p=(u32*)dmc->oftimings;
	printk("dmc_oftiming:\n");
	for(i=0;i<sizeof(struct dmc_oftiming)/4; i+=4){
			printk("%8d %8d %8d %8d\n", \
				   p[i],\
				   p[i+1],\
				   p[i+2],\
				   p[i+3]);
		}

	p=(u32*)&(dmc->regtiming->pctl_timing);
	printk("pctl_timing:\n");
	for(i=0;i<sizeof(PCTL_TIMING_T)/4; i+=4){
			printk("%8x %8x %8x %8x\n", \
				   p[i],\
				   p[i+1],\
				   p[i+2],\
				   p[i+3]);
		}

	p=(u32*)&(dmc->regtiming->phy_timing);
	printk("phy_timing:\n");
	for(i=0;i<sizeof(PHY_TIMING_T)/4; i+=4){
			printk("%8x %8x %8x %8x\n", \
				   p[i],\
				   p[i+1],\
				   p[i+2],\
				   p[i+3]);
		}

	p=(u32*)&(dmc->regtiming->noc_timing);
	printk("noc_timing:\n");
	for(i=0;i<sizeof(NOC_TIMING_T)/4; i+=4){
			printk("%8x %8x %8x %8x\n", \
				   p[i],\
				   p[i+1],\
				   p[i+2],\
				   p[i+3]);
		}

	p=(u32*)&(dmc->regtiming->noc_activate);
	printk("noc_activate:\n");
	for(i=0;i<sizeof(NOC_ACTIVATE_T)/4; i+=4){
			printk("%8x %8x %8x %8x\n", \
				   p[i],\
				   p[i+1],\
				   p[i+2],\
				   p[i+3]);
		}
}

static int ddr_change_freq(struct rk3288_dmc *dmc)
{
	int ret;
	#if defined DMCFREQ_SET_CPUFREQ_ENABLE
	unsigned long cpufreq_min_val,cpufreq_max_val;
	#endif

	if(!(readl(dmc->vop + 0x0020) & (1<<6)))
		return 0;

	dmc_print("ddr_change_freq:screen_ft_us=%lu\n",dmc->freq_t.screen_ft_us);

	ddr_get_parameter(dmc);
	#if defined DMC_DEBUG
	//dump_dmc_var(dmc);
	#endif

	#if defined DMCFREQ_SET_CPUFREQ_ENABLE
	cpufreq_apply_get_limit(&cpufreq_min_val,&cpufreq_max_val); 
	cpufreq_apply_set_min(cpufreq_max_val);
	#endif

	#ifdef RK3288_CLK_DMC_POLL_VOP_VBANK
	//rk3288_dmc_poll_wait_frame_complete();
	#endif
	ret = call_with_single_cpu(&dmc_set_rate_single_cpu, (void*)dmc);

	#if defined DMCFREQ_SET_CPUFREQ_ENABLE
	cpufreq_apply_set_min(cpufreq_min_val);
	#endif

	return ret;
}

int rk3288_dmc_set_rate(struct clk_hw *hw, unsigned long rate,
		 unsigned long parent_rate)
{
	struct rk3288_dmc *dmc = container_of(hw, struct rk3288_dmc, hw);
	u32 ret;

	//dev_info(&dmc->pdev->dev, "rate=%ld\n", rate);
	dmc->target_freq = rk3288_dmc_set_dpll(rate/1000000,0);

	dmc_print("-cym->dmc->target_freq=%d\n",dmc->target_freq);
	ret = ddr_change_freq(dmc);	
	dmc_print("-cym->dmc->cur_freq=%d ret=%d\n",dmc->cur_freq,ret);

	return 0;
}

u8 rk3288_dmc_get_parent(struct clk_hw *hw)
{
	struct rk3288_dmc *dmc = container_of(hw, struct rk3288_dmc, hw);
	u32 val;

	val = readl(dmc->cru + 0xC8);
	//val = pCRU_Reg->CRU_CLKSEL_CON[26];

	return (val>>CLKSEL_DDR_CLK_PLL_SHIFT) & CLKSEL_DDR_CLK_PLL_MASK;
}

const char *dmc_parent_clk_names[] = {
	"dpll",
	"gpll"
};

const struct clk_ops rk3288_clk_dmc_ops = {
	.recalc_rate = rk3288_dmc_recalc_rate,
	.round_rate = rk3288_dmc_round_rate,
	.set_rate = rk3288_dmc_set_rate,
	.get_parent = rk3288_dmc_get_parent,
};

#if defined RK3288_CLK_DMC_DEV_ATTR_DEBUG
static ssize_t ddr_change_show(struct device *d,
                                    struct device_attribute *attr, char *buf)
{
	struct clk *clk;
	int ret = 0;
	clk = clk_get(NULL, "ddrtest");
	if (IS_ERR(clk)) {
		ret = PTR_ERR(clk);
		return sprintf(buf,"failed to get ddrtest clock\n");
	}

	return sprintf(buf, "%ld\n",clk_get_rate(clk));
}

static ssize_t ddr_change_store(struct device *d,
                                    struct device_attribute *attr, char *buf, size_t count)
{
	int ret = 0;
	u32 freq = simple_strtoul(buf, NULL, 10);

	struct clk *clk;
	clk = clk_get(NULL, "ddrtest");
	if (IS_ERR(clk)) {
		ret = PTR_ERR(clk);
		pr_err("failed to get ddrtest clock: %d\n", ret);
		goto out;
	}

	clk_set_rate(clk, freq*1000000);
out:
	return count;
}

static ssize_t ddr_auto_pd_show(struct device *d,
									struct device_attribute *attr, char *buf)
{
	struct rk3288_dmc *dmc = platform_get_drvdata(dmc_pdev);

	return sprintf(buf,"%d\n",(readl(dmc->ddr_regs[0]+0x80)>>8)&0xff);
}

static ssize_t ddr_auto_pd_store(struct device *d,
									struct device_attribute *attr, char *buf, size_t count)
{
	struct rk3288_dmc *dmc = platform_get_drvdata(dmc_pdev);
	int ret = 0;
	struct clk *clk;

	dmc->oftimings->pd_cnt = simple_strtoul(buf, NULL, 10);

	clk = clk_get(NULL, "ddrtest");
	if (IS_ERR(clk)) {
		ret = PTR_ERR(clk);
		pr_err("failed to get ddrtest clock: %d\n", ret);
		goto out;
	}

	clk_set_rate(clk, clk_get_rate(clk)+1);
out:
	return count;
}

static ssize_t ddr_auto_sr_show(struct device *d,
									struct device_attribute *attr, char *buf)
{
	struct rk3288_dmc *dmc = platform_get_drvdata(dmc_pdev);

	return sprintf(buf,"%d\n",readl(dmc->ddr_regs[0]+0x7c)&0xff);
}

static ssize_t ddr_auto_sr_store(struct device *d,
									struct device_attribute *attr, char *buf, size_t count)
{
	struct rk3288_dmc *dmc = platform_get_drvdata(dmc_pdev);
	int ret = 0;
	struct clk *clk;

	dmc->oftimings->sr_cnt = simple_strtoul(buf, NULL, 10);

	clk = clk_get(NULL, "ddrtest");
	if (IS_ERR(clk)) {
		ret = PTR_ERR(clk);
		pr_err("failed to get ddrtest clock: %d\n", ret);
		goto out;
	}

	clk_set_rate(clk, clk_get_rate(clk)+1);
out:
	return count;
}

static DEVICE_ATTR(ddr_change, S_IRUGO | S_IWUSR, ddr_change_show, ddr_change_store);
static DEVICE_ATTR(ddr_auto_pd, S_IRUGO | S_IWUSR, ddr_auto_pd_show, ddr_auto_pd_store);
static DEVICE_ATTR(ddr_auto_sr, S_IRUGO | S_IWUSR, ddr_auto_sr_show, ddr_auto_sr_store);
#endif

static __attribute__((aligned(4096))) u32 dmc_data_training_buf[32+8192/4];	//data in two channel even use max stride
struct STRIDE_INFO_Tag
{
	u32 size;
	u32 half_cap;
};

static const struct STRIDE_INFO_Tag   stride_info[]={
    {0x10000000,0x10000000},  // 256
    {0x20000000,0x20000000},  // 512
    {0x40000000,0x40000000},  // 1G
    {0x80000000,0x80000000},  // 2G
    
    {128,0x20000000},
    {256,0x20000000},
    {512,0x20000000},
    {4096,0x20000000},
    
    {128,0x40000000},
    {256,0x40000000},
    {512,0x40000000},
    {4096,0x40000000},

    {128,0x80000000},
    {256,0x80000000},
    {512,0x80000000},
    {4096,0x80000000},

    {128,0x60000000},
    {256,0x60000000},
    {512,0x60000000},
    {4096,0x60000000},

    {0,0x20000000},
    {0,0x40000000},
    {0,0x80000000},
    {0,0x80000000},  // 4GB

    {0,0},  //reserved
    {0,0},  //reserved
    
    {0,0},
    {128,0},
};

static const uint16_t  ddr_cfg_2_rbc[] =
{
    /****************************/
    // [8:7]  bank(n:n bit bank)
    // [6:4]  row(12+n)
    // [3:2]  bank(n:n bit bank)
    // [1:0]  col(9+n)
    /****************************/
    //all config have (13col,3bank,16row,1cs)
    //bank,  row,   bank, col	       col bank row(32bit)
    ((3<<7)|(3<<4)|(0<<2)|2),  // 0	11   8	 15
    ((0<<7)|(1<<4)|(3<<2)|1),  // 1	10   8	 13
    ((0<<7)|(2<<4)|(3<<2)|1),  // 2	10   8	 14
    ((0<<7)|(3<<4)|(3<<2)|1),  // 3	10   8	 15
    ((0<<7)|(4<<4)|(3<<2)|1),  // 4	10   8	 16
    ((0<<7)|(1<<4)|(3<<2)|2),  // 5	11   8	 13  // 32bit not use
    ((0<<7)|(2<<4)|(3<<2)|2),  // 6	11   8	 14
    ((0<<7)|(3<<4)|(3<<2)|2),  // 7	11   8	 15
    ((0<<7)|(1<<4)|(3<<2)|0),  // 8	9    8	 13
    ((0<<7)|(2<<4)|(3<<2)|0),  // 9	9    8	 14
    ((0<<7)|(3<<4)|(3<<2)|0),  // 10	9    8	 15
    ((0<<7)|(2<<4)|(2<<2)|0),  // 11	9    4	 14
    ((0<<7)|(1<<4)|(2<<2)|1),  // 12	10   4	 13
    ((0<<7)|(0<<4)|(2<<2)|2),  // 13	11   4	 12
    ((3<<7)|(4<<4)|(0<<2)|1),  // 14	10   8	 16 / 10, 4,15 / 10, 8, 15
    ((0<<7)|(4<<4)|(3<<2)|2),  // 15	11   8	 16
};

void dmc_get_buf_channel_addr(struct rk3288_dmc *dmc, u32 *p_ch_addr)
{
	u32 addr;
	u32 stride;
	u32 stride_size;
	u32 stride_half_cap;
	u32 soc_addr[2];

	/*caculate aglined physical address*/
	addr =  __pa((unsigned long)dmc_data_training_buf);
	if (addr&0x3F){
		/*64byte align need*/
		addr += (64 - (addr&0x3F));
	}
	//addr -= DRAM_PHYS;

	if (dmc->channel_num == 1){
		p_ch_addr[0] = addr;
		p_ch_addr[1] = addr;
		return;
	}
	
	/*find stride info*/
	stride = readl_relaxed(dmc->sgrf + 0x8) &0x1F; 
	stride_size = stride_info[stride].size;
	stride_half_cap = stride_info[stride].half_cap;
	dev_info(&dmc->pdev->dev, "stride=%d, size=%d, stride_half_cap=%x\n", \
		  stride,stride_size,stride_half_cap);
	/*get soc addr*/
	if (addr & stride_size){
		/*odd stride size*/
		soc_addr[0] = addr + stride_size;
		soc_addr[1] = addr;
	}else{
		soc_addr[0] = addr;
		soc_addr[1] = addr + stride_size;
	}
	dev_info(&dmc->pdev->dev, "socAddr[0]=0x%x, soc_addr[1]=0x%x\n", \
		  soc_addr[0], soc_addr[1]);
	/*3GB stride*/
	if ((stride >= 0x10) && (stride <= 0x13)){
		/*conver to ch addr*/
		if (addr < 0x40000000){
			p_ch_addr[0] = soc_addr[0];
			p_ch_addr[1] = soc_addr[1] - stride_size;
		}else if (addr < 0x80000000) {
			p_ch_addr[0] = soc_addr[0] - \
				     0x40000000 + stride_size;
			p_ch_addr[1] = soc_addr[1] - 0x40000000;
		}else if (addr < 0xA0000000){
			p_ch_addr[0] = soc_addr[0] - 0x40000000;
			p_ch_addr[1] = soc_addr[1] - \
				     0x40000000 - stride_size;
		}else{
			p_ch_addr[0] = soc_addr[0] - \
				     0x60000000 + stride_size;
			p_ch_addr[1] = soc_addr[1] - 0x60000000;
		}
	}else{
		/*conver to ch addr*/
		if (addr <  stride_half_cap){
			p_ch_addr[0] = soc_addr[0];
			p_ch_addr[1] = soc_addr[1] - stride_size;
		} else{
			p_ch_addr[0] = soc_addr[0] - \
				     stride_half_cap + stride_size;
			p_ch_addr[1] = soc_addr[1] - stride_half_cap;
		}
	}
}

static void dmc_init_dtar(struct rk3288_dmc *dmc)
{
	u32 ch_addr[2];
	u32 ch;
	u32 col;
	u32 row;
	u32 bank;
	u32 bw;
	u32 conf;

	dmc_get_buf_channel_addr(dmc, ch_addr);
	dev_info(&dmc->pdev->dev, "ch_addr[0]=0x%x, ch_addr[1]=0x%x\n", ch_addr[0], ch_addr[1]);

	for(ch=0;ch<dmc->channel_num;ch++){
		/*find out col£¬row£¬bank,config*/
		row = (13+((readl(dmc->pmu + 0x9c)>>(6+(ch)*16))&0x3));
		bank = (3-((readl(dmc->pmu + 0x9c)>>(8+(ch)*16))&0x1));
		col = (9+((readl(dmc->pmu + 0x9c)>>(9+(ch)*16))&0x3));
		bw = (2>>((readl(dmc->pmu + 0x9c)>>(2+(ch)*16))&0x3));
		conf = readl(dmc->noc + (ch ? 0x80:0) + 0x8);
		/*according different address mapping, caculate DTAR register value*/
		dmc->dtar[ch] = 0;
		dmc->dtar[ch] |= ((ch_addr[ch])>>bw) & ((0x1<<col)-1);  // col
		dmc->dtar[ch] |= (((ch_addr[ch])>>(bw+col+((ddr_cfg_2_rbc[conf]>>2)&0x3))) & ((0x1<<row)-1)) << 12;  // row
		if(((ddr_cfg_2_rbc[conf]>>7)&0x3)==3){
			dmc->dtar[ch] |= ((((ch_addr[ch])>>(bw+col+row)) & ((0x1<<bank)-1))	<< 28);  // bank
		}else{
			dmc->dtar[ch] |= ((((ch_addr[ch])>>(bw+col)) & 0x7) << 28);	// bank
		}
	}
	dev_info(&dmc->pdev->dev, "dtar[0]=0x%x, dtar[1]=0x%x\n", dmc->dtar[0], dmc->dtar[1]);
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
	
	if(ch)
		dev_info(&dmc->pdev->dev, "Channel b: \n");
	else
		dev_info(&dmc->pdev->dev, "Channel a: \n");

	tmp = readl(dmc->phy_regs[ch] + 0x30) & 0x7;
	if((tmp ==  LPDDR2) \
	     && (((readl(dmc->pmu + 0x9c)>>13)&0x7) == 6))
		tmp = LPDDR3;
	switch(tmp){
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

	/*get capability per chip, not total size, used for calculate tRFC*/
	channel_bw = (2>>((readl(dmc->pmu + 0x9c)>>(2+(ch)*16))&0x3));
	die_bw = (2>>((readl(dmc->pmu + 0x9c)>>((ch)*16))&0x3));
	cs0_row = (13+((readl(dmc->pmu + 0x9c)>>(6+(ch)*16))&0x3));
	cs1_row = (13+((readl(dmc->pmu + 0x9c)>>(4+(ch)*16))&0x3));
	col = (9+((readl(dmc->pmu + 0x9c)>>(9+(ch)*16))&0x3));
	bank = (3-((readl(dmc->pmu + 0x9c)>>(8+(ch)*16))&0x1));
	cs_cnt = (((readl(dmc->pmu + 0x9c)>>(11+(ch)*16))&0x1)+1);
	
	die_cnt = (8<<channel_bw)/(8<<die_bw);
	tmp = (1 << (cs0_row + col + bank + channel_bw));
	if ((tmp/die_cnt) > dmc->ddr_capability_per_die)
		dmc->ddr_capability_per_die = tmp/die_cnt;
	
	if(cs_cnt > 1)
		tmp += tmp >> (cs0_row - cs1_row);
	if(((readl(dmc->pmu + 0x9c)>>(30+(ch)))&0x1))
		tmp = tmp*3/4;
	
	dev_info(&dmc->pdev->dev, "Bus Width=%d Col=%d Bank=%d Row=%d CS=%d Total Capability=%dMB\n",
	                                                                channel_bw*16,\
	                                                                col, \
	                                                                (0x1<<bank), \
	                                                                cs0_row, \
	                                                                cs_cnt, \
	                                                                (tmp>>20));
	dmc->cur_freq = readl(dmc->ddr_regs[0] + 0xC0);
	dev_info(&dmc->pdev->dev, "freq = %dMHz\n", dmc->cur_freq);
}

/* SRAM section definitions from the linker */
extern char __sram_code_start, __ssram_code_text, __esram_code_text;
extern char __sram_data_start, __ssram_data, __esram_data;
void rk3288_sram_init(void)
{
	char *start;
	char *end;
	char *ram;

	/*
	 * Normally devicemaps_init() would flush caches and tlb after
	 * mdesc->map_io(), but since we're called from map_io(), we
	 * must do it here.
	 */
	local_flush_tlb_all();
	flush_cache_all();

	memset((char *)RK3288_SRAM_BASE,0x0,64*1024);

	/* Copy code from RAM to SRAM CODE */
	start = &__ssram_code_text;
	end   = &__esram_code_text;
	ram   = &__sram_code_start;

	if(start != (char *)RK3288_SRAM_BASE){
		printk("lds:load address != SRAM_BASE\n");
		while(1);
	}
	
	memcpy(start, ram, (end-start));
	flush_icache_range((unsigned long) start, (unsigned long) end);

	printk("CPU SRAM: copied sram code from %p to %p - %p\n", ram, start, end);

	if (0 == memcmp(start, ram, (end-start)))
		printk("CPU SRAM: checked sram code from %p to %p - %p\n", ram, start, end);

	/* Copy data from RAM to SRAM DATA */
	start = &__ssram_data;
	end   = &__esram_data;
	ram   = &__sram_data_start;
	memcpy(start, ram, (end-start));

	printk("CPU SRAM: copied sram data from %p to %p - %p\n", ram, start, end);

	
	if (0 == memcmp(start, ram, (end-start)))
			printk("CPU SRAM: checked sram data from %p to %p - %p\n", ram, start, end);
}

static int rk3288_dmc_probe(struct platform_device *pdev)
{
	struct rk3288_dmc *dmc;
	int i,ret=0;
	struct device_node *node;
	struct resource node_res;
	struct clk_init_data init;
	struct clk *clk;
	void __iomem *sram_phy;
	dmc_pdev = pdev;

	dev_info(&pdev->dev, "rk3288_dmc_probe entry\n");
	dmc = devm_kzalloc(&pdev->dev, sizeof(struct rk3288_dmc), GFP_KERNEL);
	if (!dmc) {
		dev_err(&pdev->dev, "no memory for state\n");
		return -ENOMEM;
	}

	dmc->pdev = pdev;
	platform_set_drvdata(pdev, dmc);

	#if defined RK3288_CLK_DMC_DEV_ATTR_DEBUG
/*	dmc_kobj = kobject_create_and_add("ddr_test", NULL);
	if(dmc_kobj == NULL)
		printk("%s kobject create fail\n", __func__);
*/
	ret = device_create_file(&pdev->dev, &dev_attr_ddr_change);
	if(ret){
		dev_err(&pdev->dev, "sysfs create file fail\n");
	}

	ret = device_create_file(&pdev->dev, &dev_attr_ddr_auto_pd);
	if(ret){
		dev_err(&pdev->dev, "sysfs create file fail dev_attr_ddr_auto_pd\n");
	}

	ret = device_create_file(&pdev->dev, &dev_attr_ddr_auto_sr);
	if(ret){
		dev_err(&pdev->dev, "sysfs create file fail dev_attr_ddr_auto_sr\n");
	}
	#endif

	/*get cru,gru and pmu base regs*/
	node = of_parse_phandle(pdev->dev.of_node, "rockchip,cru", 0);
	ret = of_address_to_resource(node, 0, &node_res);
	if (ret)
		dev_err(&pdev->dev, "failed to get CRU registers\n");

	dmc->cru = devm_ioremap(&pdev->dev, node_res.start,
				resource_size(&node_res));
	if (!dmc->cru) {
		dev_err(&pdev->dev, "could not map CRU registers\n");
		return -ENOMEM;
	}

	node = of_parse_phandle(pdev->dev.of_node, "rockchip,grf", 0);
	ret = of_address_to_resource(node, 0, &node_res);
	if (ret)
		dev_err(&pdev->dev, "failed to get GRF registers\n");

	dmc->grf = devm_ioremap(&pdev->dev, node_res.start,
				resource_size(&node_res));
	if (!dmc->grf) {
		dev_err(&pdev->dev, "could not map GRF registers\n");
		return -ENOMEM;
	}

	node = of_parse_phandle(pdev->dev.of_node, "rockchip,pmu", 0);
	ret = of_address_to_resource(node, 0, &node_res);
	if (ret)
		dev_err(&pdev->dev, "failed to get PMU registers\n");

	dmc->pmu = devm_ioremap(&pdev->dev, node_res.start,
				resource_size(&node_res));
	if (!dmc->pmu) {
		dev_err(&pdev->dev, "could not map PMU registers\n");
		return -ENOMEM;
	}
	
	#if defined RK3288_CLK_DMC_POLL_VOP_VBANK
	node = of_parse_phandle(pdev->dev.of_node, "rockchip,vop", 0);
	ret = of_address_to_resource(node, 0, &node_res);
	if (ret)
		dev_err(&pdev->dev, "failed to get VOP registers\n");
	
	dmc->vop = devm_ioremap(&pdev->dev, node_res.start,
				resource_size(&node_res));
	if (!dmc->vop) {
		dev_err(&pdev->dev, "could not map VOP registers\n");
		return -ENOMEM;
	}
	#endif

	node = of_parse_phandle(pdev->dev.of_node, "rockchip,sgrf", 0);
	ret = of_address_to_resource(node, 0, &node_res);
	if (ret)
		dev_err(&pdev->dev, "failed to get SGRF registers\n");
	dmc->sgrf = devm_ioremap(&pdev->dev, node_res.start,
				resource_size(&node_res));
	if (!dmc->sgrf) {
		dev_err(&pdev->dev, "could not map SGRF registers\n");
		return -ENOMEM;
	}
	dev_info(&pdev->dev, "SGRF=%x\n", readl(dmc->sgrf));

	node = of_parse_phandle(pdev->dev.of_node, "rockchip,noc", 0);
	ret = of_address_to_resource(node, 0, &node_res);
	if (ret)
		dev_err(&pdev->dev, "failed to get NOC registers\n");

	dmc->noc = devm_ioremap(&pdev->dev, node_res.start,
				resource_size(&node_res));
	if (!dmc->noc) {
		dev_err(&pdev->dev, "could not map NOC registers\n");
		return -ENOMEM;
	}

	node = of_parse_phandle(pdev->dev.of_node, "rockchip,sram", 0);
	ret = of_address_to_resource(node, 0, &node_res);
	if (ret)
		dev_err(&pdev->dev, "failed to get SRAM registers\n");

	#if 0
	dmc->sram = devm_ioremap(&pdev->dev, node_res.start,
				resource_size(&node_res));
	if (!dmc->sram) {
		dev_err(&pdev->dev, "could not map SRAM registers\n");
		return -ENOMEM;
	}
	#else
	dev_info(&pdev->dev, "sram ioremap\n");
	//dmc->sram = __arm_ioremap_exec(RK3288_SRAM_PHYS,RK3288_SRAM_SIZE,0);
	dmc->sram = RK3288_SRAM_BASE;
	//dmc->sram = SRAM_CODE_OFFSET;
	sram_phy = ioremap_nocache(0xff700000,RK3288_SRAM_SIZE);
	#endif
	dev_info(&pdev->dev, "sram=%x\n", (u32)dmc->sram);
	sram_stack = SRAM_DATA_END;

	if(RK3288_SRAM_BASE != dmc->sram){
		printk("IORAMP:ioremap address != SRAM_BASE\n");
		while(1);
	}
	
	dev_info(&pdev->dev, "rk3288_sram_init\n");
	rk3288_sram_init();
	dev_info(&pdev->dev, "sram[0]=%x, sram[1]=%x, sram[2]=%x, sram[3]=%x, \n", \
		                 readl(dmc->sram + 0x0),
		                 readl(dmc->sram + 0x4),
		                 readl(dmc->sram + 0x8),
		                 readl(dmc->sram + 0xc));

	dev_info(&pdev->dev, "sram[0x1350]=%x, sram[0x1354]=%x, sram[0x1358]=%x, sram[0x135c]=%x, \n", \
		                 readl(dmc->sram + 0x1350),
		                 readl(dmc->sram + 0x1354),
		                 readl(dmc->sram + 0x1358),
		                 readl(dmc->sram + 0x135c));

	dev_info(&pdev->dev, "PHY:sram[0]=%x, sram[1]=%x, sram[2]=%x, sram[3]=%x, \n", \
		                 readl(sram_phy + 0x0),
		                 readl(sram_phy + 0x4),
		                 readl(sram_phy + 0x8),
		                 readl(sram_phy + 0xc));

	dev_info(&pdev->dev, "PHY:sram[0x1350]=%x, sram[0x1354]=%x, sram[0x1358]=%x, sram[0x135c]=%x, \n", \
		                 readl(sram_phy + 0x1350),
		                 readl(sram_phy + 0x1354),
		                 readl(sram_phy + 0x1358),
		                 readl(sram_phy + 0x135c));

	/*get memory controller channel number*/
	dmc->channel_num = (1+((readl(dmc->pmu + 0x9c)>>12)&0x1));
	dev_info(&pdev->dev, "pmu=%x\n", readl(dmc->pmu + 0x9c));

	dmc->ddr_capability_per_die = 0;
	/*get memory controller base regs */
	for (i = 0; i < dmc->channel_num ;i++) {
		struct resource *res;

		res = platform_get_resource(pdev, IORESOURCE_MEM, i*2);
		dmc->ddr_regs[i] = devm_ioremap_resource(&pdev->dev, res);
		if (IS_ERR(dmc->ddr_regs[i]))
			return PTR_ERR(dmc->ddr_regs[i]);

		res = platform_get_resource(pdev, IORESOURCE_MEM, i*2+1);
		dmc->phy_regs[i] = devm_ioremap_resource(&pdev->dev, res);
		if (IS_ERR(dmc->phy_regs[i]))
			return PTR_ERR(dmc->phy_regs[i]);

		dmc_init_ddr_info(dmc, i);
	}

	/*load timings from dts*/
	node = of_get_child_by_name(pdev->dev.of_node, "timings");
	if (node) {
		ret = rk3288_dmc_load_timings_from_dt(dmc, node);
		if (ret){
			return ret;
		}
	}else{
		dev_err(&pdev->dev, "needs timings property\n");
	}

	dev_info(&pdev->dev, "rk3288_dmc_set_dpll enter\n");
	dev_info(&pdev->dev, "rk3288_dmc_set_dpll %d\n", \
			rk3288_dmc_set_dpll(400,0));
	
	dev_info(&pdev->dev, "dmc_get_regtiming_addr enter\n");
	dmc->regtiming = (struct dmc_regtiming *)dmc_get_regtiming_addr();
	//dmc->regtiming = devm_kzalloc(&pdev->dev, sizeof(struct dmc_regtiming), GFP_KERNEL);
	if (!dmc->regtiming) {
		dev_err(&pdev->dev, "no memory for state\n");
		return -ENOMEM;
	}
	dev_info(&pdev->dev, "regtiming=%x\n", (u32)dmc->regtiming);

	/*transform data training buf to DTAR register*/
	dmc_init_dtar(dmc);

	/*register ddr clock*/
	init.name = "ddrtest";
	init.ops = &rk3288_clk_dmc_ops;
	init.flags = 0;
	init.parent_names = dmc_parent_clk_names;
	init.num_parents = ARRAY_SIZE(dmc_parent_clk_names);

	dmc->hw.init = &init;

	clk = devm_clk_register(&pdev->dev, &dmc->hw);
	if (IS_ERR(clk)) {
		return PTR_ERR(clk);
	}
	clk_register_clkdev(clk, "ddrtest", NULL);

	platform_set_drvdata(dmc_pdev, dmc);

	#if defined DMCFREQ_SET_CPUFREQ_ENABLE
	notify_device = kzalloc(sizeof(struct cpufreq_dmc_device),
				  GFP_KERNEL);
	if (!notify_device)
		return -ENOMEM;

	/* Register the notifier for first cpufreq cooling device */
	cpufreq_register_notifier(&dmc_cpufreq_policy_notifier_block,
				  CPUFREQ_POLICY_NOTIFIER);
	#endif

	#if defined RK3288_CLK_DMC_POLL_VOP_VBANK
	/*register vblank notifier*/
	drm_vblank_register_notifier(&vbank_notifier_block);
	#endif

	dev_info(&pdev->dev, "rk3288_dmc_probe end\n");

	return 0;
}

static int rk3288_dmc_remove(struct platform_device *pdev)
{
	return 0;
}

static struct platform_driver rk3288_dmc_driver = {
	.probe = rk3288_dmc_probe,
	.remove = rk3288_dmc_remove,
	.driver = {
		.name = "rk3288-dmc",
		.owner = THIS_MODULE,
		.of_match_table = rk3288_dmc_of_match,
		.pm = &rk3288_dmc_pm,
	},
};
module_platform_driver(rk3288_dmc_driver);

MODULE_DESCRIPTION("rockchip rk3288 CLK DMC driver");
MODULE_LICENSE("GPL v2");
MODULE_ALIAS("platform:" "rk3288-dmc");
