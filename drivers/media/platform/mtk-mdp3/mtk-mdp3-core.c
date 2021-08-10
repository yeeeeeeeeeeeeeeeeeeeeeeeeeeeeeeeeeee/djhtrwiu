// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2021 MediaTek Inc.
 * Author: Ping-Hsun Wu <ping-hsun.wu@mediatek.com>
 */

#include <linux/clk.h>
#include <linux/module.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/remoteproc.h>
#include <linux/remoteproc/mtk_scp.h>
#include <media/videobuf2-dma-contig.h>
#include "mtk-mdp3-core.h"
#include "mtk-mdp3-m2m.h"
#include "mtk-mdp3-debug.h"

/* MDP debug log level (0-3). 3 shows all the logs. */
int mtk_mdp_debug;
EXPORT_SYMBOL(mtk_mdp_debug);
module_param_named(debug, mtk_mdp_debug, int, 0644);

static const struct mdp_comp_list mt8183_comp_list = {
	.wpei 		= MT8183_MDP_COMP_WPEI,
	.wpeo 		= MT8183_MDP_COMP_WPEO,
	.wpei2 		= MT8183_MDP_COMP_WPEI2,
	.wpeo2 		= MT8183_MDP_COMP_WPEO2,
	.camin 		= MT8183_MDP_COMP_CAMIN,
	.camin2 	= MT8183_MDP_COMP_CAMIN2,
	.split 		= MDP_COMP_INVALID,
	.split2 	= MDP_COMP_INVALID,
	.rdma0 		= MT8183_MDP_COMP_RDMA0,
	.rdma1 		= MDP_COMP_INVALID,
	.rdma2 		= MDP_COMP_INVALID,
	.rdma3 		= MDP_COMP_INVALID,
	.stitch 	= MDP_COMP_INVALID,
	.fg0 		= MDP_COMP_INVALID,
	.fg1 		= MDP_COMP_INVALID,
	.fg2 		= MDP_COMP_INVALID,
	.fg3 		= MDP_COMP_INVALID,
	.hdr0 		= MDP_COMP_INVALID,
	.hdr1 		= MDP_COMP_INVALID,
	.hdr2 		= MDP_COMP_INVALID,
	.hdr3 		= MDP_COMP_INVALID,
	.aal0 		= MT8183_MDP_COMP_AAL0,
	.aal1 		= MDP_COMP_INVALID,
	.aal2 		= MDP_COMP_INVALID,
	.aal3 		= MDP_COMP_INVALID,
	.rsz0 		= MT8183_MDP_COMP_RSZ0,
	.rsz1 		= MT8183_MDP_COMP_RSZ1,
	.rsz2 		= MDP_COMP_INVALID,
	.rsz3 		= MDP_COMP_INVALID,
	.tdshp0 	= MT8183_MDP_COMP_TDSHP0,
	.tdshp1 	= MDP_COMP_INVALID,
	.tdshp2 	= MDP_COMP_INVALID,
	.tdshp3 	= MDP_COMP_INVALID,
	.color0 	= MT8183_MDP_COMP_COLOR0,
	.color1 	= MDP_COMP_INVALID,
	.color2 	= MDP_COMP_INVALID,
	.color3 	= MDP_COMP_INVALID,
	.ccorr0 	= MT8183_MDP_COMP_CCORR0,
	.ovl0 		= MDP_COMP_INVALID,
	.ovl1 		= MDP_COMP_INVALID,
	.pad0 		= MDP_COMP_INVALID,
	.pad1 		= MDP_COMP_INVALID,
	.pad2 		= MDP_COMP_INVALID,
	.pad3 		= MDP_COMP_INVALID,
	.tcc0 		= MDP_COMP_INVALID,
	.tcc1 		= MDP_COMP_INVALID,
	.wrot0 		= MT8183_MDP_COMP_WROT0,
	.wrot1 		= MDP_COMP_INVALID,
	.wrot2 		= MDP_COMP_INVALID,
	.wrot3 		= MDP_COMP_INVALID,
	.wdma 		= MT8183_MDP_COMP_WDMA,
	.vdo0dl0 	= MDP_COMP_INVALID,
	.vdo1dl0 	= MDP_COMP_INVALID,
	.vdo0dl1 	= MDP_COMP_INVALID,
	.vdo1dl1 	= MDP_COMP_INVALID,
	.path0_sout = MT8183_MDP_COMP_PATH0_SOUT,
	.path1_sout = MT8183_MDP_COMP_PATH1_SOUT,
};

