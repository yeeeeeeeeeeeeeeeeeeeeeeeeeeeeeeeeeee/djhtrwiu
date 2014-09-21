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

#define CH_MAX		       (2)

#define DDR3_DLL_RESET	  (1<<8)
#define DDR3_DLL_DISABLE   (1)
#define LPDDR2_BL4     (0x2)
#define LPDDR2_BL8     (0x3)
#define DDR3_BL8	  (0)

 /*
  * PMU
  */
 //PMU_PWRDN_ST
#define pd_scu_pwr_st	    (1<<11)
#define pd_hevc_pwr_st	    (1<<10)
#define pd_gpu_pwr_st	    (1<<9)
#define pd_video_pwr_st     (1<<8)
#define pd_vio_pwr_st	    (1<<7)
#define pd_peri_pwr_st	    (1<<6)
#define pd_bus_pwr_st	   (1<<5)
 //PMU_IDLE_REQ
#define idle_req_hevc_cfg   (1<<9)
#define idle_req_cpup_cfg   (1<<8)
#define idle_req_dma_cfg    (1<<7)
#define idle_req_alive_cfg  (1<<6)
#define idle_req_core_cfg   (1<<5)
#define idle_req_vio_cfg    (1<<4)
#define idle_req_video_cfg  (1<<3)
#define idle_req_gpu_cfg    (1<<2)
#define idle_req_peri_cfg   (1<<1)
#define idle_req_bus_cfg    (1<<0)
 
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
 
#define idle_hevc   (1<<9)
#define idle_cpup   (1<<8)
#define idle_dma    (1<<7)
#define idle_alive  (1<<6)
#define idle_core   (1<<5)
#define idle_vio    (1<<4)
#define idle_video  (1<<3)
#define idle_gpu    (1<<2)
#define idle_peri   (1<<1)
#define idle_bus    (1<<0)
 
 //PMU_PWRMODE_CON
 /* ch=0, channel a
    ch=1, channel b
  */
#define ddrio_ret_de_req(ch)  (1<<(21+(ch)))
#define ddrc_gating_en(ch)    (1<<(19+(ch)))
#define ddrio_ret_en(ch)      (1<<(17+(ch)))
#define sref_enter_en(ch)     (1<<(15+(ch)))
 
 //PMU_PWR_STATE
#define SREF_EXIT	      (1<<26)
#define DDR_IO_PWRUP	      (1<<25)
 
 //PMU registers
 typedef volatile struct tagPMU_FILE
 {
     u32 PMU_WAKEUP_CFG[2];
     u32 PMU_PWRDN_CON;
     u32 PMU_PWRDN_ST;
     u32 PMU_IDLE_REQ;
     u32 PMU_IDLE_ST;
     u32 PMU_PWRMODE_CON;
     u32 PMU_PWR_STATE;
     u32 PMU_OSC_CNT;
     u32 PMU_PLL_CNT;
     u32 PMU_STABL_CNT;
     u32 PMU_DDR0IO_PWRON_CNT;
     u32 PMU_DDR1IO_PWRON_CNT;
     u32 PMU_CORE_PWRDN_CNT;
     u32 PMU_CORE_PWRUP_CNT;
     u32 PMU_GPU_PWRDWN_CNT;
     u32 PMU_GPU_PWRUP_CNT;
     u32 PMU_WAKEUP_RST_CLR_CNT;
     u32 PMU_SFT_CON;
     u32 PMU_DDR_SREF_ST;
     u32 PMU_INT_CON;
     u32 PMU_INT_ST;
     u32 PMU_BOOT_ADDR_SEL;
     u32 PMU_GRF_CON;
     u32 PMU_GPIO_SR;
     u32 PMU_GPIO0_A_PULL;
     u32 PMU_GPIO0_B_PULL;
     u32 PMU_GPIO0_C_PULL;
     u32 PMU_GPIO0_A_DRV;
     u32 PMU_GPIO0_B_DRV;
     u32 PMU_GPIO0_C_DRV;
     u32 PMU_GPIO_OP;
     u32 PMU_GPIO0_SEL18;
     u32 PMU_GPIO0_A_IOMUX;
     u32 PMU_GPIO0_B_IOMUX;
     u32 PMU_GPIO0_C_IOMUX;
     u32 PMU_GPIO0_D_IOMUX;
     u32 PMU_PMU_SYS_REG[4];
 }PMU_FILE, *pPMU_FILE;

 /*
  * CRU
  */
 typedef enum PLL_ID_Tag
 {
	 APLL=0,
	 DPLL,
	 CPLL,
	 GPLL,
	 PLL_MAX
 }PLL_ID;

#define PLL_RESET  (((0x1<<5)<<16) | (0x1<<5))
#define PLL_DE_RESET  (((0x1<<5)<<16) | (0x0<<5))
#define NR(n)	   ((0x3F<<(8+16)) | (((n)-1)<<8))
#define NO(n)	   ((0xF<<16) | ((n)-1))
#define NF(n)	   ((0x1FFF<<16) | ((n)-1))
#define NB(n)	   ((0xFFF<<16) | ((n)-1))

//CRU Registers
typedef volatile struct tagCRU_STRUCT
{
    u32 CRU_PLL_CON[5][4];
    u32 CRU_MODE_CON;
    u32 reserved1[(0x60-0x54)/4];
    u32 CRU_CLKSEL_CON[43];
    u32 reserved2[(0x160-0x10c)/4];
    u32 CRU_CLKGATE_CON[19];
    u32 reserved3[(0x1b0-0x1ac)/4];
    u32 CRU_GLB_SRST_FST_VALUE;
    u32 CRU_GLB_SRST_SND_VALUE;
    u32 CRU_SOFTRST_CON[12];
    u32 CRU_MISC_CON;
    u32 CRU_GLB_CNT_TH;
    u32 CRU_TSADC_RST_CON;
    u32 reserved4[(0x200-0x1f4)/4];
    u32 CRU_SDMMC_CON[2];
    u32 CRU_SDIO0_CON[2];
    u32 CRU_SDIO1_CON[2];
    u32 CRU_EMMC_CON[2];
    // other regigster unused in boot
} CRU_REG, *pCRU_REG;

/*
 * GRF
 */
