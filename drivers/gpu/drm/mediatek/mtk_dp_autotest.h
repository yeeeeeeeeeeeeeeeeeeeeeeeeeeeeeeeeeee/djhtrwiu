#include "mtk_dp_reg.h"

#define PATTERN_NONE			0x0
#define PATTERN_D10_2			0x1
#define PATTERN_SYMBOL_ERR		0x2
#define PATTERN_PRBS7			0x3
#define PATTERN_80B			0x4
#define PATTERN_HBR2_COM_EYE		0x5
#define CP2520_PATTERN2                 0x6
#define CP2520_PATTERN3                 0x7

#define ENABLE_DPTX_EF_MODE		0x1
#if (ENABLE_DPTX_EF_MODE == 0x01)
#define DPTX_AUX_SET_ENAHNCED_FRAME	0x80
#else
#define DPTX_AUX_SET_ENAHNCED_FRAME	0x00
#endif
#define DPTX_TRAIN_RETRY_LIMIT		0x8
#define DPTX_TRAIN_MAX_ITERATION	0x5

#define MAX_LANECOUNT	DP_LANECOUNT_4

#define DPTX_TBC_SELBUF_CASE		2
#define DPTX_TBC_BUF_SIZE		DPTX_TBC_SELBUF_CASE
#if (DPTX_TBC_SELBUF_CASE == 2)
#define DPTX_TBC_BUF_ReadStartAdrThrd	0x08
#elif (DPTX_TBC_SELBUF_CASE == 1)
#define DPTX_TBC_BUF_ReadStartAdrThrd	0x10
#else
#define DPTX_TBC_BUF_ReadStartAdrThrd	0x1F
#endif

#define ENABLE_DPTX_FIX_LRLC		0

struct dp_cts_auto_dptx_timing {
	u16 Htt;
	u16 Hde;
	u16 Hbk;
	u16 Hfp;
	u16 Hsw;

	bool bHsp;
	u16 Hbp;
	u16 Vtt;
	u16 Vde;
	u16 Vbk;
	u16 Vfp;
	u16 Vsw;

	bool bVsp;
	u16 Vbp;
	u8 FrameRate;
	u32 PixRateKhz;
	int Video_ip_mode;
};

struct dp_cts_auto_req {
	struct drm_dp_aux *aux;
	struct regmap *regs;
	struct edid *edid;
	u8 rx_cap[16];
	u8 input_src;
	bool is_edp;
	int training_state;
	bool bDPTxAutoTest_EN;
	bool bSinkEXTCAP_En;
	u8 ubLinkRate;
	u8 ubLinkLaneCount;
	u8 ubSysMaxLinkRate;
	u8 ubSinkCountNum;
	bool bSinkSSC_En;
	bool cr_done;
	bool eq_done;
	bool bTPS3;
	bool bTPS4;
	unsigned int test_link_training;
	unsigned int test_pattern_req;
	unsigned int test_edid_read;
	unsigned int test_link_rate;	//06h:1.62Gbps, 0Ah:2.7Gbps
	unsigned int test_lane_count;
	//01h:color ramps,02h:black&white vertical,03h:color square
	unsigned int test_pattern;
	unsigned int test_h_total;
	unsigned int test_v_total;
	unsigned int test_h_start;
	unsigned int test_v_start;
	unsigned int test_hsync_width;
	unsigned int test_hsync_polarity;
	unsigned int test_vsync_width;
	unsigned int test_vsync_polarity;
	unsigned int test_h_width;
	unsigned int test_v_height;
	unsigned int test_sync_clk;
	unsigned int test_color_fmt;
	unsigned int test_dynamic_range;
	unsigned int test_YCbCr_coefficient;
	unsigned int test_bit_depth;
	unsigned int test_refresh_denominator;
	unsigned int test_interlaced;
	unsigned int test_refresh_rate_numerator;
	unsigned int test_aduio_channel_count;
	unsigned int test_aduio_samling_rate;
	struct dp_cts_auto_dptx_timing dp_cts_outbl;
};