static const struct mdp_comp_list mt8195_comp_list = {
	.wpei 		= MT8195_MDP_COMP_WPEI,
	.wpeo 		= MT8195_MDP_COMP_WPEO,
	.wpei2 		= MT8195_MDP_COMP_WPEI2,
	.wpeo2 		= MT8195_MDP_COMP_WPEO2,
	.camin 		= MT8195_MDP_COMP_CAMIN,
	.camin2 	= MT8195_MDP_COMP_CAMIN2,
	.split 		= MT8195_MDP_COMP_SPLIT,
	.split2 	= MT8195_MDP_COMP_SPLIT2,
	.rdma0 		= MT8195_MDP_COMP_RDMA0,
	.rdma1 		= MT8195_MDP_COMP_RDMA1,
	.rdma2 		= MT8195_MDP_COMP_RDMA2,
	.rdma3 		= MT8195_MDP_COMP_RDMA3,
	.stitch 	= MT8195_MDP_COMP_STITCH,
	.fg0 		= MT8195_MDP_COMP_FG0,
	.fg1 		= MT8195_MDP_COMP_FG1,
	.fg2 		= MT8195_MDP_COMP_FG2,
	.fg3 		= MT8195_MDP_COMP_FG3,
	.hdr0 		= MT8195_MDP_COMP_HDR0,
	.hdr1 		= MT8195_MDP_COMP_HDR1,
	.hdr2 		= MT8195_MDP_COMP_HDR2,
	.hdr3 		= MT8195_MDP_COMP_HDR3,
	.aal0 		= MT8195_MDP_COMP_AAL0,
	.aal1 		= MT8195_MDP_COMP_AAL1,
	.aal2 		= MT8195_MDP_COMP_AAL2,
	.aal3 		= MT8195_MDP_COMP_AAL3,
	.rsz0 		= MT8195_MDP_COMP_RSZ0,
	.rsz1 		= MT8195_MDP_COMP_RSZ1,
	.rsz2 		= MT8195_MDP_COMP_RSZ2,
	.rsz3 		= MT8195_MDP_COMP_RSZ3,
	.tdshp0 	= MT8195_MDP_COMP_TDSHP0,
	.tdshp1 	= MT8195_MDP_COMP_TDSHP1,
	.tdshp2 	= MT8195_MDP_COMP_TDSHP2,
	.tdshp3 	= MT8195_MDP_COMP_TDSHP3,
	.color0 	= MT8195_MDP_COMP_COLOR0,
	.color1 	= MT8195_MDP_COMP_COLOR1,
	.color2 	= MT8195_MDP_COMP_COLOR2,
	.color3 	= MT8195_MDP_COMP_COLOR3,
	.ccorr0 	= MDP_COMP_INVALID,
	.ovl0 		= MT8195_MDP_COMP_OVL0,
	.ovl1 		= MT8195_MDP_COMP_OVL1,
	.pad0 		= MT8195_MDP_COMP_PAD0,
	.pad1 		= MT8195_MDP_COMP_PAD1,
	.pad2 		= MT8195_MDP_COMP_PAD2,
	.pad3 		= MT8195_MDP_COMP_PAD3,
	.tcc0 		= MT8195_MDP_COMP_TCC0,
	.tcc1 		= MT8195_MDP_COMP_TCC1,
	.wrot0 		= MT8195_MDP_COMP_WROT0,
	.wrot1 		= MT8195_MDP_COMP_WROT1,
	.wrot2 		= MT8195_MDP_COMP_WROT2,
	.wrot3 		= MT8195_MDP_COMP_WROT3,
	.wdma 		= MDP_COMP_INVALID,
	.vdo0dl0 	= MT8195_MDP_COMP_VDO0DL0,
	.vdo1dl0 	= MT8195_MDP_COMP_VDO1DL0,
	.vdo0dl1 	= MT8195_MDP_COMP_VDO0DL1,
	.vdo1dl1 	= MT8195_MDP_COMP_VDO1DL1,
	.path0_sout = MDP_COMP_INVALID,
	.path1_sout = MDP_COMP_INVALID,
};

