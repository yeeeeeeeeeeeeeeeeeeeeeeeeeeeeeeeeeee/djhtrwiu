#include <drm/display/drm_dp_helper.h>
#include <drm/drm_edid.h>
#include <linux/arm-smccc.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/regmap.h>

#include <mtk_dp_autotest.h>
#include "mtk_dp_reg.h"

#define MTK_DP_SIP_CONTROL_AARCH32 0x82000523
#define MTK_DP_SIP_ATF_VIDEO_UNMUTE 0x20
#define MTK_DP_SIP_ATF_EDP_VIDEO_UNMUTE 0x21

#define MASKBIT(a)			(BIT((1 ? a) + 1) - BIT((0 ? a)))
#define _BITMASK(loc_msb, loc_lsb) \
	((1U << (loc_msb)) - (1U << (loc_lsb)) + (1U << (loc_msb)))
#define BITMASK(x) _BITMASK(1 ? x, 0 ? x)

static u32 mtk_dp_autotest_read(struct dp_cts_auto_req *mtk_dp, u32 offset)
{
	u32 read_val;
	int ret;

	ret = regmap_read(mtk_dp->regs, offset, &read_val);
	if (ret) {
		pr_err("Failed to read register 0x%x: %d\n",
			offset, ret);
		return 0;
	}

	return read_val;
}

static void mtk_dp_autotest_write(struct dp_cts_auto_req *mtk_dp, u32 offset, u32 val)
{
	int ret;

	ret = regmap_write(mtk_dp->regs, offset, val);
	if (ret)
		pr_err("Failed to write register 0x%x with value 0x%x: %d\n",
			offset, val, ret);
}

static void mtk_dp_autotest_update_bits(struct dp_cts_auto_req *mtk_dp, u32 offset, u32 val,
			       u32 mask)
{
	int ret;
	u32 reg_offset;

	reg_offset = offset & 3;

	ret = regmap_update_bits(mtk_dp->regs, offset & 0xfffc, mask << (reg_offset * 8), val << (reg_offset * 8));
	if (ret)
		pr_err("Failed to update register 0x%x with value 0x%x, mask 0x%x: %d\n",
			offset, val, mask, ret);
}

static void mhal_DPTx_SetMISC(struct dp_cts_auto_req *mtk_dp, u8 ucMISC[2])
{
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_3034,
		ucMISC[0], 0xFE);
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_3034,
		ucMISC[1] << 8, 0xFF << 8);
}

void mhal_DPTx_SetColorFormat(struct dp_cts_auto_req *mtk_dp, u8 enOutColorFormat)
{
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_3034,
		(enOutColorFormat << 0x1), MASKBIT(2 : 1));  //MISC0

	if ((enOutColorFormat == DP_CTS_COLOR_FORMAT_RGB_444)
		|| (enOutColorFormat == DP_CTS_COLOR_FORMAT_YUV_444))
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_303C,
			(0), MASKBIT(6 : 4) << 8);
	else if (enOutColorFormat == DP_CTS_COLOR_FORMAT_YUV_422)
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_303C,
			(BIT(4) << 8), MASKBIT(6 : 4) << 8);
	else if (enOutColorFormat == DP_CTS_COLOR_FORMAT_YUV_420)
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_303C, (BIT(5) << 8),
			MASKBIT(6 : 4) << 8);
}

void mhal_DPTx_SetColorDepth(struct dp_cts_auto_req *mtk_dp, u8 coloer_depth)
{
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_3034,
		(coloer_depth << 0x5), 0xE0);

	switch (coloer_depth) {
	case DP_CTS_COLOR_DEPTH_6BIT:
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_ENC0_P0_303C + 1,
			4,
			0x07);
		break;

	case DP_CTS_COLOR_DEPTH_8BIT:
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_ENC0_P0_303C + 1,
			3,
			0x07);
		break;

	case DP_CTS_COLOR_DEPTH_10BIT:
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_ENC0_P0_303C + 1,
			2,
			0x07);
		break;

	case DP_CTS_COLOR_DEPTH_12BIT:
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_ENC0_P0_303C + 1,
			1,
			0x07);
		break;

	case DP_CTS_COLOR_DEPTH_16BIT:
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_ENC0_P0_303C + 1,
			0,
			0x07);
		break;

	default:
		break;
	}
}

void mhal_DPTx_SetMSA(struct dp_cts_auto_req *mtk_dp)
{
	struct dp_cts_auto_dptx_timing *DPTX_TBL = &mtk_dp->dp_cts_outbl;

	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_3010, DPTX_TBL->Htt);
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_3018,
		DPTX_TBL->Hsw + DPTX_TBL->Hbp);
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_3028,
		DPTX_TBL->Hsw << HSW_SW_DP_ENCODER0_P0_FLDMASK_POS,
		HSW_SW_DP_ENCODER0_P0_FLDMASK);
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_3028,
		DPTX_TBL->bHsp << HSP_SW_DP_ENCODER0_P0_FLDMASK_POS,
		HSP_SW_DP_ENCODER0_P0_FLDMASK);
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_3020, DPTX_TBL->Hde);
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_3014, DPTX_TBL->Vtt);
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_301C,
		DPTX_TBL->Vsw + DPTX_TBL->Vbp);
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_302C,
		DPTX_TBL->Vsw << VSW_SW_DP_ENCODER0_P0_FLDMASK_POS,
		VSW_SW_DP_ENCODER0_P0_FLDMASK);
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_302C,
		DPTX_TBL->bVsp << VSP_SW_DP_ENCODER0_P0_FLDMASK_POS,
		VSP_SW_DP_ENCODER0_P0_FLDMASK);
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_3024, DPTX_TBL->Vde);
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_3064, DPTX_TBL->Hde);
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_3154, (DPTX_TBL->Htt));
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_3158, (DPTX_TBL->Hfp));
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_315C, (DPTX_TBL->Hsw));
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_3160,
		DPTX_TBL->Hbp + DPTX_TBL->Hsw);
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_3164, (DPTX_TBL->Hde));
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_3168, DPTX_TBL->Vtt);
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_316C, DPTX_TBL->Vfp);
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_3170, DPTX_TBL->Vsw);
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_3174,
		DPTX_TBL->Vbp + DPTX_TBL->Vsw);
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_3178, DPTX_TBL->Vde);

	pr_info("MSA:Htt=%d Vtt=%d Hact=%d Vact=%d, fps=%d\n",
			DPTX_TBL->Htt, DPTX_TBL->Vtt,
			DPTX_TBL->Hde, DPTX_TBL->Vde, DPTX_TBL->FrameRate);
}

void mhal_DPTx_EnableBypassMSA(struct dp_cts_auto_req *mtk_dp, bool bENABLE)
{
	if (bENABLE)
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_3030,
			0, 0x03FF);
	else
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_3030,
			0x03FF, 0x03FF);
}

static void mdrv_DPTx_CalculateMN(struct dp_cts_auto_req *mtk_dp)
{
	int ubTargetFrameRate = 60;
	int ulTargetPixelclk = 148500000; // default set FHD

	if (mtk_dp->dp_cts_outbl.FrameRate > 0) {
		ubTargetFrameRate = mtk_dp->dp_cts_outbl.FrameRate;
		ulTargetPixelclk = (int)mtk_dp->dp_cts_outbl.Htt*
			(int)mtk_dp->dp_cts_outbl.Vtt*ubTargetFrameRate;
	} else if (mtk_dp->dp_cts_outbl.PixRateKhz > 0) {
		ulTargetPixelclk = mtk_dp->dp_cts_outbl.PixRateKhz * 1000;
	} else {
		ulTargetPixelclk = (int)mtk_dp->dp_cts_outbl.Htt *
			(int)mtk_dp->dp_cts_outbl.Vtt * ubTargetFrameRate;
	}

	if (ulTargetPixelclk > 0)
		mtk_dp->dp_cts_outbl.PixRateKhz = ulTargetPixelclk / 1000;
}

void mhal_DPTx_PGEnable(struct dp_cts_auto_req *mtk_dp, bool bENABLE)
{
	if (bENABLE)
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_ENC0_P0_3038  + 1,
			BIT(3),
			BIT(3));
	else
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_ENC0_P0_3038  + 1,
			0,
			BIT(3));

	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_31B0, BIT(6), BIT(6));
}

void mhal_DPTx_Set_MVIDx2(struct dp_cts_auto_req *mtk_dp, bool bEnable)
{
	if (bEnable)
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_300C  + 1,
			BIT(4), BIT(6)|BIT(5)|BIT(4));
	else
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_300C  + 1,
			0, BIT(6)|BIT(5)|BIT(4));
}

u8 mhal_DPTx_GetColorBpp(struct dp_cts_auto_req *mtk_dp)
{
	u8 ColorBpp;
	u8 ubDPTXColorDepth = mtk_dp->test_bit_depth;
	u8 ubDPTXColorFormat = mtk_dp->test_color_fmt;

	switch (ubDPTXColorDepth) {
	case DP_CTS_COLOR_DEPTH_6BIT:
		if (ubDPTXColorFormat == DP_CTS_COLOR_FORMAT_YUV_422)
			ColorBpp = 16;
		else if (ubDPTXColorFormat == DP_CTS_COLOR_FORMAT_YUV_420)
			ColorBpp = 12;
		else
			ColorBpp = 18;
		break;
	case DP_CTS_COLOR_DEPTH_8BIT:
		if (ubDPTXColorFormat == DP_CTS_COLOR_FORMAT_YUV_422)
			ColorBpp = 16;
		else if (ubDPTXColorFormat == DP_CTS_COLOR_FORMAT_YUV_420)
			ColorBpp = 12;
		else
			ColorBpp = 24;
		break;
	case DP_CTS_COLOR_DEPTH_10BIT:
		if (ubDPTXColorFormat == DP_CTS_COLOR_FORMAT_YUV_422)
			ColorBpp = 20;
		else if (ubDPTXColorFormat == DP_CTS_COLOR_FORMAT_YUV_420)
			ColorBpp = 15;
		else
			ColorBpp = 30;
		break;
	case DP_CTS_COLOR_DEPTH_12BIT:
		if (ubDPTXColorFormat == DP_CTS_COLOR_FORMAT_YUV_422)
			ColorBpp = 24;
		else if (ubDPTXColorFormat == DP_CTS_COLOR_FORMAT_YUV_420)
			ColorBpp = 18;
		else
			ColorBpp = 36;
		break;
	case DP_CTS_COLOR_DEPTH_16BIT:
		if (ubDPTXColorFormat == DP_CTS_COLOR_FORMAT_YUV_422)
			ColorBpp = 32;
		else if (ubDPTXColorFormat == DP_CTS_COLOR_FORMAT_YUV_420)
			ColorBpp = 24;
		else
			ColorBpp = 48;
		break;
	default:
		ColorBpp = 24;
		pr_info("Set Wrong Bpp = %d\n", ColorBpp);
		break;
	}

	return ColorBpp;
}

void mhal_DPTx_SetTU_SramRdStart(struct dp_cts_auto_req *mtk_dp, u16 uwValue)
{
	//[5:0]video sram start address=>modify in 480P case only, default=0x1F
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_303C, uwValue, 0x3F);
}

void mhal_DPTx_SetTU_SetEncoder(struct dp_cts_auto_req *mtk_dp)
{
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_303C  + 1, BIT(7), BIT(7));
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_3040, 0x2020);
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3364, 0x2020, 0x0FFF);
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3300 + 1, 0x02, BIT(1)|BIT(0));
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3364 + 1, 0x40, 0x70);
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC1_P0_3368, 0x1111);
}

