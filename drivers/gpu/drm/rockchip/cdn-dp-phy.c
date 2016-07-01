
#include <linux/device.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/clk.h>
#include <linux/regmap.h>
#include <linux/reset.h>

#include "cdn-dp-core.h"
#include "cdn-dp-reg.h"
#include "cdn-dp-afe.h"

#define GRF_SOC_CON26		0x06268
#define GRF_USB3PHY0_CON0         0xe580
#define GRF_USB3PHY0_CON1         0xe584
#define GRF_USB3PHY0_CON2         0xe588
#define GRF_USB3PHY1_CON0         0xe58c
#define GRF_USB3PHY1_CON1         0xe590
#define GRF_USB3PHY1_CON2         0xe594
#define GRF_USB3PHY_STATUS0       0xe5c0
#define GRF_USB3PHY_STATUS1       0xe5c4
#define CRU_SOFTRST18_CON 0x0448
#define CRU_SOFTRST9_CON 0x0424


#define TCPHY_SHIFT_BIT                         2

#define TX_ANA_CTRL_REG_1           0x5020
#define TX_ANA_CTRL_REG_2           0x5021
#define TX_ANA_CTRL_REG_3           0x5026
#define TX_ANA_CTRL_REG_4           0x5027
#define TX_ANA_CTRL_REG_5           0x5029
#define TB_ADDR_CMN_TXPUCAL_CTRL	0x00E0
#define TX_DIG_CTRL_REG_2           0x5024

