/* SPDX-License-Identifier: GPL-2.0 */
//
// Copyright (c) 2018 MediaTek Inc.

#ifndef __MTK_FD_HW_H__
#define __MTK_FD_HW_H__

#include <linux/io.h>

#define FD_WR32(v, a) \
do { \
	__raw_writel((v), (void __force __iomem *)((a))); \
	mb(); /* ensure written */ \
} while (0)

#define FD_RD32(addr) ioread32((void *)addr)

#define FD_INT_EN		0x15c
#define FD_INT			0x168
#define FD_RESULT		0x178
#define FD_IRQ_MASK		0x001

#define RS_BUF_SIZE_MAX		2288788

#define MTK_FD_MAX_NO		1024
#define MAX_FACE_SEL_NUM	(MTK_FD_MAX_NO + 2)

/* The max number of face sizes could be detected, for feature scaling */
#define FACE_SIZE_NUM_MAX	14
/* FACE_SIZE_NUM_MAX + 1, first scale for input image W/H */
#define FD_SCALE_NUM		15
/* Number of Learning data sets */
#define LEARNDATA_NUM		18

enum fd_state {
	FD_INI,
	FD_ENQ,
	FD_CBD,
};

struct fd_buffer {
	__u64 va;	/* used by APMCU access */
	__u32 pa;	/* used by CM4 access */
	__u32 iova;	/* used by HW access */
} __packed;

struct fd_manager_ctx {
	struct fd_buffer learn_data_buf[2][LEARNDATA_NUM];
	struct fd_buffer fd_config;
	struct fd_buffer rs_config;
	struct fd_buffer fd_result;
	struct fd_buffer rs_result;
	struct fd_buffer src_img;
} __packed;

enum fd_scp_cmd {
	FD_CMD_INIT,
	FD_CMD_ENQ,
	FD_CMD_EXIT,
};

struct fd_face_result {
	__u64 face_idx:12, type:1, x0:10, y0:10, x1:10, y1:10,
		fcv:18, rip_dir:4, rop_dir:3, det_size:5;
};

struct fd_user_output {
	struct fd_face_result face[MAX_FACE_SEL_NUM];
	__u16 face_number;
};

struct fd_hw_param {
	u32 frame_id;
	u16 src_img_h;
	u16 src_img_w;
	struct fd_buffer src_img;
	struct fd_buffer fd_user_param;
	struct fd_buffer fd_user_result;
} __packed;

struct ipi_message {
	u8 cmd_id;
	union {
		struct fd_buffer fd_manager;
		struct fd_hw_param fd_param;
	};
} __packed;

struct mtk_fd_hw {
	struct clk *fd_clk;
	struct rproc *rproc_handle;
	struct platform_device *scp_pdev;
	struct fd_buffer scp_mem;
	wait_queue_head_t wq;
	void __iomem *fd_base;
	atomic_t fd_user_cnt;
	enum fd_state state;
	u32 fd_irq_result;
	/* Ensure only one job in hw */
	struct mutex fd_hw_lock;
};

int mtk_fd_hw_job_exec(struct mtk_fd_hw *fd_hw, struct fd_hw_param *fd_param);
int mtk_fd_hw_connect(struct mtk_fd_hw *fd_hw);
int mtk_fd_hw_disconnect(struct mtk_fd_hw *fd_hw);
int mtk_fd_hw_streamon(struct mtk_fd_hw *fd_hw);
int mtk_fd_hw_streamoff(struct mtk_fd_hw *fd_hw);

#endif/*__MTK_FD_HW_H__*/
