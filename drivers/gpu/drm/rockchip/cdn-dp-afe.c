//#include "afe_SDTC01CAY_T28HPC_4T2R_VF180_6020.h"
#include "cdn-dp-core.h"
#include "cdn-dp-afe.h"

#define DBG_REG_LOG_MODULE_PHY 0
///////////////////////////////////////////////////
///////////////////////////////////////////////////
volatile int gvoltageSwing;
volatile int gpreEmphasis;


void Afe_write(struct cdn_dp_device *dp, int addr, int val)
{
	writel(val, dp->phy_regs + (addr << 2));
	
}

int Afe_read(struct cdn_dp_device *dp, int addr)
{
	int ret;

	ret = readl(dp->phy_regs + (addr << 2));

	return ret;
}

void dbg_reg_log(int reg, int n)
{
	printk("%s %d\n",__func__,n);
}

void Afe_ConfigLane(struct cdn_dp_device *dp, unsigned char lane, unsigned char voltageSwing, unsigned char preEmphasis)
{

	//voltageSwing = 3;
	volatile unsigned short val;
	gvoltageSwing = voltageSwing;
	gpreEmphasis = preEmphasis;

	val = Afe_read(dp, TX_TXCC_CPOST_MULT_00 + (0x200*lane));
	val = Afe_read(dp, TX_TXCC_CPOST_MULT_01 + (0x200*lane));



	switch (voltageSwing)
	{
		case 0:
			switch (preEmphasis)
			{
			case 0:
				Afe_write(dp, PHY_DP_TX_CTL ,0x0000);
				Afe_write(dp, TX_TXCC_CPOST_MULT_00 +(0x200*lane),0);
				Afe_write(dp, TX_TXCC_MGNFS_MULT_000 +(0x200*lane),0x002A);

				break;
			case 1:
				Afe_write(dp, PHY_DP_TX_CTL ,0);
				Afe_write(dp, TX_TXCC_CPOST_MULT_00 +(0x200*lane),0x15);
				Afe_write(dp, TX_TXCC_MGNFS_MULT_000+(0x200*lane) ,0x001F);
				break;
			case 2:
				Afe_write(dp, PHY_DP_TX_CTL , 0);
				Afe_write(dp, TX_TXCC_CPOST_MULT_00 +(0x200*lane),0x20);
				Afe_write(dp, TX_TXCC_MGNFS_MULT_000+(0x200*lane) ,0x0014);
				break;
			case 3:
				Afe_write(dp, PHY_DP_TX_CTL ,0);
				Afe_write(dp, TX_TXCC_CPOST_MULT_00 +(0x200*lane),0x29);
				Afe_write(dp, TX_TXCC_MGNFS_MULT_000+(0x200*lane), 0x0002);
				break;
			}
			break;
		case 1:
			switch (preEmphasis)
			{
			case 0:
				Afe_write(dp, PHY_DP_TX_CTL, 0);
				Afe_write(dp, TX_TXCC_MGNFS_MULT_000+(0x200*lane), 0x0021);
				Afe_write(dp, TX_TXCC_CPOST_MULT_00 +(0x200*lane),0x0);
				break;
			case 1:
				Afe_write(dp, PHY_DP_TX_CTL, 0);
				Afe_write(dp, TX_TXCC_MGNFS_MULT_000+(0x200*lane), 0x0012);
				Afe_write(dp, TX_TXCC_CPOST_MULT_00 +(0x200*lane),0x15);
				break;
			case 2:
				Afe_write(dp, PHY_DP_TX_CTL, 0);
				Afe_write(dp, TX_TXCC_MGNFS_MULT_000+(0x200*lane), 0x0002);
				Afe_write(dp, TX_TXCC_CPOST_MULT_00 +(0x200*lane),0x20);
				break;
			case 3:
				//Not allowed
				break;
			}
			break;
		case 2:
			switch (preEmphasis)
			{
			case 0:
				Afe_write(dp, PHY_DP_TX_CTL, 0);
				Afe_write(dp, TX_TXCC_MGNFS_MULT_000 +(0x200*lane), 0x0015);
				Afe_write(dp, TX_TXCC_CPOST_MULT_00 +(0x200*lane),0);
				break;
			case 1:
				Afe_write(dp, PHY_DP_TX_CTL, 0);
				Afe_write(dp, TX_TXCC_MGNFS_MULT_000+(0x200*lane), 0x0000);
				Afe_write(dp, TX_TXCC_CPOST_MULT_00 +(0x200*lane),0x15);

				break;
			case 2:
				//not allowed
				break;
			case 3:
				//not allowed
				break;
			}

			break;
		case 3:
			switch (preEmphasis)
			{
			case 0:
				Afe_write(dp, PHY_DP_TX_CTL, 0);
				Afe_write(dp, TX_TXCC_MGNFS_MULT_000+(0x200*lane), 0x0000);
				Afe_write(dp, TX_TXCC_CPOST_MULT_00 +(0x200*lane),0);
				break;
			case 1:
				//not allowed
				break;
			case 2:
				//not allowed
				break;
			case 3:
				//not allowed
				break;
			}

			break;
	}

	val = Afe_read(dp, PHY_DP_TX_CTL );
	val = Afe_read(dp, TX_TXCC_MGNFS_MULT_000+(0x200*lane));

}