static const struct mdp_comp_match mt8183_mdp_comp_matches[MT8183_MDP_MAX_COMP_COUNT] = {
	[MT8183_MDP_COMP_WPEI]			= { MDP_COMP_TYPE_WPEI, 0, MDP_COMP_WPEI },
	[MT8183_MDP_COMP_WPEO]			= { MDP_COMP_TYPE_EXTO, 2, MDP_COMP_WPEO },
	[MT8183_MDP_COMP_WPEI2]			= { MDP_COMP_TYPE_WPEI, 1, MDP_COMP_WPEI2 },
	[MT8183_MDP_COMP_WPEO2]			= { MDP_COMP_TYPE_EXTO, 3, MDP_COMP_WPEO2 },
	[MT8183_MDP_COMP_ISP_IMGI]		= { MDP_COMP_TYPE_IMGI, 0, MDP_COMP_ISP_IMGI },
	[MT8183_MDP_COMP_ISP_IMGO]		= { MDP_COMP_TYPE_EXTO, 0, MDP_COMP_ISP_IMGO },
	[MT8183_MDP_COMP_ISP_IMG2O]		= { MDP_COMP_TYPE_EXTO, 1, MDP_COMP_ISP_IMG2O },

	[MT8183_MDP_COMP_CAMIN]			= { MDP_COMP_TYPE_DL_PATH1, 0, MDP_COMP_CAMIN },
	[MT8183_MDP_COMP_CAMIN2]		= { MDP_COMP_TYPE_DL_PATH2, 1, MDP_COMP_CAMIN2 },
	[MT8183_MDP_COMP_RDMA0]			= { MDP_COMP_TYPE_RDMA, 0, MDP_COMP_RDMA0 },
	[MT8183_MDP_COMP_CCORR0]		= { MDP_COMP_TYPE_CCORR, 0, MDP_COMP_CCORR0 },
	[MT8183_MDP_COMP_RSZ0]			= { MDP_COMP_TYPE_RSZ, 0, MDP_COMP_RSZ0 },
	[MT8183_MDP_COMP_RSZ1]			= { MDP_COMP_TYPE_RSZ, 1, MDP_COMP_RSZ1 },
	[MT8183_MDP_COMP_PATH0_SOUT]	= { MDP_COMP_TYPE_PATH1, 0, MDP_COMP_PATH0_SOUT },
	[MT8183_MDP_COMP_PATH1_SOUT]	= { MDP_COMP_TYPE_PATH2, 1, MDP_COMP_PATH1_SOUT },
	[MT8183_MDP_COMP_WROT0]			= { MDP_COMP_TYPE_WROT, 0, MDP_COMP_WROT0 },
	[MT8183_MDP_COMP_WDMA]			= { MDP_COMP_TYPE_WDMA, 0, MDP_COMP_WDMA },
};