enum DPTX_TRAINING_STATE {
	DPTX_NTSTATE_STARTUP		= 0x0,
	DPTX_NTSTATE_CHECKCAP		= 0x1,
	DPTX_NTSTATE_CHECKEDID		= 0x2,
	DPTX_NTSTATE_TRAINING_PRE	= 0x3,
	DPTX_NTSTATE_TRAINING		= 0x4,
	DPTX_NTSTATE_CHECKTIMING	= 0x5,
	DPTX_NTSTATE_NORMAL		= 0x6,
	DPTX_NTSTATE_POWERSAVE		= 0x7,
	DPTX_NTSTATE_DPIDLE		= 0x8,
	DPTX_NTSTATE_MAX,
};

enum DPTx_Return_Status {
	DPTX_NOERR			= 0,
	DPTX_PLUG_OUT			= 1,
	DPTX_TIMEOUT			= 2,
	DPTX_AUTH_FAIL			= 3,
	DPTX_EDID_FAIL			= 4,
	DPTX_TRANING_FAIL		= 5,
	DPTX_TRANING_STATE_CHANGE	= 6,
};

enum DPTx_LANE_NUM {
	DPTx_LANE0 = 0x0,
	DPTx_LANE1 = 0x1,
	DPTx_LANE2 = 0x2,
	DPTx_LANE3 = 0x3,
	DPTx_LANE_MAX,
};

enum DP_LANECOUNT {
	DP_LANECOUNT_1 = 0x1,
	DP_LANECOUNT_2 = 0x2,
	DP_LANECOUNT_4 = 0x4,
};

enum DPTx_LANE_Count {
	DPTx_LANE_0 = 0x0,
	DPTx_LANE_2 = 0x01,
	DPTx_LANE_4 = 0x02,
};

enum DP_VERSION {
	DP_VERSION_11 = 0x11,
	DP_VERSION_12 = 0x12,
	DP_VERSION_14 = 0x14,
	DP_VERSION_12_14 = 0x16,
	DP_VERSION_14_14 = 0x17,
	DP_VERSION_MAX,
};

enum DP_LINKRATE {
	DP_LINKRATE_RBR = 0x6,
	DP_LINKRATE_HBR = 0xA,
	DP_LINKRATE_HBR2 = 0x14,
	DP_LINKRATE_HBR25 = 0x19,
	DP_LINKRATE_HBR3 = 0x1E,
};

enum DPTx_SWING_NUM {
	DPTx_SWING0	= 0x00,
	DPTx_SWING1	= 0x01,
	DPTx_SWING2	= 0x02,
	DPTx_SWING3	= 0x03,
};

enum DPTx_PREEMPHASIS_NUM {
	DPTx_PREEMPHASIS0	= 0x00,
	DPTx_PREEMPHASIS1	= 0x01,
	DPTx_PREEMPHASIS2	= 0x02,
	DPTx_PREEMPHASIS3	= 0x03,
};

enum DPTx_PG_Sel {
	DPTx_PG_20bit	= 0,
	DPTx_PG_80bit	= 1,
	DPTx_PG_11bit	= 2,
	DPTx_PG_8bit	= 3,
	DPTx_PG_PRBS7	= 4,
};

#define  IEC_CH_STATUS_LEN 5
union DPRX_AUDIO_CHSTS {
	struct{
		u8 rev : 1;
		u8 ISLPCM : 1;
		u8 CopyRight : 1;
		u8 AdditionFormatInfo : 3;
		u8 ChannelStatusMode : 2;
		u8 CategoryCode;
		u8 SourceNumber : 4;
		u8 ChannelNumber : 4;
		u8 SamplingFreq : 4;
		u8 ClockAccuary : 2;
		u8 rev2 : 2;
		u8 WordLen : 4;
		u8 OriginalSamplingFreq : 4;
	} iec_ch_sts;

	u8 AUD_CH_STS[IEC_CH_STATUS_LEN];
};

