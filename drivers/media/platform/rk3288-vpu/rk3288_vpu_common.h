/*
 * Rockchip RK3288 VPU codec driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Alpha Lin <Alpha.Lin@rock-chips.com>
 *
 * Copyright (C) 2014 Google, Inc.
 *	Tomasz Figa <tfiga@chromium.org>
 *
 * Based on s5p-mfc driver by Samsung Electronics Co., Ltd.
 *
 * Copyright (C) 2011 Samsung Electronics Co., Ltd.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef rk3288_VPU_COMMON_H_
#define rk3288_VPU_COMMON_H_

#include <linux/platform_device.h>
#include <linux/videodev2.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-ioctl.h>
#include <media/videobuf2-core.h>
#include "rk3288_vpu_hw.h"
#include "rk3288_vpu_hw_h264d.h"

#define V4L2_CID_CUSTOM_BASE		(V4L2_CID_USER_BASE | 0x1000)

/* Offset base used to differentiate between CAPTURE and OUTPUT
*  while mmaping */
#define DST_QUEUE_OFF_BASE      (TASK_SIZE / 2)

#include <media/videobuf2-dma-contig.h>

#define VPU_MAX_EXTRA_DPB       5
#define VPU_MAX_BUFFERS		32
#define VPU_MAX_CTRLS		70
#define VPU_MAX_PLANES		3

#define RK3288_HEADER_SIZE	256
#define RK3288_REG_PARAMS_SIZE	656
#define RK3288_HW_PARAMS_SIZE	5487
#define RK3288_RET_PARAMS_SIZE	488

#define MB_DIM				16
#define MB_SIZE				(MB_DIM*MB_DIM)

#define MAX_REFERENCE_FRAME 17
#define INVALID_TIMESTAMP  -1

#define MAX_NBR_OF_SEGMENTS			4
#define MAX_NBR_OF_MB_REF_LF_DELTAS		4
#define MAX_NBR_OF_MB_MODE_LF_DELTAS		4
#define MAX_NBR_OF_DCT_PARTITIONS		8
#define RK3288_VP8_PROB_TABLE_SIZE		1208
#define VP8_MV_PROBS_PER_COMPONENT		19
#define VP8_MAX_REFERENCE_BUF

#define MB_WIDTH(x_size)		DIV_ROUND_UP(x_size, MB_DIM)
#define MB_HEIGHT(y_size)		DIV_ROUND_UP(y_size, MB_DIM)

#define DEBUG

#ifdef DEBUG
extern int debug;