static const struct mdp_comp_match mt8195_mdp_comp_matches[MT8195_MDP_MAX_COMP_COUNT] = {
	[MT8195_MDP_COMP_WPEI]			= { MDP_COMP_TYPE_WPEI, 0, MDP_COMP_WPEI },
	[MT8195_MDP_COMP_WPEO]			= { MDP_COMP_TYPE_EXTO, 2, MDP_COMP_WPEO },
	[MT8195_MDP_COMP_WPEI2]			= { MDP_COMP_TYPE_WPEI, 1, MDP_COMP_WPEI2 },
	[MT8195_MDP_COMP_WPEO2]			= { MDP_COMP_TYPE_EXTO, 3, MDP_COMP_WPEO2 },
	[MT8195_MDP_COMP_CAMIN]			= { MDP_COMP_TYPE_DL_PATH1, 0, MDP_COMP_CAMIN },
	[MT8195_MDP_COMP_CAMIN2]		= { MDP_COMP_TYPE_DL_PATH2, 1, MDP_COMP_CAMIN2 },
	[MT8195_MDP_COMP_SPLIT]			= { MDP_COMP_TYPE_SPLIT, 0, MDP_COMP_SPLIT },
	[MT8195_MDP_COMP_SPLIT2]		= { MDP_COMP_TYPE_SPLIT, 1, MDP_COMP_SPLIT2 },
	[MT8195_MDP_COMP_RDMA0]			= { MDP_COMP_TYPE_RDMA, 0, MDP_COMP_RDMA0 },
	[MT8195_MDP_COMP_RDMA1]			= { MDP_COMP_TYPE_RDMA, 1, MDP_COMP_RDMA1 },
	[MT8195_MDP_COMP_RDMA2]			= { MDP_COMP_TYPE_RDMA, 2, MDP_COMP_RDMA2 },
	[MT8195_MDP_COMP_RDMA3]			= { MDP_COMP_TYPE_RDMA, 3, MDP_COMP_RDMA3 },
	[MT8195_MDP_COMP_STITCH]		= { MDP_COMP_TYPE_STITCH, 0, MDP_COMP_STITCH },
	[MT8195_MDP_COMP_FG0]			= { MDP_COMP_TYPE_FG, 0, MDP_COMP_FG0 },
	[MT8195_MDP_COMP_FG1]			= { MDP_COMP_TYPE_FG, 1, MDP_COMP_FG1 },
	[MT8195_MDP_COMP_FG2]			= { MDP_COMP_TYPE_FG, 2, MDP_COMP_FG2 },
	[MT8195_MDP_COMP_FG3]			= { MDP_COMP_TYPE_FG, 3, MDP_COMP_FG3 },
	[MT8195_MDP_COMP_HDR0]			= { MDP_COMP_TYPE_HDR, 0, MDP_COMP_HDR0 },
	[MT8195_MDP_COMP_HDR1]			= { MDP_COMP_TYPE_HDR, 1, MDP_COMP_HDR1 },
	[MT8195_MDP_COMP_HDR2]			= { MDP_COMP_TYPE_HDR, 2, MDP_COMP_HDR2 },
	[MT8195_MDP_COMP_HDR3]			= { MDP_COMP_TYPE_HDR, 3, MDP_COMP_HDR3 },
	[MT8195_MDP_COMP_AAL0]			= { MDP_COMP_TYPE_AAL, 0, MDP_COMP_AAL0 },
	[MT8195_MDP_COMP_AAL1]			= { MDP_COMP_TYPE_AAL, 1, MDP_COMP_AAL1 },
	[MT8195_MDP_COMP_AAL2]			= { MDP_COMP_TYPE_AAL, 2, MDP_COMP_AAL2 },
	[MT8195_MDP_COMP_AAL3]			= { MDP_COMP_TYPE_AAL, 3, MDP_COMP_AAL3 },
	[MT8195_MDP_COMP_RSZ0]			= { MDP_COMP_TYPE_RSZ, 0, MDP_COMP_RSZ0 },
	[MT8195_MDP_COMP_RSZ1]			= { MDP_COMP_TYPE_RSZ, 1, MDP_COMP_RSZ1 },
	[MT8195_MDP_COMP_RSZ2]			= { MDP_COMP_TYPE_RSZ, 2, MDP_COMP_RSZ2 },
	[MT8195_MDP_COMP_RSZ3]			= { MDP_COMP_TYPE_RSZ, 3, MDP_COMP_RSZ3 },
	[MT8195_MDP_COMP_TDSHP0]		= { MDP_COMP_TYPE_TDSHP, 0, MDP_COMP_TDSHP0 },
	[MT8195_MDP_COMP_TDSHP1]		= { MDP_COMP_TYPE_TDSHP, 1, MDP_COMP_TDSHP1 },
	[MT8195_MDP_COMP_TDSHP2]		= { MDP_COMP_TYPE_TDSHP, 2, MDP_COMP_TDSHP2 },
	[MT8195_MDP_COMP_TDSHP3]		= { MDP_COMP_TYPE_TDSHP, 3, MDP_COMP_TDSHP3 },
	[MT8195_MDP_COMP_COLOR0]		= { MDP_COMP_TYPE_COLOR, 0, MDP_COMP_COLOR0 },
	[MT8195_MDP_COMP_COLOR1]		= { MDP_COMP_TYPE_COLOR, 1, MDP_COMP_COLOR1 },
	[MT8195_MDP_COMP_COLOR2]		= { MDP_COMP_TYPE_COLOR, 2, MDP_COMP_COLOR2 },
	[MT8195_MDP_COMP_COLOR3]		= { MDP_COMP_TYPE_COLOR, 3, MDP_COMP_COLOR3 },
	[MT8195_MDP_COMP_OVL0]			= { MDP_COMP_TYPE_OVL, 0, MDP_COMP_OVL0 },
	[MT8195_MDP_COMP_OVL1]			= { MDP_COMP_TYPE_OVL, 1, MDP_COMP_OVL1 },
	[MT8195_MDP_COMP_PAD0]			= { MDP_COMP_TYPE_PAD, 0, MDP_COMP_PAD0 },
	[MT8195_MDP_COMP_PAD1]			= { MDP_COMP_TYPE_PAD, 1, MDP_COMP_PAD1 },
	[MT8195_MDP_COMP_PAD2]			= { MDP_COMP_TYPE_PAD, 2, MDP_COMP_PAD2 },
	[MT8195_MDP_COMP_PAD3]			= { MDP_COMP_TYPE_PAD, 3, MDP_COMP_PAD3 },
	[MT8195_MDP_COMP_TCC0]			= { MDP_COMP_TYPE_TCC, 0, MDP_COMP_TCC0 },
	[MT8195_MDP_COMP_TCC1]			= { MDP_COMP_TYPE_TCC, 1, MDP_COMP_TCC1 },
	[MT8195_MDP_COMP_WROT0]			= { MDP_COMP_TYPE_WROT, 0, MDP_COMP_WROT0 },
	[MT8195_MDP_COMP_WROT1]			= { MDP_COMP_TYPE_WROT, 1, MDP_COMP_WROT1 },
	[MT8195_MDP_COMP_WROT2]			= { MDP_COMP_TYPE_WROT, 2, MDP_COMP_WROT2 },
	[MT8195_MDP_COMP_WROT3]			= { MDP_COMP_TYPE_WROT, 3, MDP_COMP_WROT3 },
	[MT8195_MDP_COMP_MERGE2]		= { MDP_COMP_TYPE_MERGE, 2, MDP_COMP_MERGE2 },
	[MT8195_MDP_COMP_MERGE3]		= { MDP_COMP_TYPE_MERGE, 3, MDP_COMP_MERGE2 },
	[MT8195_MDP_COMP_PQ0_SOUT]		= { MDP_COMP_TYPE_DUMMY, 0, MDP_COMP_PQ0_SOUT },
	[MT8195_MDP_COMP_PQ1_SOUT]		= { MDP_COMP_TYPE_DUMMY, 1, MDP_COMP_PQ1_SOUT },
	[MT8195_MDP_COMP_TO_WARP0MOUT]	= { MDP_COMP_TYPE_DUMMY, 2, MDP_COMP_TO_WARP0MOUT },
	[MT8195_MDP_COMP_TO_WARP1MOUT]	= { MDP_COMP_TYPE_DUMMY, 3, MDP_COMP_TO_WARP1MOUT },
	[MT8195_MDP_COMP_TO_SVPP2MOUT]	= { MDP_COMP_TYPE_DUMMY, 4, MDP_COMP_TO_SVPP2MOUT },
	[MT8195_MDP_COMP_TO_SVPP3MOUT]	= { MDP_COMP_TYPE_DUMMY, 5, MDP_COMP_TO_SVPP3MOUT },
	[MT8195_MDP_COMP_VPP0_SOUT]		= { MDP_COMP_TYPE_DUMMY, 6, MDP_COMP_VPP0_SOUT },
	[MT8195_MDP_COMP_VPP1_SOUT]		= { MDP_COMP_TYPE_DUMMY, 7, MDP_COMP_VPP1_SOUT },
};