void mhal_DPTx_SetSDP_DownCntinitInHblanking(struct dp_cts_auto_req *mtk_dp,
	u16 uwValue)
{
	 //[11 : 0]mtk_dp, REG_sdp_down_cnt_init_in_hblank
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3364, uwValue, 0x0FFF);

}

static void mdrv_DPTx_SetSDP_DownCntinitInHblanking(struct dp_cts_auto_req *mtk_dp)
{
	int PixClkMhz;
	u8 ucDCOffset;

	PixClkMhz = (mtk_dp->test_color_fmt == DP_CTS_COLOR_FORMAT_YUV_420) ?
		mtk_dp->dp_cts_outbl.PixRateKhz/2000 :
		mtk_dp->dp_cts_outbl.PixRateKhz/1000;

	switch (mtk_dp->ubLinkLaneCount) {
	case DP_LANECOUNT_1:
		mhal_DPTx_SetSDP_DownCntinitInHblanking(mtk_dp, 0x0020);
		break;
	case DP_LANECOUNT_2:
		ucDCOffset = (mtk_dp->dp_cts_outbl.Vtt <= 525) ? 0x14 : 0x00;
		mhal_DPTx_SetSDP_DownCntinitInHblanking(mtk_dp,
			0x0018 + ucDCOffset);
		break;
	case DP_LANECOUNT_4:
		ucDCOffset = (mtk_dp->dp_cts_outbl.Vtt <= 525) ? 0x08 : 0x00;
		if (PixClkMhz > (mtk_dp->ubLinkRate * 27)) {
			mhal_DPTx_SetSDP_DownCntinitInHblanking(mtk_dp, 0x0008);
			pr_info("Pixclk > LinkRateChange\n");
		} else {
			mhal_DPTx_SetSDP_DownCntinitInHblanking(mtk_dp,
				0x0010 + ucDCOffset);
		}
		break;
	}

}

void mhal_DPTx_SetSDP_DownCntinit(struct dp_cts_auto_req *mtk_dp, u16 uwValue)
{
	//[11 : 0]mtk_dp, REG_sdp_down_cnt_init
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_3040, uwValue, 0x0FFF);
}

static void mdrv_DPTx_SetSDP_DownCntinit(struct dp_cts_auto_req *mtk_dp,
	u16 Sram_Read_Start)
{
	u16 SDP_Down_Cnt_Init = 0x0000;
	u8 ucDCOffset;

	if (mtk_dp->dp_cts_outbl.PixRateKhz > 0)
		SDP_Down_Cnt_Init = (Sram_Read_Start *
			mtk_dp->ubLinkRate * 2700 * 8)
			/ (mtk_dp->dp_cts_outbl.PixRateKhz * 4);

	switch (mtk_dp->ubLinkLaneCount) {
	case DP_LANECOUNT_1:
		SDP_Down_Cnt_Init = (SDP_Down_Cnt_Init > 0x1A) ?
			SDP_Down_Cnt_Init : 0x1A;  //26
		break;
	case DP_LANECOUNT_2:
		// case for LowResolution && High Audio Sample Rate
		ucDCOffset = (mtk_dp->dp_cts_outbl.Vtt <= 525) ?
			0x04 : 0x00;
		SDP_Down_Cnt_Init = (SDP_Down_Cnt_Init > 0x10) ?
			SDP_Down_Cnt_Init : 0x10 + ucDCOffset; //20 or 16
		break;
	case DP_LANECOUNT_4:
		SDP_Down_Cnt_Init = (SDP_Down_Cnt_Init > 0x06) ?
			SDP_Down_Cnt_Init : 0x06; //6
		break;
	default:
		SDP_Down_Cnt_Init = (SDP_Down_Cnt_Init > 0x06) ?
			SDP_Down_Cnt_Init : 0x06;
		break;
	}

	pr_info("PixRateKhz = %d SDP_DC_Init = %x\n",
		mtk_dp->dp_cts_outbl.PixRateKhz, SDP_Down_Cnt_Init);

	mhal_DPTx_SetSDP_DownCntinit(mtk_dp, SDP_Down_Cnt_Init);
}

static void mdrv_DPTx_SetTU(struct dp_cts_auto_req *mtk_dp)
{
	int TU_size = 0;
	int NValue = 0;
	int FValue = 0;
	int PixRateMhz = 0;
	u8 ColorBpp;
	u16 Sram_Read_Start = DPTX_TBC_BUF_ReadStartAdrThrd;

	ColorBpp = mhal_DPTx_GetColorBpp(mtk_dp);
	PixRateMhz = mtk_dp->dp_cts_outbl.PixRateKhz/1000;
	TU_size = (640*(PixRateMhz)*ColorBpp)/
			(mtk_dp->ubLinkRate * 27 *
				mtk_dp->ubLinkLaneCount * 8);

	NValue = TU_size / 10;
	FValue = TU_size-NValue * 10;

	pr_info("TU_size %d, FValue %d\n", TU_size, FValue);
	if (mtk_dp->ubLinkLaneCount > 0) {
		Sram_Read_Start = mtk_dp->dp_cts_outbl.Hde /
			(mtk_dp->ubLinkLaneCount*4*2*2);
		Sram_Read_Start =
			(Sram_Read_Start < DPTX_TBC_BUF_ReadStartAdrThrd) ?
			Sram_Read_Start : DPTX_TBC_BUF_ReadStartAdrThrd;
		mhal_DPTx_SetTU_SramRdStart(mtk_dp, Sram_Read_Start);
	}

	mhal_DPTx_SetTU_SetEncoder(mtk_dp);
	mdrv_DPTx_SetSDP_DownCntinitInHblanking(mtk_dp);
	mdrv_DPTx_SetSDP_DownCntinit(mtk_dp, Sram_Read_Start);
}

void mdrv_DPTx_SetDPTXOut(struct dp_cts_auto_req *mtk_dp)
{
	mhal_DPTx_EnableBypassMSA(mtk_dp, false);
	mdrv_DPTx_CalculateMN(mtk_dp);

	switch (mtk_dp->input_src) {
	case DPTX_SRC_PG:
		mhal_DPTx_PGEnable(mtk_dp, true);
		mhal_DPTx_Set_MVIDx2(mtk_dp, false);
		pr_info("Set Pattern Gen output\n");
		break;

	case DPTX_SRC_DPINTF:
		mhal_DPTx_PGEnable(mtk_dp, false);
		pr_info("Set dpintf output\n");
		break;

	default:
		mhal_DPTx_PGEnable(mtk_dp, true);
		break;
	}

	mdrv_DPTx_SetTU(mtk_dp);
}


static unsigned long mtk_dp_atf_call(unsigned int cmd, unsigned int para)
{
#if 1
	struct arm_smccc_res res;

	arm_smccc_smc(MTK_DP_SIP_CONTROL_AARCH32, cmd, para,
		0, 0, 0, 0, 0, &res);

	pr_info("%s cmd 0x%x, p1 0x%x, ret 0x%lu-0x%lu",
		__func__, cmd, para, res.a0, res.a1);
	return res.a1;
#else
	return 0;
#endif
}

void mhal_DPTx_VideoMute(struct dp_cts_auto_req *mtk_dp, bool bENABLE)
{
	pr_info("enable = %d\n", bENABLE);

	if (bENABLE) {
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_ENC0_P0_3000,
			BIT(3)|BIT(2),
			BIT(3)|BIT(2)); //Video mute enable

		if (mtk_dp->is_edp)
			mtk_dp_atf_call(MTK_DP_SIP_ATF_EDP_VIDEO_UNMUTE, 1);
		else
			mtk_dp_atf_call(MTK_DP_SIP_ATF_VIDEO_UNMUTE, 1);
	} else {
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_ENC0_P0_3000,
			BIT(3),
			BIT(3)|BIT(2));// [3] Sw ov Mode [2] mute value

		if (mtk_dp->is_edp)
			mtk_dp_atf_call(MTK_DP_SIP_ATF_EDP_VIDEO_UNMUTE, 0);
		else
			mtk_dp_atf_call(MTK_DP_SIP_ATF_VIDEO_UNMUTE, 0);
	}
}

static void mdrv_DPTx_VideoMute(struct dp_cts_auto_req *mtk_dp, bool bENABLE)
{
	mhal_DPTx_VideoMute(mtk_dp, bENABLE);
}