//REG FILE registers
typedef volatile struct tagREG_FILE
{
    u32 GRF_GPIO1A_IOMUX;
    u32 GRF_GPIO1B_IOMUX;
    u32 GRF_GPIO1C_IOMUX;
    u32 GRF_GPIO1D_IOMUX;
    u32 GRF_GPIO2A_IOMUX;
    u32 GRF_GPIO2B_IOMUX;
    u32 GRF_GPIO2C_IOMUX;
    u32 GRF_GPIO2D_IOMUX;
    u32 GRF_GPIO3A_IOMUX;
    u32 GRF_GPIO3B_IOMUX;
    u32 GRF_GPIO3C_IOMUX;
    u32 GRF_GPIO3DL_IOMUX;
    u32 GRF_GPIO3DH_IOMUX;
    u32 GRF_GPIO4AL_IOMUX;
    u32 GRF_GPIO4AH_IOMUX;
    u32 GRF_GPIO4BL_IOMUX;
    u32 GRF_GPIO4BH_IOMUX;
    u32 GRF_GPIO4C_IOMUX;
    u32 GRF_GPIO4D_IOMUX;
    u32 GRF_GPIO5A_IOMUX;
    u32 GRF_GPIO5B_IOMUX;
    u32 GRF_GPIO5C_IOMUX;
    u32 GRF_GPIO5D_IOMUX;
    u32 GRF_GPIO6A_IOMUX;
    u32 GRF_GPIO6B_IOMUX;
    u32 GRF_GPIO6C_IOMUX;
    u32 GRF_GPIO6D_IOMUX;
    u32 GRF_GPIO7A_IOMUX;
    u32 GRF_GPIO7B_IOMUX;
    u32 GRF_GPIO7CL_IOMUX;
    u32 GRF_GPIO7CH_IOMUX;
    u32 GRF_GPIO7D_IOMUX;
    u32 GRF_GPIO8A_IOMUX;
    u32 GRF_GPIO8B_IOMUX;
    u32 GRF_GPIO8C_IOMUX;
    u32 GRF_GPIO8D_IOMUX;
    u32 reserved1[(0x100-0x90)/4];
    u32 GRF_GPIO1L_SR;
    u32 GRF_GPIO1H_SR;
    u32 GRF_GPIO2L_SR;
    u32 GRF_GPIO2H_SR;
    u32 GRF_GPIO3L_SR;
    u32 GRF_GPIO3H_SR;
    u32 GRF_GPIO4L_SR;
    u32 GRF_GPIO4H_SR;
    u32 GRF_GPIO5L_SR;
    u32 GRF_GPIO5H_SR;
    u32 GRF_GPIO6L_SR;
    u32 GRF_GPIO6H_SR;
    u32 GRF_GPIO7L_SR;
    u32 GRF_GPIO7H_SR;
    u32 GRF_GPIO8L_SR;
    u32 GRF_GPIO8H_SR;
    u32 GRF_GPIO1A_P;
    u32 GRF_GPIO1B_P;
    u32 GRF_GPIO1C_P;
    u32 GRF_GPIO1D_P;
    u32 GRF_GPIO2A_P;
    u32 GRF_GPIO2B_P;
    u32 GRF_GPIO2C_P;
    u32 GRF_GPIO2D_P;
    u32 GRF_GPIO3A_P;
    u32 GRF_GPIO3B_P;
    u32 GRF_GPIO3C_P;
    u32 GRF_GPIO3D_P;
    u32 GRF_GPIO4A_P;
    u32 GRF_GPIO4B_P;
    u32 GRF_GPIO4C_P;
    u32 GRF_GPIO4D_P;
    u32 GRF_GPIO5A_P;
    u32 GRF_GPIO5B_P;
    u32 GRF_GPIO5C_P;
    u32 GRF_GPIO5D_P;
    u32 GRF_GPIO6A_P;
    u32 GRF_GPIO6B_P;
    u32 GRF_GPIO6C_P;
    u32 GRF_GPIO6D_P;
    u32 GRF_GPIO7A_P;
    u32 GRF_GPIO7B_P;
    u32 GRF_GPIO7C_P;
    u32 GRF_GPIO7D_P;
    u32 GRF_GPIO8A_P;
    u32 GRF_GPIO8B_P;
    u32 GRF_GPIO8C_P;
    u32 GRF_GPIO8D_P;
    u32 GRF_GPIO1A_E;
    u32 GRF_GPIO1B_E;
    u32 GRF_GPIO1C_E;
    u32 GRF_GPIO1D_E;
    u32 GRF_GPIO2A_E;
    u32 GRF_GPIO2B_E;
    u32 GRF_GPIO2C_E;
    u32 GRF_GPIO2D_E;
    u32 GRF_GPIO3A_E;
    u32 GRF_GPIO3B_E;
    u32 GRF_GPIO3C_E;
    u32 GRF_GPIO3D_E;
    u32 GRF_GPIO4A_E;
    u32 GRF_GPIO4B_E;
    u32 GRF_GPIO4C_E;
    u32 GRF_GPIO4D_E;
    u32 GRF_GPIO5A_E;
    u32 GRF_GPIO5B_E;
    u32 GRF_GPIO5C_E;
    u32 GRF_GPIO5D_E;
    u32 GRF_GPIO6A_E;
    u32 GRF_GPIO6B_E;
    u32 GRF_GPIO6C_E;
    u32 GRF_GPIO6D_E;
    u32 GRF_GPIO7A_E;
    u32 GRF_GPIO7B_E;
    u32 GRF_GPIO7C_E;
    u32 GRF_GPIO7D_E;
    u32 GRF_GPIO8A_E;
    u32 GRF_GPIO8B_E;
    u32 GRF_GPIO8C_E;
    u32 GRF_GPIO8D_E;
    u32 GRF_GPIO_SMT;
    u32 GRF_SOC_CON[15];
    u32 GRF_SOC_STATUS[23];
    u32 reserved2[(0x2e0-0x2dc)/4];
    u32 GRF_DMAC2_CON[4];
    u32 GRF_DDRC0_CON0;
    u32 GRF_DDRC1_CON0;
    u32 GRF_CPU_CON[5];
    u32 reserved3[(0x318-0x30c)/4];
    u32 GRF_CPU_STATUS0;
    u32 reserved4[(0x320-0x31c)/4];
    u32 GRF_UOC0_CON[5];
    u32 GRF_UOC1_CON[5];
    u32 GRF_UOC2_CON[4];
    u32 GRF_UOC3_CON[2];
    u32 GRF_UOC4_CON[2];
    u32 GRF_DLL_CON[3];
    u32 GRF_DLL_STATUS[3];
    u32 GRF_IO_VSEL;
    u32 GRF_SARADC_TESTBIT;
    u32 GRF_TSADC_TESTBIT_L;
    u32 GRF_TSADC_TESTBIT_H;
    u32 GRF_OS_REG[4];
    u32 GRF_FAST_BOOT_ADDR;
    u32 GRF_SOC_CON15;
    u32 GRF_SOC_CON16;
} REG_FILE, *pREG_FILE;

/*
  * PCTL
  */
 //SCTL
#define INIT_STATE		       (0)
#define CFG_STATE		       (1)
#define GO_STATE		       (2)
#define SLEEP_STATE		       (3)
#define WAKEUP_STATE		       (4)
 
 //STAT
#define Init_mem		       (0)
#define Config			       (1)
#define Config_req		       (2)
#define Access			       (3)
#define Access_req		       (4)
#define Low_power		       (5)
#define Low_power_entry_req	       (6)
#define Low_power_exit_req	       (7)
 
 //MCFG
#define mddr_lpddr2_clk_stop_idle(n)   ((n)<<24)
#define pd_idle(n)		       ((n)<<8)
#define mddr_en 		       (2<<22)
#define lpddr2_en		       (3<<22)
#define ddr2_en 		       (0<<5)
#define ddr3_en 		       (1<<5)
#define lpddr2_s2		       (0<<6)
#define lpddr2_s4		       (1<<6)
#define mddr_lpddr2_bl_2	       (0<<20)
#define mddr_lpddr2_bl_4	       (1<<20)
#define mddr_lpddr2_bl_8	       (2<<20)
#define mddr_lpddr2_bl_16	       (3<<20)
#define ddr2_ddr3_bl_4		       (0)
#define ddr2_ddr3_bl_8		       (1)
#define tfaw_cfg(n)		       (((n)-4)<<18)
#define pd_exit_slow		       (0<<17)
#define pd_exit_fast		       (1<<17)
#define pd_type(n)		       ((n)<<16)
#define two_t_en(n)		       ((n)<<3)
#define bl8int_en(n)		       ((n)<<2)
#define cke_or_en(n)		       ((n)<<1)
 
 //POWCTL
#define power_up_start		       (1<<0)
 
 //POWSTAT
#define power_up_done		       (1<<0)
 
 //DFISTSTAT0
#define dfi_init_complete	       (1<<0)
 
 //CMDTSTAT
#define cmd_tstat		       (1<<0)
 
 //CMDTSTATEN
#define cmd_tstat_en		       (1<<1)
 
 //MCMD
#define Deselect_cmd		       (0)
#define PREA_cmd		       (1)
#define REF_cmd 		       (2)
#define MRS_cmd 		       (3)
#define ZQCS_cmd		       (4)
#define ZQCL_cmd		       (5)
#define RSTL_cmd		       (6)
#define MRR_cmd 		       (8)
#define DPDE_cmd		       (9)
 
#define lpddr2_op(n)		       ((n)<<12)
#define lpddr2_ma(n)		       ((n)<<4)
 
#define bank_addr(n)		       ((n)<<17)
#define cmd_addr(n)		       ((n)<<4)
 