static const enum mdp_comp_event mt8183_mdp_event[] = {
	RDMA0_SOF,
	RDMA0_DONE,
	RSZ0_SOF,
	RSZ1_SOF,
	TDSHP0_SOF,
	WROT0_SOF,
	WROT0_DONE,
	WDMA0_SOF,
	WDMA0_DONE,
	ISP_P2_0_DONE,
	ISP_P2_1_DONE,
	ISP_P2_2_DONE,
	ISP_P2_3_DONE,
	ISP_P2_4_DONE,
	ISP_P2_5_DONE,
	ISP_P2_6_DONE,
	ISP_P2_7_DONE,
	ISP_P2_8_DONE,
	ISP_P2_9_DONE,
	ISP_P2_10_DONE,
	ISP_P2_11_DONE,
	ISP_P2_12_DONE,
	ISP_P2_13_DONE,
	ISP_P2_14_DONE,
	WPE_DONE,
	WPE_B_DONE
};

static const enum mdp_comp_event mt8195_mdp_event[] = {
	RDMA0_SOF,
	WROT0_SOF,
	RDMA0_DONE,
	WROT0_DONE,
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
	WROT3_FRAME_DONE
};

static const struct mdp_comp_info mt8183_comp_dt_info[] = {
	[MDP_COMP_TYPE_RDMA]		= {2, 0, 0},
	[MDP_COMP_TYPE_RSZ]			= {1, 0, 0},
	[MDP_COMP_TYPE_WROT]		= {1, 0, 0},
	[MDP_COMP_TYPE_WDMA]		= {1, 0, 0},
	[MDP_COMP_TYPE_PATH1]		= {0, 0, 2},
	[MDP_COMP_TYPE_PATH2]		= {0, 0, 3},
	[MDP_COMP_TYPE_CCORR]		= {1, 0, 0},
	[MDP_COMP_TYPE_IMGI]		= {0, 0, 2},
	[MDP_COMP_TYPE_EXTO]		= {0, 0, 2},
	[MDP_COMP_TYPE_DL_PATH1]	= {2, 2, 1},
	[MDP_COMP_TYPE_DL_PATH2]	= {2, 4, 1},
};

