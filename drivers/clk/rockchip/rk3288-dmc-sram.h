/*
* Copyright (C) Fuzhou Rockchip Electronics Co.Ltd
*
* This program is free software; you can redistribute it and/or modify it
* under the terms of the GNU General Public License as published by the
* Free Software Foundation; either version 2 of the License, or (at your
* option) any later version.
*/
#ifndef __RK3288_DMC_SRAM_H
#define __RK3288_DMC_SRAM_H

/* Tag variables with this */
#define __sramdata __section(.sram.data)
/* Tag constants with this */
#define __sramconst __section(.sram.rodata)
/* Tag functions inside SRAM called from outside SRAM with this */
#define __sramfunc __attribute__((long_call)) __section(.sram.text) noinline
/* Tag function inside SRAM called from inside SRAM  with this */
#define __sramlocalfunc __section(.sram.text)

#define NUM_MC_CHANNEL_MAX	2

typedef struct PCTRL_TIMING_Tag
{
    u32 ddrFreq;
    //Memory Timing Registers
    u32 togcnt1u;		   //Toggle Counter 1U Register
    u32 tinit;		   //t_init Timing Register
    u32 trsth;		   //Reset High Time Register
    u32 togcnt100n;		   //Toggle Counter 100N Register
    u32 trefi;		   //t_refi Timing Register
    u32 tmrd;		   //t_mrd Timing Register
    u32 trfc;		   //t_rfc Timing Register
    u32 trp;		   //t_rp Timing Register
    u32 trtw;		   //t_rtw Timing Register
    u32 tal;		   //AL Latency Register
    u32 tcl;		   //CL Timing Register
    u32 tcwl;		   //CWL Register
    u32 tras;		   //t_ras Timing Register
    u32 trc;		   //t_rc Timing Register
    u32 trcd;		   //t_rcd Timing Register
    u32 trrd;		   //t_rrd Timing Register
    u32 trtp;		   //t_rtp Timing Register
    u32 twr;		   //t_wr Timing Register
    u32 twtr;		   //t_wtr Timing Register
    u32 texsr;		   //t_exsr Timing Register
    u32 txp;		   //t_xp Timing Register
    u32 txpdll; 	   //t_xpdll Timing Register
    u32 tzqcs;		   //t_zqcs Timing Register
    u32 tzqcsi; 	   //t_zqcsi Timing Register
    u32 tdqs;		   //t_dqs Timing Register
    u32 tcksre; 	   //t_cksre Timing Register
    u32 tcksrx; 	   //t_cksrx Timing Register
    u32 tcke;		   //t_cke Timing Register
    u32 tmod;		   //t_mod Timing Register
    u32 trstl;		   //Reset Low Timing Register
    u32 tzqcl;		   //t_zqcl Timing Register
    u32 tmrr;		   //t_mrr Timing Register
    u32 tckesr; 	   //t_ckesr Timing Register
    u32 tdpd;		   //t_dpd Timing Register
}PCTL_TIMING_T;

typedef union DTPR_0_Tag
{
    u32 d32;
    struct
    {
	unsigned tMRD : 2;
	unsigned tRTP : 3;
	unsigned tWTR : 3;
	unsigned tRP : 4;
	unsigned tRCD : 4;
	unsigned tRAS : 5;
	unsigned tRRD : 4;
	unsigned tRC : 6;
	unsigned tCCD : 1;
    } b;
}DTPR_0_T;

typedef union DTPR_1_Tag
{
    u32 d32;
    struct
    {
	unsigned tAOND : 2;
	unsigned tRTW : 1;
	unsigned tFAW : 6;
	unsigned tMOD : 2;
	unsigned tRTODT : 1;
	unsigned reserved12_15 : 4;
	unsigned tRFC : 8;
	unsigned tDQSCK : 3;
	unsigned tDQSCKmax : 3;
	unsigned reserved30_31 : 2;
    } b;
}DTPR_1_T;