#define start_cmd		       (1u<<31)
 
 typedef union STAT_Tag
 {
     u32 d32;
     struct
     {
	 unsigned ctl_stat : 3;
	 unsigned reserved3 : 1;
	 unsigned lp_trig : 3;
	 unsigned reserved7_31 : 25;
     }b;
 }STAT_T;
 
 typedef union SCFG_Tag
 {
     u32 d32;
     struct
     {
	 unsigned hw_low_power_en : 1;
	 unsigned reserved1_5 : 5;
	 unsigned nfifo_nif1_dis : 1;
	 unsigned reserved7 : 1;
	 unsigned bbflags_timing : 4;
	 unsigned reserved12_31 : 20;
     } b;
 }SCFG_T;
 
 /* DDR Controller register struct */
 typedef volatile struct DDR_REG_Tag
 {
     //Operational State, Control, and Status Registers
     SCFG_T SCFG;		    //State Configuration Register
     volatile u32 SCTL;		     //State Control Register
     STAT_T STAT;		    //State Status Register
     volatile u32 INTRSTAT;		     //Interrupt Status Register
     u32 reserved0[(0x40-0x10)/4];
     //Initailization Control and Status Registers
     volatile u32 MCMD;		     //Memory Command Register
     volatile u32 POWCTL;		     //Power Up Control Registers
     volatile u32 POWSTAT;		     //Power Up Status Register
     volatile u32 CMDTSTAT;		     //Command Timing Status Register
     volatile u32 CMDTSTATEN;	     //Command Timing Status Enable Register
     u32 reserved1[(0x60-0x54)/4];
     volatile u32 MRRCFG0;		     //MRR Configuration 0 Register
     volatile u32 MRRSTAT0;		     //MRR Status 0 Register
     volatile u32 MRRSTAT1;		     //MRR Status 1 Register
     u32 reserved2[(0x7c-0x6c)/4];
     //Memory Control and Status Registers
     volatile u32 MCFG1;		     //Memory Configuration 1 Register
     volatile u32 MCFG;		     //Memory Configuration Register
     volatile u32 PPCFG;		     //Partially Populated Memories Configuration Register
     volatile u32 MSTAT;		     //Memory Status Register
     volatile u32 LPDDR2ZQCFG;	     //LPDDR2 ZQ Configuration Register
     u32 reserved3;
     //DTU Control and Status Registers
     volatile u32 DTUPDES;		     //DTU Status Register
     volatile u32 DTUNA;		     //DTU Number of Random Addresses Created Register
     volatile u32 DTUNE;		     //DTU Number of Errors Register
     volatile u32 DTUPRD0;		     //DTU Parallel Read 0
     volatile u32 DTUPRD1;		     //DTU Parallel Read 1
     volatile u32 DTUPRD2;		     //DTU Parallel Read 2
     volatile u32 DTUPRD3;		     //DTU Parallel Read 3
     volatile u32 DTUAWDT;		     //DTU Address Width
     u32 reserved4[(0xc0-0xb4)/4];
     //Memory Timing Registers
     volatile u32 TOGCNT1U;		     //Toggle Counter 1U Register
     volatile u32 TINIT;		     //t_init Timing Register
     volatile u32 TRSTH;		     //Reset High Time Register
     volatile u32 TOGCNT100N;	     //Toggle Counter 100N Register
     volatile u32 TREFI;		     //t_refi Timing Register
     volatile u32 TMRD;		     //t_mrd Timing Register
     volatile u32 TRFC;		     //t_rfc Timing Register
     volatile u32 TRP;		     //t_rp Timing Register
     volatile u32 TRTW;		     //t_rtw Timing Register
     volatile u32 TAL;		     //AL Latency Register
     volatile u32 TCL;		     //CL Timing Register
     volatile u32 TCWL;		     //CWL Register
     volatile u32 TRAS;		     //t_ras Timing Register
     volatile u32 TRC;		     //t_rc Timing Register
     volatile u32 TRCD;		     //t_rcd Timing Register
     volatile u32 TRRD;		     //t_rrd Timing Register
     volatile u32 TRTP;		     //t_rtp Timing Register
     volatile u32 TWR;		     //t_wr Timing Register
     volatile u32 TWTR;		     //t_wtr Timing Register
     volatile u32 TEXSR;		     //t_exsr Timing Register
     volatile u32 TXP;		     //t_xp Timing Register
     volatile u32 TXPDLL;		     //t_xpdll Timing Register
     volatile u32 TZQCS;		     //t_zqcs Timing Register
     volatile u32 TZQCSI;		     //t_zqcsi Timing Register
     volatile u32 TDQS;		     //t_dqs Timing Register
     volatile u32 TCKSRE;		     //t_cksre Timing Register
     volatile u32 TCKSRX;		     //t_cksrx Timing Register
     volatile u32 TCKE;		     //t_cke Timing Register
     volatile u32 TMOD;		     //t_mod Timing Register
     volatile u32 TRSTL;		     //Reset Low Timing Register
     volatile u32 TZQCL;		     //t_zqcl Timing Register
     volatile u32 TMRR;		     //t_mrr Timing Register
     volatile u32 TCKESR;		     //t_ckesr Timing Register
     volatile u32 TDPD;		     //t_dpd Timing Register
     u32 reserved5[(0x180-0x148)/4];
     //ECC Configuration, Control, and Status Registers
     volatile u32 ECCCFG;		       //ECC Configuration Register
     volatile u32 ECCTST;		       //ECC Test Register
     volatile u32 ECCCLR;		       //ECC Clear Register
     volatile u32 ECCLOG;		       //ECC Log Register
     u32 reserved6[(0x200-0x190)/4];
     //DTU Control and Status Registers
     volatile u32 DTUWACTL;		       //DTU Write Address Control Register
     volatile u32 DTURACTL;		       //DTU Read Address Control Register
     volatile u32 DTUCFG;		       //DTU Configuration Control Register
     volatile u32 DTUECTL;		       //DTU Execute Control Register
     volatile u32 DTUWD0;		       //DTU Write Data 0
     volatile u32 DTUWD1;		       //DTU Write Data 1
     volatile u32 DTUWD2;		       //DTU Write Data 2
     volatile u32 DTUWD3;		       //DTU Write Data 3
     volatile u32 DTUWDM;		       //DTU Write Data Mask
     volatile u32 DTURD0;		       //DTU Read Data 0
     volatile u32 DTURD1;		       //DTU Read Data 1
     volatile u32 DTURD2;		       //DTU Read Data 2
     volatile u32 DTURD3;		       //DTU Read Data 3
     volatile u32 DTULFSRWD; 	       //DTU LFSR Seed for Write Data Generation
     volatile u32 DTULFSRRD; 	       //DTU LFSR Seed for Read Data Generation
     volatile u32 DTUEAF;		       //DTU Error Address FIFO
     //DFI Control Registers
     volatile u32 DFITCTRLDELAY;	       //DFI tctrl_delay Register
     volatile u32 DFIODTCFG; 	       //DFI ODT Configuration Register
     volatile u32 DFIODTCFG1;	       //DFI ODT Configuration 1 Register
     volatile u32 DFIODTRANKMAP;	       //DFI ODT Rank Mapping Register
     //DFI Write Data Registers
     volatile u32 DFITPHYWRDATA;	       //DFI tphy_wrdata Register
     volatile u32 DFITPHYWRLAT;	       //DFI tphy_wrlat Register
     u32 reserved7[(0x260-0x258)/4];
     volatile u32 DFITRDDATAEN;	       //DFI trddata_en Register
     volatile u32 DFITPHYRDLAT;	       //DFI tphy_rddata Register
     u32 reserved8[(0x270-0x268)/4];
     //DFI Update Registers
     volatile u32 DFITPHYUPDTYPE0;	       //DFI tphyupd_type0 Register
     volatile u32 DFITPHYUPDTYPE1;	       //DFI tphyupd_type1 Register
     volatile u32 DFITPHYUPDTYPE2;	       //DFI tphyupd_type2 Register
     volatile u32 DFITPHYUPDTYPE3;	       //DFI tphyupd_type3 Register
     volatile u32 DFITCTRLUPDMIN;	       //DFI tctrlupd_min Register
     volatile u32 DFITCTRLUPDMAX;	       //DFI tctrlupd_max Register
     volatile u32 DFITCTRLUPDDLY;	       //DFI tctrlupd_dly Register
     u32 reserved9;
     volatile u32 DFIUPDCFG; 	       //DFI Update Configuration Register
     volatile u32 DFITREFMSKI;	       //DFI Masked Refresh Interval Register
     volatile u32 DFITCTRLUPDI;	       //DFI tctrlupd_interval Register
     u32 reserved10[(0x2ac-0x29c)/4];
     volatile u32 DFITRCFG0; 	       //DFI Training Configuration 0 Register
     volatile u32 DFITRSTAT0;	       //DFI Training Status 0 Register
     volatile u32 DFITRWRLVLEN;	       //DFI Training dfi_wrlvl_en Register
     volatile u32 DFITRRDLVLEN;	       //DFI Training dfi_rdlvl_en Register
     volatile u32 DFITRRDLVLGATEEN;	       //DFI Training dfi_rdlvl_gate_en Register
     //DFI Status Registers
     volatile u32 DFISTSTAT0;	       //DFI Status Status 0 Register
     volatile u32 DFISTCFG0; 	       //DFI Status Configuration 0 Register
     volatile u32 DFISTCFG1; 	       //DFI Status configuration 1 Register
     u32 reserved11;
     volatile u32 DFITDRAMCLKEN;	       //DFI tdram_clk_enalbe Register
     volatile u32 DFITDRAMCLKDIS;	       //DFI tdram_clk_disalbe Register
     volatile u32 DFISTCFG2; 	       //DFI Status configuration 2 Register
     volatile u32 DFISTPARCLR;	       //DFI Status Parity Clear Register
     volatile u32 DFISTPARLOG;	       //DFI Status Parity Log Register
     u32 reserved12[(0x2f0-0x2e4)/4];
     //DFI Low Power Registers
     volatile u32 DFILPCFG0; 	       //DFI Low Power Configuration 0 Register
     u32 reserved13[(0x300-0x2f4)/4];
     //DFI Training 2 Registers
     volatile u32 DFITRWRLVLRESP0;	       //DFI Training dif_wrlvl_resp Status 0 Register
     volatile u32 DFITRWRLVLRESP1;	       //DFI Training dif_wrlvl_resp Status 1 Register
     volatile u32 DFITRWRLVLRESP2;	       //DFI Training dif_wrlvl_resp Status 2 Register
     volatile u32 DFITRRDLVLRESP0;	       //DFI Training dif_rdlvl_resp Status 0 Register
     volatile u32 DFITRRDLVLRESP1;	       //DFI Training dif_rdlvl_resp Status 1 Register
     volatile u32 DFITRRDLVLRESP2;	       //DFI Training dif_rdlvl_resp Status 2 Register
     volatile u32 DFITRWRLVLDELAY0;	       //DFI Training dif_wrlvl_delay Configuration 0 Register
     volatile u32 DFITRWRLVLDELAY1;	       //DFI Training dif_wrlvl_delay Configuration 1 Register
     volatile u32 DFITRWRLVLDELAY2;	       //DFI Training dif_wrlvl_delay Configuration 2 Register
     volatile u32 DFITRRDLVLDELAY0;	       //DFI Training dif_rdlvl_delay Configuration 0 Register
     volatile u32 DFITRRDLVLDELAY1;	       //DFI Training dif_rdlvl_delay Configuration 1 Register
     volatile u32 DFITRRDLVLDELAY2;	       //DFI Training dif_rdlvl_delay Configuration 2 Register
     volatile u32 DFITRRDLVLGATEDELAY0;     //DFI Training dif_rdlvl_gate_delay Configuration 0 Register
     volatile u32 DFITRRDLVLGATEDELAY1;     //DFI Training dif_rdlvl_gate_delay Configuration 1 Register
     volatile u32 DFITRRDLVLGATEDELAY2;     //DFI Training dif_rdlvl_gate_delay Configuration 2 Register
     volatile u32 DFITRCMD;		       //DFI Training Command Register
     u32 reserved14[(0x3f8-0x340)/4];
     //IP Status Registers
     volatile u32 IPVR;		       //IP Version Register
     volatile u32 IPTR;		       //IP Type Register
 }DDR_REG_T, *pDDR_REG_T;
 
 /*
  * PUBL
  */
 //PIR