#define TCPHY_CMN_DIAG_PLL1_INCLK_CTRL		(0x01da<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_SSM_BANDGAP                   (0x0021<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_SSM_BIAS                      (0x0022<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLLSM0_PLLEN                  (0x0029<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLLSM0_PLLPRE                 (0x002A<<TCPHY_SHIFT_BIT)       
#define TCPHY_CMN_PLLSM0_PLLVREF                (0x002B<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLLSM0_PLLLOCK                (0x002C<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLLSM1_PLLEN                  (0x0031<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLLSM1_PLLPRE                 (0x0032<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLLSM1_PLLVREF                (0x0033<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLLSM1_PLLLOCK                (0x0034<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLLSM1_USER_DEF_CTRL		(0x0037<<TCPHY_SHIFT_BIT)
//#define TCPHY_CMN_BGCAL_OVRD                  (0x0081<<TCPHY_SHIFT_BIT)
//#define TCPHY_CMN_PLL0CPICAL_OVRD             (0x00A1<<TCPHY_SHIFT_BIT)
//#define TCPHY_CMN_PLL1CPICAL_OVRD             (0x00B1<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_ICAL_OVRD                     (0x00C1<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL0_VCOCAL_OVRD              (0x0083<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL0_VCOCAL_INIT              (0x0084<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL0_VCOCAL_ITER              (0x0085<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL0_LOCK_REFCNT_START        (0x0090<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL0_LOCK_PLLCNT_START        (0x0092<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL0_LOCK_PLLCNT_THR          (0x0093<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL0_INTDIV                   (0x0094<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL0_FRACDIV                  (0x0095<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL0_HIGH_THR                 (0x0096<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL0_DSM_DIAG                 (0x0097<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL0_SS_CTRL1                 (0x0098<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL0_SS_CTRL2                 (0x0099<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL1_VCOCAL_START		(0x00A1<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL1_VCOCAL_OVRD              (0x00A3<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL1_VCOCAL_INIT              (0x00A4<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL1_VCOCAL_ITER              (0x00A5<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL1_LOCK_REFCNT_START        (0x00B0<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL1_LOCK_PLLCNT_START        (0x00B2<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL1_LOCK_PLLCNT_THR          (0x00B3<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL1_INTDIV                   (0x00B4<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL1_FRACDIV                  (0x00B5<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL1_HIGH_THR                 (0x00B6<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL1_DSM_DIAG                 (0x00B7<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL1_SS_CTRL1                 (0x00B8<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_PLL1_SS_CTRL2                 (0x00B9<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_TXPUCAL_OVRD                  (0x00E1<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_TXPDCAL_OVRD                  (0x00F1<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_RXCAL_OVRD                    (0x00D1<<TCPHY_SHIFT_BIT)
//#define TCPHY_CMN_SD_CAL_OVRD                 (0x0143<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_DIAG_PLL0_FBH_OVRD            (0x01C0<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_DIAG_PLL0_FBL_OVRD            (0x01C1<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_DIAG_PLL0_OVRD                (0x01C2<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_DIAG_PLL0_V2I_TUNE		(0x01c5<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_DIAG_PLL0_CP_TUNE		(0x01c6<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_DIAG_PLL0_LF_PROG		(0x01c7<<TCPHY_SHIFT_BIT)
//#define TCPHY_CMN_DIAG_PLL0_LFBW                (0x01E5<<TCPHY_SHIFT_BIT)
//#define TCPHY_CMN_DIAG_PLL0_LFBWI               (0x01E6<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_DIAG_PLL1_FBH_OVRD            (0x01D0<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_DIAG_PLL1_FBL_OVRD            (0x01D1<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_DIAG_PLL1_OVRD                (0x01D2<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_DIAG_PLL1_V2I_TUNE		(0x01D5<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_DIAG_PLL1_CP_TUNE		(0x01D6<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_DIAG_PLL1_LF_PROG		(0x01D7<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_DIAG_PLL1_PTATIS_TUNE1	(0x01D8<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_DIAG_PLL1_PTATIS_TUNE2	(0x01D9<<TCPHY_SHIFT_BIT)
//#define TCPHY_CMN_DIAG_PLL1_LFBW                (0x01ED<<TCPHY_SHIFT_BIT)
//#define TCPHY_CMN_DIAG_PLL1_LFBWI               (0x01EE<<TCPHY_SHIFT_BIT)
#define TCPHY_CMN_DIAG_HSCLK_SEL                (0x01E0<<TCPHY_SHIFT_BIT)
#define TCPHY_XCVR_PSM_RCTRL                    (0x4001<<TCPHY_SHIFT_BIT)
#define TCPHY_XCVR_PSM_CAL                      (0x4002<<TCPHY_SHIFT_BIT)
#define TCPHY_XCVR_PSM_A0IN                     (0x4003<<TCPHY_SHIFT_BIT)
#define TCPHY_TX_TXCC_MGNFS_MULT_000            (0x4050<<TCPHY_SHIFT_BIT)
#define TCPHY_XCVR_DIAG_PLLDRC_CTRL             (0x40E0<<TCPHY_SHIFT_BIT)
#define TCPHY_XCVR_DIAG_RX_LANE_CAL_RST         (0x40EA<<TCPHY_SHIFT_BIT)
#define TCPHY_XCVR_DIAG_LANE_FCM_EN_TO          (0x40F0<<TCPHY_SHIFT_BIT)
#define TCPHY_XCVR_DIAG_LANE_FCM_EN_MGN         (0x40F2<<TCPHY_SHIFT_BIT)
#define TCPHY_XCVR_DIAG_BIDI_CTRL               (0x40E8<<TCPHY_SHIFT_BIT)
#define TCPHY_TX_PSC_A0                         (0x4100<<TCPHY_SHIFT_BIT)
#define TCPHY_TX_PSC_A1                         (0x4101<<TCPHY_SHIFT_BIT)
#define TCPHY_TX_PSC_A2                         (0x4102<<TCPHY_SHIFT_BIT)
#define TCPHY_TX_PSC_A3                         (0x4103<<TCPHY_SHIFT_BIT)
#define TCPHY_TX_RCVDET_CTRL                    (0x4120<<TCPHY_SHIFT_BIT)
#define TCPHY_TX_RCVDET_EN                     	(0x4122<<TCPHY_SHIFT_BIT)
#define TCPHY_TX_RCVDET_ST      		(0x4123<<TCPHY_SHIFT_BIT)
#define TCPHY_TX_DIAG_BGREF_PREDRV_DELAY        (0x41E7<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_PSC_A0                         (0x8000<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_PSC_A1                         (0x8001<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_PSC_A2                         (0x8002<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_PSC_A3                         (0x8003<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_PSC_CAL                        (0x8006<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_PSC_RDY		        (0x8007<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_IQPI_ILL_CAL_OVRD              (0x8023<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_EPI_ILL_CAL_OVRD               (0x8033<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SDCAL0_OVRD                    (0x8041<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SDCAL1_OVRD                    (0x8049<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_INIT                       (0x806D<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_RUN                        (0x806E<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_CDRLF_CNFG2                    (0x8081<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SIGDET_HL_FILT                 (0x8090<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_IOP0_OVRD                  (0x8101<<TCPHY_SHIFT_BIT) 
#define TCPHY_RX_SLC_IOP1_OVRD                  (0x8105<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_QOP0_OVRD                  (0x8109<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_QOP1_OVRD                  (0x810d<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_EOP0_OVRD                  (0x8111<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_EOP1_OVRD                  (0x8115<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_ION0_OVRD                  (0x8119<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_ION1_OVRD                  (0x811d<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_QON0_OVRD                  (0x8121<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_QON1_OVRD                  (0x8125<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_EON0_OVRD                  (0x8129<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_EON1_OVRD                  (0x812d<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_IEP0_OVRD                  (0x8131<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_IEP1_OVRD                  (0x8135<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_QEP0_OVRD                  (0x8139<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_QEP1_OVRD                  (0x813d<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_EEP0_OVRD                  (0x8141<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_EEP1_OVRD                  (0x8145<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_IEN0_OVRD                  (0x8149<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_IEN1_OVRD                  (0x814d<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_QEN0_OVRD                  (0x8151<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_QEN1_OVRD                  (0x8155<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_EEN0_OVRD                  (0x8159<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_SLC_EEN1_OVRD                  (0x815d<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_DIAG_SIGDET_TUNE               (0x81DC<<TCPHY_SHIFT_BIT)
#define TCPHY_RX_DIAG_SC2C_DELAY                (0x81E1<<TCPHY_SHIFT_BIT)
#define TCPHY_PMA_LANE_CFG                      (0xC000<<TCPHY_SHIFT_BIT)
#define TCPHY_PIPE_CMN_CTRL1                    (0xC001<<TCPHY_SHIFT_BIT)
#define TCPHY_PIPE_CMN_CTRL2                    (0xC002<<TCPHY_SHIFT_BIT)
#define TCPHY_PIPE_COM_LOCK_CFG1                (0xC003<<TCPHY_SHIFT_BIT)
#define TCPHY_PIPE_COM_LOCK_CFG2                (0xC004<<TCPHY_SHIFT_BIT)
#define TCPHY_PIPE_RCV_DET_INH                  (0xC005<<TCPHY_SHIFT_BIT)
#define TCPHY_DP_MODE_CTL                       (0xC008<<TCPHY_SHIFT_BIT)
#define TCPHY_DP_CLK_CTL                        (0xC009<<TCPHY_SHIFT_BIT)
#define TCPHY_STS                               (0xC00F<<TCPHY_SHIFT_BIT)
#define TCPHY_PMA_CMN_CTRL1                     (0xC800<<TCPHY_SHIFT_BIT)