///////////////////////////////////////////////////
///////////////////////////////////////////////////
void AFE_EnableLanes(struct cdn_dp_device *dp, int activeLanes)
{
	volatile unsigned short val;
	val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);

	//reset
	//val = val & 0xFEFF;
	//Afe_write(dp,  AFE_PHY_DP_MODE_CTL,val);
/////////////////////////////////////////////////////////



		//? Write PHY_DP_MODE_CTL[3:0] with 0b1000. (Place the PHY lanes in the A3 power state.)
		dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x01);
		val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
		val = val & 0xFFF0;
		val = val | 8;
		dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x02);
		Afe_write(dp,  AFE_PHY_DP_MODE_CTL,val);


		//? Wait for PHY_DP_MODE_CTL[7:4] == 0b1000
		do
		{
			dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x03);
			val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
			val = val & 0x00F0;
			val = val >>4;
		}while (val !=8);

		//? Clear PHY_DP_CLK_CTL[2]. Gate the PLL clocks from PMA.
		val = Afe_read(dp, AFE_DP_Clock_Control);
		val = val & 0xFFFB;
		Afe_write(dp,  AFE_DP_Clock_Control,val);

		//? Wait for PHY_DP_CLK_CTL[3] == 0.
		do
		{
			dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x04);
			val = Afe_read(dp, AFE_DP_Clock_Control);
			val = val &8;
			val = val >>3;
		}while (val !=0);

		//? Clear PHY_DP_CLK_CTL[0]. Disable the PLL.
		val = Afe_read(dp, AFE_DP_Clock_Control);
		val = val & 0xFFFE;
		Afe_write(dp,  AFE_DP_Clock_Control,val);

		//? Wait for PHY_DP_CLK_CTL[1] == 0.
		do
		{
			dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x05);
			val = Afe_read(dp, AFE_DP_Clock_Control);
			val = val & 2;
			val = val >>1;
		}while (val !=0);

val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
		//set lanes
			val = val | 0xF000;
			switch (activeLanes)
			{
			case 0:

				break;
			case 1:
				val = val & (~(1<<12));
				break;
			case 2:
				val = val & (~(3<<12));
				break;
			case 3:
				val = val & (~(7<<12));
				break;
			case 4:
				val = val & (~(15<<12));
				break;

			}
			Afe_write(dp,  AFE_PHY_DP_MODE_CTL,val);












			/*//link reset
			val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
			//reset
			val = val & 0xFEFF;
			Afe_write(dp,  AFE_PHY_DP_MODE_CTL,val);
			//out of reset
			//delay
			for (i=0;i<10000;i++);
			val = val | 1<<8;
			Afe_write(dp,  AFE_PHY_DP_MODE_CTL,val);

	*/







		//? Set PHY_DP_CLK_CTL[0]. Enable the PLL.
		val = Afe_read(dp, AFE_DP_Clock_Control);
		val = val |1;
		Afe_write(dp,  AFE_DP_Clock_Control,val);

		//? Wait for PHY_DP_CLK_CTL[1] == 1.
		do
		{
			dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x06);
			val = Afe_read(dp, AFE_DP_Clock_Control);
			val = val & 2;
			val = val >>1;
		}while (val !=1);

		//? Set PHY_DP_CLK_CTL[2]. Enable PMA PLL clocks.
		val = Afe_read(dp, AFE_DP_Clock_Control);
		val = val |4;
		Afe_write(dp,  AFE_DP_Clock_Control,val);

		//? Wait for PHY_DP_CLK_CTL[3] == 1.
		do
		{
			dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x07);
			val = Afe_read(dp, AFE_DP_Clock_Control);
			val = val & 8;
			val = val >>3;
		}while (val !=1);

		//? Write PHY_DP_MODE_CTL[3:0] with 0b0100 (A2 power state). The PMA must go through the A2 power state upon a data rate change.
		val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
		val = val & 0xFF00;
		val = val | 4;
		Afe_write(dp,  AFE_PHY_DP_MODE_CTL,val);

		//? Wait for PHY_DP_MODE_CTL[7:4] == 0b0100.
		do
		{
			dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x08);
			val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
			val = val & 0x00F0;
			val = val >>4;
		}while (val !=4);

		//? As required, change the PHY power state to A0
		val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
		val = val & 0xFF00;
		val = val | 1;
		dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x09);
		Afe_write(dp,  AFE_PHY_DP_MODE_CTL,val);
		dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x0A);
		//? Wait for PHY_DP_MODE_CTL[7:4] == 0b0001.
		do
		{

			val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
			val = val & 0x00F0;
			val = val >>4;
		}while (val !=1);
		dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x0B);









	//////////////////////////////////////////////////////




	//set out of reset
	//val = val | 1<<8;
	//Afe_write(dp,  AFE_PHY_DP_MODE_CTL,val);

}