enum DP_CTS_COLOR_FORMAT_TYPE {
	DP_CTS_COLOR_FORMAT_RGB_444     = 0,
	DP_CTS_COLOR_FORMAT_YUV_422     = 1,
	DP_CTS_COLOR_FORMAT_YUV_444     = 2,
	DP_CTS_COLOR_FORMAT_YUV_420     = 3,
	DP_CTS_COLOR_FORMAT_YONLY       = 4,
	DP_CTS_COLOR_FORMAT_RAW         = 5,
	DP_CTS_COLOR_FORMAT_RESERVED    = 6,
	DP_CTS_COLOR_FORMAT_DEFAULT     = DP_CTS_COLOR_FORMAT_RGB_444,
	DP_CTS_COLOR_FORMAT_UNKNOWN     = 15,
};

enum DP_CTS_COLOR_DEPTH_TYPE {
	DP_CTS_COLOR_DEPTH_6BIT       = 0,
	DP_CTS_COLOR_DEPTH_8BIT       = 1,
	DP_CTS_COLOR_DEPTH_10BIT      = 2,
	DP_CTS_COLOR_DEPTH_12BIT      = 3,
	DP_CTS_COLOR_DEPTH_16BIT      = 4,
	DP_CTS_COLOR_DEPTH_UNKNOWN    = 5,
};

enum AUDIO_FS {
	FS_22K = 0x0,
	FS_32K = 0x1,
	FS_44K = 0x2,
	FS_48K = 0x3,
	FS_88K = 0x4,
	FS_96K = 0x5,
	FS_176K = 0x6,
	FS_192K = 0x7,
	FS_MAX,
};

enum AUDIO_WORD_LEN {
	WL_16bit = 1,
	WL_20bit = 2,
	WL_24bit = 3,
	WL_MAX,
};

enum DPTX_VIDEO_MODE {
	DPTX_VIDEO_INTERLACE    = 0,
	DPTX_VIDEO_PROGRESSIVE  = 1,
};

enum DPTx_SDP_PKG_TYPE {
	DPTx_SDPTYP_NONE = 0x00,
	DPTx_SDPTYP_ACM  = 0x01,
	DPTx_SDPTYP_ISRC = 0x02,
	DPTx_SDPTYP_AVI  = 0x03,
	DPTx_SDPTYP_AUI  = 0x04,
	DPTx_SDPTYP_SPD  = 0x05,
	DPTx_SDPTYP_MPEG = 0x06,
	DPTx_SDPTYP_NTSC = 0x07,
	DPTx_SDPTYP_VSP  = 0x08,
	DPTx_SDPTYP_VSC  = 0x09,
	DPTx_SDPTYP_EXT  = 0x0A,
	DPTx_SDPTYP_PPS0 = 0x0B,
	DPTx_SDPTYP_PPS1 = 0x0C,
	DPTx_SDPTYP_PPS2 = 0x0D,
	DPTx_SDPTYP_PPS3 = 0x0E,
	DPTx_SDPTYP_DRM  = 0x10,
	DPTx_SDPTYP_MAX_NUM
};

enum DPTx_SDP_HB1_PKG_TYPE {
	DP_SPEC_SDPTYP_RESERVE	= 0x00,
	DP_SPEC_SDPTYP_AUDIO_TS	= 0x01,
	DP_SPEC_SDPTYP_AUDIO	= 0x02,
	DP_SPEC_SDPTYP_EXT	= 0x04,
	DP_SPEC_SDPTYP_ACM	= 0x05,
	DP_SPEC_SDPTYP_ISRC	= 0x06,
	DP_SPEC_SDPTYP_VSC	= 0x07,
	DP_SPEC_SDPTYP_CAMERA   = 0x08,
	DP_SPEC_SDPTYP_PPS      = 0x10,
	DP_SPEC_SDPTYP_EXT_VESA = 0x20,
	DP_SPEC_SDPTYP_EXT_CEA  = 0x21,
	DP_SPEC_SDPTYP_NON_AINFO = 0x80,
	DP_SPEC_SDPTYP_VS_INFO	= 0x81,
	DP_SPEC_SDPTYP_AVI_INFO	= 0x82,
	DP_SPEC_SDPTYP_SPD_INFO = 0x83,
	DP_SPEC_SDPTYP_AINFO    = 0x84,
	DP_SPEC_SDPTYP_MPG_INFO = 0x85,
	DP_SPEC_SDPTYP_NTSC_INFO = 0x86,
	DP_SPEC_SDPTYP_DRM_INFO = 0x87,
	DP_SPEC_SDPTYP_MAX_NUM
};