void dp_clock_reset_seq(struct cdn_dp_device *dp)
{
  unsigned int reg_data;
  unsigned int Addr,Data;

  reg_data = 0x1 /*dptx_pixel_clk_en          */ << 0  | 
             0x1 /*dptx_pixel_rstn_en         */ << 1  | 
             0x1 /*dptx_sys_clk_en            */ << 2  | 
             0x1 /*dptx_sys_clk_rstn_en       */ << 3  | 
             0x1 /*source_aux_sys_clk_en      */ << 4  | 
             0x1 /*source_aux_sys_clk_rstn_en */ << 5  | 
             0x1 /*dptx_phy_char_clk_en       */ << 6  | 
             0x1 /*dptx_phy_char_rstn_en      */ << 7  | 
             0x1 /*dptx_phy_data_clk_en       */ << 8  | 
             0x1 /*dptx_phy_data_rstn_en      */ << 9  | 
             0x1 /*dptx_frmr_data_clk_rstn_en */ << 10 | 
             0x1 /*dptx_frmr_data_clk_en      */ << 11 ; 

  // Writing to the register SOURCE_DPTX_CAR Register
	Addr = 0x00904;
	Data = reg_data; 
	
	writel(Data, dp->regs + Addr);

  // Set fields for register SOURCE_PHY_CAR
  reg_data =  0x1 << 0 | // source_phy_clk_en      ;
      0x1 << 1 | // source_phy_rstn_en     ;
      0x1 << 2 ; // source_phy_char_clk_inv;
  // Writing to the register SOURCE_PHY_CAR Register

      Addr = 0x00908;
      Data = reg_data;

      writel(Data, dp->regs + Addr);

  // Set fields for register SOURCE_PKT_CAR
  reg_data = 
         0x1 << 0 | // source_pkt_data_clk_en;
         0x1 << 1 | // source_pkt_data_rstn_en;
         0x1 << 2 | // source_pkt_sys_clk_en;
         0x1 << 3 ; // source_pkt_sys_rstn_en;
         // Writing to the register SOURCE_PKT_CAR Register
	Addr = 0x00918;
	Data = reg_data;
	
	writel(Data, dp->regs + Addr);

  // Set fields for register SOURCE_AIF_CAR
  reg_data =  1 << 0 | //source_aif_clk_en;
              1 << 1 | //source_aif_clk_rstn_en;
              1 << 2 | //source_aif_sys_clk_en;
	      1 << 3 ; //source_aif_clk_en;
  // Writing to the register SOURCE_AIF_CAR Register
	Addr = 0x0091c;
	Data = reg_data;
	
	writel(Data, dp->regs + Addr);

//// Unmask interrupts DP_CTRL_APB_INT_MASK (write 0 for unmusking interrupts)
  reg_data = 0x0f;
//// Writing to the register SOURCE_CIPHER_CAR Register
  Addr = 0x00920;
  Data = reg_data;
  
  writel(Data, dp->regs + Addr);

//// Unmask interrupts DP_CTRL_APB_INT_MASK (write 0 for unmusking interrupts)
  reg_data = 0x03;
//// Writing to the register SOURCE_CRYPTO_CAR Register
  Addr = 0x00924;
  Data = reg_data;
  
  writel(Data, dp->regs + Addr);

  // Unmask interrupts DP_CTRL_APB_INT_MASK (write 0 for unmusking interrupts)
  reg_data = 0;
  // Writing to the register SOURCE_AIF_CAR Register
  Addr = 0x0006c;
  Data = reg_data;
  
  writel(Data, dp->regs + Addr);
}

