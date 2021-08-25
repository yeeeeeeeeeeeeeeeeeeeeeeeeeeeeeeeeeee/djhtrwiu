/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Ping-Hsun Wu <ping-hsun.wu@mediatek.com>
 */

#ifndef __MTK_MDP3_COMP_H__
#define __MTK_MDP3_COMP_H__

#include "mtk-mdp3-cmdq.h"

enum mdp_comp_type {
	MDP_COMP_TYPE_INVALID = 0,

	MDP_COMP_TYPE_IMGI,
	MDP_COMP_TYPE_WPEI,
	MDP_COMP_TYPE_SPLIT,
	MDP_COMP_TYPE_STITCH,
	MDP_COMP_TYPE_RDMA,
	MDP_COMP_TYPE_FG,
	MDP_COMP_TYPE_HDR,
	MDP_COMP_TYPE_AAL,
	MDP_COMP_TYPE_RSZ,
	MDP_COMP_TYPE_TDSHP,
	MDP_COMP_TYPE_COLOR,
	MDP_COMP_TYPE_DRE,
	MDP_COMP_TYPE_CCORR,
	MDP_COMP_TYPE_OVL,
	MDP_COMP_TYPE_PAD,
	MDP_COMP_TYPE_TCC,
	MDP_COMP_TYPE_WROT,
    MDP_COMP_TYPE_MERGE,
    MDP_COMP_TYPE_WDMA,
    MDP_COMP_TYPE_PATH,
	MDP_COMP_TYPE_EXTO,	/* External path */
	MDP_COMP_TYPE_DL_PATH,	/* Direct-link path */
	MDP_COMP_TYPE_DUMMY,

	MDP_COMP_TYPE_COUNT	/* ALWAYS keep at the end */
};

enum mdp_comp_id {
	MDP_COMP_NONE = -1,	/* Invalid engine */

	/* ISP */
	MDP_COMP_WPEI = 0,
	MDP_COMP_WPEO,			  /* 1 */
	MDP_COMP_WPEI2,			  /* 2 */
	MDP_COMP_WPEO2,			  /* 3 */

	/* MDP */
	MDP_COMP_CAMIN,			  /* 4 */
	MDP_COMP_CAMIN2,	   	  /* 5 */
	MDP_COMP_SPLIT,           /* 6 */
	MDP_COMP_SPLIT2,          /* 7 */
	MDP_COMP_RDMA0,           /* 8 */
	MDP_COMP_RDMA1,           /* 9 */
	MDP_COMP_RDMA2,           /* 10 */
	MDP_COMP_RDMA3,           /* 11 */
	MDP_COMP_STITCH,          /* 12 */
	MDP_COMP_FG0,             /* 13 */
	MDP_COMP_FG1,             /* 14 */
	MDP_COMP_FG2,             /* 15 */
	MDP_COMP_FG3,             /* 16 */
	MDP_COMP_TO_SVPP2MOUT,    /* 17 */
	MDP_COMP_TO_SVPP3MOUT,    /* 18 */
	MDP_COMP_TO_WARP0MOUT,    /* 19 */
	MDP_COMP_TO_WARP1MOUT,    /* 20 */
	MDP_COMP_VPP0_SOUT,       /* 21 */
	MDP_COMP_VPP1_SOUT,       /* 22 */
	MDP_COMP_PQ0_SOUT,        /* 23 */
	MDP_COMP_PQ1_SOUT,        /* 24 */
	MDP_COMP_HDR0,            /* 25 */
	MDP_COMP_HDR1,            /* 26 */
	MDP_COMP_HDR2,            /* 27 */
	MDP_COMP_HDR3,            /* 28 */
	MDP_COMP_AAL0,            /* 29 */
	MDP_COMP_AAL1,            /* 30 */
	MDP_COMP_AAL2,            /* 31 */
	MDP_COMP_AAL3,            /* 32 */
	MDP_COMP_RSZ0,            /* 33 */
	MDP_COMP_RSZ1,            /* 34 */
	MDP_COMP_RSZ2,            /* 35 */
	MDP_COMP_RSZ3,            /* 36 */
	MDP_COMP_TDSHP0,          /* 37 */
	MDP_COMP_TDSHP1,          /* 38 */
	MDP_COMP_TDSHP2,          /* 39 */
	MDP_COMP_TDSHP3,          /* 40 */
	MDP_COMP_COLOR0,          /* 41 */
	MDP_COMP_COLOR1,          /* 42 */
	MDP_COMP_COLOR2,          /* 43 */
	MDP_COMP_COLOR3,          /* 44 */
	MDP_COMP_OVL0,            /* 45 */
	MDP_COMP_OVL1,            /* 46 */
	MDP_COMP_PAD0,            /* 47 */
	MDP_COMP_PAD1,            /* 48 */
	MDP_COMP_PAD2,            /* 49 */
	MDP_COMP_PAD3,            /* 50 */
	MDP_COMP_TCC0,            /* 51 */
	MDP_COMP_TCC1,            /* 52 */
	MDP_COMP_WROT0,           /* 53 */
	MDP_COMP_WROT1,           /* 54 */
	MDP_COMP_WROT2,           /* 55 */
	MDP_COMP_WROT3,           /* 56 */
	MDP_COMP_MERGE2,          /* 57 */
	MDP_COMP_MERGE3,          /* 58 */