static const struct mdp_comp_info mt8195_comp_dt_info[] = {
	[MDP_COMP_TYPE_SPLIT]		= {1,0,0},
	[MDP_COMP_TYPE_STITCH]		= {1,0,0},
	[MDP_COMP_TYPE_RDMA]		= {1,0,0},
	[MDP_COMP_TYPE_FG]			= {1,0,0},
	[MDP_COMP_TYPE_HDR]			= {1,0,0},
	[MDP_COMP_TYPE_AAL]			= {1,0,0},
	[MDP_COMP_TYPE_RSZ]			= {1,0,0},
	[MDP_COMP_TYPE_TDSHP]		= {1,0,0},
	[MDP_COMP_TYPE_COLOR]		= {1,0,0},
	[MDP_COMP_TYPE_OVL]			= {1,0,0},
	[MDP_COMP_TYPE_PAD]			= {1,0,0},
	[MDP_COMP_TYPE_TCC]			= {1,0,0},
	[MDP_COMP_TYPE_WROT]		= {1,0,0},
	[MDP_COMP_TYPE_MERGE]		= {1,0,0},
};

static const struct mtk_mdp_driver_data mt8183_mdp_driver_data = {
	.event = mt8183_mdp_event,
	.event_len = ARRAY_SIZE(mt8183_mdp_event),
	.comp_list = &mt8183_comp_list,
	.comp_match = mt8183_mdp_comp_matches,
	.comp_match_len = ARRAY_SIZE(mt8183_mdp_comp_matches),
	.comp_info = mt8183_comp_dt_info,
	.comp_info_len = ARRAY_SIZE(mt8183_comp_dt_info),
};