bool mdrv_DPTx_Video_PG_AutoTest(struct dp_cts_auto_req *mtk_dp)//, u8 ubDPCD_201)
{
	u8 i;
	u8 dpcd22x[16];  //220~22F
	u8 dpcd23x[5];   //230~234
	u8 dpcd27x[10];	//220~22F
	u8 ucMISC[2] = {0x00};

	drm_dp_dpcd_read(mtk_dp->aux, DPCD_00220, dpcd22x, 16);
	drm_dp_dpcd_read(mtk_dp->aux, DPCD_00230, dpcd23x, 5);
	drm_dp_dpcd_read(mtk_dp->aux, DPCD_00271, dpcd27x, 10);

	for (i = 0; i < 10; i++)
		pr_info("dpcd27%d = 0x%x\n", i+1, dpcd27x[i]);

	mtk_dp->input_src = DPTX_SRC_DPINTF;

	mtk_dp->test_aduio_channel_count = (((dpcd27x[0]) & 0xF0) >> 4) + 1;
	mtk_dp->test_aduio_samling_rate = ((dpcd27x[0]) & 0x0F) + 1;
	pr_info("channel = %d, sr = %d\n",
		mtk_dp->test_aduio_channel_count,
		mtk_dp->test_aduio_samling_rate);
	mtk_dp->test_pattern = (dpcd22x[1]);
	mtk_dp->test_h_total = ((dpcd22x[2]<<8) + (dpcd22x[3]));
	mtk_dp->test_v_total = ((dpcd22x[4]<<8) + (dpcd22x[5]));
	mtk_dp->test_h_start = ((dpcd22x[6]<<8) + (dpcd22x[7]));
	mtk_dp->test_v_start = ((dpcd22x[8]<<8) + (dpcd22x[9]));
	mtk_dp->test_hsync_polarity = ((dpcd22x[0xa] & 0x80)>>7);
	mtk_dp->test_hsync_width =
		(((dpcd22x[0xa] & 0x7f)<<8) + (dpcd22x[0xb]));
	mtk_dp->test_vsync_polarity = ((dpcd22x[0xc] & 0x80)>>7);
	mtk_dp->test_vsync_width =
		(((dpcd22x[0xc] & 0x7f)<<8) + (dpcd22x[0xd]));
	mtk_dp->test_h_width = ((dpcd22x[0xe]<<8) + (dpcd22x[0xf]));
	mtk_dp->test_v_height = ((dpcd23x[0]<<8) + (dpcd23x[1]));
	mtk_dp->test_sync_clk = (dpcd23x[2] & 0x1);
	mtk_dp->test_color_fmt = ((dpcd23x[2] & 0x6)>>1);
	mtk_dp->test_dynamic_range = ((dpcd23x[2] & 0x8)>>3);
	mtk_dp->test_YCbCr_coefficient = ((dpcd23x[2] & 0x10)>>4);
	mtk_dp->test_bit_depth = ((dpcd23x[2] & 0xe0)>>5);
	mtk_dp->test_refresh_denominator = (dpcd23x[3] & 0x1);
	mtk_dp->test_interlaced = ((dpcd23x[3] & 0x2)>>1);
	mtk_dp->test_refresh_rate_numerator = (dpcd23x[4]);

	pr_info("[DPTXCTS] test request:\n");
	pr_info("req.test_pattern = %d\n", mtk_dp->test_pattern);
	pr_info("req.test_h_total = %d\n", mtk_dp->test_h_total);
	pr_info("req.test_v_total = %d\n", mtk_dp->test_v_total);
	pr_info("req.test_h_start = %d\n", mtk_dp->test_h_start);
	pr_info("req.test_v_start = %d\n", mtk_dp->test_v_start);
	pr_info("req.test_hsync_polarity = %d\n",
		mtk_dp->test_hsync_polarity);
	pr_info("req.test_vsync_polarity = %d\n",
		mtk_dp->test_vsync_polarity);
	pr_info("req.test_vsync_width =  %d\n",
		mtk_dp->test_vsync_width);
	pr_info("req.test_h_width = %d\n", mtk_dp->test_h_width);
	pr_info("req.test_v_height = %d\n", mtk_dp->test_v_height);
	pr_info("req.test_sync_clk = %d\n", mtk_dp->test_sync_clk);
	pr_info("req.test_color_fmt = %d\n", mtk_dp->test_color_fmt);
	pr_info("req.test_dynamic_range = %d\n",
		mtk_dp->test_dynamic_range);
	pr_info("req.test_YCbCr_coefficient = %d\n",
		mtk_dp->test_YCbCr_coefficient);
	pr_info("req.test_bit_depth = %d\n", mtk_dp->test_bit_depth);
	pr_info("req.test_refresh_denominator = %d\n",
		mtk_dp->test_refresh_denominator);
	pr_info("req.test_interlaced = %d\n",
		mtk_dp->test_interlaced);
	pr_info("req.test_refresh_rate_numerator = %d\n",
		mtk_dp->test_refresh_rate_numerator);

	mtk_dp->dp_cts_outbl.Htt = mtk_dp->test_h_total;
	mtk_dp->dp_cts_outbl.Hde = mtk_dp->test_h_width;
	mtk_dp->dp_cts_outbl.Hfp = mtk_dp->test_h_total - mtk_dp->test_h_start - mtk_dp->test_h_width;
	mtk_dp->dp_cts_outbl.Hsw = mtk_dp->test_hsync_width;
	mtk_dp->dp_cts_outbl.bHsp = mtk_dp->test_hsync_polarity;
	mtk_dp->dp_cts_outbl.Hbp = mtk_dp->test_h_start - mtk_dp->test_hsync_width;
	mtk_dp->dp_cts_outbl.Vtt = mtk_dp->test_v_total;
	mtk_dp->dp_cts_outbl.Vde = mtk_dp->test_v_height;
	mtk_dp->dp_cts_outbl.Vfp = mtk_dp->test_v_total - mtk_dp->test_v_start - mtk_dp->test_v_height;
	mtk_dp->dp_cts_outbl.Vsw = mtk_dp->test_vsync_width;
	mtk_dp->dp_cts_outbl.bVsp = mtk_dp->test_vsync_polarity;
	mtk_dp->dp_cts_outbl.Vbp = mtk_dp->test_v_start - mtk_dp->test_vsync_width;
	mtk_dp->dp_cts_outbl.Hbk = mtk_dp->test_h_total - mtk_dp->test_h_width;
	mtk_dp->dp_cts_outbl.FrameRate = mtk_dp->test_refresh_rate_numerator;
	mtk_dp->dp_cts_outbl.PixRateKhz = 0;
	mtk_dp->dp_cts_outbl.Video_ip_mode = DPTX_VIDEO_PROGRESSIVE;
	if (mtk_dp->test_interlaced)
		pr_info("Warning: not support interlace\n");

	//Clear MISC1&0 except [2:1]Colorfmt & [7:5]ColorDepth
	mhal_DPTx_SetMISC(mtk_dp, ucMISC);

	//mtk_dp->info.DPTX_MISC.dp_misc.spec_def1 = mtk_dp->test_dynamic_range;

	mhal_DPTx_SetColorFormat(mtk_dp, mtk_dp->test_color_fmt);
	mhal_DPTx_SetColorDepth(mtk_dp, mtk_dp->test_bit_depth);
	mhal_DPTx_SetMSA(mtk_dp);
	mdrv_DPTx_SetDPTXOut(mtk_dp);
	mdrv_DPTx_VideoMute(mtk_dp, false);

	return 0;
}

void mhal_DPTx_Audio_SDP_Setting(struct dp_cts_auto_req *mtk_dp, u8 Channel)
{
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_312C,
		0x00, 0xFF);	//[7 : 0] //HB2

	if (Channel == 8)
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_312C,
			0x0700, 0xFF00);//[15 : 8]channel-1
	else
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_312C,
			0x0100, 0xFF00);
}

void mhal_DPTx_Audio_Ch_Status_Set(struct dp_cts_auto_req *mtk_dp, u8 Channel,
	u8 Fs, u8 Wordlength)
{
	union DPRX_AUDIO_CHSTS AudChSts;

	memset(&AudChSts, 0, sizeof(AudChSts));

	switch (Fs) {
	case FS_32K:
		AudChSts.iec_ch_sts.SamplingFreq = 3;
		break;
	case FS_44K:
		AudChSts.iec_ch_sts.SamplingFreq = 0;
		break;
	case FS_48K:
		AudChSts.iec_ch_sts.SamplingFreq = 2;
		break;
	case FS_88K:
		AudChSts.iec_ch_sts.SamplingFreq = 8;
		break;
	case FS_96K:
		AudChSts.iec_ch_sts.SamplingFreq = 0xA;
		break;
	case FS_192K:
		AudChSts.iec_ch_sts.SamplingFreq = 0xE;
		break;
	default:
		AudChSts.iec_ch_sts.SamplingFreq = 0x1;
		break;
	}

	switch (Wordlength) {
	case WL_16bit:
		AudChSts.iec_ch_sts.WordLen = 0x02;
		break;
	case WL_20bit:
		AudChSts.iec_ch_sts.WordLen = 0x03;
		break;
	case WL_24bit:
		AudChSts.iec_ch_sts.WordLen = 0x0B;
		break;
	}

	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_308C,
		AudChSts.AUD_CH_STS[1] << 8 | AudChSts.AUD_CH_STS[0]);
	mtk_dp_autotest_write(mtk_dp, MTK_DP_ENC0_P0_3090,
		AudChSts.AUD_CH_STS[3] << 8 | AudChSts.AUD_CH_STS[2]);
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_3094,
		AudChSts.AUD_CH_STS[4], 0xff);
}

void mhal_DPTx_AudioMute(struct dp_cts_auto_req *mtk_dp, bool bENABLE)
{
	pr_info("%s\n", __func__);
	if (bENABLE) {
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_ENC0_P0_3030,
			0x01 << VBID_AUDIO_MUTE_SW_DP_ENCODER0_P0_FLDMASK_POS,
			VBID_AUDIO_MUTE_FLAG_SW_DP_ENCODER0_P0_FLDMASK);

		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_ENC0_P0_3030,
			0x01 << VBID_AUDIO_MUTE_SEL_DP_ENCODER0_P0_FLDMASK_POS,
			VBID_AUDIO_MUTE_FLAG_SEL_DP_ENCODER0_P0_FLDMASK);

		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_ENC0_P0_3088,
			0x0 << AU_EN_DP_ENCODER0_P0_FLDMASK_POS,
			AU_EN_DP_ENCODER0_P0_FLDMASK);
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_ENC0_P0_30A4,
			0x00, 0xff);

	} else {
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_ENC0_P0_3030,
			0x00 << VBID_AUDIO_MUTE_SEL_DP_ENCODER0_P0_FLDMASK_POS,
			VBID_AUDIO_MUTE_FLAG_SEL_DP_ENCODER0_P0_FLDMASK);

		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_3088,
			0x1 << AU_EN_DP_ENCODER0_P0_FLDMASK_POS,
			AU_EN_DP_ENCODER0_P0_FLDMASK);
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_ENC0_P0_30A4,
			0x0F, 0xff);
	}
}

void mdrv_DPTx_AudioMute(struct dp_cts_auto_req *mtk_dp, bool bENABLE)
{
	mhal_DPTx_AudioMute(mtk_dp, bENABLE);
}

void mdrv_DPTx_I2S_Audio_Enable(struct dp_cts_auto_req *mtk_dp, bool bEnable)
{
	if (bEnable) {
		mdrv_DPTx_AudioMute(mtk_dp, false);
		pr_info("I2S Audio Enable!\n");
	} else {
		mdrv_DPTx_AudioMute(mtk_dp, true);
		pr_info("I2S Audio Disable!\n");
	}
}