#define INIT		     (1<<0)
#define DLLSRST 	     (1<<1)
#define DLLLOCK 	     (1<<2)
#define ZCAL		     (1<<3)
#define ITMSRST 	     (1<<4)
#define DRAMRST 	     (1<<5)
#define DRAMINIT	     (1<<6)
#define QSTRN		     (1<<7)
#define EYETRN		     (1<<8)
#define ICPC		     (1<<16)
#define DLLBYP		     (1<<17)
#define CTLDINIT	     (1<<18)
#define CLRSR		     (1<<28)
#define LOCKBYP 	     (1<<29)
#define ZCALBYP 	     (1<<30)
#define INITBYP 	     (1u<<31)
 
 //PGCR
#define DFTLMT(n)	     ((n)<<3)
#define DFTCMP(n)	     ((n)<<2)
#define DQSCFG(n)	     ((n)<<1)
#define ITMDMD(n)	     ((n)<<0)
#define RANKEN(n)	     ((n)<<18)
 
 //PGSR
#define IDONE		     (1<<0)
#define DLDONE		     (1<<1)
#define ZCDONE		     (1<<2)
#define DIDONE		     (1<<3)
#define DTDONE		     (1<<4)
#define DTERR		     (1<<5)
#define DTIERR		     (1<<6)
#define DFTERR		     (1<<7)
#define TQ		     (1u<<31)
 
 //PTR0
#define tITMSRST(n)	     ((n)<<18)
#define tDLLLOCK(n)	     ((n)<<6)
#define tDLLSRST(n)	     ((n)<<0)
 
 //PTR1
#define tDINIT1(n)	     ((n)<<19)
#define tDINIT0(n)	     ((n)<<0)
 
 //PTR2
#define tDINIT3(n)	     ((n)<<17)
#define tDINIT2(n)	     ((n)<<0)
 
 //DSGCR
#define DQSGE(n)	     ((n)<<8)
#define DQSGX(n)	     ((n)<<5)
 
 typedef union DCR_Tag
 {
     u32 d32;
     struct
     {
	 unsigned DDRMD : 3;
	 unsigned DDR8BNK : 1;
	 unsigned PDQ : 3;
	 unsigned MPRDQ : 1;
	 unsigned DDRTYPE : 2;
	 unsigned reserved10_26 : 17;
	 unsigned NOSRA : 1;
	 unsigned DDR2T : 1;
	 unsigned UDIMM : 1;
	 unsigned RDIMM : 1;
	 unsigned TPD : 1;
     } b;
 }DCR_T;
 
 typedef volatile struct DATX8_REG_Tag
 {
     volatile u32 DXGCR;		    //DATX8 General Configuration Register
     volatile u32 DXGSR[2];		    //DATX8 General Status Register
     volatile u32 DXDLLCR;		    //DATX8 DLL Control Register
     volatile u32 DXDQTR;		    //DATX8 DQ Timing Register
     volatile u32 DXDQSTR;		    //DATX8 DQS Timing Register
     u32 reserved[0x80-0x76];
 }DATX8_REG_T;
 
 /* DDR PHY register struct */
 typedef volatile struct DDRPHY_REG_Tag
 {
     volatile u32 RIDR;		     //Revision Identification Register
     volatile u32 PIR;		     //PHY Initialization Register
     volatile u32 PGCR;		     //PHY General Configuration Register
     volatile u32 PGSR;		     //PHY General Status Register
     volatile u32 DLLGCR;		     //DLL General Control Register
     volatile u32 ACDLLCR;		     //AC DLL Control Register
     volatile u32 PTR[3];		     //PHY Timing Registers 0-2
     volatile u32 ACIOCR;		     //AC I/O Configuration Register
     volatile u32 DXCCR;		     //DATX8 Common Configuration Register
     volatile u32 DSGCR;		     //DDR System General Configuration Register
     DCR_T DCR; 		   //DRAM Configuration Register
     volatile u32 DTPR[3];		     //DRAM Timing Parameters Register 0-2
     volatile u32 MR[4];		       //Mode Register 0-3
     volatile u32 ODTCR;		     //ODT Configuration Register
     volatile u32 DTAR;		     //Data Training Address Register
     volatile u32 DTDR[2];		     //Data Training Data Register 0-1
 
     u32 reserved1[0x30-0x18];
     u32 DCU[0x38-0x30];
     u32 reserved2[0x40-0x38];
     u32 BIST[0x51-0x40];
     u32 reserved3[0x60-0x51];
 
     volatile u32 ZQ0CR[2];		     //ZQ 0 Impedance Control Register 0-1
     volatile u32 ZQ0SR[2];		     //ZQ 0 Impedance Status Register 0-1
     volatile u32 ZQ1CR[2];		     //ZQ 1 Impedance Control Register 0-1
     volatile u32 ZQ1SR[2];		     //ZQ 1 Impedance Status Register 0-1
     volatile u32 ZQ2CR[2];		     //ZQ 2 Impedance Control Register 0-1
     volatile u32 ZQ2SR[2];		     //ZQ 2 Impedance Status Register 0-1
     volatile u32 ZQ3CR[2];		     //ZQ 3 Impedance Control Register 0-1
     volatile u32 ZQ3SR[2];		     //ZQ 3 Impedance Status Register 0-1
 
     DATX8_REG_T     DATX8[9];		     //DATX8 Register
 }DDRPHY_REG_T, *pDDRPHY_REG_T;
 
 typedef volatile struct MSCH_REG_Tag
 {
     volatile u32 coreid;
     volatile u32 revisionid;
     volatile u32 ddrconf;
     volatile NOC_TIMING_T ddrtiming;
     volatile u32 ddrmode;
     volatile u32 readlatency;
     u32 reserved1[(0x38-0x18)/4];
     volatile NOC_ACTIVATE_T activate;
     volatile u32 devtodev;
 }MSCH_REG, *pMSCH_REG;

#define GET_DDR3_DS_ODT()      ((0x1<<28) | (0x2<<15) | (0x2<<10) | (0x19<<5) | 0x19)
#define GET_LPDDR2_DS_ODT()    ((0x1<<28) | (0x2<<15) | (0x2<<10) | (0x19<<5) | 0x19)
#define GET_LPDDR3_DS_ODT()    ((0x1<<28) | (0x2<<15) | (0x2<<10) | (0x19<<5) | 0x19)
#define DDR_HW_WAKEUP(ch,en)   do{pGRF_Reg->GRF_SOC_CON[0] = (1<<(16+5+ch)) | (en<<(5+ch));}while(0)
#define READ_GRF_REG()	       (pGRF_Reg->GRF_SOC_CON[0])
#define GET_DPLL_LOCK_STATUS() (pGRF_Reg->GRF_SOC_STATUS[1] & (1<<5))
#define SET_DDR_PLL_SRC(src, div)   do{pCRU_Reg->CRU_CLKSEL_CON[26] = ((0x3|(0x1<<2))<<16)|(src<<2)| div;}while(0)
#define SET_PLL_MODE(pll, mode) do{pCRU_Reg->CRU_MODE_CON = ((mode<<((pll)*4))|(0x3<<(16+(pll)*4)));}while(0)
#define SET_PLL_PD(pll, pd)	do{pCRU_Reg->CRU_PLL_CON[pll][3] = ((0x1<<1)<<16) | (pd<<1);}while(0)
#define GET_DDR_PLL_SRC()	    ((pCRU_Reg->CRU_CLKSEL_CON[26]&(1<<2)) ? GPLL : DPLL)
#define DDR_GPLL_CLK_GATE(en)	    do{pCRU_Reg->CRU_CLKGATE_CON[0] = 0x02000000 | (en<<9);}while(0)
#define SET_DDRPHY_CLKGATE(ch,dis)  do{pCRU_Reg->CRU_CLKGATE_CON[4] = ((0x1<<(12+ch))<<16) | (dis<<(12+ch));}while(0)

typedef enum DRAM_TYPE_Tag
{
    LPDDR = 0,
    DDR,
    DDR2,
    DDR3,
    LPDDR2,
    LPDDR3,

    DRAM_MAX
}DRAM_TYPE;

__sramdata struct dmc_regtiming   g_ddr_timing;

typedef struct CHANNEL_INFO_Tag
{
    pDDR_REG_T	  pDDR_Reg;
    pDDRPHY_REG_T pPHY_Reg;
    pMSCH_REG	  pMSCH_Reg;
    DRAM_TYPE     mem_type; // =DRAM_MAX, channel invalid
}CH_INFO,*pCH_INFO;

struct dmc_sram {
	u32 cur_freq;
	u32 target_freq;
	u32 freq_slew;
	u32 dqstr_value;
	u32 arm_freq;

	u32 channel_num;
	u32 dtar[NUM_MC_CHANNEL_MAX];
	