	MDP_COMP_VDO0DL0,         /* 59 */
	MDP_COMP_VDO1DL0,         /* 60 */
	MDP_COMP_VDO0DL1,         /* 61 */
	MDP_COMP_VDO1DL1,         /* 62 */
	/* Dummy Engine */
	MDP_COMP_WDMA,

	MDP_MAX_COMP_COUNT	/* ALWAYS keep at the end */
};

enum mdp_comp_event {
    RDMA0_SOF,
    WROT0_SOF,
    RDMA0_FRAME_DONE,
    WROT0_FRAME_DONE,
    RDMA1_SOF,
    RDMA2_SOF,
    RDMA3_SOF,
    WROT1_SOF,
    WROT2_SOF,
    WROT3_SOF,
    RDMA1_FRAME_DONE,
    RDMA2_FRAME_DONE,
    RDMA3_FRAME_DONE,
    WROT1_FRAME_DONE,
    WROT2_FRAME_DONE,
    WROT3_FRAME_DONE,
	MDP_MAX_EVENT_COUNT	/* ALWAYS keep at the end */
};

struct mdp_comp_match {
	enum mdp_comp_type	type;
	u32			alias_id;
};

static const struct mdp_comp_match mdp_comp_matches[MDP_MAX_COMP_COUNT] = {
	[MDP_COMP_WPEI] =	{ MDP_COMP_TYPE_WPEI, 0 },
	[MDP_COMP_WPEO] =	{ MDP_COMP_TYPE_EXTO, 2 },
	[MDP_COMP_WPEI2] =	{ MDP_COMP_TYPE_WPEI, 1 },
	[MDP_COMP_WPEO2] =	{ MDP_COMP_TYPE_EXTO, 3 },
	[MDP_COMP_CAMIN] =	{ MDP_COMP_TYPE_DL_PATH, 0 },
	[MDP_COMP_CAMIN2] =	{ MDP_COMP_TYPE_DL_PATH, 1 },
	[MDP_COMP_SPLIT] =	{ MDP_COMP_TYPE_SPLIT, 0 },
	[MDP_COMP_SPLIT2] =	{ MDP_COMP_TYPE_SPLIT, 1 },
	[MDP_COMP_RDMA0] =	{ MDP_COMP_TYPE_RDMA, 0 },
	[MDP_COMP_RDMA1] =	{ MDP_COMP_TYPE_RDMA, 1 },
	[MDP_COMP_RDMA2] =	{ MDP_COMP_TYPE_RDMA, 2 },
	[MDP_COMP_RDMA3] =	{ MDP_COMP_TYPE_RDMA, 3 },
	[MDP_COMP_STITCH] =	{ MDP_COMP_TYPE_STITCH, 0 },
	[MDP_COMP_FG0] =	{ MDP_COMP_TYPE_FG, 0 },
	[MDP_COMP_FG1] =	{ MDP_COMP_TYPE_FG, 1 },
	[MDP_COMP_FG2] =	{ MDP_COMP_TYPE_FG, 2 },
	[MDP_COMP_FG3] =	{ MDP_COMP_TYPE_FG, 3 },
	[MDP_COMP_HDR0] =	{ MDP_COMP_TYPE_HDR, 0 },
	[MDP_COMP_HDR1] =	{ MDP_COMP_TYPE_HDR, 1 },
	[MDP_COMP_HDR2] =	{ MDP_COMP_TYPE_HDR, 2 },
	[MDP_COMP_HDR3] =	{ MDP_COMP_TYPE_HDR, 3 },
	[MDP_COMP_AAL0] =	{ MDP_COMP_TYPE_AAL, 0 },
	[MDP_COMP_AAL1] =	{ MDP_COMP_TYPE_AAL, 1 },
	[MDP_COMP_AAL2] =	{ MDP_COMP_TYPE_AAL, 2 },
	[MDP_COMP_AAL3] =	{ MDP_COMP_TYPE_AAL, 3 },
	[MDP_COMP_RSZ0] =	{ MDP_COMP_TYPE_RSZ, 0 },
	[MDP_COMP_RSZ1] =	{ MDP_COMP_TYPE_RSZ, 1 },
	[MDP_COMP_RSZ2] =	{ MDP_COMP_TYPE_RSZ, 2 },
	[MDP_COMP_RSZ3] =	{ MDP_COMP_TYPE_RSZ, 3 },
	[MDP_COMP_TDSHP0] =	{ MDP_COMP_TYPE_TDSHP, 0 },
	[MDP_COMP_TDSHP1] =	{ MDP_COMP_TYPE_TDSHP, 1 },
	[MDP_COMP_TDSHP2] =	{ MDP_COMP_TYPE_TDSHP, 2 },
	[MDP_COMP_TDSHP3] =	{ MDP_COMP_TYPE_TDSHP, 3 },
	[MDP_COMP_COLOR0] =	{ MDP_COMP_TYPE_COLOR, 0 },
	[MDP_COMP_COLOR1] =	{ MDP_COMP_TYPE_COLOR, 1 },
	[MDP_COMP_COLOR2] =	{ MDP_COMP_TYPE_COLOR, 2 },
	[MDP_COMP_COLOR3] =	{ MDP_COMP_TYPE_COLOR, 3 },
	[MDP_COMP_OVL0] =	{ MDP_COMP_TYPE_OVL, 0 },
	[MDP_COMP_OVL1] =	{ MDP_COMP_TYPE_OVL, 1 },
	[MDP_COMP_PAD0] =	{ MDP_COMP_TYPE_PAD, 0 },
	[MDP_COMP_PAD1] =	{ MDP_COMP_TYPE_PAD, 1 },
	[MDP_COMP_PAD2] =	{ MDP_COMP_TYPE_PAD, 2 },
	[MDP_COMP_PAD3] =	{ MDP_COMP_TYPE_PAD, 3 },
	[MDP_COMP_TCC0] =	{ MDP_COMP_TYPE_TCC, 0 },
	[MDP_COMP_TCC1] =	{ MDP_COMP_TYPE_TCC, 1 },
	[MDP_COMP_WROT0] =	{ MDP_COMP_TYPE_WROT, 0 },
	[MDP_COMP_WROT1] =	{ MDP_COMP_TYPE_WROT, 1 },
	[MDP_COMP_WROT2] =	{ MDP_COMP_TYPE_WROT, 2 },
	[MDP_COMP_WROT3] =	{ MDP_COMP_TYPE_WROT, 3 },
	[MDP_COMP_MERGE2] =	{ MDP_COMP_TYPE_MERGE, 2 },
	[MDP_COMP_MERGE3] =	{ MDP_COMP_TYPE_MERGE, 3 },
	[MDP_COMP_PQ0_SOUT] =		{ MDP_COMP_TYPE_DUMMY, 0 },
	[MDP_COMP_PQ1_SOUT] =		{ MDP_COMP_TYPE_DUMMY, 1 },
	[MDP_COMP_TO_WARP0MOUT] =	{ MDP_COMP_TYPE_DUMMY, 2 },
	[MDP_COMP_TO_WARP1MOUT] =	{ MDP_COMP_TYPE_DUMMY, 3 },
	[MDP_COMP_TO_SVPP2MOUT] =	{ MDP_COMP_TYPE_DUMMY, 4 },
	[MDP_COMP_TO_SVPP3MOUT] =	{ MDP_COMP_TYPE_DUMMY, 5 },
	[MDP_COMP_VPP0_SOUT] =		{ MDP_COMP_TYPE_DUMMY, 6 },
	[MDP_COMP_VPP1_SOUT] =		{ MDP_COMP_TYPE_DUMMY, 7 },

};