void mhal_DPTx_SPKG_SDP(struct dp_cts_auto_req *mtk_dp, bool bEnable, u8 ucSDPType,
	u8 *pHB, u8 *pDB)
{
	u8 ucDBOffset;
	u16 ucSTOffset;
	u8 ucpHBOffset;
	u8 bRegIndex;

	if (bEnable) {
		for (ucDBOffset = 0; ucDBOffset < 0x10; ucDBOffset++)
			for (bRegIndex = 0; bRegIndex < 2; bRegIndex++) {
				u32 addr = MTK_DP_ENC1_P0_3200
					+ ucDBOffset * 4 + bRegIndex;

				mtk_dp_autotest_update_bits(mtk_dp, addr,
					pDB[ucDBOffset * 2 + bRegIndex], 0xff);
			}

		if (ucSDPType == DPTx_SDPTYP_DRM)
			for (ucpHBOffset = 0; ucpHBOffset < 4/2; ucpHBOffset++)
				for (bRegIndex = 0;
					bRegIndex < 2; bRegIndex++) {
					u32 addr = MTK_DP_ENC0_P0_3138 
						+ ucpHBOffset * 4 + bRegIndex;
					u8 pOffset = ucpHBOffset * 2
						+ bRegIndex;

					mtk_dp_autotest_update_bits(mtk_dp, addr, pHB[pOffset], 0xff);
					pr_info("W Reg addr: %x, index %d\n",
						addr, pOffset);
				}
		else if (ucSDPType >= DPTx_SDPTYP_PPS0
			&& ucSDPType <= DPTx_SDPTYP_PPS3) {
			for (ucpHBOffset = 0; ucpHBOffset < (4/2);
				ucpHBOffset++)
				for (bRegIndex = 0; bRegIndex < 2;
						bRegIndex++) {
					u32 addr = MTK_DP_ENC0_P0_3130 
						+ ucpHBOffset * 4 + bRegIndex;
					u8 pOffset = ucpHBOffset * 2
						+ bRegIndex;

					mtk_dp_autotest_update_bits(mtk_dp, addr, pHB[pOffset], 0xff);
					pr_info("W H1 Reg addr:%x,index:%d\n",
						addr, pOffset);
				}
		} else {
			ucSTOffset = (ucSDPType - DPTx_SDPTYP_ACM) * 8;
			for (ucpHBOffset = 0; ucpHBOffset < 4/2; ucpHBOffset++)
				for (bRegIndex = 0; bRegIndex < 2;
					bRegIndex++) {
					u32 addr = MTK_DP_ENC0_P0_30D8 
						+ ucSTOffset
						+ ucpHBOffset * 4 + bRegIndex;
					u8 pOffset = ucpHBOffset * 2
						+ bRegIndex;

					mtk_dp_autotest_update_bits(mtk_dp, addr, pHB[pOffset], 0xff);
					pr_info("W H2 Reg addr: %x,index %d\n",
						addr, pOffset);
				}
		}
	}

	switch (ucSDPType) {
	case DPTx_SDPTYP_NONE:
		break;
	case DPTx_SDPTYP_ACM:
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30B4, 0x00, 0xff);

		if (bEnable) {
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				DPTx_SDPTYP_ACM, BIT(4)|BIT(3)|BIT(2)|BIT(1)|BIT(0));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				BIT(5), BIT(5));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30B4, 0x05, 0xff);
			pr_info("SENT SDP TYPE ACM\n");
		}
		break;
	case DPTx_SDPTYP_ISRC:
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30B4  + 1, 0x00, 0xff);
		if (bEnable) {
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_31EC  + 1, 0x1C, 0xff);
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				DPTx_SDPTYP_ISRC, BIT(4)|BIT(3)|BIT(2)|BIT(1)|BIT(0));
			if (pHB[3] & BIT(2))
				mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30BC,
					BIT(0), BIT(0));
			else
				mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30BC,
					0, BIT(0));

			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				BIT(5), BIT(5));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30B4  + 1, 0x05, 0xff);
			pr_info("SENT SDP TYPE ISRC\n");
		}
		break;
	case DPTx_SDPTYP_AVI:
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30A4  + 1, 0x00, 0xff);
		if (bEnable) {
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				DPTx_SDPTYP_AVI, BIT(4)|BIT(3)|BIT(2)|BIT(1)|BIT(0));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				BIT(5), BIT(5));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30A4  + 1, 0x05, 0xff);
			pr_info("SENT SDP TYPE AVI\n");
		}
		break;
	case DPTx_SDPTYP_AUI:
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30A8, 0x00, 0xff);
		if (bEnable) {
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				DPTx_SDPTYP_AUI, BIT(4)|BIT(3)|BIT(2)|BIT(1)|BIT(0));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				BIT(5), BIT(5));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30A8, 0x05, 0xff);
			pr_info("SENT SDP TYPE AUI\n");
		}
		break;
	case DPTx_SDPTYP_SPD:
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30A8  + 1, 0x00, 0xff);
		if (bEnable) {
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				DPTx_SDPTYP_SPD, BIT(4)|BIT(3)|BIT(2)|BIT(1)|BIT(0));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				BIT(5), BIT(5));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30A8  + 1, 0x05, 0xff);
			pr_info("SENT SDP TYPE SPD\n");
		}
		break;
	case DPTx_SDPTYP_MPEG:
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30AC, 0x00, 0xff);
		if (bEnable) {
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				DPTx_SDPTYP_MPEG, BIT(4)|BIT(3)|BIT(2)|BIT(1)|BIT(0));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				BIT(5), BIT(5));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30AC, 0x05, 0xff);
			pr_info("SENT SDP TYPE MPEG\n");
		}
		break;
	case DPTx_SDPTYP_NTSC:
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30AC  + 1, 0x00, 0xff);
		if (bEnable) {
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				DPTx_SDPTYP_NTSC, BIT(4)|BIT(3)|BIT(2)|BIT(1)|BIT(0));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				BIT(5), BIT(5));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30AC  + 1, 0x05, 0xff);
			pr_info("SENT SDP TYPE NTSC\n");
		}
		break;
	case DPTx_SDPTYP_VSP:
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30B0, 0x00, 0xff);
		if (bEnable) {
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				DPTx_SDPTYP_VSP, BIT(4)|BIT(3)|BIT(2)|BIT(1)|BIT(0));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				BIT(5), BIT(5));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30B0, 0x05, 0xff);
			pr_info("SENT SDP TYPE VSP\n");
		}
		break;
	case DPTx_SDPTYP_VSC:
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30B8, 0x00, 0xff);
		if (bEnable) {
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				DPTx_SDPTYP_VSC, BIT(4)|BIT(3)|BIT(2)|BIT(1)|BIT(0));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				BIT(5), BIT(5));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30B8, 0x05, 0xff);
			pr_info("SENT SDP TYPE VSC\n");
		}
		break;
	case DPTx_SDPTYP_EXT:
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30B0  + 1, 0x00, 0xff);
		if (bEnable) {
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				DPTx_SDPTYP_EXT, BIT(4)|BIT(3)|BIT(2)|BIT(1)|BIT(0));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				BIT(5), BIT(5));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_30B0  + 1, 0x05, 0xff);
			pr_info("SENT SDP TYPE EXT\n");
		}
		break;

	case DPTx_SDPTYP_PPS0:
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_31E8, 0x00, 0xff);
		if (bEnable) {
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				DPTx_SDPTYP_PPS0, BIT(4)|BIT(3)|BIT(2)|BIT(1)|BIT(0));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				BIT(5), BIT(5));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_31E8, 0x05, 0xff);
			pr_info("SENT SDP TYPE PPS0\n");
		}
	break;

	case DPTx_SDPTYP_PPS1:
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_31E8, 0x00, 0xff);
		if (bEnable) {
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				DPTx_SDPTYP_PPS1, BIT(4)|BIT(3)|BIT(2)|BIT(1)|BIT(0));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				BIT(5), BIT(5));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_31E8, 0x05, 0xff);
			pr_info("SENT SDP TYPE PPS1\n");
		}
	break;

	case DPTx_SDPTYP_PPS2:
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_31E8, 0x00, 0xff);
		if (bEnable) {
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				DPTx_SDPTYP_PPS2, BIT(4)|BIT(3)|BIT(2)|BIT(1)|BIT(0));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				BIT(5), BIT(5));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_31E8, 0x05, 0xff);
			pr_info("SENT SDP TYPE PPS2\n");
		}
	break;

	case DPTx_SDPTYP_PPS3:
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_31E8, 0x00, 0xff);
		if (bEnable) {
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				DPTx_SDPTYP_PPS3, BIT(4)|BIT(3)|BIT(2)|BIT(1)|BIT(0));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				BIT(5), BIT(5));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_31E8, 0x05, 0xff);
			pr_info("SENT SDP TYPE PPS3\n");
		}
	break;

	case DPTx_SDPTYP_DRM:
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_31DC, 0x00, 0xff);
		if (bEnable) {
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_3138, pHB[0], 0xff);
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_3138  + 1, pHB[1], 0xff);
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_313C, pHB[2], 0xff);
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_313C  + 1, pHB[3], 0xff);
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				DPTx_SDPTYP_DRM, BIT(4)|BIT(3)|BIT(2)|BIT(1)|BIT(0));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC1_P0_3280,
				BIT(5), BIT(5));
			mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_ENC0_P0_31DC, 0x05, 0xff);
			pr_info("SENT SDP TYPE DRM\n");
		}
	break;
	default:
		break;
	}
}

void mdrv_DPTx_SPKG_SDP(struct dp_cts_auto_req *mtk_dp, bool bEnable, u8 ucSDPType,
	u8 *pHB, u8 *pDB)
{
	mhal_DPTx_SPKG_SDP(mtk_dp, bEnable, ucSDPType, pHB, pDB);
}

void mdrv_DPTx_Audio_PG_AutoTest(struct dp_cts_auto_req *mtk_dp)
{
	u8 SDP_DB[32] = {0};
	u8 SDP_HB[4] = {0};
	u8 ucWordlength = WL_24bit;

	mhal_DPTx_Audio_SDP_Setting(mtk_dp, mtk_dp->test_aduio_channel_count);
	mhal_DPTx_Audio_Ch_Status_Set(mtk_dp, mtk_dp->test_aduio_channel_count,
		mtk_dp->test_aduio_samling_rate, ucWordlength);
	mdrv_DPTx_I2S_Audio_Enable(mtk_dp, false);

	SDP_HB[1] = DP_SPEC_SDPTYP_AINFO;
	SDP_HB[2] = 0x1B;
	SDP_HB[3] = 0x48;

	mdrv_DPTx_SPKG_SDP(mtk_dp, 1, 4, SDP_HB, SDP_DB);
}

bool mhal_DPTx_SetSwingtPreEmphasis(struct dp_cts_auto_req *mtk_dp, int lane_num,
	int swingValue, int preEmphasis)
{
	pr_info("lane%d, set Swing = %x, Emp =%x\n", lane_num,
		swingValue, preEmphasis);

	switch (lane_num) {
	case DPTx_LANE0:
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_TOP_SWING_EMP,
			swingValue << DP_TX0_VOLT_SWING_FLDMASK_POS,
			DP_TX0_VOLT_SWING_FLDMASK);
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_TOP_SWING_EMP,
			preEmphasis << DP_TX0_PRE_EMPH_FLDMASK_POS,
			DP_TX0_PRE_EMPH_FLDMASK);
		break;
	case DPTx_LANE1:
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_TOP_SWING_EMP,
			swingValue << DP_TX1_VOLT_SWING_FLDMASK_POS,
			DP_TX1_VOLT_SWING_FLDMASK);
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_TOP_SWING_EMP,
			preEmphasis << DP_TX1_PRE_EMPH_FLDMASK_POS,
			DP_TX1_PRE_EMPH_FLDMASK);
		break;
	case DPTx_LANE2:
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_TOP_SWING_EMP,
			swingValue << DP_TX2_VOLT_SWING_FLDMASK_POS,
			DP_TX2_VOLT_SWING_FLDMASK);
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_TOP_SWING_EMP,
			preEmphasis << DP_TX2_PRE_EMPH_FLDMASK_POS,
			DP_TX2_PRE_EMPH_FLDMASK);
		break;
	case DPTx_LANE3:
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_TOP_SWING_EMP,
			swingValue << DP_TX3_VOLT_SWING_FLDMASK_POS,
			DP_TX3_VOLT_SWING_FLDMASK);
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_TOP_SWING_EMP,
			preEmphasis << DP_TX3_PRE_EMPH_FLDMASK_POS,
			DP_TX3_PRE_EMPH_FLDMASK);
		break;
	default:
		pr_err("lane number is error\n");
		return false;
	}

	return true;
}

