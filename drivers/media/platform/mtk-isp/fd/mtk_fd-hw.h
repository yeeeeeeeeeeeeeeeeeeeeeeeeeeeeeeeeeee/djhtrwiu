/* SPDX-License-Identifier: GPL-2.0
 * Copyright (C) 2015 MediaTek Inc.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

#ifndef __MTK_FD_HW_H__
#define __MTK_FD_HW_H__

#include <linux/io.h>
#define SIG_ERESTARTSYS 512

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
#define VA_OFFSET		0xffff000000000000

#define MTK_FD_MAX_NO		1024
#define MAX_FACE_SEL_NUM	(MTK_FD_MAX_NO + 2)

/* The max number of face sizes could be detected, for feature scaling */
#define FACE_SIZE_NUM_MAX	14

/* FACE_SIZE_NUM_MAX + 1, first scale for input image W/H */
#define FD_SCALE_NUM		15

/* Number of Learning data sets */
#define LEARNDATA_NUM		18

#define mtk_fd_us_to_jiffies(us) \
	((((unsigned long)(us) / 1000) * HZ + 512) >> 10)

enum fd_irq {
	FD_IRQ_IDX = 0,
	FD_IRQ_IDX_NUM
};

enum fd_state {
	FD_INI,
	FD_ENQ,
	FD_CBD,
};

enum stream_stat {
	STREAM_OFF,
	STREAM_ON,
};

struct fd_buffer {
	__u64 va;	/* used by APMCU access */
	__u32 pa;	/* used by CM4 access */
	__u32 iova;	/* used by HW access */
} __packed;

struct ipi_fd_enq_param {
	u8 source_img_fmt;
	struct fd_buffer output_addr;
	struct fd_buffer src_y;
	struct fd_buffer src_uv;
	struct fd_buffer config_addr;
} __packed;

struct fd_manager_ctx {
	struct fd_buffer learn_data_buf[2][LEARNDATA_NUM];
	struct fd_buffer fd_config;
	struct fd_buffer rs_config;
	struct fd_buffer fd_result;
	struct fd_buffer rs_result;
	struct fd_buffer src_img;
} __packed;

enum fd_img_format {
	FMT_VYUY = 2,
	FMT_UYVY,
	FMT_YVYU,
	FMT_YUYV,
};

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
	dev_t fd_devno;
	struct clk *fd_clk;
	enum fd_state state;
	wait_queue_head_t wq;
	u32 fd_irq_result;
	void __iomem *fd_base;
	struct sg_table sgtable;
	struct platform_device *scp_pdev;
	struct rproc *rproc_handle;
	atomic_t fd_user_cnt;
	/* Ensure only one job in hw */
	struct mutex fd_hw_lock;
};

int mtk_fd_hw_job_exec(struct mtk_fd_hw *fd_hw,
		       struct fd_hw_param *fd_param);

int mtk_fd_hw_connect(struct mtk_fd_hw *fd_hw);

int mtk_fd_hw_disconnect(struct mtk_fd_hw *fd_hw);

int mtk_fd_hw_streamon(struct mtk_fd_hw *fd_hw);

int mtk_fd_hw_streamoff(struct mtk_fd_hw *fd_hw);

#endif/*__MTK_FD_HW_H__*/