///////////////////////////////////////////////////
///////////////////////////////////////////////////
void AFE_SetLinkRate(struct cdn_dp_device *dp, int link_rate, int ssc)
{

	volatile unsigned short val;

	//? Write PHY_DP_MODE_CTL[3:0] with 0b1000. (Place the PHY lanes in the A3 power state.)
	dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x01);
	val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
	val = val & 0xFFF0;
	val = val | 8;
	dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x02);
	Afe_write(dp,  AFE_PHY_DP_MODE_CTL,val);

	/*val = Afe_read(dp, CMN_DIAG_PLL1_CP_TUNE);
	Afe_write(dp,  CMN_DIAG_PLL1_CP_TUNE,0x1234);
	val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
	val = Afe_read(dp, CMN_DIAG_PLL1_CP_TUNE);

*/

	
	
	/*val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
	val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
	val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
	val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
	val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
	val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
	val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
*/
	//? Wait for PHY_DP_MODE_CTL[7:4] == 0b1000
	do
	{
		dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x03);
		val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
		val = val & 0x00F0;
		val = val >>4;
	}while (val !=8);

	//? Clear PHY_DP_CLK_CTL[2]. Gate the PLL clocks from PMA.
	val = Afe_read(dp, AFE_DP_Clock_Control);
	val = val & 0xFFFB;
	Afe_write(dp,  AFE_DP_Clock_Control,val);

	//? Wait for PHY_DP_CLK_CTL[3] == 0.
	do
	{
		dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x04);
		val = Afe_read(dp, AFE_DP_Clock_Control);
		val = val &8;
		val = val >>3;
	}while (val !=0);

	//? Clear PHY_DP_CLK_CTL[0]. Disable the PLL.
	val = Afe_read(dp, AFE_DP_Clock_Control);
	val = val & 0xFFFE;
	Afe_write(dp,  AFE_DP_Clock_Control,val);

	//? Wait for PHY_DP_CLK_CTL[1] == 0.
	do
	{
		dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x05);
		val = Afe_read(dp, AFE_DP_Clock_Control);
		val = val & 2;
		val = val >>1;
	}while (val !=0);

	//? Re-configure PMA registers for the new data rate (as defined in the programmer?s guide).
	///////////////////////////////////////////////////
		val = Afe_read(dp, AFE_DP_Clock_Control);
		val = val & 0x00FF;
		switch (link_rate)
		{
		case AFE_LINK_RATE_1_6 :case AFE_LINK_RATE_2_7:
			val = val | (0x24<<8);
			break;

		case AFE_LINK_RATE_5_4:
			val = val | (0x12<<8);
			break;
		}
		Afe_write(dp,  AFE_DP_Clock_Control,val);
	///////////////////////////////////////////////////
		switch (link_rate)
			{
			case AFE_LINK_RATE_1_6:
				if ((ssc ==0))
				{//no SSC
					val = 0x87;
				}
				else
				{//SSC
					val = 0x86;
				}

				break;

			case AFE_LINK_RATE_5_4:
			case AFE_LINK_RATE_2_7:

				if ((ssc ==0))
				{//no SSC
					val = 0xe1;
				}
				else
				{//SSC
					val = 0xe0;
				}




				break;
			}
			Afe_write(dp,  AFE_CMN_PLL1_INTDIV,val);
		///////////////////////////////////////////
			switch (link_rate)
					{
						case AFE_LINK_RATE_1_6 :

							Afe_write(dp, CMN_PLL1_VCOCAL_START,0x30b9);
							Afe_write(dp, CMN_PLLSM1_USER_DEF_CTRL,0x0000);
							Afe_write(dp, CMN_DIAG_PLL1_V2I_TUNE,0x0006);
							Afe_write(dp, CMN_DIAG_PLL1_PTATIS_TUNE1,0x0100);
							Afe_write(dp, CMN_DIAG_PLL1_PTATIS_TUNE2,0x0007);

							Afe_write(dp, CMN_PLL1_HIGH_THR,0x22);

							if (ssc == 0)
							{//no SSC
								Afe_write(dp, CMN_DIAG_PLL1_INCLK_CTRL,0x0001);
								Afe_write(dp, CMN_PLL1_FRACDIV,0x0000);
								Afe_write(dp, CMN_PLL1_SS_CTRL1,0x8000);
								Afe_write(dp, CMN_PLL1_SS_CTRL2,0x0000);

							}
							else
							{//SSC
								Afe_write(dp, CMN_DIAG_PLL1_INCLK_CTRL,0x0001);
								Afe_write(dp, CMN_PLL1_FRACDIV,0xf915);
								Afe_write(dp, CMN_PLL1_SS_CTRL1,0x140);
								Afe_write(dp, CMN_PLL1_SS_CTRL2,0x7f03);


							}

							break;
						case AFE_LINK_RATE_2_7 :
							//Afe_write(dp, CMN_PLL1_FRACDIV,0x0000);
							Afe_write(dp, CMN_PLL1_VCOCAL_START,0x30b4);
							Afe_write(dp, CMN_PLLSM1_USER_DEF_CTRL,0x1000);
							Afe_write(dp, CMN_DIAG_PLL1_V2I_TUNE,0x0007);
							Afe_write(dp, CMN_DIAG_PLL1_PTATIS_TUNE1,0x001);
							Afe_write(dp, CMN_DIAG_PLL1_PTATIS_TUNE2,0x0001);
							Afe_write(dp, CMN_DIAG_PLL1_INCLK_CTRL,0x0001);
							Afe_write(dp, CMN_PLL1_HIGH_THR,0x5);

							if (ssc == 0)
							{//no SSC
								Afe_write(dp, CMN_PLL1_FRACDIV,0x0000);
								Afe_write(dp, CMN_PLL1_SS_CTRL1,0x8000);
								Afe_write(dp, CMN_PLL1_SS_CTRL2,0x0000);
							}
							else
							{//SSC
								Afe_write(dp, CMN_PLL1_FRACDIV,0xf479);
								Afe_write(dp, CMN_PLL1_SS_CTRL1,0x204);
								Afe_write(dp, CMN_PLL1_SS_CTRL2,0x7f03);
							}


							break;

						case AFE_LINK_RATE_5_4 :
							//Afe_write(dp, CMN_PLL1_FRACDIV,0x0000);
							Afe_write(dp, CMN_PLL1_VCOCAL_START,0x30b4);
							Afe_write(dp, CMN_PLLSM1_USER_DEF_CTRL,0x1000);
							Afe_write(dp, CMN_DIAG_PLL1_V2I_TUNE,0x0007);
							Afe_write(dp, CMN_DIAG_PLL1_PTATIS_TUNE1,0x001);
							Afe_write(dp, CMN_DIAG_PLL1_PTATIS_TUNE2,0x0001);
							Afe_write(dp, CMN_DIAG_PLL1_INCLK_CTRL,0x0001);
							Afe_write(dp, CMN_PLL1_HIGH_THR,0x5);
							if (ssc == 0)
							{//no SSC
								Afe_write(dp, CMN_PLL1_FRACDIV,0x0000);
								Afe_write(dp, CMN_PLL1_SS_CTRL1,0x8000);
								Afe_write(dp, CMN_PLL1_SS_CTRL2,0x0000);
							}
							else
							{//SSC
								Afe_write(dp, CMN_PLL1_FRACDIV,0xf479);
								Afe_write(dp, CMN_PLL1_SS_CTRL1,0x204);
								Afe_write(dp, CMN_PLL1_SS_CTRL2,0x7f03);
							}




							break;
					}

	/////////////////////////////////////////////////

		val = Afe_read(dp, AFE_CMN_DIAG_HSCLK_SEL);
		val = val & 0xFFCF;
		switch (link_rate)
		{
		case AFE_LINK_RATE_1_6 :case AFE_LINK_RATE_2_7:
			val = val | (3<<4);
			break;

		case AFE_LINK_RATE_5_4:
			val = val | (2<<4);
			break;
		}
		Afe_write(dp,  AFE_CMN_DIAG_HSCLK_SEL,val);


	///////////////////////////////////////////////////

	///////////////////////////////////////////////////






		val = Afe_read(dp, XCVR_DIAG_PLLDRC_CTRL0);
		val = val & 0x8FFF;
		switch (link_rate)
		{
		case AFE_LINK_RATE_1_6 :case AFE_LINK_RATE_2_7:
			val = val | (6<<12);
			break;

		case AFE_LINK_RATE_5_4:
			val = val | (4<<12);
			break;
		}
		Afe_write(dp,  XCVR_DIAG_PLLDRC_CTRL0,val);

		val = Afe_read(dp, XCVR_DIAG_PLLDRC_CTRL1);
		val = val & 0x8FFF;
		switch (link_rate)
		{
		case AFE_LINK_RATE_1_6 :case AFE_LINK_RATE_2_7:
			val = val | (6<<12);
			break;

		case AFE_LINK_RATE_5_4:
			val = val | (4<<12);
			break;
		}
		Afe_write(dp,  XCVR_DIAG_PLLDRC_CTRL1,val);

		val = Afe_read(dp, XCVR_DIAG_PLLDRC_CTRL2);
		val = val & 0x8FFF;
		switch (link_rate)
		{
		case AFE_LINK_RATE_1_6 :case AFE_LINK_RATE_2_7:
			val = val | (6<<12);
			break;

		case AFE_LINK_RATE_5_4:
			val = val | (4<<12);
			break;
		}
		Afe_write(dp,  XCVR_DIAG_PLLDRC_CTRL2,val);

		val = Afe_read(dp, XCVR_DIAG_PLLDRC_CTRL3);
		val = val & 0x8FFF;
		switch (link_rate)
		{
		case AFE_LINK_RATE_1_6 :case AFE_LINK_RATE_2_7:
			val = val | (6<<12);
			break;

		case AFE_LINK_RATE_5_4:
			val = val | (4<<12);
			break;
		}
		Afe_write(dp,  XCVR_DIAG_PLLDRC_CTRL3,val);












		/*//link reset
		val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
		//reset
		val = val & 0xFEFF;
		Afe_write(dp,  AFE_PHY_DP_MODE_CTL,val);
		//out of reset
		//delay
		for (i=0;i<10000;i++);
		val = val | 1<<8;
		Afe_write(dp,  AFE_PHY_DP_MODE_CTL,val);

*/







	//? Set PHY_DP_CLK_CTL[0]. Enable the PLL.
	val = Afe_read(dp, AFE_DP_Clock_Control);
	val = val |1;
	Afe_write(dp,  AFE_DP_Clock_Control,val);

	//? Wait for PHY_DP_CLK_CTL[1] == 1.
	do
	{
		dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x06);
		val = Afe_read(dp, AFE_DP_Clock_Control);
		val = val & 2;
		val = val >>1;
	}while (val !=1);

	//? Set PHY_DP_CLK_CTL[2]. Enable PMA PLL clocks.
	val = Afe_read(dp, AFE_DP_Clock_Control);
	val = val |4;
	Afe_write(dp,  AFE_DP_Clock_Control,val);

	//? Wait for PHY_DP_CLK_CTL[3] == 1.
	do
	{
		dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x07);
		val = Afe_read(dp, AFE_DP_Clock_Control);
		val = val & 8;
		val = val >>3;
	}while (val !=1);

	//? Write PHY_DP_MODE_CTL[3:0] with 0b0100 (A2 power state). The PMA must go through the A2 power state upon a data rate change.
	val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
	val = val & 0xFF00;
	val = val | 4;
	Afe_write(dp,  AFE_PHY_DP_MODE_CTL,val);

	//? Wait for PHY_DP_MODE_CTL[7:4] == 0b0100.
	do
	{
		dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x08);
		val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
		val = val & 0x00F0;
		val = val >>4;
	}while (val !=4);

	//? As required, change the PHY power state to A0
	val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
	val = val & 0xFF00;
	val = val | 1;
	dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x09);
	Afe_write(dp,  AFE_PHY_DP_MODE_CTL,val);
	dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x0A);
	//? Wait for PHY_DP_MODE_CTL[7:4] == 0b0001.
	do
	{

		val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
		val = val & 0x00F0;
		val = val >>4;
	}while (val !=1);
	dbg_reg_log(DBG_REG_LOG_MODULE_PHY, 0x0B);

}

