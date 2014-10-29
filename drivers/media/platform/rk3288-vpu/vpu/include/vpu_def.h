/*****************************************************************************
	File:
		vpu_type.h
	Description:
		type definition
	Author:
		Jian Huan
		2010-12-8 16:48:32
******************************************************************************/
#ifndef _VPU_DEF_H
#define _VPU_DEF_H

#define DWL_MPEG2_E			31  /* 1 bit */
#define DWL_VC1_E			29  /* 2 bits */
#define DWL_JPEG_E			28  /* 1 bit */
#define DWL_MPEG4_E			26  /* 2 bits */
#define DWL_H264_E			24  /* 2 bits */
#define DWL_VP6_E			23  /* 1 bit */
#define DWL_PJPEG_E			22  /* 1 bit */
#define DWL_REF_BUFF_E			20  /* 1 bit */

#define DWL_JPEG_EXT_E			31  /* 1 bit */
#define DWL_REF_BUFF_ILACE_E		30  /* 1 bit */
#define DWL_MPEG4_CUSTOM_E		29  /* 1 bit */
#define DWL_REF_BUFF_DOUBLE_E		28  /* 1 bit */
#define DWL_RV_E			26  /* 2 bits */
#define DWL_VP7_E			24  /* 1 bit */
#define DWL_VP8_E			23  /* 1 bit */
#define DWL_AVS_E			22  /* 1 bit */
#define DWL_MVC_E			20  /* 2 bits */

#define DWL_CFG_E			24  /* 4 bits */
#define DWL_PP_E			16  /* 1 bit */

#define DWL_SORENSONSPARK_E		11  /* 1 bit */

#define DWL_H264_FUSE_E			31  /* 1 bit */
#define DWL_MPEG4_FUSE_E		30  /* 1 bit */
#define DWL_MPEG2_FUSE_E		29  /* 1 bit */
#define DWL_SORENSONSPARK_FUSE_E	28  /* 1 bit */
#define DWL_JPEG_FUSE_E			27  /* 1 bit */
#define DWL_VP6_FUSE_E			26  /* 1 bit */
#define DWL_VC1_FUSE_E			25  /* 1 bit */
#define DWL_PJPEG_FUSE_E		24  /* 1 bit */
#define DWL_CUSTOM_MPEG4_FUSE_E		23  /* 1 bit */
#define DWL_RV_FUSE_E			22  /* 1 bit */
#define DWL_VP7_FUSE_E			21  /* 1 bit */
#define DWL_VP8_FUSE_E			20  /* 1 bit */
#define DWL_AVS_FUSE_E			19  /* 1 bit */
#define DWL_MVC_FUSE_E			18  /* 1 bit */

#define DWL_DEC_MAX_1920_FUSE_E		15  /* 1 bit */
#define DWL_DEC_MAX_1280_FUSE_E		14  /* 1 bit */
#define DWL_DEC_MAX_720_FUSE_E		13  /* 1 bit */
#define DWL_DEC_MAX_352_FUSE_E		12  /* 1 bit */
#define DWL_REF_BUFF_FUSE_E		7   /* 1 bit */

#define DWL_PP_FUSE_E			31  /* 1 bit */
#define DWL_PP_DEINTERLACE_FUSE_E	30  /* 1 bit */
#define DWL_PP_ALPHA_BLEND_FUSE_E	29  /* 1 bit */
#define DWL_PP_MAX_1920_FUSE_E		15  /* 1 bit */
#define DWL_PP_MAX_1280_FUSE_E		14  /* 1 bit */
#define DWL_PP_MAX_720_FUSE_E		13  /* 1 bit */
#define DWL_PP_MAX_352_FUSE_E		12  /* 1 bit */

#define MPEG4_NOT_SUPPORTED		(uint32_t)(0x00)
#define MPEG4_SIMPLE_PROFILE		(uint32_t)(0x01)
#define MPEG4_ADVANCED_SIMPLE_PROFILE	(uint32_t)(0x02)
#define MPEG4_CUSTOM_NOT_SUPPORTED	(uint32_t)(0x00)
#define MPEG4_CUSTOM_FEATURE_1		(uint32_t)(0x01)
#define H264_NOT_SUPPORTED		(uint32_t)(0x00)
#define H264_BASELINE_PROFILE		(uint32_t)(0x01)
#define H264_MAIN_PROFILE		(uint32_t)(0x02)
#define H264_HIGH_PROFILE		(uint32_t)(0x03)
#define VC1_NOT_SUPPORTED		(uint32_t)(0x00)
#define VC1_SIMPLE_PROFILE		(uint32_t)(0x01)
#define VC1_MAIN_PROFILE		(uint32_t)(0x02)
#define VC1_ADVANCED_PROFILE		(uint32_t)(0x03)
#define MPEG2_NOT_SUPPORTED		(uint32_t)(0x00)
#define MPEG2_MAIN_PROFILE		(uint32_t)(0x01)
#define JPEG_NOT_SUPPORTED		(uint32_t)(0x00)
#define JPEG_BASELINE			(uint32_t)(0x01)
#define JPEG_PROGRESSIVE		(uint32_t)(0x02)
#define PP_NOT_SUPPORTED		(uint32_t)(0x00)
#define PP_SUPPORTED			(uint32_t)(0x01)
#define PP_DITHERING			(uint32_t)(0x10000000)
#define PP_SCALING			(uint32_t)(0x0C000000)
#define PP_DEINTERLACING		(uint32_t)(0x02000000)
#define PP_ALPHA_BLENDING		(uint32_t)(0x01000000)
#define SORENSON_SPARK_NOT_SUPPORTED	(uint32_t)(0x00)
#define SORENSON_SPARK_SUPPORTED	(uint32_t)(0x01)
#define VP6_NOT_SUPPORTED		(uint32_t)(0x00)
#define VP6_SUPPORTED			(uint32_t)(0x01)
#define VP7_NOT_SUPPORTED		(uint32_t)(0x00)
#define VP7_SUPPORTED			(uint32_t)(0x01)
#define VP8_NOT_SUPPORTED		(uint32_t)(0x00)
#define VP8_SUPPORTED			(uint32_t)(0x01)
#define REF_BUF_NOT_SUPPORTED		(uint32_t)(0x00)
#define REF_BUF_SUPPORTED		(uint32_t)(0x01)
#define REF_BUF_INTERLACED		(uint32_t)(0x02)
#define REF_BUF_DOUBLE			(uint32_t)(0x04)
#define AVS_NOT_SUPPORTED		(uint32_t)(0x00)
#define AVS_SUPPORTED			(uint32_t)(0x01)
#define JPEG_EXT_NOT_SUPPORTED		(uint32_t)(0x00)
#define JPEG_EXT_SUPPORTED		(uint32_t)(0x01)
#define RV_NOT_SUPPORTED		(uint32_t)(0x00)
#define RV_SUPPORTED			(uint32_t)(0x01)
#define MVC_NOT_SUPPORTED		(uint32_t)(0x00)
#define MVC_SUPPORTED			(uint32_t)(0x01)