void tcphy_cfg_24m(struct cdn_dp_device *dp, unsigned int num_lanes) {
	unsigned int i;

	//writel(0x0800, dp->phy_regs + (TCPHY_PMA_CMN_CTRL1|(i<<(9+TCPHY_SHIFT_BIT))));
	writel(0x0800|(0x3<<4), dp->phy_regs + TCPHY_PMA_CMN_CTRL1);
	for (i=0; i<num_lanes; i++){
		writel(0x0090, dp->phy_regs + (TCPHY_XCVR_DIAG_LANE_FCM_EN_MGN|(i<<(9+TCPHY_SHIFT_BIT))));
		writel(0x0960, dp->phy_regs + (TCPHY_TX_RCVDET_EN|(i<<(9+TCPHY_SHIFT_BIT))));
		writel(0x0030, dp->phy_regs + (TCPHY_TX_RCVDET_ST|(i<<(9+TCPHY_SHIFT_BIT))));
	}
}

//24MHz only
void tcphy_cfg_usb_cmn(struct cdn_dp_device *dp){
	unsigned int rdata;

	rdata=readl(dp->phy_regs + TCPHY_CMN_DIAG_HSCLK_SEL);
	writel(rdata&0xFFFC, dp->phy_regs + TCPHY_CMN_DIAG_HSCLK_SEL);
  writel(0xF0, dp->phy_regs + TCPHY_CMN_PLL0_VCOCAL_INIT);
  writel(0x0018, dp->phy_regs + TCPHY_CMN_PLL0_VCOCAL_ITER);
  writel(0x00D0, dp->phy_regs + TCPHY_CMN_PLL0_INTDIV);
  writel(0x4A4A, dp->phy_regs + TCPHY_CMN_PLL0_FRACDIV);
  writel(0x0034, dp->phy_regs + TCPHY_CMN_PLL0_HIGH_THR);
  writel(0x01EE, dp->phy_regs + TCPHY_CMN_PLL0_SS_CTRL1);
  writel(0x7F03, dp->phy_regs + TCPHY_CMN_PLL0_SS_CTRL2);
  writel(0x0020, dp->phy_regs + TCPHY_CMN_PLL0_DSM_DIAG);
  writel(0x0000, dp->phy_regs + TCPHY_CMN_DIAG_PLL0_OVRD);
  writel(0x0000, dp->phy_regs + TCPHY_CMN_DIAG_PLL0_FBH_OVRD);
  writel(0x0000, dp->phy_regs + TCPHY_CMN_DIAG_PLL0_FBL_OVRD);
  writel(0x0007, dp->phy_regs + TCPHY_CMN_DIAG_PLL0_V2I_TUNE);
  writel(0x0045, dp->phy_regs + TCPHY_CMN_DIAG_PLL0_CP_TUNE);
  writel(0x0008, dp->phy_regs + TCPHY_CMN_DIAG_PLL0_LF_PROG);
}


//24MHz only
void tcphy_cfg_dp_cmn_pll1(struct cdn_dp_device *dp){
  unsigned int rdata;

//  writel(0x0198, dp->phy_regs + (0x5020<<TCPHY_SHIFT_BIT)); //DPTX has
//  writel(0x030C, dp->phy_regs + (0x5021<<TCPHY_SHIFT_BIT)); //DPTX has
  writel(0x2405, dp->phy_regs + TCPHY_DP_CLK_CTL);
  rdata=readl(dp->phy_regs + TCPHY_CMN_DIAG_HSCLK_SEL);
  writel((rdata&0xFFCF)|(0x0030), dp->phy_regs + TCPHY_CMN_DIAG_HSCLK_SEL);
  writel(0x00F0, dp->phy_regs + TCPHY_CMN_PLL1_VCOCAL_INIT);
  writel(0x0018, dp->phy_regs + TCPHY_CMN_PLL1_VCOCAL_ITER);
  writel(0x30b9, dp->phy_regs + TCPHY_CMN_PLL1_VCOCAL_START);
  writel(0x0087, dp->phy_regs + TCPHY_CMN_PLL1_INTDIV);
  writel(0x0000, dp->phy_regs + TCPHY_CMN_PLL1_FRACDIV);
  writel(0x0005, dp->phy_regs + TCPHY_CMN_PLL1_HIGH_THR);
  writel(0x0035, dp->phy_regs + TCPHY_CMN_PLL1_SS_CTRL1); //DP 0x8035
  writel(0x7F1E, dp->phy_regs + TCPHY_CMN_PLL1_SS_CTRL2);
  writel(0x0020, dp->phy_regs + TCPHY_CMN_PLL1_DSM_DIAG);
  writel(0x0000, dp->phy_regs + TCPHY_CMN_PLLSM1_USER_DEF_CTRL);
  writel(0x0000, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_OVRD);
  writel(0x0000, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_FBH_OVRD);
  writel(0x0000, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_FBL_OVRD);
  writel(0x0006, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_V2I_TUNE);
  writel(0x0045, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_CP_TUNE);
  writel(0x0008, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_LF_PROG);
  writel(0x0100, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_PTATIS_TUNE1);
  writel(0x0007, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_PTATIS_TUNE2);
}