bool mdrv_DPTx_PHY_AdjustSwingPre(struct dp_cts_auto_req *mtk_dp, u8 ubLaneCount)
{
	u8 ubSwingValue;
	u8 ubPreemphasis;
	u8 ubTempBuf1[0x2];
	u8 ubDPCP_Buffer1[0x4];
	bool bReplyStatus = false;

	memset(ubDPCP_Buffer1, 0x0, sizeof(ubDPCP_Buffer1));
	bReplyStatus = drm_dp_dpcd_read(mtk_dp->aux, DPCD_00206,
				ubTempBuf1, 0x2);
	drm_dp_dpcd_write(mtk_dp->aux, DPCD_00103, ubDPCP_Buffer1, 0x4);
	if (bReplyStatus) {
		if (ubLaneCount >= 0x1) {
			ubSwingValue = (ubTempBuf1[0x0]&0x3);
			ubPreemphasis = ((ubTempBuf1[0x0]&0x0C)>>2);
			//Adjust the swing and pre-emphasis
			mhal_DPTx_SetSwingtPreEmphasis(mtk_dp, DPTx_LANE0,
				ubSwingValue, ubPreemphasis);
			//Adjust the swing and pre-emphasis done,
				//notify Sink Side
			ubDPCP_Buffer1[0x0] =
				ubSwingValue | (ubPreemphasis << 3);
			//MAX_SWING_REACHED
			if (ubSwingValue == DPTx_SWING3)
				ubDPCP_Buffer1[0x0] |= BIT(2);

			//MAX_PRE-EMPHASIS_REACHED
			if (ubPreemphasis == DPTx_PREEMPHASIS3)
				ubDPCP_Buffer1[0x0] |= BIT(5);

		}

		if (ubLaneCount >= 0x2) {
			ubSwingValue = (ubTempBuf1[0x0]&0x30) >> 4;
			ubPreemphasis = ((ubTempBuf1[0x0]&0xC0)>>6);
			//Adjust the swing and pre-emphasis
			mhal_DPTx_SetSwingtPreEmphasis(mtk_dp, DPTx_LANE1,
				ubSwingValue, ubPreemphasis);
			//Adjust the swing and pre-emphasis done,
				//notify Sink Side
			ubDPCP_Buffer1[0x1] =
				ubSwingValue | (ubPreemphasis << 3);
			if (ubSwingValue == DPTx_SWING3) {  //MAX_SWING_REACHED
				ubDPCP_Buffer1[0x1] |= BIT(2);
			}
			//MAX_PRE-EMPHASIS_REACHED
			if (ubPreemphasis == DPTx_PREEMPHASIS3)
				ubDPCP_Buffer1[0x1] |= BIT(5);

		}

		if (ubLaneCount == 0x4) {
			ubSwingValue = (ubTempBuf1[0x1]&0x3);
			ubPreemphasis = ((ubTempBuf1[0x1]&0x0C)>>2);

			//Adjust the swing and pre-emphasis
			mhal_DPTx_SetSwingtPreEmphasis(mtk_dp, DPTx_LANE2,
				ubSwingValue, ubPreemphasis);
			//Adjust the swing and pre-emphasis done,
				//notify Sink Side
			ubDPCP_Buffer1[0x2] =
				ubSwingValue | (ubPreemphasis << 3);
			if (ubSwingValue == DPTx_SWING3) { //MAX_SWING_REACHED
				ubDPCP_Buffer1[0x2] |= BIT(2);
			}
			//MAX_PRE-EMPHASIS_REACHED
			if (ubPreemphasis == DPTx_PREEMPHASIS3)
				ubDPCP_Buffer1[0x2] |= BIT(5);


			ubSwingValue = (ubTempBuf1[0x1]&0x30) >> 4;
			ubPreemphasis = ((ubTempBuf1[0x1]&0xC0)>>6);

			//Adjust the swing and pre-emphasis
			mhal_DPTx_SetSwingtPreEmphasis(mtk_dp, DPTx_LANE3,
				ubSwingValue, ubPreemphasis);
			//Adjust the swing and pre-emphasis done,
				//notify Sink Side
			ubDPCP_Buffer1[0x3] =
				ubSwingValue | (ubPreemphasis << 3);
			if (ubSwingValue == DPTx_SWING3) { //MAX_SWING_REACHED
				ubDPCP_Buffer1[0x3] |= BIT(2);
			}
			//MAX_PRE-EMPHASIS_REACHED
			if (ubPreemphasis == DPTx_PREEMPHASIS3)
				ubDPCP_Buffer1[0x3] |= BIT(5);

		}
		drm_dp_dpcd_write(mtk_dp->aux, DPCD_00103,
			ubDPCP_Buffer1, 0x4);
	}
	return true;
}

void mhal_DPTx_SetTxLane(struct dp_cts_auto_req *mtk_dp, int  Value)
{
	pr_info("%s\n", __func__);

	if (Value == 0)
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_TRANS_P0_35F0,
			0,
			BIT(3)|BIT(2));
	else
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_TRANS_P0_35F0,
			BIT(3),
			BIT(3)|BIT(2));

	mtk_dp_autotest_update_bits(mtk_dp,
		MTK_DP_ENC0_P0_3000,
		Value,
		BIT(1)|BIT(0));

	mtk_dp_autotest_update_bits(mtk_dp,
		MTK_DP_TRANS_P0_34A4,
		(Value << 2),
		BIT(3)|BIT(2));
}

void mhal_DPTx_ProgramPatternEnable(struct dp_cts_auto_req *mtk_dp, bool bENABLE)
{
	pr_info("%s\n", __func__);
	if (bENABLE)
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_TRANS_P0_3440,
			0x0F,
			MASKBIT(3 : 0));
	else
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_TRANS_P0_3440,
			0,
			MASKBIT(3 : 0));
}

void mhal_DPTx_PatternSelect(struct dp_cts_auto_req *mtk_dp, int Value)
{
	pr_info("%s\n", __func__);
	mtk_dp_autotest_update_bits(mtk_dp,
		MTK_DP_TRANS_P0_3440, (Value << 4), MASKBIT(6 : 4));
	mtk_dp_autotest_update_bits(mtk_dp,
		MTK_DP_TRANS_P0_3440 + 1, (Value), MASKBIT(2 : 0));
	mtk_dp_autotest_update_bits(mtk_dp,
		MTK_DP_TRANS_P0_3440 + 1, (Value << 4), MASKBIT(6 : 4));
	mtk_dp_autotest_update_bits(mtk_dp,
		MTK_DP_TRANS_P0_3444, (Value), MASKBIT(2 : 0));
}

void mhal_DPTx_PRBSEnable(struct dp_cts_auto_req *mtk_dp, bool bENABLE)
{
	pr_info("%s\n", __func__);
	if (bENABLE)
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_3444, (BIT(3)), BIT(3));
	else
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_3444, (0), BIT(3));
}

void mhal_DPTx_ComplianceEyeEnSetting(struct dp_cts_auto_req *mtk_dp, bool bENABLE)
{
	pr_info("%s\n", __func__);
	if (bENABLE)
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_3478, (BIT(0)), BIT(0));
	else
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_3478, (0), BIT(0));
}

void mhal_DPTx_PHY_ResetPattern(struct dp_cts_auto_req *mtk_dp)
{
	pr_info("%s\n", __func__);
	//reset pattern
	mhal_DPTx_SetTxLane(mtk_dp, DPTx_LANE_4);
	mhal_DPTx_ProgramPatternEnable(mtk_dp, false);
	mhal_DPTx_PatternSelect(mtk_dp, 0x00);
	mhal_DPTx_PRBSEnable(mtk_dp, false);
	mhal_DPTx_ComplianceEyeEnSetting(mtk_dp, false);
}

void mhal_DPTx_SetProgramPattern(struct dp_cts_auto_req *mtk_dp,
	u8 Value, u8  *usData)
{
	pr_info("%s\n", __func__);
	//16bit RG need *2
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_3448 + Value*6*2, usData[0], 0xff);
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_3448 + 1 + Value*6*2, usData[1], 0xff);
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_344C + Value*6*2, usData[2], 0xff);
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_344C + 1 + Value*6*2, usData[3], 0xff);
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_3450 + Value*6*2, usData[4], 0xff);
	mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_3450 + 1 + Value*6*2, 0x00, 0xff);
}

void mhal_DPTx_DataLanePNSwap(struct dp_cts_auto_req *mtk_dp, bool bENABLE)
{
	if (bENABLE) {
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_3428,
			POST_MISC_PN_SWAP_EN_LANE0_DP_TRANS_P0_FLDMASK_POS,
			POST_MISC_PN_SWAP_EN_LANE0_DP_TRANS_P0_FLDMASK);
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_3428,
			POST_MISC_PN_SWAP_EN_LANE1_DP_TRANS_P0_FLDMASK_POS,
			POST_MISC_PN_SWAP_EN_LANE1_DP_TRANS_P0_FLDMASK);
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_3428,
			POST_MISC_PN_SWAP_EN_LANE2_DP_TRANS_P0_FLDMASK_POS,
			POST_MISC_PN_SWAP_EN_LANE2_DP_TRANS_P0_FLDMASK);
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_3428,
			POST_MISC_PN_SWAP_EN_LANE3_DP_TRANS_P0_FLDMASK_POS,
			POST_MISC_PN_SWAP_EN_LANE3_DP_TRANS_P0_FLDMASK);
	} else {
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_3428, 0,
			POST_MISC_PN_SWAP_EN_LANE0_DP_TRANS_P0_FLDMASK);
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_3428, 0,
			POST_MISC_PN_SWAP_EN_LANE1_DP_TRANS_P0_FLDMASK);
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_3428, 0,
			POST_MISC_PN_SWAP_EN_LANE2_DP_TRANS_P0_FLDMASK);
		mtk_dp_autotest_update_bits(mtk_dp, MTK_DP_TRANS_P0_3428, 0,
			POST_MISC_PN_SWAP_EN_LANE3_DP_TRANS_P0_FLDMASK);
	}
}


void mhal_DPTx_PHY_SetIdlePattern(struct dp_cts_auto_req *mtk_dp, bool bENABLE)
{
	pr_info("Idle pattern enable(%d)\n", bENABLE);
	if (bENABLE) // if Set TPS1
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_TRANS_P0_3580 + 1,
			0x0F,
			0x0F);  // enable programmable 80bit to zero
	else
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_TRANS_P0_3580 + 1,
			0x0,
			0x0F);  // disab
}

void mhal_DPTx_SetTxTrainingPattern(struct dp_cts_auto_req *mtk_dp, int  Value)
{
	pr_info("Set Train Pattern =0x%x\n ", Value);

	if (Value == BIT(4)) // if Set TPS1
		mhal_DPTx_PHY_SetIdlePattern(mtk_dp, false);

	mtk_dp_autotest_update_bits(mtk_dp,
		MTK_DP_TRANS_P0_3400 + 1,
		Value,
		MASKBIT(7 : 4));
}

bool mdrv_DPTx_PHY_PatternSetting(struct dp_cts_auto_req *mtk_dp, u8 ubPatternType,
	u8 ubTEST_LANE_COUNT)
{
	u8 i;
	u8 PGdata[5] = {0x1F, 0x7C, 0xF0, 0xC1, 0x07};

	mhal_DPTx_DataLanePNSwap(mtk_dp, false);
	mhal_DPTx_PHY_ResetPattern(mtk_dp);
	switch (ubPatternType) {
	case PATTERN_NONE:
		//Disable U02 patch code, add interskew for test pattern,
			//lane1/2/3 select lane0 pipe delay
		break;
	case PATTERN_D10_2:
		mhal_DPTx_SetTxTrainingPattern(mtk_dp, BIT(4));
		mhal_DPTx_SetTxLane(mtk_dp, (ubTEST_LANE_COUNT/2));
		break;
	case PATTERN_SYMBOL_ERR:
		break;
	case PATTERN_PRBS7:
		mhal_DPTx_DataLanePNSwap(mtk_dp, true);
		mhal_DPTx_ProgramPatternEnable(mtk_dp, true);
		mhal_DPTx_PRBSEnable(mtk_dp, true);
		mhal_DPTx_ProgramPatternEnable(mtk_dp, true);
		mhal_DPTx_PRBSEnable(mtk_dp, true);
		mhal_DPTx_PatternSelect(mtk_dp, DPTx_PG_PRBS7);
		break;
	case PATTERN_80B:
		for (i = 0x0; i < 4; i++)
			mhal_DPTx_SetProgramPattern(mtk_dp, i, PGdata);

		mhal_DPTx_ProgramPatternEnable(mtk_dp, true);
		mhal_DPTx_PatternSelect(mtk_dp, DPTx_PG_80bit);
		break;
	case PATTERN_HBR2_COM_EYE:
		mhal_DPTx_ComplianceEyeEnSetting(mtk_dp, true);
		break;
	};
	return true;
}

void mhal_DPTx_SSCOnOffSetting(struct dp_cts_auto_req *mtk_dp, bool bENABLE)
{
	pr_info("SSC enable = %d\n", bENABLE);

	mtk_dp_autotest_update_bits(mtk_dp, 0x2000, BIT(0), BITMASK(0:1));

	if (bENABLE)
		mtk_dp_autotest_update_bits(mtk_dp, 0x1014, BIT(3), BIT(3));
	else
		mtk_dp_autotest_update_bits(mtk_dp, 0x1014, 0x0, BIT(3));

	mtk_dp_autotest_update_bits(mtk_dp, 0x2000, BIT(0)|BIT(1), BITMASK(0:1));

	udelay(50);
}