///////////////////////////////////////////////////
///////////////////////////////////////////////////
void AFE_Init(struct cdn_dp_device *dp, int link_rate)
{
	int i;
	for (i=0;i<4;i++)
	{
		Afe_write(dp, TX_TXCC_MGNFS_MULT_000 + (0x200*i), 0);
		Afe_write(dp, TX_TXCC_MGNFS_MULT_001 + (0x200*i), 0);
		Afe_write(dp, TX_TXCC_MGNFS_MULT_010 + (0x200*i), 0);
		Afe_write(dp, TX_TXCC_MGNFS_MULT_011 + (0x200*i), 0);
		Afe_write(dp, TX_TXCC_MGNFS_MULT_100 + (0x200*i), 0);
		Afe_write(dp, TX_TXCC_MGNFS_MULT_101 + (0x200*i), 0);
		Afe_write(dp, TX_TXCC_MGNFS_MULT_110 + (0x200*i), 0);
		Afe_write(dp, TX_TXCC_MGNFS_MULT_111 + (0x200*i), 0);



		Afe_write(dp, TX_TXCC_CPOST_MULT_10+ (0x200*i), 0);
		Afe_write(dp, TX_TXCC_CPOST_MULT_01+ (0x200*i), 0);

		Afe_write(dp, TX_TXCC_CPOST_MULT_00+ (0x200*i), 0);
		Afe_write(dp, TX_TXCC_CPOST_MULT_11+ (0x200*i), 0);

		Afe_write(dp, TX_TXCC_CAL_SCLR_MULT+ (0x200*i), 0x128);
		Afe_write(dp, TX_DIAG_TX_DRV + (0x200*i), 0x0400 );

		//Afe_write(dp, TX_TXCC_CAL_SCLR_MULT+ (0x200*i), 0x115);

	}

	Afe_write(dp, PHY_DP_TX_CTL, 0);



/*
	val = Afe_read(dp, TX_TXCC_MGNFS_MULT_0000);
	val = Afe_read(dp, TX_TXCC_MGNFS_MULT_0001);
	val = Afe_read(dp, TX_TXCC_MGNFS_MULT_0002);
	val = Afe_read(dp, TX_TXCC_MGNFS_MULT_0003);
	*/
//NEED TO MOVE TO BRING UP INIT SEQUENCE
//	Afe_write(dp, TX_TXCC_MGNFS_MULT_0000, 0);
//	Afe_write(dp, TX_TXCC_MGNFS_MULT_0001, 0);
//	Afe_write(dp, TX_TXCC_MGNFS_MULT_0002, 0);
//	Afe_write(dp, TX_TXCC_MGNFS_MULT_0003, 0);

	//? As required, change the PHY power state to A0
	/*unsigned short val;
		val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
		val = val & 0xFF00;
		val = val | 1;

		Afe_write(dp,  AFE_PHY_DP_MODE_CTL,val);

		//? Wait for PHY_DP_MODE_CTL[7:4] == 0b0001.
		do
		{

			val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
			val = val & 0x00F0;
			val = val >>4;
		}while (val !=1);


*/












	//no init needed, it done externally by host
	/*unsigned short val;
	//init sequence with rbr

	///////////////////////////////
	Afe_write(dp, XCVR_DIAG_LANE_FCM_EN_MGN_TMR0,0x90);
	Afe_write(dp, XCVR_DIAG_LANE_FCM_EN_MGN_TMR1,0x90);
	Afe_write(dp, XCVR_DIAG_LANE_FCM_EN_MGN_TMR2,0x90);
	Afe_write(dp, XCVR_DIAG_LANE_FCM_EN_MGN_TMR3,0x90);
	///////////////////////////////
	val = Afe_read(dp, CMN_DIAG_HSCLK_SEL);
	val = val&(~0x3);
	Afe_write(dp,  CMN_DIAG_HSCLK_SEL, val);
	val = val&(~0x30);
	val = val | (0x3<<4);
	Afe_write(dp,  CMN_DIAG_HSCLK_SEL, val);

	Afe_write(dp, CMN_PLL0_VCOCAL_INIT_TMR,0xF0);
	Afe_write(dp, CMN_PLL0_VCOCAL_ITER_TMR,0x18);
	Afe_write(dp, CMN_PLL0_INTDIV,0xD0);
	Afe_write(dp, CMN_PLL0_FRACDIV,0x4A4A);
	Afe_write(dp, CMN_PLL0_HIGH_THR,0x34);
	Afe_write(dp, CMN_PLL0_SS_CTRL1,0x1EE);
	Afe_write(dp, CMN_PLL0_SS_CTRL2,0x7F03);
	Afe_write(dp, CMN_PLL0_DSM_DIAG,0x20);
	Afe_write(dp, CMN_DIAG_PLL0_OVRD,0);
	Afe_write(dp, CMN_DIAG_PLL0_FBH_OVRD,0);
	Afe_write(dp, CMN_DIAG_PLL0_FBL_OVRD,0);
	Afe_write(dp, CMN_DIAG_PLL0_V2I_TUNE,0x7);
	Afe_write(dp, CMN_DIAG_PLL0_CP_TUNE,0x45);
	Afe_write(dp, CMN_DIAG_PLL0_LF_PROG,0x8);
	Afe_write(dp, PHY_DP_CLK_CTL,0x2405);
	Afe_write(dp, CMN_PLL1_VCOCAL_INIT_TMR,0xF0);
	Afe_write(dp, CMN_PLL1_VCOCAL_ITER_TMR,0x18);
	Afe_write(dp, CMN_PLL1_VCOCAL_START,0x30b9);
	Afe_write(dp, CMN_PLL1_INTDIV,0x87);
	Afe_write(dp, CMN_PLL1_FRACDIV,0);
	Afe_write(dp, CMN_PLL1_HIGH_THR,5);
	Afe_write(dp, CMN_PLL1_SS_CTRL1,0x35);
	Afe_write(dp, CMN_PLL1_SS_CTRL2,0x7F1E);
	Afe_write(dp, CMN_PLL1_DSM_DIAG,0x20);
	Afe_write(dp, CMN_PLLSM1_USER_DEF_CTRL,0);
	Afe_write(dp, CMN_DIAG_PLL1_OVRD,0);
	Afe_write(dp, CMN_DIAG_PLL1_V2I_TUNE,0x6);
	Afe_write(dp, CMN_DIAG_PLL1_CP_TUNE,0x45);
	Afe_write(dp, CMN_DIAG_PLL1_LF_PROG,0x8);
	Afe_write(dp, CMN_DIAG_PLL1_PTATIS_TUNE1,0x100);
	Afe_write(dp, CMN_DIAG_PLL1_PTATIS_TUNE2,0x7);
	Afe_write(dp, CMN_DIAG_PLL1_FBH_OVRD,0);
	Afe_write(dp, CMN_DIAG_PLL1_FBL_OVRD,0);
	 ///////////////////////////////
	Afe_write(dp, XCVR_PSM_RCTRL0,0xBEFC);
	Afe_write(dp, XCVR_PSM_RCTRL1,0xBEFC);
	Afe_write(dp, XCVR_PSM_RCTRL2,0xBEFC);
	Afe_write(dp, XCVR_PSM_RCTRL3,0xBEFC);
	 ///////////////////////////////
	Afe_write(dp, TX_TXCC_MGNFS_MULT_0000,0);
	Afe_write(dp, TX_TXCC_MGNFS_MULT_0001,0);
	Afe_write(dp, TX_TXCC_MGNFS_MULT_0002,0);
	Afe_write(dp, TX_TXCC_MGNFS_MULT_0003,0);
	///////////////////////////////
	Afe_write(dp, TX_PSC_A00,0x6799);
	Afe_write(dp, TX_PSC_A01,0x6799);
	Afe_write(dp, TX_PSC_A02,0x6799);
	Afe_write(dp, TX_PSC_A03,0x6799);

	Afe_write(dp, TX_PSC_A10,0x6798); //bug in documentation, this is the correct value !!!!!
	Afe_write(dp, TX_PSC_A11,0x6798); //bug in documentation, this is the correct value !!!!!
	Afe_write(dp, TX_PSC_A12,0x6798); //bug in documentation, this is the correct value !!!!!
	Afe_write(dp, TX_PSC_A13,0x6798); //bug in documentation, this is the correct value !!!!!

	Afe_write(dp, TX_PSC_A20,0x98);
	Afe_write(dp, TX_PSC_A21,0x98);
	Afe_write(dp, TX_PSC_A22,0x98);
	Afe_write(dp, TX_PSC_A23,0x98);

	Afe_write(dp, TX_PSC_A30,0x98);
	Afe_write(dp, TX_PSC_A31,0x98);
	Afe_write(dp, TX_PSC_A32,0x98);
	Afe_write(dp, TX_PSC_A33,0x98);

	val = Afe_read(dp, XCVR_DIAG_PLLDRC_CTRL0);
	val = val & (~0x7000);
	val = val | (0x6<<12);
	Afe_write(dp, XCVR_DIAG_PLLDRC_CTRL0,val);

	val = Afe_read(dp, XCVR_DIAG_PLLDRC_CTRL1);
	val = val & (~0x7000);
	val = val | (0x6<<12);
	Afe_write(dp, XCVR_DIAG_PLLDRC_CTRL1,val);

	val = Afe_read(dp, XCVR_DIAG_PLLDRC_CTRL2);
	val = val & (~0x7000);
	val = val | (0x6<<12);
	Afe_write(dp, XCVR_DIAG_PLLDRC_CTRL2,val);

	val = Afe_read(dp, XCVR_DIAG_PLLDRC_CTRL3);
	val = val & (~0x7000);
	val = val | (0x6<<12);
	Afe_write(dp, XCVR_DIAG_PLLDRC_CTRL3,val);

	//use mode a,c, or E according to system
	//in this example we use A
	//only 1 register, not like in spec
	Afe_write(dp, PHY_PMA_LANE_CFG,0x19D5);
	Afe_write(dp,  AFE_PHY_DP_MODE_CTL,0x0100);
*/
}