enum DPTx_SOURCE_TYPE {
	DPTX_SRC_DPINTF = 0,
	DPTX_SRC_PG	= 1,
};

#define DPCD_00000		0x00000
#define DPCD_00001		0x00001
#define DPCD_00002		0x00002
#define DPCD_00003		0x00003
#define DPCD_00004		0x00004
#define DPCD_00005		0x00005
#define DPCD_0000A		0x0000A
#define DPCD_0000E		0x0000E
#define DPCD_00021		0x00021
#define DPCD_00030		0x00030
#define DPCD_00060		0x00060
#define DPCD_00080		0x00080
#define DPCD_00090		0x00090
#define DPCD_00100		0x00100
#define DPCD_00101		0x00101
#define DPCD_00102		0x00102
#define DPCD_00103		0x00103
#define DPCD_00104		0x00104
#define DPCD_00105		0x00105
#define DPCD_00106		0x00106
#define DPCD_00107		0x00107
#define DPCD_00111		0x00111
#define DPCD_00120		0x00120
#define DPCD_00160		0x00160
#define DPCD_001A1		0x001A1
#define DPCD_001C0		0x001C0
#define DPCD_00200		0x00200
#define DPCD_00201		0x00201
#define DPCD_00202		0x00202
#define DPCD_00203		0x00203
#define DPCD_00204		0x00204
#define DPCD_00205		0x00205
#define DPCD_00206		0x00206
#define DPCD_00210		0x00210
#define DPCD_00218		0x00218
#define DPCD_00219		0x00219
#define DPCD_00220		0x00220
#define DPCD_00230		0x00230
#define DPCD_00250		0x00250
#define DPCD_00260		0x00260
#define DPCD_00261		0x00261
#define DPCD_00271		0x00271
#define DPCD_00280		0x00280
#define DPCD_00281		0x00281
#define DPCD_00282		0x00282
#define DPCD_002C0		0x002C0
#define DPCD_00600		0x00600
#define DPCD_01000		0x01000
#define DPCD_01200		0x01200
#define DPCD_01400		0x01400
#define DPCD_01600		0x01600
#define DPCD_02002		0x02002
#define DPCD_02003		0x02003
#define DPCD_0200C		0x0200C
#define DPCD_0200D		0x0200D
#define DPCD_0200E		0x0200E
#define DPCD_0200F		0x0200F
#define DPCD_02200		0x02200
#define DPCD_02201		0x02201
#define DPCD_02202		0x02202
#define DPCD_02203		0x02203
#define DPCD_02204		0x02204
#define DPCD_02205		0x02205
#define DPCD_02206		0x02206
#define DPCD_02207		0x02207
#define DPCD_02208		0x02208
#define DPCD_02209		0x02209
#define DPCD_0220A		0x0220A
#define DPCD_0220B		0x0220B
#define DPCD_0220C		0x0220C
#define DPCD_0220D		0x0220D
#define DPCD_0220E		0x0220E
#define DPCD_0220F		0x0220F
#define DPCD_02210		0x02210
#define DPCD_02211		0x02211
#define DPCD_68000		0x68000
#define DPCD_68005		0x68005
#define DPCD_68007		0x68007
#define DPCD_6800C		0x6800C
#define DPCD_68014		0x68014
#define DPCD_68018		0x68018
#define DPCD_6801C		0x6801C
#define DPCD_68020		0x68020
#define DPCD_68024		0x68024
#define DPCD_68028		0x68028
#define DPCD_68029		0x68029
#define DPCD_6802A		0x6802A
#define DPCD_6802C		0x6802C
#define DPCD_6803B		0x6803B
#define DPCD_6921D		0x6921D
#define DPCD_69000		0x69000
#define DPCD_69008		0x69008
#define DPCD_6900B		0x6900B
#define DPCD_69215		0x69215
#define DPCD_6921D		0x6921D
#define DPCD_69220		0x69220
#define DPCD_692A0		0x692A0
#define DPCD_692B0		0x692B0
#define DPCD_692C0		0x692C0
#define DPCD_692E0		0x692E0
#define DPCD_692F0		0x692F0
#define DPCD_692F8		0x692F8
#define DPCD_69318		0x69318
#define DPCD_69328		0x69328
#define DPCD_69330		0x69330
#define DPCD_69332		0x69332
#define DPCD_69335		0x69335
#define DPCD_69345		0x69345
#define DPCD_693E0		0x693E0
#define DPCD_693F0		0x693F0
#define DPCD_693F3		0x693F3
#define DPCD_693F5		0x693F5
#define DPCD_69473		0x69473
#define DPCD_69493		0x69493
#define DPCD_69494		0x69494
#define DPCD_69518		0x69518