void tcphy_dp_cfg_ln(struct cdn_dp_device *dp, unsigned int lane, unsigned pll_sel){
  unsigned int rdata;

  writel(0xBEFC, dp->phy_regs + (TCPHY_XCVR_PSM_RCTRL|(lane<<(9+TCPHY_SHIFT_BIT))));
  writel(0x6799, dp->phy_regs + (TCPHY_TX_PSC_A0|(lane<<(9+TCPHY_SHIFT_BIT))));
  writel(0x6798, dp->phy_regs + (TCPHY_TX_PSC_A1|(lane<<(9+TCPHY_SHIFT_BIT))));
  writel(0x0098, dp->phy_regs + (TCPHY_TX_PSC_A2|(lane<<(9+TCPHY_SHIFT_BIT)))); //DP 0x2098
  writel(0x0098, dp->phy_regs + (TCPHY_TX_PSC_A3|(lane<<(9+TCPHY_SHIFT_BIT)))); //DP 0x2098
  writel(0x0000, dp->phy_regs + (TCPHY_TX_TXCC_MGNFS_MULT_000|(lane<<(9+TCPHY_SHIFT_BIT))));
  rdata=readl(dp->phy_regs + (TCPHY_XCVR_DIAG_PLLDRC_CTRL|(lane<<(9+TCPHY_SHIFT_BIT)))); 
  // Configure for 1.62 Gbps
  if (pll_sel==0x1){
     rdata=(rdata&0x8FFF)|0x6000;
  }
  else {
     rdata=(rdata&0x8FFF)|0x2000;
  }
  writel(rdata, dp->phy_regs + (TCPHY_XCVR_DIAG_PLLDRC_CTRL|(lane<<(9+TCPHY_SHIFT_BIT))));
}


void tcphy_cfg_pin_assign_A(struct cdn_dp_device *dp){
	writel(0x19D5, dp->phy_regs + TCPHY_PMA_LANE_CFG); //DP 0xD951
}

void tcphy_cfg_pin_assign_C(struct cdn_dp_device *dp){
	writel(0x9d15, dp->phy_regs + TCPHY_PMA_LANE_CFG);
}

void apb_write(struct cdn_dp_device *dp, int addr, int val)
{
	writel(val, dp->phy_regs + (addr << 2));
	
}

int apb_read(struct cdn_dp_device *dp, int addr)
{
	int ret;

	ret = readl(dp->phy_regs + (addr << 2));

	return ret;
}

void aux_calibration(struct cdn_dp_device *dp)
{
	int rdata, rdata2;

	rdata2 = apb_read(dp, TB_ADDR_CMN_TXPUCAL_CTRL);

	rdata = apb_read(dp, TX_ANA_CTRL_REG_1);

	rdata = rdata & 0xdfff;

	apb_write(dp, TX_ANA_CTRL_REG_1, rdata);

	rdata = apb_read(dp, TX_DIG_CTRL_REG_2);

	rdata  = rdata & 0xffc0;

	rdata2 = rdata2 & 0x003f;

	rdata  = rdata | rdata2;

	apb_write(dp, TX_DIG_CTRL_REG_2, rdata);
	udelay(10000);

	rdata = apb_read(dp, TX_ANA_CTRL_REG_1);

	rdata = rdata | 0x2000;

	apb_write(dp, TX_ANA_CTRL_REG_1, rdata);

	udelay(150);
}

//1.62Gbps
void tcphy_cfg_dp_pll1_1pt62(struct cdn_dp_device *dp, unsigned link_cfg){
  unsigned int i;
  unsigned int rdata;
  rdata=readl(dp->phy_regs + TCPHY_DP_CLK_CTL);
  rdata=(rdata&0x00FF)|0x2400;
  writel(rdata, dp->phy_regs + TCPHY_DP_CLK_CTL);
  writel(0x021c, dp->phy_regs + TCPHY_CMN_PLL1_INTDIV);
  writel(0x0004, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_INCLK_CTRL); //ahari add
  writel(0x0000, dp->phy_regs + TCPHY_CMN_PLL1_FRACDIV);
  writel(0x30b9, dp->phy_regs + TCPHY_CMN_PLL1_VCOCAL_START);
  writel(0x0000, dp->phy_regs + TCPHY_CMN_PLLSM1_USER_DEF_CTRL);
  writel(0x0006, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_V2I_TUNE);
  writel(0x0100, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_PTATIS_TUNE1);
  writel(0x0007, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_PTATIS_TUNE2);
  rdata=readl(dp->phy_regs + TCPHY_CMN_DIAG_HSCLK_SEL);
  rdata=(rdata&0xFFCF)|0x0030;
  writel(rdata, dp->phy_regs + TCPHY_CMN_DIAG_HSCLK_SEL);
 
  for (i=0; i<4; i++){
      if ((link_cfg>>i)&0x1){
         rdata=readl(dp->phy_regs + (TCPHY_XCVR_DIAG_PLLDRC_CTRL|(i<<(9+TCPHY_SHIFT_BIT))));
         rdata=(rdata&0x8FFF)|0x6000;
         writel(rdata, dp->phy_regs + (TCPHY_XCVR_DIAG_PLLDRC_CTRL|(i<<(9+TCPHY_SHIFT_BIT)))); 
      }
  } 
}