	//CH_INFO ddr_ch[2];
	//pCRU_REG pCRU_Reg;
	//pREG_FILE pGRF_Reg;
	//pPMU_FILE pPMU_Reg;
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

__sramdata pCRU_REG pCRU_Reg;
__sramdata pREG_FILE pGRF_Reg;
__sramdata pPMU_FILE pPMU_Reg;
__sramdata CH_INFO ddr_ch[2];

__sramdata struct dmc_sram g_dmc_sram;
static __sramdata u32 clkr;
static __sramdata u32 clkf;
static __sramdata u32 clkod;

__sramdata volatile u32 loops_per_us;

#define LPJ_100MHZ  999456UL

/*static*/ void __sramfunc ddr_delayus(u32 us)
{
    do
    {
	volatile unsigned int i = (loops_per_us*us);
	if (i < 7) i = 7;
	barrier();
	asm volatile(".align 4; 1: subs %0, %0, #1; bne 1b;" : "+r" (i));
    } while (0);
}

void __sramfunc ddr_copy(uint64_t *pDest, uint64_t *pSrc, u32 wword)
{
    u32 i;

    for(i=0; i<wword; i++)
    {
	pDest[i] = pSrc[i];
    }
}

u32 __sramfunc  rk3288_dmc_get_pll_freq(u32 pll_id)   //APLL-1;CPLL-2;DPLL-3;GPLL-4
{
    uint32_t ret = 0;

    // freq = (Fin/NR)*NF/OD
    if(((pCRU_Reg->CRU_MODE_CON>>(0*4))&3) == 1)		  // DPLL Normal mode
	ret= 24 *((pCRU_Reg->CRU_PLL_CON[0][1]&0xffff)+1)	  // NF = 2*(CLKF+1)
		/((((pCRU_Reg->CRU_PLL_CON[0][0]>>8)&0x3f)+1)	     // NR = CLKR+1
		*((pCRU_Reg->CRU_PLL_CON[0][0]&0x3F)+1));		   // OD = 2^CLKOD
    else
	ret = 24;
 
    return ret;
}

u32 __sramfunc rk3288_dmc_set_dpll(u32 nMHz, u32 set)
{
    u32 ret = 0;
    int delay;

    if(nMHz == 24)
    {
		ret = 24;
		goto out;
    }

    if(set==0)
    {
		if(nMHz <= 150)
		{
		    clkod = 8;
		}
		else if(nMHz <= 200)
		{
		    clkod = 6;
		}
		else if(nMHz <= 300)
		{
		    clkod = 4;
		}
		else if(nMHz <= 600)
		{
		    clkod = 2;
		}
		else
		{
		    clkod = 1;
		}
		clkr = 1;
		clkf=(nMHz*clkr*clkod)/24;
		ret = (24*clkf)/(clkr*clkod);
    }
    else
    {
		SET_PLL_MODE(DPLL,0);		 //PLL slow-mode
		dsb();

		pCRU_Reg->CRU_PLL_CON[DPLL][3] = PLL_RESET;
		ddr_delayus(1);
		pCRU_Reg->CRU_PLL_CON[DPLL][0] = NR(clkr) | NO(clkod);
		pCRU_Reg->CRU_PLL_CON[DPLL][1] = NF(clkf);
		pCRU_Reg->CRU_PLL_CON[DPLL][2] = NB(clkf>>1);
		ddr_delayus(1);
		pCRU_Reg->CRU_PLL_CON[DPLL][3] = PLL_DE_RESET;
		dsb();

		delay = 1000;
		while (delay > 0)
		{
		    if (GET_DPLL_LOCK_STATUS())
			break;
		    ddr_delayus(1);
		    delay--;
		}

		SET_DDR_PLL_SRC(0, 0);	//clk_ddr_src = DDR PLL,clk_ddr_src:clk_ddrphy = 1:1
		SET_PLL_MODE(DPLL,1);		 //PLL normal
		dsb();
    }
    
out:
    return ret;
}

static void __sramfunc idle_port(void)
{
	register int i=0,j=0;
	u32 clk_gate[19];

	pPMU_Reg->PMU_IDLE_REQ |= idle_req_core_cfg;
	dsb();
	while( (pPMU_Reg->PMU_IDLE_ST & idle_core) == 0 );

	//save clock gate status
	for(i=0;i<19;i++)
		clk_gate[i]=pCRU_Reg->CRU_CLKGATE_CON[i];

	//enable all clock gate for request idle
	for(i=0;i<19;i++)
		pCRU_Reg->CRU_CLKGATE_CON[i]=0xffff0000;

	i = pPMU_Reg->PMU_PWRDN_ST;
	j = idle_req_dma_cfg;
#if 1
	if ( (i & pd_peri_pwr_st) == 0 )
	{
		j |= idle_req_peri_cfg;
	}
	if ( (i & pd_video_pwr_st) == 0 )
	{
		j |= idle_req_video_cfg;
	}

	if ( (i & pd_gpu_pwr_st) == 0 )
	{
		j |= idle_req_gpu_cfg;
	}

	if ( (i & pd_hevc_pwr_st) == 0 )
	{
		j |= idle_req_hevc_cfg;
	}

	if ( (i & pd_vio_pwr_st) == 0 )
	{
		j |= idle_req_vio_cfg;
	}
#endif	
	pPMU_Reg->PMU_IDLE_REQ |= j;
	dsb();
	
	while( (pPMU_Reg->PMU_IDLE_ST & j) != j );
	//resume clock gate status
	for(i=0;i<19;i++)
		pCRU_Reg->CRU_CLKGATE_CON[i]=  (clk_gate[i] | 0xffff0000);
}

static void inline deidle_port(void)
{
	register int i,j;
	u32 clk_gate[19];

	//save clock gate status
	for(i=0;i<19;i++)
		clk_gate[i]=pCRU_Reg->CRU_CLKGATE_CON[i];

	//enable all clock gate for request idle
	for(i=0;i<19;i++)
		pCRU_Reg->CRU_CLKGATE_CON[i]=0xffff0000;

	i = pPMU_Reg->PMU_PWRDN_ST;
	j = idle_req_dma_cfg;
#if 1

	if ( (i & pd_peri_pwr_st) == 0 )
	{
		j |= idle_req_peri_cfg;
	}

	if ( (i & pd_video_pwr_st) == 0 )
	{
		j |= idle_req_video_cfg;
	}

	if ( (i & pd_gpu_pwr_st) == 0 )
	{
		j |= idle_req_gpu_cfg;
	}

	if ( (i & pd_hevc_pwr_st) == 0 )
	{
		j |= idle_req_hevc_cfg;
	}

	if ( (i & pd_vio_pwr_st) == 0 )
	{
		j |= idle_req_vio_cfg;
	}
#endif

	pPMU_Reg->PMU_IDLE_REQ &= ~j;
	dsb();
	while( (pPMU_Reg->PMU_IDLE_ST & j) != 0 );

	pPMU_Reg->PMU_IDLE_REQ &= ~idle_req_core_cfg;
	dsb();
	while( (pPMU_Reg->PMU_IDLE_ST & idle_core) != 0 );

	//resume clock gate status
	for(i=0;i<19;i++)
		pCRU_Reg->CRU_CLKGATE_CON[i]=  (clk_gate[i] | 0xffff0000);
}

static void __sramfunc ddr_reset_dll(u32 ch)
{
    pDDR_REG_T    pDDR_Reg = ddr_ch[ch].pDDR_Reg;
    pDDRPHY_REG_T pPHY_Reg = ddr_ch[ch].pPHY_Reg;
    
    pPHY_Reg->ACDLLCR &= ~0x40000000;
    pPHY_Reg->DATX8[0].DXDLLCR &= ~0x40000000;
    pPHY_Reg->DATX8[1].DXDLLCR &= ~0x40000000;
    if(!(pDDR_Reg->PPCFG & 1))
    {
	pPHY_Reg->DATX8[2].DXDLLCR &= ~0x40000000;
	pPHY_Reg->DATX8[3].DXDLLCR &= ~0x40000000;
    }
    ddr_delayus(1);
    pPHY_Reg->ACDLLCR |= 0x40000000;
    pPHY_Reg->DATX8[0].DXDLLCR |= 0x40000000;
    pPHY_Reg->DATX8[1].DXDLLCR |= 0x40000000;
    if(!(pDDR_Reg->PPCFG & 1))
    {
	pPHY_Reg->DATX8[2].DXDLLCR |= 0x40000000;
	pPHY_Reg->DATX8[3].DXDLLCR |= 0x40000000;
    }
    ddr_delayus(1);
}

static __sramfunc void ddr_move_to_Lowpower_state(u32 ch)
{
    register u32 value;
    register pDDR_REG_T	  pDDR_Reg = ddr_ch[ch].pDDR_Reg;

    while(1)
    {
	value = pDDR_Reg->STAT.b.ctl_stat;
	if(value == Low_power)
	{
	    break;
	}
	switch(value)
	{
	    case Init_mem:
		pDDR_Reg->SCTL = CFG_STATE;
		dsb();
		while((pDDR_Reg->STAT.b.ctl_stat) != Config);
	    case Config:
		pDDR_Reg->SCTL = GO_STATE;
		dsb();
		while((pDDR_Reg->STAT.b.ctl_stat) != Access);
	    case Access:
		pDDR_Reg->SCTL = SLEEP_STATE;
		dsb();
		while((pDDR_Reg->STAT.b.ctl_stat) != Low_power);
		break;
	    default:  //Transitional state
		break;
	}
    }
}

static __sramfunc void ddr_move_to_Access_state(u32 ch)
{
    register u32 value;
    register pDDR_REG_T    pDDR_Reg = ddr_ch[ch].pDDR_Reg;
    register pDDRPHY_REG_T pPHY_Reg = ddr_ch[ch].pPHY_Reg;

    //set auto self-refresh idle
    pDDR_Reg->MCFG1=(pDDR_Reg->MCFG1&0xffffff00) | g_dmc_sram.sr_cnt | (1<<31);
    dsb();

    while(1)
    {
	value = pDDR_Reg->STAT.b.ctl_stat;
	if((value == Access)
	   || ((pDDR_Reg->STAT.b.lp_trig == 1) && ((pDDR_Reg->STAT.b.ctl_stat) == Low_power)))
	{
	    break;
	}
	switch(value)
	{
	    case Low_power:
		pDDR_Reg->SCTL = WAKEUP_STATE;
		dsb();
		while((pDDR_Reg->STAT.b.ctl_stat) != Access);
		while((pPHY_Reg->PGSR & DLDONE) != DLDONE);  //wait DLL lock
		break;
	    case Init_mem:
		pDDR_Reg->SCTL = CFG_STATE;
		dsb();
		while((pDDR_Reg->STAT.b.ctl_stat) != Config);
	    case Config:
		pDDR_Reg->SCTL = GO_STATE;
		dsb();
		while(!(((pDDR_Reg->STAT.b.ctl_stat) == Access)
		      || ((pDDR_Reg->STAT.b.lp_trig == 1) && ((pDDR_Reg->STAT.b.ctl_stat) == Low_power))));
		break;
	    default:  //Transitional state
		break;
	}
    }
    /* de_hw_wakeup :enable auto sr if sr_idle != 0 */
    DDR_HW_WAKEUP(ch,0);
}

static __sramfunc void ddr_move_to_Config_state(u32 ch)
{
    register u32 value;
    register pDDR_REG_T    pDDR_Reg = ddr_ch[ch].pDDR_Reg;
    register pDDRPHY_REG_T pPHY_Reg = ddr_ch[ch].pPHY_Reg;

    /* hw_wakeup :disable auto sr */
    DDR_HW_WAKEUP(ch,1);
	dsb();

    while(1)
    {
	value = pDDR_Reg->STAT.b.ctl_stat;
	if(value == Config)
	{
	    break;
	}
	switch(value)
	{
	    case Low_power:
		pDDR_Reg->SCTL = WAKEUP_STATE;
		dsb();
		while((pDDR_Reg->STAT.b.ctl_stat) != Access);
		while((pPHY_Reg->PGSR & DLDONE) != DLDONE);  //wait DLL lock
	    case Access:
	    case Init_mem:
		pDDR_Reg->SCTL = CFG_STATE;
		dsb();
		while((pDDR_Reg->STAT.b.ctl_stat) != Config);
		break;
	    default:  //Transitional state
		break;
	}
    }
}

//arg包括bank_addr和cmd_addr
static void __sramfunc ddr_send_command(u32 ch, u32 rank, u32 cmd, u32 arg)
{
    pDDR_REG_T	  pDDR_Reg = ddr_ch[ch].pDDR_Reg;
    
    pDDR_Reg->MCMD = (start_cmd | (rank<<20) | arg | cmd);
    dsb();
    while(pDDR_Reg->MCMD & start_cmd);
}

//对type类型的DDR的几个cs进行DTT
//0  DTT成功
//!0 DTT失败
static u32 __sramfunc ddr_data_training_trigger(u32 ch)
{
    u32	  cs;
    pDDR_REG_T    pDDR_Reg = ddr_ch[ch].pDDR_Reg;
    pDDRPHY_REG_T pPHY_Reg = ddr_ch[ch].pPHY_Reg;

    // disable auto refresh
    pDDR_Reg->TREFI = 0;
    dsb();
    if((ddr_ch[ch].mem_type != LPDDR2)
       && (ddr_ch[ch].mem_type != LPDDR3))
    {
	// passive window
	pPHY_Reg->PGCR |= (1<<1);
    }
    // clear DTDONE status
    pPHY_Reg->PIR |= CLRSR;
    cs = ((pPHY_Reg->PGCR>>18) & 0xF);
    pPHY_Reg->PGCR = (pPHY_Reg->PGCR & (~(0xF<<18))) | (1<<18);  //use cs0 dtt
    // trigger DTT
    pPHY_Reg->PIR |= INIT | QSTRN | LOCKBYP | ZCALBYP | CLRSR | ICPC;
    return cs;
}
//对type类型的DDR的几个cs进行DTT
//0  DTT成功
//!0 DTT失败
static u32 __sramfunc ddr_data_training(u32 ch, u32 cs)
{
    u32	  i,byte;
    pDDR_REG_T    pDDR_Reg = ddr_ch[ch].pDDR_Reg;
    pDDRPHY_REG_T pPHY_Reg = ddr_ch[ch].pPHY_Reg;
    
    // wait echo byte DTDONE
    while((pPHY_Reg->DATX8[0].DXGSR[0] & 1) != 1);
    while((pPHY_Reg->DATX8[1].DXGSR[0] & 1) != 1);
    if(!(pDDR_Reg->PPCFG & 1))
    {
	while((pPHY_Reg->DATX8[2].DXGSR[0] & 1) != 1);
	while((pPHY_Reg->DATX8[3].DXGSR[0] & 1) != 1);
	byte=4;
    }
    pPHY_Reg->PGCR = (pPHY_Reg->PGCR & (~(0xF<<18))) | (cs<<18);  //restore cs
    for(i=0;i<byte;i++)
    {
	pPHY_Reg->DATX8[i].DXDQSTR = (pPHY_Reg->DATX8[i].DXDQSTR & (~((0x7<<3)|(0x3<<14))))
				      | ((pPHY_Reg->DATX8[i].DXDQSTR & 0x7)<<3)
				      | (((pPHY_Reg->DATX8[i].DXDQSTR>>12) & 0x3)<<14);
    }
    // send some auto refresh to complement the lost while DTT，//测到1个CS的DTT最长时间是10.7us。最多补2次刷新
    if(cs > 1)
    {
	ddr_send_command(ch,cs, REF_cmd, 0);
	ddr_send_command(ch,cs, REF_cmd, 0);
	ddr_send_command(ch,cs, REF_cmd, 0);
	ddr_send_command(ch,cs, REF_cmd, 0);
    }
    else
    {
	ddr_send_command(ch,cs, REF_cmd, 0);
	ddr_send_command(ch,cs, REF_cmd, 0);
    }
    if((ddr_ch[ch].mem_type != LPDDR2)
       && (ddr_ch[ch].mem_type != LPDDR3))
    {
	// active window
	pPHY_Reg->PGCR &= ~(1<<1);
    }
    // resume auto refresh
    pDDR_Reg->TREFI = g_dmc_sram.regtiming->pctl_timing.trefi;

    if(pPHY_Reg->PGSR & DTERR)
    {
	return (-1);
    }
    else
    {
	return 0;
    }
}

static void __sramfunc ddr_set_dll_bypass(u32 ch, u32 freq)
{
    pDDR_REG_T    pDDR_Reg = ddr_ch[ch].pDDR_Reg;
    pDDRPHY_REG_T pPHY_Reg = ddr_ch[ch].pPHY_Reg;
    
    if(freq<=150)
    {
	pPHY_Reg->DLLGCR &= ~(1<<23);
	pPHY_Reg->ACDLLCR |= 0x80000000;
	pPHY_Reg->DATX8[0].DXDLLCR |= 0x80000000;
	pPHY_Reg->DATX8[1].DXDLLCR |= 0x80000000;
	pPHY_Reg->DATX8[2].DXDLLCR |= 0x80000000;
	pPHY_Reg->DATX8[3].DXDLLCR |= 0x80000000;
	pPHY_Reg->PIR |= DLLBYP;
    }
    else if(freq<=250)
    {
	pPHY_Reg->DLLGCR |= (1<<23);
	pPHY_Reg->ACDLLCR |= 0x80000000;
	pPHY_Reg->DATX8[0].DXDLLCR |= 0x80000000;
	pPHY_Reg->DATX8[1].DXDLLCR |= 0x80000000;
	pPHY_Reg->DATX8[2].DXDLLCR |= 0x80000000;
	pPHY_Reg->DATX8[3].DXDLLCR |= 0x80000000;
	pPHY_Reg->PIR |= DLLBYP;
    }
    else
    {
	pPHY_Reg->DLLGCR &= ~(1<<23);
	pPHY_Reg->ACDLLCR &= ~0x80000000;
	pPHY_Reg->DATX8[0].DXDLLCR &= ~0x80000000;
	pPHY_Reg->DATX8[1].DXDLLCR &= ~0x80000000;
	if(!(pDDR_Reg->PPCFG & 1))
	{
	    pPHY_Reg->DATX8[2].DXDLLCR &= ~0x80000000;
	    pPHY_Reg->DATX8[3].DXDLLCR &= ~0x80000000;
	}
	pPHY_Reg->PIR &= ~DLLBYP;
    }
}

static u32 __sramfunc ddr_update_timing(u32 ch)
{
    u32 i,bl_tmp=0;
    PCTL_TIMING_T *p_pctl_timing=&(g_dmc_sram.regtiming->pctl_timing);
    PHY_TIMING_T  *p_publ_timing=&(g_dmc_sram.regtiming->phy_timing);
    volatile NOC_TIMING_T  *p_noc_timing=&(g_dmc_sram.regtiming->noc_timing);
    volatile NOC_ACTIVATE_T  *p_noc_activate=&(g_dmc_sram.regtiming->noc_activate);
    pDDR_REG_T    pDDR_Reg = ddr_ch[ch].pDDR_Reg;
    pDDRPHY_REG_T pPHY_Reg = ddr_ch[ch].pPHY_Reg;
    pMSCH_REG     pMSCH_Reg= ddr_ch[ch].pMSCH_Reg;

    ddr_copy((uint64_t *)&(pDDR_Reg->TOGCNT1U), (uint64_t*)&(p_pctl_timing->togcnt1u), 17);
    pPHY_Reg->DTPR[0] = p_publ_timing->dtpr0.d32;
    pPHY_Reg->DTPR[1] = p_publ_timing->dtpr1.d32;
    pPHY_Reg->DTPR[2] = p_publ_timing->dtpr2.d32;
    pMSCH_Reg->ddrtiming.d32 = (pMSCH_Reg->ddrtiming.b.BwRatio) | p_noc_timing->d32;
    pMSCH_Reg->activate.d32 = p_noc_activate->d32;
    // Update PCTL BL
    if(ddr_ch[ch].mem_type == DDR3)
    {
	bl_tmp = ((p_publ_timing->mr[0] & 0x3) == DDR3_BL8) ? ddr2_ddr3_bl_8 : ddr2_ddr3_bl_4;
	pDDR_Reg->MCFG = (pDDR_Reg->MCFG & (~(0x1|(0x3<<18)|(0x1<<17)|(0x1<<16)))) | bl_tmp | tfaw_cfg(5)|pd_exit_slow|pd_type(1);
	if(g_dmc_sram.target_freq <= g_dmc_sram.dll_disable_freq)
	{
	    pDDR_Reg->DFITRDDATAEN   = pDDR_Reg->TCL-3;
	}
	else
	{
	    pDDR_Reg->DFITRDDATAEN   = pDDR_Reg->TCL-2;
	}
	pDDR_Reg->DFITPHYWRLAT	 = pDDR_Reg->TCWL-1;
    }	 
    else if((ddr_ch[ch].mem_type == LPDDR2)||(ddr_ch[ch].mem_type == LPDDR3))    
    {
	if(((p_publ_timing->mr[1]) & 0x7) == LPDDR2_BL8)
	{
	    bl_tmp = mddr_lpddr2_bl_8;
	}
	else if(((p_publ_timing->mr[1]) & 0x7) == LPDDR2_BL4)
	{
	    bl_tmp = mddr_lpddr2_bl_4;
	}
	else //if(((p_publ_timing->mr[1]) & 0x7) == LPDDR2_BL16)
	{
	    bl_tmp = mddr_lpddr2_bl_16;
	}	 
	if((g_dmc_sram.target_freq>=200)||(ddr_ch[ch].mem_type == LPDDR3))	
	{
	    pDDR_Reg->MCFG = (pDDR_Reg->MCFG & (~((0x3<<20)|(0x3<<18)|(0x1<<17)|(0x1<<16)))) | bl_tmp | tfaw_cfg(5)|pd_exit_fast|pd_type(1);
	}
	else
	{
	    pDDR_Reg->MCFG = (pDDR_Reg->MCFG & (~((0x3<<20)|(0x3<<18)|(0x1<<17)|(0x1<<16)))) | bl_tmp | tfaw_cfg(6)|pd_exit_fast|pd_type(1);
	}
	i = ((pPHY_Reg->DTPR[1] >> 27) & 0x7) - ((pPHY_Reg->DTPR[1] >> 24) & 0x7);
	pPHY_Reg->DSGCR = (pPHY_Reg->DSGCR & (~(0x3F<<5))) | (i<<5) | (i<<8);  //tDQSCKmax-tDQSCK
	pDDR_Reg->DFITRDDATAEN	 = pDDR_Reg->TCL-1;
	pDDR_Reg->DFITPHYWRLAT	 = pDDR_Reg->TCWL;
    }

    return 0;
}

static u32 __sramfunc ddr_update_mr(u32 ch)
{
    PHY_TIMING_T  *p_publ_timing=&(g_dmc_sram.regtiming->phy_timing);
    u32	   cs,dll_off;
    pDDRPHY_REG_T  pPHY_Reg = ddr_ch[ch].pPHY_Reg;

    cs = ((pPHY_Reg->PGCR>>18) & 0xF);
    dll_off = (pPHY_Reg->MR[1] & DDR3_DLL_DISABLE) ? 1:0;
    ddr_copy((uint64_t *)&(pPHY_Reg->MR[0]), (uint64_t*)&(p_publ_timing->mr[0]), 2);
    if(ddr_ch[ch].mem_type == DDR3)
    {
	ddr_send_command(ch,cs, MRS_cmd, bank_addr(0x2) | cmd_addr((p_publ_timing->mr[2])));
	if(g_dmc_sram.target_freq > g_dmc_sram.dll_disable_freq)
	{
	    if(dll_off)  // off -> on
	    {
		ddr_send_command(ch,cs, MRS_cmd, bank_addr(0x1) | cmd_addr((p_publ_timing->mr[1])));  //DLL enable
		ddr_send_command(ch,cs, MRS_cmd, bank_addr(0x0) | cmd_addr(((p_publ_timing->mr[0]))| DDR3_DLL_RESET));	//DLL reset
		ddr_delayus(1);  //at least 200 DDR cycle
		ddr_send_command(ch,cs, MRS_cmd, bank_addr(0x0) | cmd_addr((p_publ_timing->mr[0])));
	    }
	    else // on -> on
	    {
		ddr_send_command(ch,cs, MRS_cmd, bank_addr(0x1) | cmd_addr((p_publ_timing->mr[1])));
		ddr_send_command(ch,cs, MRS_cmd, bank_addr(0x0) | cmd_addr((p_publ_timing->mr[0])));
	    }
	}
	else
	{
	    pPHY_Reg->MR[1] = (((p_publ_timing->mr[1])) | DDR3_DLL_DISABLE);
	    ddr_send_command(ch,cs, MRS_cmd, bank_addr(0x1) | cmd_addr(((p_publ_timing->mr[1])) | DDR3_DLL_DISABLE));  //DLL disable
	    ddr_send_command(ch,cs, MRS_cmd, bank_addr(0x0) | cmd_addr((p_publ_timing->mr[0])));
	}
    }	 
    else if((ddr_ch[ch].mem_type == LPDDR2)||(ddr_ch[ch].mem_type == LPDDR3))    
    {
	ddr_send_command(ch,cs, MRS_cmd, lpddr2_ma(0x1) | lpddr2_op((p_publ_timing->mr[1])));
	ddr_send_command(ch,cs, MRS_cmd, lpddr2_ma(0x2) | lpddr2_op((p_publ_timing->mr[2])));
	ddr_send_command(ch,cs, MRS_cmd, lpddr2_ma(0x3) | lpddr2_op((p_publ_timing->mr[3])));	     
	if(ddr_ch[ch].mem_type == LPDDR3)
	{
	    ddr_send_command(ch,cs, MRS_cmd, lpddr2_ma(11) | lpddr2_op((p_publ_timing->mr11)));
	}
    }
    else //mDDR
    {
	ddr_send_command(ch,cs, MRS_cmd, bank_addr(0x0) | cmd_addr((p_publ_timing->mr[0])));
	ddr_send_command(ch,cs, MRS_cmd, bank_addr(0x1) | cmd_addr((p_publ_timing->mr[2]))); //mr[2] is mDDR MR1
    }
    return 0;
}

static void __sramfunc ddr_update_odt(u32 ch)
{
    u32	  cs,tmp;
    pDDR_REG_T    pDDR_Reg = ddr_ch[ch].pDDR_Reg;
    pDDRPHY_REG_T pPHY_Reg = ddr_ch[ch].pPHY_Reg;

    //adjust DRV and ODT
    if((ddr_ch[ch].mem_type == DDR3) || (ddr_ch[ch].mem_type == LPDDR3))
    {
	if(g_dmc_sram.target_freq <= g_dmc_sram.odt_disable_freq)
	{
	    pPHY_Reg->DATX8[0].DXGCR &= ~(0x3<<9);  //dynamic RTT disable
	    pPHY_Reg->DATX8[1].DXGCR &= ~(0x3<<9);
	    if(!(pDDR_Reg->PPCFG & 1))
	    {
		pPHY_Reg->DATX8[2].DXGCR &= ~(0x3<<9);
		pPHY_Reg->DATX8[3].DXGCR &= ~(0x3<<9);
	    }
	}
	else
	{
	    pPHY_Reg->DATX8[0].DXGCR |= (0x3<<9);  //dynamic RTT enable
	    pPHY_Reg->DATX8[1].DXGCR |= (0x3<<9);
	    if(!(pDDR_Reg->PPCFG & 1))
	    {
		pPHY_Reg->DATX8[2].DXGCR |= (0x3<<9);
		pPHY_Reg->DATX8[3].DXGCR |= (0x3<<9);
	    }
	}
    }
    else
    {
	pPHY_Reg->DATX8[0].DXGCR &= ~(0x3<<9);	//dynamic RTT disable
	pPHY_Reg->DATX8[1].DXGCR &= ~(0x3<<9);
	if(!(pDDR_Reg->PPCFG & 1))
	{
	    pPHY_Reg->DATX8[2].DXGCR &= ~(0x3<<9);
	    pPHY_Reg->DATX8[3].DXGCR &= ~(0x3<<9);
	}
    }
    if(ddr_ch[ch].mem_type == LPDDR2)
    {
	tmp = GET_LPDDR2_DS_ODT();  //DS=34ohm,ODT=171ohm
    }
    else if(ddr_ch[ch].mem_type == LPDDR3)
    {
	tmp = GET_LPDDR3_DS_ODT();  //DS=34ohm,ODT=171ohm
    }
    else
    {
	tmp = GET_DDR3_DS_ODT();  //DS=34ohm,ODT=171ohm
    }
    cs = ((pPHY_Reg->PGCR>>18) & 0xF);
    if(cs > 1)
    {
	pPHY_Reg->ZQ1CR[0] = tmp;
	dsb();
    }
    pPHY_Reg->ZQ0CR[0] = tmp;
    dsb();
}

static void __sramfunc ddr_selfrefresh_enter(u32 nMHz)
{
    u32 ch;
    pDDR_REG_T    pDDR_Reg;

    for(ch=0;ch<CH_MAX;ch++)
    {
        pDDR_Reg = ddr_ch[ch].pDDR_Reg;

        if(ddr_ch[ch].mem_type != DRAM_MAX)
        {
            ddr_move_to_Lowpower_state(ch);
            pDDR_Reg->TZQCSI = 0;
        }
    }
}

volatile bool __sramdata cpu_pause[NR_CPUS];
volatile u32  __sramdata major_cpu;
static inline bool is_cpu0_paused(unsigned int cpu) { smp_rmb(); return cpu_pause[major_cpu]; }
static inline void set_cpuX_paused(unsigned int cpu, bool pause) { cpu_pause[cpu] = pause; smp_wmb(); }
bool __sramfunc is_cpuX_paused(unsigned int cpu) { smp_rmb(); return cpu_pause[cpu]; }
void __sramfunc set_major_cpu_paused(unsigned int cpu, bool pause)
{
	cpu_pause[cpu] = pause;
	major_cpu=cpu;
	smp_wmb();
}

void __sramfunc pause_cpu_in_sram(void *arg)
{
    unsigned int cpu = (unsigned int)arg;
    
    set_cpuX_paused(cpu, true);
    while (is_cpu0_paused(cpu));
    set_cpuX_paused(cpu, false);
}

void __sramfunc ddr_adjust_config(u32 ch)
{
	pDDR_REG_T    pDDR_Reg = ddr_ch[ch].pDDR_Reg;
	pDDRPHY_REG_T pPHY_Reg = ddr_ch[ch].pPHY_Reg;
    
	//set data training address
	pPHY_Reg->DTAR = g_dmc_sram.dtar[ch];

	//set auto power down idle
	pDDR_Reg->MCFG=(pDDR_Reg->MCFG&0xffff00ff)|(g_dmc_sram.pd_cnt<<8);

	//CKDV=00
	pPHY_Reg->PGCR &= ~(0x3<<12);

	//enable the hardware low-power interface
	pDDR_Reg->SCFG.b.hw_low_power_en = 1;

	if(pDDR_Reg->PPCFG & 1){
		pPHY_Reg->DATX8[2].DXGCR &= ~(1);	   //disable byte
		pPHY_Reg->DATX8[3].DXGCR &= ~(1);
		pPHY_Reg->DATX8[2].DXDLLCR |= 0x80000000;  //disable DLL
		pPHY_Reg->DATX8[3].DXDLLCR |= 0x80000000;
	}
}

void dump_dmc_sram_var(struct dmc_sram *dmc)
{	
	printk("cur_freq=%d\n", dmc->cur_freq);
	printk("target_freq=%d\n", dmc->target_freq);
	printk("freq_slew=%d\n", dmc->freq_slew);
	printk("dqstr_value=%x\n", dmc->dqstr_value);
	printk("arm_freq=%d\n", dmc->arm_freq);
	printk("channel_num=%d\n", dmc->channel_num);
	printk("dtar[0]=%x\n", dmc->dtar[0]);
	printk("dtar[1]=%x\n", dmc->dtar[1]);
	printk("sram=%x\n", (u32)dmc->sram);
	printk("ddr_type=%d\n", dmc->ddr_type);
	printk("odt_disable_freq=%d\n", dmc->odt_disable_freq);
	printk("dll_disable_freq=%d\n", dmc->dll_disable_freq);
	printk("sr_enable_freq=%d\n", dmc->sr_enable_freq);
	printk("pd_enable_freq=%d\n", dmc->pd_enable_freq);
	printk("sr_cnt=%d\n", dmc->sr_cnt);
	printk("pd_cnt=%d\n", dmc->pd_cnt);
	printk("regtiming=%x\n", (u32)dmc->regtiming);

	printk("pCRU_Reg=%x\n", (u32)pCRU_Reg);
	printk("pGRF_Reg=%x\n", (u32)pGRF_Reg);
	printk("pPMU_Reg=%x\n", (u32)pPMU_Reg);
	printk("ddr_ch[0].pDDR_Reg=%x\n", (u32)ddr_ch[0].pDDR_Reg);
	printk("ddr_ch[1].pDDR_Reg=%x\n", (u32)ddr_ch[1].pDDR_Reg);
	printk("ddr_ch[0].pPHY_Reg=%x\n", (u32)ddr_ch[0].pPHY_Reg);
	printk("ddr_ch[1].pPHY_Reg=%x\n", (u32)ddr_ch[1].pPHY_Reg);
	printk("ddr_ch[0].pMSCH_Reg=%x\n", (u32)ddr_ch[0].pMSCH_Reg);
	printk("ddr_ch[0].pMSCH_Reg=%x\n", (u32)ddr_ch[1].pMSCH_Reg);
	printk("ddr_ch[0].mem_type=%d\n", ddr_ch[0].mem_type);
	printk("ddr_ch[1].mem_type=%d\n", ddr_ch[1].mem_type);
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

	if(dmc->target_freq <= dmc->oftimings->sr_enable_freq)		
		g_dmc_sram.sr_cnt = dmc->oftimings->sr_cnt;
	else
		g_dmc_sram.sr_cnt = 0;

	if(dmc->target_freq <= dmc->oftimings->pd_enable_freq)
		g_dmc_sram.pd_cnt = dmc->oftimings->pd_cnt;
	else
		g_dmc_sram.pd_cnt = 0;

	g_dmc_sram.regtiming = dmc->regtiming;
	
	pCRU_Reg = (pCRU_REG)(dmc->cru);
	pGRF_Reg = (pREG_FILE)(dmc->grf);
	pPMU_Reg = (pPMU_FILE)(dmc->pmu);

	ddr_ch[0].pDDR_Reg = (pDDR_REG_T)(dmc->ddr_regs[0]);
	ddr_ch[1].pDDR_Reg = (pDDR_REG_T)(dmc->ddr_regs[1]);
	ddr_ch[0].pPHY_Reg = (pDDRPHY_REG_T)(dmc->phy_regs[0]);
	ddr_ch[1].pPHY_Reg = (pDDRPHY_REG_T)(dmc->phy_regs[1]);
	ddr_ch[0].pMSCH_Reg = (pMSCH_REG)(dmc->noc);
	ddr_ch[1].pMSCH_Reg = (pMSCH_REG)(dmc->noc + 0x80);
	if(dmc->channel_num > 1){
		ddr_ch[0].mem_type = dmc->ddr_type;
		ddr_ch[1].mem_type = dmc->ddr_type;
	}else{
		ddr_ch[0].mem_type = dmc->ddr_type;
		ddr_ch[1].mem_type = DRAM_MAX;
	}

	//dump_dmc_sram_var(&g_dmc_sram);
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
	loops_per_us = LPJ_100MHZ * dmc->arm_freq/1000000;
	//dump_dmc_sram_var(&g_dmc_sram);
        
	for(n=0;n<(64*1024)/4096;n++){
		n = readl(g_dmc_sram.sram + n*4096);
		barrier();
	}
	for(n=0;n<g_dmc_sram.channel_num;n++){
		tmp = ddr_ch[n].pDDR_Reg->SCFG.d32;
		tmp = ddr_ch[n].pPHY_Reg->RIDR;
		tmp = ddr_ch[n].pMSCH_Reg->ddrconf;
	}
	n= pCRU_Reg->CRU_PLL_CON[0][0];
	n= pPMU_Reg->PMU_WAKEUP_CFG[0];
	n= pGRF_Reg->GRF_SOC_CON[0];
	dsb();

	/** 2. ddr enter self-refresh mode or precharge power-down mode */
	idle_port();
	#if 1
	ddr_selfrefresh_enter(g_dmc_sram.target_freq);
	
	#if 1
	/** 3. change frequence  */
	rk3288_dmc_set_dpll(g_dmc_sram.target_freq,1);
	g_dmc_sram.cur_freq = g_dmc_sram.target_freq;

	/** 5. Issues a Mode Exit command	*/
	for(ch=0;ch<CH_MAX;ch++){
		if(ddr_ch[ch].mem_type != DRAM_MAX){
			ddr_set_dll_bypass(ch,g_dmc_sram.target_freq);
			ddr_reset_dll(ch);
			//ddr_delayus(10);	 //wait DLL lock
			ddr_move_to_Config_state(ch);
			ddr_update_timing(ch);
			ddr_update_mr(ch);
			ddr_update_odt(ch);
			ddr_adjust_config(ch);
			cs[ch] = ddr_data_training_trigger(ch);
		}
	}
	#else
	ddr_delayus(300);
	#endif

	for(ch=0;ch<CH_MAX;ch++){
		if(ddr_ch[ch].mem_type != DRAM_MAX){
			n = ddr_data_training(ch,cs[ch]);
			ddr_move_to_Access_state(ch);
			if(n!=0){
				//sram_printascii("DTT failed!\n");
			}
		}
	}
	#endif
	dmc->cur_freq = g_dmc_sram.cur_freq;
	deidle_port();
	dsb();
}


u32 __sramfunc dmc_get_regtiming_addr(void)
{
	return (u32)&g_ddr_timing;
}

MODULE_DESCRIPTION("rockchip rk3288 DMC driver");
MODULE_LICENSE("GPL v2");