bool mdrv_DPTx_CheckSSC(struct dp_cts_auto_req *mtk_dp)
{
	u8 ubTempBuffer[0x2];

	drm_dp_dpcd_read(mtk_dp->aux,
		DPCD_00003 + DPCD_02200*mtk_dp->bSinkEXTCAP_En,
		ubTempBuffer, 0x1);

	if (ubTempBuffer[0x0] & 0x1) {
		ubTempBuffer[0x0] = 0x10;
		drm_dp_dpcd_write(mtk_dp->aux, DPCD_00107, ubTempBuffer, 0x1);
		mtk_dp->bSinkSSC_En = true;
		mhal_DPTx_SSCOnOffSetting(mtk_dp, true);
	} else {
		mtk_dp->bSinkSSC_En = false;
		mhal_DPTx_SSCOnOffSetting(mtk_dp, false);
	}

	return true;
}

struct edid *mtk_dp_handle_edid(struct dp_cts_auto_req *mtk_dp)
{
	struct drm_connector connector;

	/* use cached edid if we have one */
	if (mtk_dp->edid) {
		/* invalid edid */
		if (IS_ERR(mtk_dp->edid))
			return NULL;

		pr_info("duplicate edid from mtk_dp->edid!\n");
		return drm_edid_duplicate(mtk_dp->edid);
	}

	pr_info("Get edid from RX!\n");
	return drm_get_edid(&connector, &mtk_dp->aux->ddc);
}

void mhal_DPTx_PHYD_Reset(struct dp_cts_auto_req *mtk_dp)
{
	mtk_dp_autotest_update_bits(mtk_dp, 0x1038, 0, BIT(0));
	udelay(50);
	mtk_dp_autotest_update_bits(mtk_dp, 0x1038, BIT(0), BIT(0));
}

bool mhal_DPTx_ResetSwingtPreEmphasis(struct dp_cts_auto_req *mtk_dp)
{
	mtk_dp_autotest_update_bits(mtk_dp,
		MTK_DP_TOP_SWING_EMP, 0, DP_TX0_VOLT_SWING_FLDMASK);
	mtk_dp_autotest_update_bits(mtk_dp,
		MTK_DP_TOP_SWING_EMP, 0, DP_TX1_VOLT_SWING_FLDMASK);
	mtk_dp_autotest_update_bits(mtk_dp,
		MTK_DP_TOP_SWING_EMP, 0, DP_TX2_VOLT_SWING_FLDMASK);
	mtk_dp_autotest_update_bits(mtk_dp,
		MTK_DP_TOP_SWING_EMP, 0, DP_TX3_VOLT_SWING_FLDMASK);
	mtk_dp_autotest_update_bits(mtk_dp,
		MTK_DP_TOP_SWING_EMP, 0, DP_TX0_PRE_EMPH_FLDMASK);
	mtk_dp_autotest_update_bits(mtk_dp,
		MTK_DP_TOP_SWING_EMP, 0, DP_TX1_PRE_EMPH_FLDMASK);
	mtk_dp_autotest_update_bits(mtk_dp,
		MTK_DP_TOP_SWING_EMP, 0, DP_TX2_PRE_EMPH_FLDMASK);
	mtk_dp_autotest_update_bits(mtk_dp,
		MTK_DP_TOP_SWING_EMP, 0, DP_TX3_PRE_EMPH_FLDMASK);
	return true;
}

static bool mdrv_DPTx_TrainingChangeMode(struct dp_cts_auto_req *mtk_dp)
{
	mhal_DPTx_PHYD_Reset(mtk_dp);
	mhal_DPTx_ResetSwingtPreEmphasis(mtk_dp);
	mhal_DPTx_SSCOnOffSetting(mtk_dp, mtk_dp->bSinkSSC_En);

	mdelay(2);
	return true;
}

void mhal_DPTx_SetTxRate(struct dp_cts_auto_req *mtk_dp, int Value)
{
	pr_info("%s\n", __func__);

	mtk_dp_autotest_write(mtk_dp, 0x2000, 0x00000001); // power off TPLL and Lane;
	/// Set gear : 0x0 : RBR, 0x1 : HBR, 0x2 : HBR2, 0x3 : HBR3
	switch (Value) {
	case 0x06:
		mtk_dp_autotest_write(mtk_dp,
			0x103C,
			0x00000000);
		break;
	case 0x0A:
		mtk_dp_autotest_write(mtk_dp,
			0x103C,
			0x00000001);
		break;
	case 0x14:
		mtk_dp_autotest_write(mtk_dp,
			0x103C,
			0x00000002);
		break;
	case 0x1E:
		mtk_dp_autotest_write(mtk_dp,
			0x103C,
			0x00000003);
		break;
	default:
		break;
	}

	mtk_dp_autotest_write(mtk_dp,
		0x2000,
		0x00000003); // power on BandGap, TPLL and Lane;
}

void mhal_DPTx_SetScramble(struct dp_cts_auto_req *mtk_dp, bool  bENABLE)
{
	if (bENABLE)
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_TRANS_P0_3404,
			BIT(0),
			BIT(0)); //[0]dp tx transmitter scramble enable
	else
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_TRANS_P0_3404,
			0,
			BIT(0)); //[0]dp tx transmitter scramble enable
}

static bool mdrv_DPTx_TrainingCheckSwingPre(struct dp_cts_auto_req *mtk_dp,
	u8 ubTargetLaneCount, u8 *ubDPCP202_x, u8 *ubDPCP_Buffer1)
{
	u8 ubSwingValue;
	u8 ubPreemphasis;

	if (ubTargetLaneCount >= 0x1) { //lane0
		ubSwingValue = (ubDPCP202_x[0x4]&0x3);
		ubPreemphasis = ((ubDPCP202_x[0x4]&0x0C)>>2);
		//Adjust the swing and pre-emphasis
		mhal_DPTx_SetSwingtPreEmphasis(mtk_dp, DPTx_LANE0,
			ubSwingValue, ubPreemphasis);
		//Adjust the swing and pre-emphasis done, notify Sink Side
		ubDPCP_Buffer1[0x0] = ubSwingValue | (ubPreemphasis << 3);
		if (ubSwingValue == DPTx_SWING3) { //MAX_SWING_REACHED
			ubDPCP_Buffer1[0x0] |= BIT(2);
		}
		//MAX_PRE-EMPHASIS_REACHED
		if (ubPreemphasis == DPTx_PREEMPHASIS3)
			ubDPCP_Buffer1[0x0] |= BIT(5);

	}

	if (ubTargetLaneCount >= 0x2) { //lane1
		ubSwingValue = (ubDPCP202_x[0x4]&0x30) >> 4;
		ubPreemphasis = ((ubDPCP202_x[0x4]&0xC0)>>6);
		//Adjust the swing and pre-emphasis
		mhal_DPTx_SetSwingtPreEmphasis(mtk_dp, DPTx_LANE1,
			ubSwingValue, ubPreemphasis);
		//Adjust the swing and pre-emphasis done, notify Sink Side
		ubDPCP_Buffer1[0x1] = ubSwingValue | (ubPreemphasis << 3);
		if (ubSwingValue == DPTx_SWING3) { //MAX_SWING_REACHED
			ubDPCP_Buffer1[0x1] |= BIT(2);
		}
		//MAX_PRE-EMPHASIS_REACHED
		if (ubPreemphasis == DPTx_PREEMPHASIS3)
			ubDPCP_Buffer1[0x1] |= BIT(5);

	}

	if (ubTargetLaneCount == 0x4) { //lane 2,3
		ubSwingValue = (ubDPCP202_x[0x5]&0x3);
		ubPreemphasis = ((ubDPCP202_x[0x5]&0x0C)>>2);

		//Adjust the swing and pre-emphasis
		mhal_DPTx_SetSwingtPreEmphasis(mtk_dp, DPTx_LANE2,
			(ubDPCP202_x[0x5]&0x3), ((ubDPCP202_x[0x5]&0x0C)>>2));
		//Adjust the swing and pre-emphasis done, notify Sink Side
		ubDPCP_Buffer1[0x2] = ubSwingValue | (ubPreemphasis << 3);
		if (ubSwingValue == DPTx_SWING3) { //MAX_SWING_REACHED
			ubDPCP_Buffer1[0x2] |= BIT(2);
		}
		//MAX_PRE-EMPHASIS_REACHED
		if (ubPreemphasis == DPTx_PREEMPHASIS3)
			ubDPCP_Buffer1[0x2] |= BIT(5);


		ubSwingValue = (ubDPCP202_x[0x5]&0x30) >> 4;
		ubPreemphasis = ((ubDPCP202_x[0x5]&0xC0)>>6);

		//Adjust the swing and pre-emphasis
		mhal_DPTx_SetSwingtPreEmphasis(mtk_dp, DPTx_LANE3,
			((ubDPCP202_x[0x5]&0x30)>>4),
			((ubDPCP202_x[0x5]&0xC0)>>6));
		//Adjust the swing and pre-emphasis done, notify Sink Side
		ubDPCP_Buffer1[0x3] = ubSwingValue | (ubPreemphasis << 3);
		if (ubSwingValue == DPTx_SWING3) { //MAX_SWING_REACHED
			ubDPCP_Buffer1[0x3] |= BIT(2);
		}
		//MAX_PRE-EMPHASIS_REACHED
		if (ubPreemphasis == DPTx_PREEMPHASIS3)
			ubDPCP_Buffer1[0x3] |= BIT(5);
	}

	//Wait signal stable enough
	mdelay(2);
	return true;
}

void mhal_DPTx_SetEF_Mode(struct dp_cts_auto_req *mtk_dp, bool  bENABLE)
{
	if (bENABLE)//[4] REG_enhanced_frame_mode [1 : 0]mtk_dp, REG_lane_num
		mtk_dp_autotest_update_bits(mtk_dp,
			MTK_DP_ENC0_P0_3000,
			BIT(4),
			BIT(4));
	else //[4]mtk_dp, REG_enhanced_frame_mode [1 : 0]mtk_dp, REG_lane_num
		mtk_dp_autotest_update_bits(mtk_dp,
		MTK_DP_ENC0_P0_3000,
		0,
		BIT(4));

}