#define MTK_DP_ENC0_P0_313C (ENC0_OFFSET + 0x13C)

#define MTK_DP_TRANS_P0_3428 (TRANS_OFFSET + 0x028)

#define MTK_DP_TRANS_P0_3440 (TRANS_OFFSET + 0x040)
#define MTK_DP_TRANS_P0_3444 (TRANS_OFFSET + 0x044)
#define MTK_DP_TRANS_P0_3448 (TRANS_OFFSET + 0x048)
#define MTK_DP_TRANS_P0_344C (TRANS_OFFSET + 0x04c)
#define MTK_DP_TRANS_P0_3450 (TRANS_OFFSET + 0x050)

#define MTK_DP_TRANS_P0_3478 (TRANS_OFFSET + 0x078)


#define HSW_SW_DP_ENCODER0_P0_FLDMASK                                   0x7fff
#define HSW_SW_DP_ENCODER0_P0_FLDMASK_POS                               0
#define HSW_SW_DP_ENCODER0_P0_FLDMASK_LEN                               15

#define HSP_SW_DP_ENCODER0_P0_FLDMASK                                   0x8000
#define HSP_SW_DP_ENCODER0_P0_FLDMASK_POS                               15
#define HSP_SW_DP_ENCODER0_P0_FLDMASK_LEN                               1

#define VSW_SW_DP_ENCODER0_P0_FLDMASK                                   0x7fff
#define VSW_SW_DP_ENCODER0_P0_FLDMASK_POS                               0
#define VSW_SW_DP_ENCODER0_P0_FLDMASK_LEN                               15

#define VSP_SW_DP_ENCODER0_P0_FLDMASK                                   0x8000
#define VSP_SW_DP_ENCODER0_P0_FLDMASK_POS                               15
#define VSP_SW_DP_ENCODER0_P0_FLDMASK_LEN                               1
#define VBID_AUDIO_MUTE_FLAG_SW_DP_ENCODER0_P0_FLDMASK                  0x800
#define VBID_AUDIO_MUTE_SW_DP_ENCODER0_P0_FLDMASK_POS                   11
#define VBID_AUDIO_MUTE_FLAG_SEL_DP_ENCODER0_P0_FLDMASK                 0x1000
#define VBID_AUDIO_MUTE_SEL_DP_ENCODER0_P0_FLDMASK_POS                  12
#define AU_EN_DP_ENCODER0_P0_FLDMASK                                      0x40
#define AU_EN_DP_ENCODER0_P0_FLDMASK_POS                                  6

#define DP_TX0_VOLT_SWING_FLDMASK                                         0x3
#define DP_TX0_VOLT_SWING_FLDMASK_POS                                     0
#define DP_TX0_VOLT_SWING_FLDMASK_LEN                                     2

