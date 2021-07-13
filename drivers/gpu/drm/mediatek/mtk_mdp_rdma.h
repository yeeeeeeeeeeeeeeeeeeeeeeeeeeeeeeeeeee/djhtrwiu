/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#ifndef __MTK_MDP_RDMA_H__
#define __MTK_MDP_RDMA_H__

enum rdma_format {
	RDMA_INPUT_FORMAT_RGB565 = 0,
	RDMA_INPUT_FORMAT_RGB888 = 1,
	RDMA_INPUT_FORMAT_RGBA8888 = 2,
	RDMA_INPUT_FORMAT_ARGB8888 = 3,
	RDMA_INPUT_FORMAT_UYVY = 4,
	RDMA_INPUT_FORMAT_YUY2 = 5,
	RDMA_INPUT_FORMAT_Y8 = 7,
	RDMA_INPUT_FORMAT_YV12 = 8,
	RDMA_INPUT_FORMAT_UYVY_3PL = 9,
	RDMA_INPUT_FORMAT_NV12 = 12,
	RDMA_INPUT_FORMAT_UYVY_2PL = 13,
	RDMA_INPUT_FORMAT_Y410 = 14
};

enum rdma_profile {
	RDMA_CSC_RGB_TO_JPEG = 0,
	RDMA_CSC_RGB_TO_FULL709 = 1,
	RDMA_CSC_RGB_TO_BT601 = 2,
	RDMA_CSC_RGB_TO_BT709 = 3,
	RDMA_CSC_JPEG_TO_RGB = 4,
	RDMA_CSC_FULL709_TO_RGB = 5,
	RDMA_CSC_BT601_TO_RGB = 6,
	RDMA_CSC_BT709_TO_RGB = 7,
	RDMA_CSC_JPEG_TO_BT601 = 8,
	RDMA_CSC_JPEG_TO_BT709 = 9,
	RDMA_CSC_BT601_TO_JPEG = 10,
	RDMA_CSC_BT709_TO_BT601 = 11,
	RDMA_CSC_BT601_TO_BT709 = 12
};

enum rdma_encode {
	RDMA_ENCODE_NONE = 0,
	RDMA_ENCODE_AFBC = 1,
	RDMA_ENCODE_HYFBC = 2,
	RDMA_ENCODE_UFO_DCP = 3
};

enum rdma_block {
	RDMA_BLOCK_NONE = 0,
	RDMA_BLOCK_8x8 = 1,
	RDMA_BLOCK_8x16 = 2,
	RDMA_BLOCK_8x32 = 3,
	RDMA_BLOCK_16x8 = 4,
	RDMA_BLOCK_16x16 = 5,
	RDMA_BLOCK_16x32 = 6,
	RDMA_BLOCK_32x8 = 7,
	RDMA_BLOCK_32x16 = 8,
	RDMA_BLOCK_32x32 = 9
};

struct mtk_mdp_rdma_cfg {
	enum rdma_encode encode_type;
	enum rdma_block block_size;
	enum rdma_profile profile;
	unsigned int source_width;
	unsigned int addr0;
	unsigned int addr1;
	unsigned int addr2;
	unsigned int width;
	unsigned int height;
	unsigned int x_left;
	unsigned int y_top;
	bool csc_enable;
	int fmt;
};

struct mtk_mdp_rdma_fifo {
	int read_request_type;
	int command_div;
	int ext_preutra_en;
	int ultra_en;
	int pre_ultra_en;
	int ext_ultra_en;
	int extrd_arb_max_0;
	int buf_resv_size_0;
	int issue_req_th_0;
	int ultra_h_con_0;
	int ultra_l_con_0;
};

void mtk_mdp_rdma_start(void __iomem *base,
			struct cmdq_pkt *cmdq_pkt,
			struct cmdq_client_reg *cmdq_base);

void mtk_mdp_rdma_stop(void __iomem *base,
		       struct cmdq_pkt *cmdq_pkt,
		       struct cmdq_client_reg *cmdq_base);

void mtk_mdp_rdma_fifo_config(void __iomem *base,
			      struct cmdq_pkt *cmdq_pkt,
			      struct cmdq_client_reg *cmdq_base,
			      const struct mtk_mdp_rdma_fifo *fifo);

void mtk_mdp_rdma_config(void __iomem *base,
			 struct mtk_mdp_rdma_cfg *cfg,
			 struct cmdq_pkt *cmdq_pkt,
			 struct cmdq_client_reg *cmdq_base);

#endif // __MTK_MDP_RDMA_H__