#define vpu_debug(level, fmt, args...)				\
	do {							\
		if (debug >= level)				\
			pr_info("%s:%d: " fmt,	                \
				 __func__, __LINE__, ##args);	\
	} while (0)
#else
#define vpu_debug(level, fmt, args...)
#endif

#define vpu_debug_enter()   vpu_debug(0, "enter\n")

#define vpu_debug_enter_t(type)		\
			do { \
				if (type == \
				    V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) { \
					vpu_debug(0, "enter dst\n"); \
				} else { \
					vpu_debug(0, "enter src\n"); \
				} \
			} while (0)

#define vpu_debug_leave() vpu_debug(0, "leave\n")

#define vpu_err(fmt, args...)				\
		pr_err("%s:%d: " fmt, __func__, __LINE__, ##args)

/* Macro for making hardware specific calls */
#define rk3288_vpu_srv_call(f, op, args...) \
	((f && f->op) ? f->op(args) : -ENODEV)

#define fh_to_ctx(__fh) container_of(__fh, struct rk3288_vpu_ctx, fh)
#define ctrl_to_ctx(__ctrl) \
	container_of((__ctrl)->handler, struct rk3288_vpu_ctx, ctrl_handler)

struct rk3288_vpu_variant;
struct rk3288_vpu_ctx;
struct rk3288_vpu_codec_ops;

enum vpu_codec_mode {
	RK_VPU_CODEC_NONE = -1,
	RK_VPU_CODEC_H264D,
	RK_VPU_CODEC_VP8D,
	RK_VPU_CODEC_H264E,
	RK_VPU_CODEC_VP8E
};

/**
 * enum vpu_fmt_type - type of the pixelformat
 */
enum vpu_fmt_type {
	VPU_FMT_DEC,
	VPU_FMT_ENC,
	VPU_FMT_RAW,
};

enum {
	VPU_BUF_FLAG_USED	= BIT(0),
	VPU_BUF_FLAG_EOS	= BIT(1),
};

enum {
	PLANE_LUMA	= 0,
	PLANE_CHROMA	= 1,
	PLANE_CB	= 1,
	PLANE_CR	= 2,
};

struct rk3288_vpu_buf {
	struct list_head list;
	struct vb2_buffer *b;
	u32 timestamp;

	int flags;
};

enum rk3288_vpu_state {
	VPU_RUNNING	= BIT(0),
};

/*
 * Reference Frame Queue
 * This queue holds all ref frames of current frame.
 * Drivers should use this queue to mv ref buffers,
 * so that the queue can be set to hw correctly.
 */
struct v4l2_refq {
	/*
	 * Reference frame queue, this queue holds the
	 * frame id.
	 *
	 * VP8 has four types of reference frame:
	 * queue[0] - reconstruct frame
	 * queue[1] - reference frame
	 * queue[2] - golden frame
	 * queue[3] - alternative frame
	 *
	 * h264 TODO
	 */
	s32 queue[MAX_REFERENCE_FRAME];
};

struct rk3288_vpu_dev {
	struct v4l2_device v4l2_dev;
	struct video_device *vfd_dec;
	struct video_device *vfd_enc;
	struct platform_device *pdev;
	struct device *dev;
	void *alloc_ctx;
	struct clk *aclk_vcodec;
	struct clk *hclk_vcodec;
	void __iomem *base;
	void __iomem *enc_base;
	void __iomem *dec_base;
	struct dma_iommu_mapping *mapping;

	struct mutex vpu_mutex;	/* video_device lock */
	spinlock_t irqlock;
	unsigned long state;
	struct list_head ready_ctxs;
	const struct rk3288_vpu_variant *variant;
	struct rk3288_vpu_ctx *current_ctx;
	struct delayed_work watchdog_work;
};

enum rk3288_vpu_ctx_state {
	VPU_CTX_CAP_STREAMING	= BIT(0),
	VPU_CTX_OUT_STREAMING	= BIT(1),
	VPU_CTX_STREAMING	= BIT(2),
	VPU_CTX_ACTIVE		= BIT(3),
};

struct rk3288_vpu_run_ops {
	void (*prepare_run)(struct rk3288_vpu_ctx *);
	void (*run_done)(struct rk3288_vpu_ctx *, int);
};

struct vp8d_entropy {
	u8 prob_luma_16x16_pred_mode[4];
	u8 prob_chroma_pred_mode[3];
	/* mv prob */
	u8 prob_mv_context[2][VP8_MV_PROBS_PER_COMPONENT];
	/* coeff probs */
	u8 prob_coeffs[4][8][3][11];
};

/*
 * probability table, total 1208 bytes,
 * 4K page is far enough.
 */
struct vp8d_prob_table {
	u8 prob_mb_skip_false;
	u8 prob_intra;
	u8 prob_ref_last;
	u8 prob_ref_golden;
	u8 prob_segment[3];

	struct vp8d_entropy entropy;
};

struct vp8d_hw_params {
	/* general information */
	u32 vp_version;
	u32 coeff_skip_mode;
	bool keyframe;

	/* loop filter */
	u32 loop_filter_type;
	u32 loop_filter_level;
	u32 loop_filter_sharpness;

	/* segment loop filter */
	u32 segment_filter_mode;
	s32 segment_filter[MAX_NBR_OF_SEGMENTS];

	/* mode ref loop filter */
	u32 mode_ref_lf_enabled;
	s32 mb_ref_lf_delta[MAX_NBR_OF_MB_REF_LF_DELTAS];
	s32 mb_mode_lf_delta[MAX_NBR_OF_MB_MODE_LF_DELTAS];

	/* segment and macroblock specific values */
	u32 segmentation_enabled;
	u32 segmentation_map_update;

	/* quantization parameters */
	u32 qp_y_ac;
	u32 qp_y_dc;
	u32 qp_y2_ac;
	u32 qp_y2_dc;
	u32 qp_ch_ac;
	u32 qp_ch_dc;
	s32 segment_qp[MAX_NBR_OF_SEGMENTS];

	/* mb control partition */
	u32 control_partition_offset;
	u32 control_partition_start_bits;
	size_t control_partition_len;

	/* dct coefficient partitions */
	u32 offset_to_dct_parts;
	u32 dct_parts_len;
	u32 nbr_dct_partitions;
	u32 dct_partition_offsets[MAX_NBR_OF_DCT_PARTITIONS];

	/* bool decoder status, needed by hw */
	u32 bool_value;
	u32 bool_range;

	uint8_t ref_sign_bias[2];
} ;

/**
 * struct rk3288_vpu_ctx - Context (instance) private data.
 *
 * TODO
 *
 * @vb2_src_buf:	Source videobuf2 buffer.
 * @vb2_dst_buf:	Destination videobuf2 buffer.
 * @priv_src_buf:	DMA address of buffer with private per-run
 *			information for the hardware
 * @priv_dst_buf:	DMA address of buffer with private per-run
 *			information from the hardware
 * @src_buf:		DMA address of source data
 * @dst_buf:		DMA address of destination data
 * @src_size:		Size of source buffer
 * @dst_size:		Size of destination buffer
 *
 * TODO
 */
struct rk3288_vpu_ctx {
	struct rk3288_vpu_dev *dev;
	struct v4l2_fh fh;

	/* Format info */
	struct rk3288_vpu_fmt *vpu_src_fmt;
	struct rk3288_vpu_fmt *vpu_dst_fmt;
	struct v4l2_pix_format_mplane src_fmt;
	struct v4l2_pix_format_mplane dst_fmt;

	/* VB2 queue data */
	struct vb2_queue vq_src;
	struct vb2_queue vq_dst;
	struct list_head src_queue;
	struct list_head dst_queue;
	unsigned int src_queue_cnt;
	unsigned int dst_queue_cnt;

	/* Private data for VB2 buffers */
	struct rk3288_vpu_buf src_bufs[VPU_MAX_BUFFERS];
	int src_bufs_cnt;
	struct rk3288_vpu_buf dst_bufs[VPU_MAX_BUFFERS];
	int dst_bufs_cnt;

	/* Control values */
	u8 header[RK3288_HEADER_SIZE];
	u32 reg_params[RK3288_REG_PARAMS_SIZE / 4];
	void *priv_src;
	void *priv_dst;

	/* Controls */
	struct v4l2_ctrl *ctrls[VPU_MAX_CTRLS];
	struct v4l2_ctrl_handler ctrl_handler;
	unsigned num_ctrls;

	/* Various runtime data */
	struct list_head list;
	struct completion complete;
	unsigned long state;

	/* Current run */
	const struct rk3288_vpu_run_ops *run_ops;
	struct vb2_buffer *vb2_src_buf;
	struct vb2_buffer *vb2_dst_buf;
	dma_addr_t priv_src_buf;
	dma_addr_t priv_dst_buf;
	dma_addr_t src_buf[VPU_MAX_PLANES];
	size_t src_size[VPU_MAX_PLANES];
	void *src_vir_buf[VPU_MAX_PLANES]; /* just for debug */
	dma_addr_t dst_buf;
	size_t dst_size;
	size_t bitstream_size; /* Only for only for decoding. */
	bool keyframe;
	struct v4l2_refq refq;
	dma_addr_t ref_bufs[MAX_REFERENCE_FRAME];

	union {
		struct {
			struct rk_v4l2_ctrl_h264_sps *sps;
			struct rk_v4l2_ctrl_h264_pps *pps;
			struct rk_v4l2_ctrl_h264_scaling_matrix *scaling_matrix;
			struct rk_v4l2_ctrl_h264_slice_param *slice_param;
			struct rk_v4l2_ctrl_h264_decode_param *decode_param;
			dma_addr_t dpb_buf[16];
		} h264d;
	} run;

	/* Context used by hardware programming code */
	const struct rk3288_vpu_codec_ops *codec_ops;
	union {
		struct {
			uint32_t dct_partition_offset;
			uint32_t hdr_size;
			dma_addr_t ctrl_buf_dma;
			u32 *ctrl_buf;
			dma_addr_t ext_buf_dma;
			void *ext_buf;
			dma_addr_t ref_buf_dma;
			void *mv_buf;
			dma_addr_t mv_buf_dma;
		} vp8e;
		struct {
			/*
			 * vp8 frame stream layout:
			 * +-----------+------------+---------------------------------------------+
			 * | frame tag | frame head |                  mb data                    |
			 * +-----------+------------+---------------------------------------------+
			 *                          |
			 *                          +
			 *                          v
			 *              mb_control_partition start
			 */

			/* segment map buffer */
			dma_addr_t segment_map_dma;
			void *segment_map_vir;
			size_t segment_map_size;

			/* probability table */
			struct vp8d_prob_table prob_tbl;
			dma_addr_t prob_private_dma;
			void *prob_private_vir;

			struct vp8d_hw_params hw_params;
		} vp8d;
		struct {
			/* TODO */
		} h264e;
		struct {
			/* private buffer for tables. buffer contains:
			 *	CABAC table
			 *		size 3680
			 *		(fix value)
			 *	poc table
			 *		size 34*4 = 136
			 *		(changes from frame to frame)
			 *	scaling list table
			 *		size 6*16+2*64 = 224
			 *		(changes from frame to frame)
			 *  total 4040 bytes
			 */
			/* FIXME: hardcode to max size of 264 and vp8 first */
			void *priv_tbl_buf;	/* rk3288_vpu_h264d_priv_tbl */
			dma_addr_t priv_tbl_buf_dma;
		} h264d;
	} hw;
};

/*
 * struct rk3288_vpu_fmt - structure used to store information about
 * pixelformats used by the VPU
 */
struct rk3288_vpu_fmt {
	char *name;
	u32 fourcc;
	u32 codec_mode;
	enum vpu_fmt_type type;
	u32 num_planes;
	u8 depth[VPU_MAX_PLANES];
};

/**
 * struct rk3288_vpu_control -	structure used to store information about
 *				 controls. It is used to initialize the
 *				 control framework.
 */
struct rk3288_vpu_control {
	u32 id;
	enum v4l2_ctrl_type type;
	u8 name[32];		/* Whatever */
	s32 minimum;		/* Note signedness */
	s32 maximum;
	s32 max_stores;
	s32 step;
	u32 menu_skip_mask;
	s32 default_value;
	u32 flags;
	u32 dims[V4L2_CTRL_MAX_DIMS];
	u32 elem_size;
	bool is_volatile:1;
	bool is_read_only:1;
	bool can_store:1;
};

int rk3288_vpu_ctrls_setup(struct rk3288_vpu_ctx *ctx,
			   const struct v4l2_ctrl_ops *ctrl_ops,
			   struct rk3288_vpu_control *controls,
			   unsigned num_ctrls);
void rk3288_vpu_ctrls_delete(struct rk3288_vpu_ctx *ctx);

void rk3288_vpu_try_context(struct rk3288_vpu_dev *dev,
			    struct rk3288_vpu_ctx *ctx);

void rk3288_vpu_run_done(struct rk3288_vpu_ctx *ctx, int result);

static inline char *fmt2str(u32 fmt, char *str)
{
	char a = fmt & 0xFF;
	char b = (fmt >> 8) & 0xFF;
	char c = (fmt >> 16) & 0xFF;
	char d = (fmt >> 24) & 0xFF;

	sprintf(str, "%c%c%c%c", a, b, c, d);

	return str;
}

int rk3288_vpu_write(const char *file, void *buf, size_t size);

#endif /* rk3288_VPU_COMMON_H_ */