#define H264_NOT_SUPPORTED_FUSE			(uint32_t)(0x00)
#define H264_FUSE_ENABLED			(uint32_t)(0x01)
#define MPEG4_NOT_SUPPORTED_FUSE		(uint32_t)(0x00)
#define MPEG4_FUSE_ENABLED			(uint32_t)(0x01)
#define MPEG2_NOT_SUPPORTED_FUSE		(uint32_t)(0x00)
#define MPEG2_FUSE_ENABLED			(uint32_t)(0x01)
#define SORENSON_SPARK_NOT_SUPPORTED_FUSE	(uint32_t)(0x00)
#define SORENSON_SPARK_ENABLED			(uint32_t)(0x01)
#define JPEG_NOT_SUPPORTED_FUSE			(uint32_t)(0x00)
#define JPEG_FUSE_ENABLED			(uint32_t)(0x01)
#define VP6_NOT_SUPPORTED_FUSE			(uint32_t)(0x00)
#define VP6_FUSE_ENABLED			(uint32_t)(0x01)
#define VP7_NOT_SUPPORTED_FUSE			(uint32_t)(0x00)
#define VP7_FUSE_ENABLED			(uint32_t)(0x01)
#define VP8_NOT_SUPPORTED_FUSE			(uint32_t)(0x00)
#define VP8_FUSE_ENABLED			(uint32_t)(0x01)
#define VC1_NOT_SUPPORTED_FUSE			(uint32_t)(0x00)
#define VC1_FUSE_ENABLED			(uint32_t)(0x01)
#define JPEG_PROGRESSIVE_NOT_SUPPORTED_FUSE	(uint32_t)(0x00)
#define JPEG_PROGRESSIVE_FUSE_ENABLED		(uint32_t)(0x01)
#define REF_BUF_NOT_SUPPORTED_FUSE		(uint32_t)(0x00)
#define REF_BUF_FUSE_ENABLED			(uint32_t)(0x01)
#define AVS_NOT_SUPPORTED_FUSE			(uint32_t)(0x00)
#define AVS_FUSE_ENABLED			(uint32_t)(0x01)
#define RV_NOT_SUPPORTED_FUSE			(uint32_t)(0x00)
#define RV_FUSE_ENABLED				(uint32_t)(0x01)
#define MVC_NOT_SUPPORTED_FUSE			(uint32_t)(0x00)
#define MVC_FUSE_ENABLED			(uint32_t)(0x01)

#define PP_NOT_SUPPORTED_FUSE			(uint32_t)(0x00)
#define PP_FUSE_ENABLED				(uint32_t)(0x01)
#define PP_FUSE_DEINTERLACING_ENABLED		(uint32_t)(0x40000000)
#define PP_FUSE_ALPHA_BLENDING_ENABLED		(uint32_t)(0x20000000)
#define MAX_PP_OUT_WIDHT_1920_FUSE_ENABLED	(uint32_t)(0x00008000)
#define MAX_PP_OUT_WIDHT_1280_FUSE_ENABLED	(uint32_t)(0x00004000)
#define MAX_PP_OUT_WIDHT_720_FUSE_ENABLED	(uint32_t)(0x00002000)
#define MAX_PP_OUT_WIDHT_352_FUSE_ENABLED	(uint32_t)(0x00001000)

#define VPU_DEC_HWCFG0			50
#define VPU_DEC_HWCFG1			51
#define VPU_DEC_HW_FUSE_CFG		57
#define VPU_PP_HW_SYNTH_CFG		40
#define VPU_PP_HW_FUSE_CFG		41

#define VPU_REG_NUM_DEC			(60)
#define VPU_REG_NUM_PP			(41)
#define VPU_REG_NUM_DEC_PP		(VPU_REG_NUM_DEC+VPU_REG_NUM_PP)
#define VPU_REG_NUM_ENC			(96)

#define VPU_SUCCESS			(0)
#define VPU_FAILURE			(-1)

#endif /*_VPU_TYPE_H*/