struct mdp_comp_ops;

struct mdp_comp {
	struct mdp_dev			*mdp_dev;
	void __iomem			*regs;
	phys_addr_t			reg_base;
	u16				subsys_id;
	phys_addr_t			aux_base;
	u16				aux_subsys_id;
	phys_addr_t			vpp0_base;
	u16				vpp0_subsys_id;
	phys_addr_t			vpp1_base;
	u16				vpp1_subsys_id;
	struct clk			*clks[20];
	struct device			*comp_dev;
	enum mdp_comp_type		type;
	enum mdp_comp_id		id;
	u32				alias_id;
	const struct mdp_comp_ops	*ops;
};

struct mdp_comp_ctx {
	struct mdp_comp			*comp;
	const struct img_compparam	*param;
	const struct img_input		*input;
	const struct img_output		*outputs[IMG_MAX_HW_OUTPUTS];
};

struct mdp_comp_ops {
	s64 (*get_comp_flag)(const struct mdp_comp_ctx *ctx);
	int (*init_comp)(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd);
	int (*config_frame)(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd,
			    const struct v4l2_rect *compose);
	int (*config_subfrm)(struct mdp_comp_ctx *ctx,
			     struct mdp_cmd *cmd, u32 index);
	int (*wait_comp_event)(struct mdp_comp_ctx *ctx,
			       struct mdp_cmd *cmd);
	int (*advance_subfrm)(struct mdp_comp_ctx *ctx,
			      struct mdp_cmd *cmd, u32 index);
	int (*post_process)(struct mdp_comp_ctx *ctx, struct mdp_cmd *cmd);
};

struct hyfbcPatchStruct {
    bool is10b;
    u32 width_in_mb;
    u32 height_in_mb;
    u32 w_stride_in_mb;
    u32 h_stride_in_mb;
    u32 byte_per_mb;
    u32 pa_base;
};

struct mdp_dev;

int mdp_component_init(struct mdp_dev *mdp);
void mdp_component_deinit(struct mdp_dev *mdp);
void mdp_comp_clock_on(struct device *dev, struct mdp_comp *comp);
void mdp_comp_clock_off(struct device *dev, struct mdp_comp *comp);
int mdp_comp_ctx_init(struct mdp_dev *mdp, struct mdp_comp_ctx *ctx,
							const struct img_compparam *param,
							const struct img_ipi_frameparam *frame);
int mdp_hyfbc_patch(struct mdp_dev *mdp, struct mdp_cmd *cmd,
					struct hyfbcPatchStruct *hyfbc, enum mdp_comp_id wrot);

#endif  /* __MTK_MDP3_COMP_H__ */