static const struct mtk_mdp_driver_data mt8195_mdp_driver_data = {
	.event = mt8195_mdp_event,
	.event_len = ARRAY_SIZE(mt8195_mdp_event),
	.comp_list = &mt8195_comp_list,
	.comp_match = mt8195_mdp_comp_matches,
	.comp_match_len = ARRAY_SIZE(mt8195_mdp_comp_matches),
	.comp_info = mt8195_comp_dt_info,
	.comp_info_len = ARRAY_SIZE(mt8195_comp_dt_info),
};

static const struct of_device_id mdp_of_ids[] = {
	{ .compatible = "mediatek,mt8183-mdp3",
	  .data = &mt8183_mdp_driver_data,
	},
	{ .compatible = "mediatek,mt8195-mdp3",
	  .data = &mt8195_mdp_driver_data,
	},
	{},
};
MODULE_DEVICE_TABLE(of, mdp_of_ids);

struct platform_device *mdp_get_plat_device(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *mdp_node;
	struct platform_device *mdp_pdev;

	mdp_node = of_parse_phandle(dev->of_node, "mediatek,mdp3", 0);
	if (!mdp_node) {
		dev_err(dev, "can't get mdp node\n");
		return NULL;
	}

	mdp_pdev = of_find_device_by_node(mdp_node);
	of_node_put(mdp_node);
	if (WARN_ON(!mdp_pdev)) {
		dev_err(dev, "mdp pdev failed\n");
		return NULL;
	}

	return mdp_pdev;
}
EXPORT_SYMBOL_GPL(mdp_get_plat_device);

int mdp_vpu_get_locked(struct mdp_dev *mdp)
{
	int ret = 0;

	if (mdp->vpu_count++ == 0) {
		ret = rproc_boot(mdp->rproc_handle);
		if (ret) {
			dev_err(&mdp->pdev->dev,
				"vpu_load_firmware failed %d\n", ret);
			goto err_load_vpu;
		}
		ret = mdp_vpu_register(mdp);
		if (ret) {
			dev_err(&mdp->pdev->dev,
				"mdp_vpu register failed %d\n", ret);
			goto err_reg_vpu;
		}
		ret = mdp_vpu_dev_init(&mdp->vpu, mdp->scp, &mdp->vpu_lock);
		if (ret) {
			dev_err(&mdp->pdev->dev,
				"mdp_vpu device init failed %d\n", ret);
			goto err_init_vpu;
		}
	}
	return 0;

err_init_vpu:
	mdp_vpu_unregister(mdp);
err_reg_vpu:
err_load_vpu:
	mdp->vpu_count--;
	return ret;
}

void mdp_vpu_put_locked(struct mdp_dev *mdp)
{
	if (--mdp->vpu_count == 0) {
		mdp_vpu_dev_deinit(&mdp->vpu);
		mdp_vpu_unregister(mdp);
	}
}

static int mdp_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mdp_dev *mdp;
	struct mtk_mdp_driver_data *data;
	int ret;

	mdp = devm_kzalloc(dev, sizeof(*mdp), GFP_KERNEL);
	if (!mdp)
		return -ENOMEM;

	mdp->pdev = pdev;
	mdp->data = of_device_get_match_data(&pdev->dev);


	ret = mdp_component_init(mdp);
	if (ret) {
		dev_err(dev, "Failed to initialize mdp components\n");
		goto err_return;
	}

	mdp->job_wq = alloc_workqueue(MDP_MODULE_NAME, WQ_FREEZABLE, 0);
	if (!mdp->job_wq) {
		dev_err(dev, "Unable to create job workqueue\n");
		ret = -ENOMEM;
		goto err_deinit_comp;
	}

	mdp->clock_wq = alloc_workqueue(MDP_MODULE_NAME "-clock", WQ_FREEZABLE,
					0);
	if (!mdp->clock_wq) {
		dev_err(dev, "Unable to create clock workqueue\n");
		ret = -ENOMEM;
		goto err_destroy_job_wq;
	}

	mdp->scp = scp_get(pdev);
	if (!mdp->scp) {
		dev_err(&pdev->dev, "Could not get scp device\n");
		ret = -ENODEV;
		goto err_destroy_clock_wq;
	}

	mdp->rproc_handle = scp_get_rproc(mdp->scp);
	dev_info(&pdev->dev, "MDP rproc_handle: %pK", mdp->rproc_handle);

	mutex_init(&mdp->vpu_lock);
	mutex_init(&mdp->m2m_lock);

	mdp->cmdq_clt = cmdq_mbox_create(dev, 0);
	if (IS_ERR(mdp->cmdq_clt)) {
		ret = PTR_ERR(mdp->cmdq_clt);
		goto err_put_scp;
	}

	init_waitqueue_head(&mdp->callback_wq);
	ida_init(&mdp->mdp_ida);
	platform_set_drvdata(pdev, mdp);