//2.7Gbps
void tcphy_cfg_dp_pll1_2pt7(struct cdn_dp_device *dp, unsigned link_cfg){
  unsigned int i;
  unsigned int rdata;

  rdata=readl(dp->phy_regs + TCPHY_DP_CLK_CTL);
  rdata=(rdata&0x00FF)|0x2400;
  writel(rdata, dp->phy_regs + TCPHY_DP_CLK_CTL);
  writel(0x00E1, dp->phy_regs + TCPHY_CMN_PLL1_INTDIV);
  writel(0x0000, dp->phy_regs + TCPHY_CMN_PLL1_FRACDIV);
  writel(0x30b4, dp->phy_regs + TCPHY_CMN_PLL1_VCOCAL_START);
  writel(0x1000, dp->phy_regs + TCPHY_CMN_PLLSM1_USER_DEF_CTRL);
  writel(0x0007, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_V2I_TUNE);
  writel(0x0001, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_PTATIS_TUNE1);
  writel(0x0001, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_PTATIS_TUNE2);
  rdata=readl(dp->phy_regs + TCPHY_CMN_DIAG_HSCLK_SEL);
  rdata=(rdata&0xFFCF)|0x0030;
  writel(rdata, dp->phy_regs + TCPHY_CMN_DIAG_HSCLK_SEL);
  for (i=0; i<4; i++){
      if ((link_cfg>>i)&0x1){
         rdata=readl(dp->phy_regs + (TCPHY_XCVR_DIAG_PLLDRC_CTRL|(i<<(9+TCPHY_SHIFT_BIT))));
         rdata=(rdata&0x8FFF)|0x6000;
         writel(rdata, dp->phy_regs + (TCPHY_XCVR_DIAG_PLLDRC_CTRL|(i<<(9+TCPHY_SHIFT_BIT)))); 
      }
  } 
}

//5.4Gbps
void tcphy_cfg_dp_pll1_5pt4(struct cdn_dp_device *dp, unsigned link_cfg){
  unsigned int i;
  unsigned int rdata;

  rdata=readl(dp->phy_regs + TCPHY_DP_CLK_CTL);
  rdata=(rdata&0x00FF)|0x1200;
  writel(rdata, dp->phy_regs + TCPHY_DP_CLK_CTL);
  writel(0x00E1, dp->phy_regs + TCPHY_CMN_PLL1_INTDIV);
  writel(0x0000, dp->phy_regs + TCPHY_CMN_PLL1_FRACDIV);
  writel(0x30b4, dp->phy_regs + TCPHY_CMN_PLL1_VCOCAL_START);
  writel(0x1000, dp->phy_regs + TCPHY_CMN_PLLSM1_USER_DEF_CTRL);
  writel(0x0007, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_V2I_TUNE);
  writel(0x0001, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_PTATIS_TUNE1);
  writel(0x0001, dp->phy_regs + TCPHY_CMN_DIAG_PLL1_PTATIS_TUNE2);
  rdata=readl(dp->phy_regs + TCPHY_CMN_DIAG_HSCLK_SEL);
  rdata=(rdata&0xFFCF)|0x0020;
  writel(rdata, dp->phy_regs + TCPHY_CMN_DIAG_HSCLK_SEL);
  for (i=0; i<4; i++){
      if ((link_cfg>>i)&0x1){
         rdata=readl(dp->phy_regs + (TCPHY_XCVR_DIAG_PLLDRC_CTRL|(i<<(9+TCPHY_SHIFT_BIT))));
         rdata=(rdata&0x8FFF)|0x4000;
         writel(rdata, dp->phy_regs + (TCPHY_XCVR_DIAG_PLLDRC_CTRL|(i<<(9+TCPHY_SHIFT_BIT)))); 
      }
  } 
}

void tcphy_cfg_typec(struct cdn_dp_device *dp, unsigned int link_cfg)
{
	unsigned int i;

	tcphy_cfg_24m(dp, 0x4);
	tcphy_cfg_usb_cmn(dp);
	tcphy_cfg_dp_cmn_pll1(dp);
	//PMA lane configuration DP or USB3

	for (i=0; i<4; i++)
		if ((link_cfg>>i)&0x1) { //Enable corresponding lane for DP TX
			tcphy_dp_cfg_ln(dp, i, 0x1);
	}
}