#define DP_TX0_PRE_EMPH_FLDMASK                                           0xc
#define DP_TX0_PRE_EMPH_FLDMASK_POS                                       2
#define DP_TX0_PRE_EMPH_FLDMASK_LEN                                       2

#define DP_TX0_DATAK_FLDMASK                                              0xf0
#define DP_TX0_DATAK_FLDMASK_POS                                          4
#define DP_TX0_DATAK_FLDMASK_LEN                                          4

#define DP_TX1_VOLT_SWING_FLDMASK                                         0x300
#define DP_TX1_VOLT_SWING_FLDMASK_POS                                     8
#define DP_TX1_VOLT_SWING_FLDMASK_LEN                                     2

#define DP_TX1_PRE_EMPH_FLDMASK                                           0xc00
#define DP_TX1_PRE_EMPH_FLDMASK_POS                                       10
#define DP_TX1_PRE_EMPH_FLDMASK_LEN                                       2

#define DP_TX1_DATAK_FLDMASK                                              0xf000
#define DP_TX1_DATAK_FLDMASK_POS                                          12
#define DP_TX1_DATAK_FLDMASK_LEN                                          4

#define DP_TX2_VOLT_SWING_FLDMASK                              0x30000
#define DP_TX2_VOLT_SWING_FLDMASK_POS                          16
#define DP_TX2_VOLT_SWING_FLDMASK_LEN                          2

#define DP_TX2_PRE_EMPH_FLDMASK                                0xc0000
#define DP_TX2_PRE_EMPH_FLDMASK_POS                            18
#define DP_TX2_PRE_EMPH_FLDMASK_LEN                            2

#define DP_TX2_DATAK_FLDMASK                                   0xf00000
#define DP_TX2_DATAK_FLDMASK_POS                               20
#define DP_TX2_DATAK_FLDMASK_LEN                               4

#define DP_TX3_VOLT_SWING_FLDMASK                              0x3000000
#define DP_TX3_VOLT_SWING_FLDMASK_POS                          24
#define DP_TX3_VOLT_SWING_FLDMASK_LEN                          2

#define DP_TX3_PRE_EMPH_FLDMASK                                0xc000000
#define DP_TX3_PRE_EMPH_FLDMASK_POS                            26
#define DP_TX3_PRE_EMPH_FLDMASK_LEN                            2

#define DP_TX3_DATAK_FLDMASK                                   0xf0000000L
#define DP_TX3_DATAK_FLDMASK_POS                               28
#define DP_TX3_DATAK_FLDMASK_LEN                               4

#define POST_MISC_PN_SWAP_EN_LANE0_DP_TRANS_P0_FLDMASK                    0x10
#define POST_MISC_PN_SWAP_EN_LANE0_DP_TRANS_P0_FLDMASK_POS                4
#define POST_MISC_PN_SWAP_EN_LANE0_DP_TRANS_P0_FLDMASK_LEN                1

#define POST_MISC_PN_SWAP_EN_LANE1_DP_TRANS_P0_FLDMASK                    0x20
#define POST_MISC_PN_SWAP_EN_LANE1_DP_TRANS_P0_FLDMASK_POS                5
#define POST_MISC_PN_SWAP_EN_LANE1_DP_TRANS_P0_FLDMASK_LEN                1

#define POST_MISC_PN_SWAP_EN_LANE2_DP_TRANS_P0_FLDMASK                    0x40
#define POST_MISC_PN_SWAP_EN_LANE2_DP_TRANS_P0_FLDMASK_POS                6
#define POST_MISC_PN_SWAP_EN_LANE2_DP_TRANS_P0_FLDMASK_LEN                1

#define POST_MISC_PN_SWAP_EN_LANE3_DP_TRANS_P0_FLDMASK                    0x80
#define POST_MISC_PN_SWAP_EN_LANE3_DP_TRANS_P0_FLDMASK_POS                7
#define POST_MISC_PN_SWAP_EN_LANE3_DP_TRANS_P0_FLDMASK_LEN                1

extern void mtk_dp_checksinkesi(struct dp_cts_auto_req *mtk_dp);