static int mdrv_DPTx_TrainingFlow(struct dp_cts_auto_req *mtk_dp, u8 ubLaneRate, u8 ubLaneCount)
{
	u8  ubTempValue[0x6];
	u8  ubTargetLinkRate = ubLaneRate;
	u8  ubTargetLaneCount = ubLaneCount;
	u8  ubDPCP_Buffer1[0x4];
	u8  bPassTPS1 = false;
	u8  bPassTPS2_3 = false;
	u8  ubTrainRetryTimes;
	u8  ubStatusControl;
	u8  ubIterationCount;
	u8  ubDPCD206;

	memset(ubTempValue, 0x0, sizeof(ubTempValue));
	memset(ubDPCP_Buffer1, 0x0, sizeof(ubDPCP_Buffer1));

	pr_info("training on ubLaneRate = 0x%x, ubLaneCount = 0x%x\n", ubLaneRate, ubLaneCount);

	drm_dp_dpcd_read(mtk_dp->aux, DPCD_00600, ubTempValue, 0x1);
	if (ubTempValue[0] != 0x01) {
		ubTempValue[0] = 0x01;
		drm_dp_dpcd_write(mtk_dp->aux, DPCD_00600, ubTempValue, 0x1);
		mdelay(1);
	}

	ubTempValue[0] = ubTargetLinkRate;
	ubTempValue[1] = ubTargetLaneCount | DPTX_AUX_SET_ENAHNCED_FRAME;
	drm_dp_dpcd_write(mtk_dp->aux, DPCD_00100, ubTempValue, 0x2);

	if (mtk_dp->bSinkSSC_En) {
		ubTempValue[0x0] = 0x10;
		drm_dp_dpcd_write(mtk_dp->aux, DPCD_00107, ubTempValue, 0x1);
	}

	ubTrainRetryTimes = 0x0;
	ubStatusControl = 0x0;
	ubIterationCount = 0x1;
	ubDPCD206 = 0xFF;

	mhal_DPTx_SetTxLane(mtk_dp, ubTargetLaneCount/2);
	mhal_DPTx_SetTxRate(mtk_dp, ubTargetLinkRate);

	do {
		ubTrainRetryTimes++;

		if (mtk_dp->training_state < DPTX_NTSTATE_TRAINING)
			return DPTX_TRANING_STATE_CHANGE;

		if (!bPassTPS1)	{
			pr_info("CR Training START\n");
			mhal_DPTx_SetScramble(mtk_dp, false);

			if (ubStatusControl == 0x0)	{
				mhal_DPTx_SetTxTrainingPattern(mtk_dp, BIT(4));
				ubStatusControl = 0x1;
				ubTempValue[0] = 0x21;
				drm_dp_dpcd_write(mtk_dp->aux, DPCD_00102,
					ubTempValue, 0x1);
				drm_dp_dpcd_read(mtk_dp->aux, DPCD_00206,
					(ubTempValue+4), 0x2);
				ubIterationCount++;

				mdrv_DPTx_TrainingCheckSwingPre(mtk_dp,
					ubTargetLaneCount, ubTempValue,
					ubDPCP_Buffer1);
			}
			drm_dp_dpcd_write(mtk_dp->aux, DPCD_00103,
				ubDPCP_Buffer1, ubTargetLaneCount);

			drm_dp_link_train_clock_recovery_delay(mtk_dp->aux,
				mtk_dp->rx_cap);
			drm_dp_dpcd_read(mtk_dp->aux, DPCD_00202,
				ubTempValue, 0x6);

			if (drm_dp_clock_recovery_ok(ubTempValue,
				ubTargetLaneCount)) {
				pr_info("CR Training Success\n");
				mtk_dp->cr_done = true;
				bPassTPS1 = true;
				ubTrainRetryTimes = 0x0;
				ubIterationCount = 0x1;
			} else {
				//request swing & emp is the same eith last time
				if (ubDPCD206 == ubTempValue[0x4]) {
					ubIterationCount++;
					if (ubDPCD206&0x3)
						ubIterationCount =
						DPTX_TRAIN_MAX_ITERATION;
				} else {
					ubDPCD206 = ubTempValue[0x4];
				}

				pr_info("CR Training Fail\n");
			}
		} else if (bPassTPS1 && !bPassTPS2_3) {
			pr_info("EQ Training START\n");
			if (ubStatusControl == 0x1) {
				if (mtk_dp->bTPS4) {
					mhal_DPTx_SetTxTrainingPattern(mtk_dp,
						BIT(7));
					pr_info("LT TPS4\n");
				} else if (mtk_dp->bTPS3) {
					mhal_DPTx_SetTxTrainingPattern(mtk_dp,
						BIT(6));
					pr_info("LT TP3\n");
				} else {
					mhal_DPTx_SetTxTrainingPattern(mtk_dp,
						BIT(5));
					pr_info("LT TPS2\n");
				}

				if (mtk_dp->bTPS4) {
					ubTempValue[0] = 0x07;
					drm_dp_dpcd_write(mtk_dp->aux,
						DPCD_00102, ubTempValue, 0x1);
				} else if (mtk_dp->bTPS3) {
					ubTempValue[0] = 0x23;
					drm_dp_dpcd_write(mtk_dp->aux,
						DPCD_00102, ubTempValue, 0x1);
				} else {
					ubTempValue[0] = 0x22;
					drm_dp_dpcd_write(mtk_dp->aux,
						DPCD_00102, ubTempValue, 0x1);
				}

				ubStatusControl = 0x2;
				drm_dp_dpcd_read(mtk_dp->aux, DPCD_00206,
					(ubTempValue+4), 0x2);

				ubIterationCount++;
				mdrv_DPTx_TrainingCheckSwingPre(mtk_dp,
					ubTargetLaneCount, ubTempValue,
					ubDPCP_Buffer1);
			}

			drm_dp_dpcd_write(mtk_dp->aux, DPCD_00103,
				ubDPCP_Buffer1, ubTargetLaneCount);
			drm_dp_link_train_channel_eq_delay(mtk_dp->aux,
				mtk_dp->rx_cap);

			drm_dp_dpcd_read(mtk_dp->aux, DPCD_00202,
				ubTempValue, 0x6);

			if (!drm_dp_clock_recovery_ok(ubTempValue,
				ubTargetLaneCount)) {
				mtk_dp->cr_done = false;
				mtk_dp->eq_done = false;
				break;
			}

			if (drm_dp_channel_eq_ok(ubTempValue,
				ubTargetLaneCount)) {
				mtk_dp->eq_done = true;
				bPassTPS2_3 = true;
				pr_info("EQ Training Success\n");
				break;
			}
			pr_info("EQ Training Fail\n");

			if (ubDPCD206 == ubTempValue[0x4])
				ubIterationCount++;
			else
				ubDPCD206 = ubTempValue[0x4];
		}

		mdrv_DPTx_TrainingCheckSwingPre(mtk_dp, ubTargetLaneCount,
			ubTempValue, ubDPCP_Buffer1);
		pr_info("ubTrainRetryTimes = %d, ubIterationCount = %d\n",
			ubTrainRetryTimes, ubIterationCount);

	} while ((ubTrainRetryTimes < DPTX_TRAIN_RETRY_LIMIT) &&
		(ubIterationCount < DPTX_TRAIN_MAX_ITERATION));

	ubTempValue[0] = 0x0;
	drm_dp_dpcd_write(mtk_dp->aux, DPCD_00102, ubTempValue, 0x1);
	mhal_DPTx_SetTxTrainingPattern(mtk_dp, 0);

	if (bPassTPS2_3) {
		mtk_dp->ubLinkRate = ubTargetLinkRate;
		mtk_dp->ubLinkLaneCount = ubTargetLaneCount;

		mhal_DPTx_SetScramble(mtk_dp, true);

		ubTempValue[0] = ubTargetLaneCount
			| DPTX_AUX_SET_ENAHNCED_FRAME;
		drm_dp_dpcd_write(mtk_dp->aux, DPCD_00101, ubTempValue, 0x1);
		mhal_DPTx_SetEF_Mode(mtk_dp, ENABLE_DPTX_EF_MODE);

		pr_info("Link Training PASS\n");
		return DPTX_NOERR;
	}

	pr_info("Link Training Fail\n");
	return DPTX_TRANING_FAIL;
}

bool mhal_DPTx_GetHPDPinLevel(struct dp_cts_auto_req *mtk_dp)
{
	bool ret = (mtk_dp_autotest_read(mtk_dp, MTK_DP_TRANS_P0_3414) & BIT(2)) ? 1 : 0;

	pr_info("%s hpd %d\n", __func__, ret);

	return ret;
}

int mdrv_DPTx_SetTrainingStart(struct dp_cts_auto_req *mtk_dp)
{
	u8 ret = DPTX_NOERR;
	u8 ubLaneCount;
	u8 ubLinkRate;
	u8 ubTemp[16];
	u8 ubTrainTimeLimits;
#if !ENABLE_DPTX_FIX_LRLC
	u8 maxLinkRate;
#endif

	if (!mhal_DPTx_GetHPDPinLevel(mtk_dp)) {
		pr_info("Start Training Abort!=> HPD low !\n");

		ubTrainTimeLimits = 6;
		while (ubTrainTimeLimits > 6) {
			if (mhal_DPTx_GetHPDPinLevel(mtk_dp))
				break;

			ubTrainTimeLimits--;
			mdelay(1);
		}

		if (ubTrainTimeLimits == 0)	{
			mtk_dp->training_state = DPTX_NTSTATE_DPIDLE;
			return DPTX_PLUG_OUT;
		}
	}

	if (!mtk_dp->bDPTxAutoTest_EN) {
		ubTemp[0] = 0x1;
		drm_dp_dpcd_write(mtk_dp->aux, DPCD_00600, ubTemp, 0x1);

		ubLinkRate = mtk_dp->rx_cap[1];
		ubLaneCount = mtk_dp->rx_cap[2] & 0x1F;
		pr_info("RX support ubLinkRate = 0x%x,ubLaneCount = %x",
			ubLinkRate, ubLaneCount);

#if !ENABLE_DPTX_FIX_LRLC
		mtk_dp->ubLinkRate =
			(ubLinkRate >= mtk_dp->ubSysMaxLinkRate) ?
			mtk_dp->ubSysMaxLinkRate : ubLinkRate;
		mtk_dp->ubLinkLaneCount =
			(ubLaneCount >= MAX_LANECOUNT) ?
			MAX_LANECOUNT : ubLaneCount;
#endif
		if (mtk_dp->bSinkEXTCAP_En)
			drm_dp_dpcd_read(mtk_dp->aux, DPCD_02002, ubTemp, 0x1);
		else
			drm_dp_dpcd_read(mtk_dp->aux, DPCD_00200, ubTemp, 0x1);

		if ((ubTemp[0x0] & 0xBF) != 0) {
			mtk_dp->ubSinkCountNum = ubTemp[0x0]&0xBF;
			pr_info("ExtSink Count = %d\n",
				mtk_dp->ubSinkCountNum);
		}
	}

	ubLinkRate = mtk_dp->ubLinkRate;
	ubLaneCount = mtk_dp->ubLinkLaneCount;

	switch (ubLinkRate) {
	case DP_LINKRATE_RBR:
	case DP_LINKRATE_HBR:
	case DP_LINKRATE_HBR2:
	case DP_LINKRATE_HBR25:
	case DP_LINKRATE_HBR3:
		break;
	default:
		mtk_dp->ubLinkRate = DP_LINKRATE_HBR3;
		break;
	};

#if !ENABLE_DPTX_FIX_LRLC
	maxLinkRate = ubLinkRate;
	ubTrainTimeLimits = 0x6;
#endif
	do {
		pr_info("LinkRate:0x%x, LaneCount:%x", ubLinkRate, ubLaneCount);

		mtk_dp->cr_done = false;
		mtk_dp->eq_done = false;

		mdrv_DPTx_TrainingChangeMode(mtk_dp);
		ret = mdrv_DPTx_TrainingFlow(mtk_dp, ubLinkRate, ubLaneCount);
		if (ret == DPTX_PLUG_OUT || ret == DPTX_TRANING_STATE_CHANGE)
			return ret;

		if (!mtk_dp->cr_done) {
#if !ENABLE_DPTX_FIX_LRLC
			switch (ubLinkRate) {
			case DP_LINKRATE_RBR:
				ubLaneCount = ubLaneCount/2;
				ubLinkRate = maxLinkRate;
				if (ubLaneCount == 0x0) {
					mtk_dp->training_state
						= DPTX_NTSTATE_DPIDLE;
					return DPTX_TRANING_FAIL;
				}
				break;
			case DP_LINKRATE_HBR:
				ubLinkRate = DP_LINKRATE_RBR;
				break;
			case DP_LINKRATE_HBR2:
				ubLinkRate = DP_LINKRATE_HBR;
				break;
			case DP_LINKRATE_HBR3:
				ubLinkRate = DP_LINKRATE_HBR2;
				break;
			default:
				return DPTX_TRANING_FAIL;
			};
#endif
			ubTrainTimeLimits--;
		} else if (!mtk_dp->eq_done) {
#if !ENABLE_DPTX_FIX_LRLC
			if (ubLaneCount == DP_LANECOUNT_4)
				ubLaneCount = DP_LANECOUNT_2;
			else if (ubLaneCount == DP_LANECOUNT_2)
				ubLaneCount = DP_LANECOUNT_1;
			else
				return DPTX_TRANING_FAIL;
#endif
			ubTrainTimeLimits--;
		} else
			return DPTX_NOERR;

	} while (ubTrainTimeLimits > 0);

	return DPTX_TRANING_FAIL;
}