void tcphy_init_dp_only(struct cdn_dp_device *dp, u8 port, unsigned int dpmode, int rate)
{
	unsigned int tmp;

	reset_control_assert(dp->tcphy_reset0);
	reset_control_assert(dp->tcphy_reset1);

	//assert tcphy reset
	dp_clock_reset_seq(dp);
  
	regmap_write(dp->grf, GRF_SOC_CON26, (3<<12) | (3<<28)); //force hpd

	reset_control_deassert(dp->tcphy_reset0);
	reset_control_deassert(dp->tcphy_reset1);

	reset_control_assert(dp->reset0);
	reset_control_assert(dp->reset1);

	if (port == 0) {
		dp->phy_regs = dp->phy0_regs;
		regmap_write(dp->grf,  GRF_USB3PHY0_CON2,   (1<<14)|(1<<(14+16))); //select external psm clock 

		regmap_write(dp->grf,  GRF_SOC_CON26,   (0<<3 )|(1<<(3 +16))); //select TCPHY0 for DPTX
	} else {
		dp->phy_regs = dp->phy1_regs;
		regmap_write(dp->grf,  GRF_USB3PHY1_CON2,   (1<<14)|(1<<(14+16))); //select external psm clock 

		regmap_write(dp->grf,  GRF_SOC_CON26,   (1<<3 )|(1<<(3 +16))); //select TCPHY1 for DPTX
	}

	regmap_read(dp->grf, GRF_SOC_CON26, &tmp);

	printk("%s %d GRF_SOC_CON26 = %x\n",__func__,__LINE__,tmp);
	//set typeC connection direction
#ifdef TYPEC_FLIP_DIR
	if (port == 0)
		regmap_write(dp->grf,  GRF_USB3PHY0_CON0,   (1<<0 )|(1<<(0 +16))); 
	else
		regmap_write(dp->grf,  GRF_USB3PHY1_CON0,   (1<<0 )|(1<<(0 +16))); 

#else
	if (port == 0)
		regmap_write(dp->grf,  GRF_USB3PHY0_CON0,   (0<<0 )|(1<<(0 +16))); 
	else
		regmap_write(dp->grf,  GRF_USB3PHY1_CON0,   (0<<0 )|(1<<(0 +16))); 
#endif

	printk("%s %d \n",__func__,__LINE__);
	tcphy_cfg_typec(dp, 0xf);
	tcphy_cfg_pin_assign_C(dp);
	if (rate == 27)
		tcphy_cfg_dp_pll1_2pt7(dp, 0xf);
	else if (rate == 54)
		tcphy_cfg_dp_pll1_5pt4(dp, 0xf);
	else
		tcphy_cfg_dp_pll1_1pt62(dp, 0xf);
  
	//Enable DP upone release of TCPHY reset
	if (dpmode==0x0)  //DP_1X
		writel(0xE104, dp->phy_regs + TCPHY_DP_MODE_CTL);
	else if (dpmode==0x1) //DP_2X
		writel(0xC104, dp->phy_regs + TCPHY_DP_MODE_CTL);
	else   //DP_4X
		writel(0x0104, dp->phy_regs + TCPHY_DP_MODE_CTL);

	//release tcphy reset
	reset_control_deassert(dp->reset0);
	reset_control_deassert(dp->reset1);

	//wait TCPHY for DP ready
	while(1){
		tmp=readl(dp->phy_regs + TCPHY_DP_MODE_CTL);
		printk("%s %x\n",__func__,tmp);
		if ((tmp>>6)&0x1)
			break;
	}

	printk("%s %d \n",__func__,__LINE__);
	aux_calibration(dp);
	//Place TCPHY in DP A0 state
	if (dpmode==0x0)  //DP_1X
		writel(0xE101, dp->phy_regs + TCPHY_DP_MODE_CTL);
	else if (dpmode==0x1) //DP_2X
		writel(0xC101, dp->phy_regs + TCPHY_DP_MODE_CTL);
	else   //DP_4X
		writel(0x0101, dp->phy_regs + TCPHY_DP_MODE_CTL);

	printk("%s %d \n",__func__,__LINE__);
	while(1){
		tmp=readl(dp->phy_regs + TCPHY_DP_MODE_CTL);
		printk("%s 2 %x\n",__func__,tmp);
		if ((tmp>>4)&0x1){break;}
	}
	printk("%s %d \n",__func__,__LINE__);
}


/* TODO this macro was removed from ip-xact, this propably needs to be replaced with something else */
#define F_LANE_VID_REF_CYC(x) (((x) & ((1 << 24) - 1 )) << 0 )