#ifdef MDP_DEBUG
	mdp_debug_init(pdev);
#endif

	vb2_dma_contig_set_max_seg_size(&pdev->dev, DMA_BIT_MASK(32));

	ret = v4l2_device_register(dev, &mdp->v4l2_dev);
	if (ret) {
		dev_err(dev, "Failed to register v4l2 device\n");
		ret = -EINVAL;
		goto err_mbox_destroy;
	}

	ret = mdp_m2m_device_register(mdp);
	if (ret) {
		v4l2_err(&mdp->v4l2_dev, "Failed to register m2m device\n");
		goto err_unregister_device;
	}

	dev_dbg(dev, "mdp-%d registered successfully\n", pdev->id);
	return 0;

err_unregister_device:
	v4l2_device_unregister(&mdp->v4l2_dev);
err_mbox_destroy:
	cmdq_mbox_destroy(mdp->cmdq_clt);
err_put_scp:
	scp_put(mdp->scp);
err_destroy_clock_wq:
	destroy_workqueue(mdp->clock_wq);
err_destroy_job_wq:
	destroy_workqueue(mdp->job_wq);
err_deinit_comp:
	mdp_component_deinit(mdp);
err_return:
	dev_dbg(dev, "Errno %d\n", ret);
	return ret;
}

static int mdp_remove(struct platform_device *pdev)
{
	struct mdp_dev *mdp = platform_get_drvdata(pdev);

	mdp_m2m_device_unregister(mdp);
	v4l2_device_unregister(&mdp->v4l2_dev);

	scp_put(mdp->scp);

	destroy_workqueue(mdp->job_wq);
	destroy_workqueue(mdp->clock_wq);

	pm_runtime_disable(&pdev->dev);

	vb2_dma_contig_clear_max_seg_size(&pdev->dev);
	mdp_component_deinit(mdp);

#ifdef MDP_DEBUG
	mdp_debug_deinit();
#endif

	mdp_vpu_shared_mem_free(&mdp->vpu);

	dev_dbg(&pdev->dev, "%s driver unloaded\n", pdev->name);
	return 0;
}

static int __maybe_unused mdp_suspend(struct device *dev)
{
	struct mdp_dev *mdp = dev_get_drvdata(dev);
	int ret;

	atomic_set(&mdp->suspended, 1);

	if (atomic_read(&mdp->job_count)) {
		ret = wait_event_timeout(mdp->callback_wq,
					 !atomic_read(&mdp->job_count),
					 2 * HZ);
		if (ret == 0) {
			dev_err(dev,
				"%s:flushed cmdq task incomplete, count=%d\n",
				__func__, atomic_read(&mdp->job_count));
			return -EBUSY;
		}
	}

	return 0;
}

static int __maybe_unused mdp_resume(struct device *dev)
{
	struct mdp_dev *mdp = dev_get_drvdata(dev);

	atomic_set(&mdp->suspended, 0);

	return 0;
}

static const struct dev_pm_ops mdp_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(mdp_suspend, mdp_resume)
};

static struct platform_driver mdp_driver = {
	.probe		= mdp_probe,
	.remove		= mdp_remove,
	.driver = {
		.name	= MDP_MODULE_NAME,
		.pm	= &mdp_pm_ops,
		.of_match_table = of_match_ptr(mdp_of_ids),
	},
};

module_platform_driver(mdp_driver);

MODULE_AUTHOR("Ping-Hsun Wu <ping-hsun.wu@mediatek.com>");
MODULE_DESCRIPTION("Mediatek image processor 3 driver");
MODULE_LICENSE("GPL v2");