int AFE_TestAccess(struct cdn_dp_device *dp)
{
    unsigned short temp, val;

    val = Afe_read(dp, AFE_PHY_DP_MODE_CTL);

    temp = val&0xFFF0;
    Afe_write(dp,  AFE_PHY_DP_MODE_CTL, temp);
    temp = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
    if((temp & 0x000F) != 0) return 0;

    temp |= 0x8;
    Afe_write(dp,  AFE_PHY_DP_MODE_CTL, temp);
    temp = Afe_read(dp, AFE_PHY_DP_MODE_CTL);
    if((temp & 0x000F) != 0x8) return 0;

    Afe_write(dp,  AFE_PHY_DP_MODE_CTL, val);
    return 1;
}




void AFE_AUX_Init(struct cdn_dp_device *dp)
{
	volatile unsigned short val;
	Afe_write(dp, TX_ANA_CTRL_REG_2, 0x0100);

	Afe_write(dp, TX_ANA_CTRL_REG_2, 0x0300);
	Afe_write(dp, TX_ANA_CTRL_REG_3, 0x0000);
	Afe_write(dp, TX_ANA_CTRL_REG_1, 0x2008);
	Afe_write(dp, TX_ANA_CTRL_REG_1, 0x2018);

	Afe_write(dp, TX_ANA_CTRL_REG_2, 0x030C);
	Afe_write(dp, TX_ANA_CTRL_REG_5, 0x0000);

	Afe_write(dp, TX_ANA_CTRL_REG_4, 0x1001);

	Afe_write(dp, TX_ANA_CTRL_REG_1, 0x2098);
	Afe_write(dp, TX_ANA_CTRL_REG_1, 0x2198);

	Afe_write(dp, TX_ANA_CTRL_REG_2, 0x030d);
	Afe_write(dp, TX_ANA_CTRL_REG_2, 0x030f);


 //for debug
	Afe_write(dp, TX_ANA_CTRL_REG_1, 0xa078);



	Afe_write(dp, TX_ANA_CTRL_REG_2, 0x303);
	Afe_write(dp, TX_ANA_CTRL_REG_3, 0x0000);
	//Afe_write(dp, TX_ANA_CTRL_REG_4, 0x0101);
	Afe_write(dp, TX_ANA_CTRL_REG_4, 0x0);

	Afe_write(dp, TX_ANA_CTRL_REG_5, 0x0000);
	//Afe_write(dp, TX_DIG_CTRL_REG2, 0x0028);

	Afe_write(dp, TXDA_COEFF_CALC_CTRL, 4);

	Afe_write(dp, 0x5025, 0);

	 val = Afe_read(dp, TX_DIG_CTRL_REG2);;
	 val = val | (1<<15);
	 Afe_write(dp, TX_DIG_CTRL_REG2, val);





}