typedef union DTPR_2_Tag
{
    u32 d32;
    struct
    {
	unsigned tXS : 10;
	unsigned tXP : 5;
	unsigned tCKE : 4;
	unsigned tDLLK : 10;
	unsigned reserved29_31 : 3;
    } b;
}DTPR_2_T;

typedef struct PHY_TIMING_Tag
{
    DTPR_0_T  dtpr0;
    DTPR_1_T  dtpr1;
    DTPR_2_T  dtpr2;
    u32    mr[4];   //LPDDR2 no MR0, mr[2] is mDDR MR1
    u32    mr11;    //for LPDDR3 only
}PHY_TIMING_T;

typedef union NOC_TIMING_Tag
{
    u32 d32;
    struct
    {
	unsigned ActToAct : 6;
	unsigned RdToMiss : 6;
	unsigned WrToMiss : 6;
	unsigned BurstLen : 3;
	unsigned RdToWr : 5;
	unsigned WrToRd : 5;
	unsigned BwRatio : 1;
    } b;
}NOC_TIMING_T;

typedef union NOC_ACTIVATE_Tag
{
    u32 d32;
    struct 
    {
	unsigned Rrd : 4;  //bit[0:3]
	unsigned Faw : 6;  //bit[4:9]
	unsigned Fawbank : 1; //bit 10
	unsigned reserved : 21;
    } b;
}NOC_ACTIVATE_T;

struct dmc_regtiming{
    PCTL_TIMING_T  pctl_timing;
    PHY_TIMING_T   phy_timing;
    NOC_TIMING_T   noc_timing;
    NOC_ACTIVATE_T noc_activate;
};

struct dmc_oftiming {
	u32 normal_freq;
	u32 suspend_freq;
	u32 odt_disable_freq;
	u32 dll_disable_freq;	
	u32 sr_enable_freq;
	u32 pd_enable_freq;
	u32 sr_cnt;
	u32 pd_cnt;
	u32 ddr_speed_bin;
	u32 tRCD;
	u32 tRP;
};

struct ddr_freq_t {
	unsigned long long last_framedone_t;
	unsigned long long framedone_t;
	unsigned long screen_ft_us;
	unsigned long long t0;
	unsigned long long t1;
	unsigned long t2;	
	unsigned long t3;
};

typedef struct freq_tag{
	u32 nMHz;
	struct ddr_freq_t *p_ddr_freq_t;
}freq_t;

struct rk3288_dmc {
	struct platform_device *pdev;
	struct device *dev;
	struct clk_hw hw;
	struct clk *armclk;	

	u32 cur_freq;
	u32 target_freq;
	u32 freq_slew;
	u32 dqstr_value;
	u32 arm_freq;

	u32 channel_num;
	u32 dtar[NUM_MC_CHANNEL_MAX];
	void __iomem *ddr_regs[NUM_MC_CHANNEL_MAX];
	void __iomem *phy_regs[NUM_MC_CHANNEL_MAX];
	void __iomem *cru;
	void __iomem *grf;
	void __iomem *pmu;
	void __iomem *sgrf;
	void __iomem *noc;
	void __iomem *sram;
	void __iomem *vop;

	u32 ddr_type;
	struct ddr_freq_t freq_t;
	/*only record the max capability per die*/
	u32 ddr_capability_per_die;

	struct dmc_oftiming *oftimings;
	struct dmc_regtiming *regtiming;
 };

extern volatile u32 major_cpu;
u32 rk3288_dmc_get_pll_freq(u32 pll_id);
u32 rk3288_dmc_set_dpll(u32 nMHz, u32 set);
bool is_cpuX_paused(unsigned int cpu);
void set_major_cpu_paused(unsigned int cpu, bool pause);
void pause_cpu_in_sram(void *arg);
void dmc_set_rate_in_sram(void *arg);
u32 dmc_get_regtiming_addr(void);
void ddr_delayus(u32 us);

#endif
