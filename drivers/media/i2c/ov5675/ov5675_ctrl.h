
/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * A V4L2 driver for OmniVision OV5670 cameras.
 */


#ifndef __OV5675_CTRL_H__
#define __OV5675_CTRL_H__


//=======================================================

#define sizeof_u32(__struct_name__) (sizeof(__struct_name__) / sizeof(u32))
#define sizeof_u16(__struct_name__) (sizeof(__struct_name__) / sizeof(u16))

struct mtk_mbus_frame_desc_entry_csi2 {
	u8 channel;
	u8 data_type;
	u8 enable;
	u16 hsize;
	u16 vsize;
	u16 user_data_desc;
};

struct mtk_mbus_frame_desc_entry {
	//enum v4l2_mbus_frame_desc_flags flags;
	//u32 pixelcode;
	//u32 length;
	union {
		struct mtk_mbus_frame_desc_entry_csi2 csi2;
	} bus;
};
#define MTK_FRAME_DESC_ENTRY_MAX 8


enum mtk_mbus_frame_desc_type {
	MTK_MBUS_FRAME_DESC_TYPE_PLATFORM,
	MTK_MBUS_FRAME_DESC_TYPE_PARALLEL,
	MTK_MBUS_FRAME_DESC_TYPE_CCP2,
	MTK_MBUS_FRAME_DESC_TYPE_CSI2,
};

struct mtk_mbus_frame_desc {
	enum mtk_mbus_frame_desc_type type;
	struct mtk_mbus_frame_desc_entry entry[MTK_FRAME_DESC_ENTRY_MAX];
	unsigned short num_entries;
};

struct mtk_csi_param {
	__u8 dphy_trail;
	__u8 dphy_data_settle;
	__u8 dphy_clk_settle;
	__u8 cphy_settle;
};

struct mtk_sensor_static_param {
	__u32 scenario_id;
	__u32 fps;
	__u32 vblank;
	__u32 hblank;
	__u32 pixelrate;
	__u32 cust_pixelrate;
};

enum IMGSENSOR_STAGGER_EXPOSURE {
	IMGSENSOR_STAGGER_EXPOSURE_LE,
	IMGSENSOR_STAGGER_EXPOSURE_ME,
	IMGSENSOR_STAGGER_EXPOSURE_SE,
	IMGSENSOR_STAGGER_EXPOSURE_SSE,
	IMGSENSOR_STAGGER_EXPOSURE_SSSE,
	IMGSENSOR_STAGGER_EXPOSURE_CNT,
};

struct mtk_hdr_exposure {
	union {
		struct {
			__u32 le_exposure;
			__u32 me_exposure;
			__u32 se_exposure;
			__u32 sse_exposure;
			__u32 ssse_exposure;
		};

		__u32 arr[IMGSENSOR_STAGGER_EXPOSURE_CNT];
	};

};

struct mtk_hdr_gain {
	union {
		struct {
			__u32 le_gain;
			__u32 me_gain;
			__u32 se_gain;
			__u32 sse_gain;
			__u32 ssse_gain;
		};

		__u32 arr[IMGSENSOR_STAGGER_EXPOSURE_CNT];
	};

};

struct mtk_hdr_ae {
	struct mtk_hdr_exposure exposure;
	struct mtk_hdr_gain gain;
	__u32 actions;
	__u32 subsample_tags;
};

struct mtk_stagger_info {
	__u32 scenario_id;
	__u32 count;
	int order[IMGSENSOR_STAGGER_EXPOSURE_CNT];
};

enum VC_FEATURE {
  VC_NONE =0,
  VC_MIN_NUM,
  VC_RAW_DATA = VC_MIN_NUM,
  VC_RAW_DATA_MAX,

  VC_PDAF_MIN_NUM = VC_RAW_DATA_MAX,
  VC_PDAF_STATS = VC_PDAF_MIN_NUM,
  VC_PDAF_STATS_NE,
  VC_PDAF_STATS_ME,
  VC_PDAF_STATS_SE,
  VC_PDAF_STATS_PIX_1,
  VC_PDAF_STATS_PIX_2,
  VC_PDAF_STATS_NE_PIX_1 = VC_PDAF_STATS_PIX_1,
  VC_PDAF_STATS_NE_PIX_2 = VC_PDAF_STATS_PIX_2,
  VC_PDAF_STATS_ME_PIX_1,
  VC_PDAF_STATS_ME_PIX_2,
  VC_PDAF_STATS_SE_PIX_1,
  VC_PDAF_STATS_SE_PIX_2,
  VC_PDAF_MAX_NUM,

  VC_HDR_MIN_NUM = VC_PDAF_MAX_NUM,
  VC_HDR_MVHDR = VC_HDR_MIN_NUM,
  VC_HDR_MAX_NUM,

  VC_3HDR_MIN_NUM = VC_HDR_MAX_NUM,
  VC_3HDR_EMBEDDED = VC_3HDR_MIN_NUM,
  VC_3HDR_FLICKER,
  VC_3HDR_Y,
  VC_3HDR_AE,
  VC_3HDR_MAX_NUM,
  VC_STAGGER_MIN_NUM = VC_3HDR_MAX_NUM,
  VC_STAGGER_EMBEDDED = VC_STAGGER_MIN_NUM,
  VC_STAGGER_NE,//9
  VC_STAGGER_ME,//10
  VC_STAGGER_SE,//11
  VC_STAGGER_MAX_NUM,

  VC_YUV_MIN_NUM = VC_STAGGER_MAX_NUM,
  VC_YUV_Y = VC_YUV_MIN_NUM,
  VC_YUV_UV,
  VC_YUV_MAX_NUM,

  VC_RAW_EXT_MIN_NUM = VC_YUV_MAX_NUM,
  VC_RAW_W_DATA = VC_RAW_EXT_MIN_NUM,
  VC_RAW_PROCESSED_DATA,
  VC_RAW_EXT_MAX_NUM,

  VC_GENERAL_DATA_MIN_NUM = VC_RAW_EXT_MAX_NUM,
  VC_GENERAL_EMBEDDED = VC_GENERAL_DATA_MIN_NUM,
  VC_GENERAL_DATA_MAX_NUM,

  VC_MAX_NUM = VC_GENERAL_DATA_MAX_NUM,
};

struct mtk_test_pattern_data {
	__u32 Channel_R;
	__u32 Channel_Gr;
	__u32 Channel_Gb;
	__u32 Channel_B;
};

u64 to_pixel_rate(u32 f_index);
u64 to_pixels_per_line(u32 hts, u32 f_index);
int ext_ctrl(struct v4l2_ctrl *ctrl);

int ov5675_init_ext_controls(struct v4l2_ctrl_handler *ctrl_hdlr);

#endif

