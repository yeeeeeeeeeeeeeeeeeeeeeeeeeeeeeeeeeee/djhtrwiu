/*****************************************************************************
	File:
		vpu_type.h
	Description:
		type definition
	Author:
		Jian Huan
		2010-12-8 16:48:32
******************************************************************************/
#ifndef _VPU_TYPE_H
#define _VPU_TYPE_H

#define RK_U8		unsigned char
#define RK_U16		unsigned short
#define RK_U32		unsigned int
#define RK_U64		unsigned long long int

#define RK_S8		signed char
#define RK_S16		signed short
#define RK_S32		signed int
#define RK_S64		signed long long int

#define VOID		void

/* _hardware decoder configuration description */
struct vpu_dec_conf {
	/* maximum video decoding width supported */
	unsigned long max_dec_pic_width;
	/* maximum output width of post-processor */
	unsigned long max_pp_out_pic_width;
	/* HW supports h.264 */
	unsigned long h264_support;
	/* HW supports JPEG */
	unsigned long jpeg_support;
	/* HW supports MPEG-4 */
	unsigned long mpeg4_support;
	/* HW supports custom MPEG-4 features */
	unsigned long custom_mpeg4_support;
	unsigned long vc1_support;	/* HW supports VC-1 _simple */
	unsigned long mpeg2_support;	/* HW supports MPEG-2 */
	unsigned long pp_support;	/* HW supports post-processor */
	/* HW post-processor functions bitmask */
	unsigned long pp_config;
	/* HW supports _sorenson _spark */
	unsigned long sorenson_spark_support;
	/* HW supports reference picture buffering */
	unsigned long ref_buf_support;
	unsigned long vp6_support;	/* HW supports VP6 */
	unsigned long vp7_support;	/* HW supports VP7 */
	unsigned long vp8_support;	/* HW supports VP8 */
	unsigned long avs_support;	/* HW supports AVS */
	unsigned long jpege_support;	/* HW supports JPEG extensions */
	unsigned long rv_support;	/* HW supports REAL */
	unsigned long mvc_support;	/* HW supports H264 MVC extension */
	int regs_len;
};

/* _hardware encoder configuration description */

struct vpu_hw_enc_config_t {
	/* maximum supported width for video encoding (not JPEG) */
	unsigned long max_encoded_width;
	unsigned long h264_enabled;	/* HW supports H.264 */
	unsigned long jpeg_enabled;	/* HW supports JPEG */
	unsigned long mpeg4_enabled;	/* HW supports MPEG-4 */
	unsigned long vs_enabled;	/* HW supports video stabilization */
	unsigned long rgb_enabled;	/* HW supports RGB input */
	unsigned long reg_size;
	unsigned long reserv[2];	/* reverved */
};

struct vpu_hw_cfg_req_t {
	unsigned long *cfg;
	unsigned long size;
};

struct vpu_hw_fuse_status_t {
	RK_U32 h264_support_fuse;	/* HW supports h.264 */
	RK_U32 mpeg4_support_fuse;	/* HW supports MPEG-4 */
	RK_U32 mpeg2_support_fuse;	/* HW supports MPEG-2 */
	/* HW supports _sorenson _spark */
	RK_U32 sorenson_spark_support_fuse;
	RK_U32 jpeg_support_fuse;	/* HW supports JPEG */
	RK_U32 vp6_support_fuse;	/* HW supports VP6 */
	RK_U32 vp7_support_fuse;	/* HW supports VP6 */
	/* HW supports VP6 */
	RK_U32 vp8_support_fuse;
	/* HW supports VC-1 _simple */
	RK_U32 vc1_support_fuse;
	/* HW supports _progressive JPEG */
	RK_U32 jpeg_prog_support_fuse;
	/* HW supports post-processor */
	RK_U32 pp_support_fuse;
	/* HW post-processor functions bitmask */
	RK_U32 pp_config_fuse;
	/* _maximum video decoding width supported  */
	RK_U32 max_dec_pic_width_fuse;
	/* _maximum output width of _post-_processor */
	RK_U32 max_pp_out_pic_width_fuse;
	/* HW supports reference picture buffering */
	RK_U32 ref_buf_support_fuse;
	/* one of the AVS values defined above */
	RK_U32 avs_support_fuse;
	/* one of the REAL values defined above */
	RK_U32 rv_support_fuse;
	RK_U32 mvc_support_fuse;
	/* _fuse for custom MPEG-4 */
	RK_U32 custom_mpeg4_support_fuse;
};