bool mdrv_DPTx_PHY_AutoTest(struct dp_cts_auto_req *mtk_dp, u8 ubDPCD_201)
{
	bool bAutoTestIRQ = false;
	u8 ubDPCD_218 = 0x0;
	u8 ubTempBuffer[0x10];
	u8 ubDPCD_248;
	u16 usSYMERRCNT_N;             // for sym Error Count
	// for  1.sym Error Count (DPCD0210-0217)  / 2.PHY 80b(DPCD_0250-0259)
	u8 ubDPCDRDBUF[10];
	u8 ubTEST_LINK_RATE;   // DPCD_219
	u8 ubTEST_LANE_COUNT;  // DPCD_220

	pr_notice("xinlei: %s enter", __func__);
	memset(ubTempBuffer, 0x0, sizeof(ubTempBuffer));
	pr_info("PHY_AutoTest Start\n");
	pr_info("DPCD 201 = 0x%x\n", ubDPCD_201);

	if (ubDPCD_201 & BIT(1)) {
		bAutoTestIRQ = true;
		drm_dp_dpcd_write(mtk_dp->aux, DPCD_00201, &ubDPCD_201, 0x1);
		usleep_range(1000, 2000);
		drm_dp_dpcd_read(mtk_dp->aux, DPCD_00218, &ubDPCD_218, 0x1);
		pr_info("DPCD 218 = 0x%x\n", ubDPCD_218);

		switch (ubDPCD_218 & 0xFF)	{
		case BIT(0)://TEST_LINK_TRAINING:
			pr_info("TEST_LINK_TRAINING\n");
			ubTempBuffer[0x0] = 0x01;
			drm_dp_dpcd_write(mtk_dp->aux, DPCD_00260,
				ubTempBuffer, 0x1);
			drm_dp_dpcd_read(mtk_dp->aux, DPCD_00219,
				&ubTEST_LINK_RATE, 0x1);
			drm_dp_dpcd_read(mtk_dp->aux, DPCD_00220,
				&ubTEST_LANE_COUNT, 0x1);
			mtk_dp->bDPTxAutoTest_EN = true;

			if ((ubTEST_LINK_RATE != 0x0) &&
				(ubTEST_LANE_COUNT != 0x0)) {
				mtk_dp->ubLinkRate
					= ubTEST_LINK_RATE;
				mtk_dp->ubLinkLaneCount =
					ubTEST_LANE_COUNT;
				ubTempBuffer[0x0] = 0x0;
				drm_dp_dpcd_write(mtk_dp->aux, DPCD_00102,
					ubTempBuffer, 0x1);
				ubTempBuffer[0x0] = 0x2;
				drm_dp_dpcd_write(mtk_dp->aux, DPCD_00600,
					ubTempBuffer, 0x1);
				mdrv_DPTx_SetTrainingStart(mtk_dp);
			}
			return true;
			break;

		case BIT(1): //TEST_VIDEO_PATTERN
			pr_info("TEST_PATTERN\n");
			mtk_dp->bDPTxAutoTest_EN = true;
			mdrv_DPTx_Video_PG_AutoTest(mtk_dp);
/*
 *			ubTempBuffer[0x0] = 0x01;
 *			drm_dp_dpcd_write(mtk_dp->aux, DPCD_00260,
 *				ubTempBuffer, 0x1);
 */
			return true;
			break;

		case (BIT(1) | BIT(5))://(TEST_VIDEO_PATTERN | TEST_AUDIO_PATTERN)
			pr_info("TEST VIDEO/AUDIO PATTERN\n");
			mtk_dp->bDPTxAutoTest_EN = true;
			mdrv_DPTx_Video_PG_AutoTest(mtk_dp);
			mdrv_DPTx_Audio_PG_AutoTest(mtk_dp);
			ubTempBuffer[0x0] = 0x01;
			drm_dp_dpcd_write(mtk_dp->aux, DPCD_00260,
				ubTempBuffer, 0x1);
			return true;

		case BIT(2): //TEST_EDID_READ
			pr_info("TEST_EDID_R\n");
			if (mtk_dp->edid)
				kfree(mtk_dp->edid);
			mtk_dp->edid = mtk_dp_handle_edid(mtk_dp);
			msleep(20);
			ubTempBuffer[0x0] = mtk_dp->edid->checksum;
			drm_dp_dpcd_write(mtk_dp->aux, DPCD_00261, ubTempBuffer, 0x1);
			ubTempBuffer[0x0] = 0x05;
			drm_dp_dpcd_write(mtk_dp->aux, DPCD_00260, ubTempBuffer, 0x1);
			return true;
			break;

		case BIT(3)://TEST_PHY_PATTERN
			pr_info("PHY_TEST_PATTERN");
			drm_dp_dpcd_read(mtk_dp->aux, 0x00248,
				&ubDPCD_248, 0x1);
			drm_dp_dpcd_read(mtk_dp->aux, 0x00220,
				&ubTEST_LANE_COUNT, 0x1);
			mdrv_DPTx_PHY_AdjustSwingPre(mtk_dp, ubTEST_LANE_COUNT);
			switch (ubDPCD_248&0x07) {
			case PATTERN_NONE:
				mdrv_DPTx_PHY_PatternSetting(mtk_dp,
					PATTERN_NONE, ubTEST_LANE_COUNT);
				ubTempBuffer[0x0] = 0x01;
				drm_dp_dpcd_write(mtk_dp->aux,
					DPCD_00260, ubTempBuffer, 0x1);
				break;
			case PATTERN_D10_2:
				mdrv_DPTx_PHY_PatternSetting(mtk_dp,
					PATTERN_D10_2, ubTEST_LANE_COUNT);
				usleep_range(2000, 3000);
				ubTempBuffer[0x0] = 0x01;
				drm_dp_dpcd_write(mtk_dp->aux, DPCD_00260,
					ubTempBuffer, 0x1);
				break;
			case PATTERN_SYMBOL_ERR:
				mdrv_DPTx_PHY_PatternSetting(mtk_dp,
					PATTERN_SYMBOL_ERR, ubTEST_LANE_COUNT);
				ubTempBuffer[0x0] = 0x01;
				drm_dp_dpcd_write(mtk_dp->aux, DPCD_00260,
					ubTempBuffer, 0x1);
				usSYMERRCNT_N = 0x0005;
				msleep(1000);
				drm_dp_dpcd_read(mtk_dp->aux, DPCD_00210,
					ubDPCDRDBUF, 8);
				break;
			case PATTERN_PRBS7:
				mdrv_DPTx_PHY_PatternSetting(mtk_dp,
					PATTERN_PRBS7, ubTEST_LANE_COUNT);
				ubTempBuffer[0x0] = 0x01;
				drm_dp_dpcd_write(mtk_dp->aux, DPCD_00260,
					ubTempBuffer, 0x1);
				msleep(1000);
				drm_dp_dpcd_read(mtk_dp->aux, DPCD_00210,
					ubDPCDRDBUF, 8);
				break;
			case PATTERN_80B:
				mdrv_DPTx_PHY_PatternSetting(mtk_dp,
					PATTERN_80B, ubTEST_LANE_COUNT);
				drm_dp_dpcd_read(mtk_dp->aux, DPCD_00250,
					ubDPCDRDBUF, 10);
				ubTempBuffer[0x0] = 0x01;
				drm_dp_dpcd_write(mtk_dp->aux, DPCD_00260,
					ubTempBuffer, 0x1);
				break;

			case PATTERN_HBR2_COM_EYE:
				mdrv_DPTx_PHY_PatternSetting(mtk_dp,
					PATTERN_HBR2_COM_EYE,
					ubTEST_LANE_COUNT);
				ubTempBuffer[0x0] = 0x01;
				drm_dp_dpcd_write(mtk_dp->aux, DPCD_00260,
					ubTempBuffer, 0x1);
				drm_dp_dpcd_read(mtk_dp->aux, DPCD_00210,
					ubDPCDRDBUF, 8);
				ubTempBuffer[0x0] = 0x01;
				drm_dp_dpcd_write(mtk_dp->aux, DPCD_00260,
					ubTempBuffer, 0x1);
				break;
			case CP2520_PATTERN3:
				mhal_DPTx_SetTxTrainingPattern(mtk_dp, BIT(7));
				mhal_DPTx_SetTxLane(mtk_dp,
					ubTEST_LANE_COUNT / 2);
				break;
			default:
				break;
			};
			break;

		default:
			pr_info("DPCD 218 Not support\n");
			return false;
		}
	} else {
		bAutoTestIRQ = false;
		return false;
	}

	usleep_range(1000, 2000);
	mdrv_DPTx_CheckSSC(mtk_dp);
	return true;
}

void mtk_dp_checksinkesi(struct dp_cts_auto_req *mtk_dp)
{
	u8 ubTempValue;
	u8 ubDPCD20x[6];
	u8 ubDPCD2002[2];
	u8 bTempBuffer[0x10];

	pr_notice("xinlei: %s", __func__);
	memset(ubDPCD20x, 0x0, sizeof(ubDPCD20x));
	memset(ubDPCD2002, 0x0, sizeof(ubDPCD2002));

	drm_dp_dpcd_read(mtk_dp->aux, DPCD_02002, ubDPCD2002, 0x2);
	drm_dp_dpcd_read(mtk_dp->aux, DPCD_00200, ubDPCD20x, 0x6);
	drm_dp_dpcd_read(mtk_dp->aux, DPCD_00000, bTempBuffer, 0x10);

	mtk_dp->bSinkEXTCAP_En = (bTempBuffer[0x0E]&BIT(7)) ?
		true : false;

	if (mtk_dp->bSinkEXTCAP_En) {
		drm_dp_dpcd_read(mtk_dp->aux, DPCD_02200, bTempBuffer, 0x10);
	}

	memcpy(mtk_dp->rx_cap, bTempBuffer, 0x10);
	mtk_dp->rx_cap[0xe] &= 0x7F;

	memcpy(mtk_dp->rx_cap, bTempBuffer, 0x10);

	pr_notice("xinlei: %s  ubDPCD20x[0x1] = 0x%x, ubDPCD2002[0x1] = 0x%x ", __func__, ubDPCD20x[0x1], ubDPCD2002[0x1]);
	if ((ubDPCD20x[0x1]&BIT(1)) || (ubDPCD2002[0x1]&BIT(1))) {
		if (!mdrv_DPTx_PHY_AutoTest(mtk_dp,
			ubDPCD20x[0x1] | ubDPCD2002[0x1])) {
			if (mtk_dp->training_state > DPTX_NTSTATE_TRAINING_PRE)
				mtk_dp->training_state
					= DPTX_NTSTATE_TRAINING_PRE;
		}
	}

	if (ubDPCD20x[0x1]&BIT(0)) { // not support, clrear it.
		ubTempValue = BIT(0);
		drm_dp_dpcd_write(mtk_dp->aux, DPCD_00201, &ubTempValue, 0x1);
	}
}