void afe_test(struct cdn_dp_device *dp, struct cdn_dp_afe *afe_dev)
{
	int val;

	tcphy_init_dp_only(dp, afe_dev->port, afe_dev->lanes-1, afe_dev->rate);
	AFE_Init(dp, afe_dev->rate);

//	writel(0xff, dp->regs + SOURCE_HDTX_CAR);
	writel(0xfff, dp->regs + SOURCE_DPTX_CAR);
	writel(0xff, dp->regs + SOURCE_PHY_CAR);
	writel(0xff, dp->regs + SOURCE_PKT_CAR);
	writel(0xff, dp->regs + SOURCE_AIF_CAR);
//	writel(0xff, dp->regs + SOURCE_CEC_CAR);
//	writel(0xff, dp->regs + SOURCE_CBUS_CAR);
	writel(0xff, dp->regs + SOURCE_CIPHER_CAR);
	writel(0xff, dp->regs + SOURCE_CRYPTO_CAR);

	val = F_LANE_VID_REF_CYC(1<<15) | F_NMVID_MEAS_TOLERANCE(5);

	writel(val, dp->regs + CM_VID_CTRL);

	//than call the following part to generate the pattern:
	writel(0xB6812E4C, dp->regs + DP_TX_PHY_TRAINING_01_04);//DP_TX_PHY_SCRAMBLER_SEED);

	writel(1, dp->regs + DP_SW_RESET);
	writel(0, dp->regs + DP_SW_RESET);

	//this custom pattern should be used in hbr2 only
	if (afe_dev->training_type == 1 ||
	    afe_dev->training_type == 2	||
	    afe_dev->training_type == 3) {
		if (afe_dev->training_type == 1) {//PLTPAT
			writel(0xF83E0F83, dp->regs + DP_TX_PHY_TRAINING_01_04);
			writel(0xE0F83E0F, dp->regs + DP_TX_PHY_TRAINING_05_08);
			writel(0x83E0, dp->regs + DP_TX_PHY_TRAINING_09_10);
		} else if(afe_dev->training_type == 2) {//PCTPAT
			writel(0xF83E0F83, dp->regs + DP_TX_PHY_TRAINING_01_04);
			writel(0x33333332, dp->regs + DP_TX_PHY_TRAINING_05_08);
			writel(0xaaaa, dp->regs + DP_TX_PHY_TRAINING_09_10);
		} else { //COMP
			writel(0, dp->regs + DP_TX_PHY_TRAINING_01_04);
			writel(0, dp->regs + DP_TX_PHY_TRAINING_05_08);
			writel(0, dp->regs + DP_TX_PHY_TRAINING_09_10);
		}

		val = F_DP_TX_PHY_TRAINING_ENABLE(1) |
			F_DP_TX_PHY_TRAINING_TYPE(5) |
			F_DP_TX_PHY_SCRAMBLER_BYPASS(1) |
			F_DP_TX_PHY_ENCODER_BYPASS(1) |
			F_DP_TX_PHY_SKEW_BYPASS(0) |
			F_DP_TX_PHY_DISPARITY_RST(0) |
			F_DP_TX_PHY_LANE0_SKEW(0) |
			F_DP_TX_PHY_LANE1_SKEW(0) |
			F_DP_TX_PHY_LANE2_SKEW(0) |
			F_DP_TX_PHY_LANE3_SKEW(0) |
			F_DP_TX_PHY_10BIT_ENABLE(0);
	} else if (afe_dev->training_type >= 8 && afe_dev->training_type <= 10) {
		writel(1, dp->regs + DPTX_ENHNCD); // enhance
		val = F_DP_TX_PHY_TRAINING_ENABLE(1) |
			F_DP_TX_PHY_TRAINING_TYPE(afe_dev->training_type) |
			F_DP_TX_PHY_SCRAMBLER_BYPASS(0) |      // enable scrambler
			F_DP_TX_PHY_ENCODER_BYPASS(0) |        // enable encoder
			F_DP_TX_PHY_SKEW_BYPASS(0) |
			F_DP_TX_PHY_DISPARITY_RST(0) |
			F_DP_TX_PHY_LANE0_SKEW(0) |
			F_DP_TX_PHY_LANE1_SKEW(1) |
			F_DP_TX_PHY_LANE2_SKEW(2) |
			F_DP_TX_PHY_LANE3_SKEW(3) |
			F_DP_TX_PHY_10BIT_ENABLE(0);
	} else {
	        //set the digital phy
		val = F_DP_TX_PHY_TRAINING_ENABLE(1) |
			F_DP_TX_PHY_TRAINING_TYPE(afe_dev->training_type) |
			F_DP_TX_PHY_SCRAMBLER_BYPASS(1) |
			F_DP_TX_PHY_ENCODER_BYPASS(0) |
			F_DP_TX_PHY_SKEW_BYPASS(0) |
			F_DP_TX_PHY_DISPARITY_RST(0) |
			F_DP_TX_PHY_LANE0_SKEW(0) |
			F_DP_TX_PHY_LANE1_SKEW(1) |
			F_DP_TX_PHY_LANE2_SKEW(2) |
			F_DP_TX_PHY_LANE3_SKEW(3) |
			F_DP_TX_PHY_10BIT_ENABLE(0);
	}

	writel(val, dp->regs + DP_TX_PHY_CONFIG_REG);

        val = F_NUM_LANES((afe_dev->lanes -1)) |
		F_MST_SST(0) |
		F_GLOBAL_EN(1) |
		F_RG_EN(0) |
		F_NO_VIDEO(1) |  F_ENC_RST_DIS(1) | F_WR_VHSYNC_FALL(1);

	writel(val, dp->regs + DP_FRAMER_GLOBAL_CONFIG);

        val = (1 << afe_dev->lanes) -1;
	writel(val, dp->regs + DPTX_LANE_EN);

	//than the code to control the phy
        AFE_EnableLanes(dp, afe_dev->lanes);
        AFE_SetLinkRate(dp, afe_dev->rate, afe_dev->ssc);//speed (rbr 6,hbr 0xa, hbr2 ox14);
        Afe_ConfigLane(dp, 0, afe_dev->swing, afe_dev->preEmphasis);
        Afe_ConfigLane(dp, 1, afe_dev->swing, afe_dev->preEmphasis);
	Afe_ConfigLane(dp, 2, afe_dev->swing, afe_dev->preEmphasis);
	Afe_ConfigLane(dp, 3, afe_dev->swing, afe_dev->preEmphasis);
}