enum VPU_CMD_TYPE {
	/* common command */
	VPU_CMD_REGISTER,
	VPU_CMD_REGISTER_ACK_OK,
	VPU_CMD_REGISTER_ACK_FAIL,
	VPU_CMD_UNREGISTER,

	VPU_SEND_CONFIG,
	/* send the configures success, and hw reset */
	VPU_SEND_CONFIG_ACK_OK,
	/* send the configures failed, hw return a error and reset */
	VPU_SEND_CONFIG_ACK_FAIL,

	VPU_GET_HW_INFO,
	VPU_GET_HW_INFO_ACK_OK,
	VPU_GET_HW_INFO_ACK_FAIL,

	VPU_CMD_BUTT,
};

struct vpu_req {
	RK_U32 *req;
	RK_U32 size;
};

enum VPU_CLIENT_TYPE {
	VPU_ENC = 0x0,
	VPU_DEC = 0x1,
	VPU_PP = 0x2,
	VPU_DEC_PP = 0x3,
	VPU_TYPE_BUTT,
};

enum VPU_ENC_PIC_TYPE {
	VPU_ENC_YUV420_PLANAR = 0,	/* YYYY... UUUU... VVVV */
	VPU_ENC_YUV420_SEMIPLANAR = 1,	/* YYYY... UVUVUV...    */
	VPU_ENC_YUV422_INTERLEAVED_YUYV = 2,	/* YUYVYUYV...          */
	VPU_ENC_YUV422_INTERLEAVED_UYVY = 3,	/* UYVYUYVY...          */
	VPU_ENC_RGB565 = 4,	/* 16-bit RGB           */
	VPU_ENC_BGR565 = 5,	/* 16-bit RGB           */
	VPU_ENC_RGB555 = 6,	/* 15-bit RGB           */
	VPU_ENC_BGR555 = 7,	/* 15-bit RGB           */
	VPU_ENC_RGB444 = 8,	/* 12-bit RGB           */
	VPU_ENC_BGR444 = 9,	/* 12-bit RGB           */
	VPU_ENC_RGB888 = 10,	/* 24-bit RGB           */
	VPU_ENC_BGR888 = 11,	/* 24-bit RGB           */
	VPU_ENC_RGB101010 = 12,	/* 30-bit RGB           */
	VPU_ENC_BGR101010 = 13	/* 30-bit RGB           */
};

struct vpu_enc_param {
	/*RK_S32 width; */
	/*RK_S32 height; */
	RK_S32 width;
	RK_S32 height;
	/*RK_S32 hor_offset_src; */
	/*RK_S32 ver_offset_src; */
	RK_S32 frmrate_numer;
	RK_S32 frmrate_denom;
	/*RK_S32 input_rate_numer; */
	/*RK_S32 input_rate_denom; */
	RK_S32 level;
	RK_S32 cpb_size;
	RK_S32 intra_pic_rate;
	/*RK_S32 disable_deblocking; */
	/*RK_S32 qp_hdr; */
	RK_S32 qp_min;
	RK_S32 qp_max;
	RK_S32 bit_per_second;
	RK_S32 pic_rc;
	RK_S32 mb_rc;
	/*RK_S32 rotation; */
	RK_S32 input_format;
	/*RK_S32 color_conversion; */
	/*RK_S32 video_range; */
	/*RK_S32 chroma_qp_offset; */
	RK_S32 trans8x8;
	/*RK_S32 enable_cabac; */
	/*RK_S32 cabac_init_idc; */
	/*RK_S32 quarter_pixel_mv; */
	RK_S32 sei;
	/*RK_S32 intra_qp_delta; */
	/*RK_S32 fixed_intra_qp; */
	/*RK_S32 mb_qp_adjustment; */
	RK_S32 profile_idc;
};

#endif /*_VPU_TYPE_H*/
