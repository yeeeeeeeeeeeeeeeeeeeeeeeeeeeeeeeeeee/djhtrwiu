/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 */

#ifndef __CAMERA_ISP_H
#define __CAMERA_ISP_H

#include <linux/cdev.h>
#include <linux/clk.h>
#include <linux/interrupt.h>
#include <linux/ioctl.h>
#include <linux/irqreturn.h>
#include <linux/miscdevice.h>
#include <linux/pm_qos.h>
#include <linux/scatterlist.h>

#include "mtk_cam-dev.h"
#include "mtk_cam-scp.h"

#define CAM_A_MAX_WIDTH		3328U
#define CAM_A_MAX_HEIGHT	2496U
#define CAM_B_MAX_WIDTH		5376U
#define CAM_B_MAX_HEIGHT	4032U

#define CAM_MIN_WIDTH		80U
#define CAM_MIN_HEIGHT		60U

#define IMG_MAX_WIDTH		CAM_B_MAX_WIDTH
#define IMG_MAX_HEIGHT		CAM_B_MAX_HEIGHT
#define IMG_MIN_WIDTH		CAM_MIN_WIDTH
#define IMG_MIN_HEIGHT		CAM_MIN_HEIGHT

#define RRZ_MAX_WIDTH		CAM_B_MAX_WIDTH
#define RRZ_MAX_HEIGHT		CAM_B_MAX_HEIGHT
#define RRZ_MIN_WIDTH		CAM_MIN_WIDTH
#define RRZ_MIN_HEIGHT		CAM_MIN_HEIGHT

#define R_IMGO		BIT(0)
#define R_RRZO		BIT(1)
#define R_AAO		BIT(3)
#define R_AFO		BIT(4)
#define R_LCSO		BIT(5)
#define R_PDO		BIT(6)
#define R_LMVO		BIT(7)
#define R_FLKO		BIT(8)
#define R_RSSO		BIT(9)
#define R_PSO		BIT(10)

#define ISP_COMPOSING_MAX_NUM		4
#define ISP_FRAME_COMPOSING_MAX_NUM	3

#define IRQ_DATA_BUF_SIZE		4
#define COMPOSRE_EVENT_BUF_SIZE		4

#define CQ_ADDRESS_OFFSET		0x640
#define CQ_BUFFER_COUNT			3

#define IRQ_STAT_STR "cam%c, SOF_%d irq(0x%x), " \
			"dma(0x%x), frame_num(%d)/cq_num(%d)\n"

/*
 * In order with the sequence of device nodes defined in dtsi rule,
 * one hardware module should be mapping to one node.
 */
enum isp_dev_node_enum {
	ISP_CAMSYS_CONFIG_IDX = 0,
	ISP_CAM_UNI_IDX,
	ISP_CAM_A_IDX,
	ISP_CAM_B_IDX,
	ISP_DEV_NODE_NUM
};

/* Image RAW path for ISP P1 module. */
enum isp_raw_path_enum {
	ISP_PROCESS_RAW_PATH = 0,
	ISP_PURE_RAW_PATH
};

enum {
	img_fmt_unknown		= 0x0000,
	img_fmt_raw_start	= 0x2200,
	img_fmt_bayer8		= img_fmt_raw_start,
	img_fmt_bayer10,
	img_fmt_bayer12,
	img_fmt_bayer14,
	img_fmt_fg_bayer8,
	img_fmt_fg_bayer10,
	img_fmt_fg_bayer12,
	img_fmt_fg_bayer14,
};

enum {
	raw_pxl_id_b   = 0,
	raw_pxl_id_gb,
	raw_pxl_id_gr,
	raw_pxl_id_r
};

enum {
	default_pixel_mode = 0,
	one_pixel_mode,
	two_pixel_mode,
	four_pixel_mode,
	pixel_mode_num,
};

enum mtk_isp_scp_ipi_type {
	SCP_ISP_CMD = 0,
	SCP_ISP_FRAME,
};

struct isp_queue {
	struct list_head queue;
	atomic_t queue_cnt;
	spinlock_t lock; /* queue attributes protection */
};

struct isp_thread {
	struct task_struct *thread;
	wait_queue_head_t wq;
};

struct mtk_isp_queue_work {
	union {
		struct mtk_isp_scp_p1_cmd cmd;
		struct p1_frame_param frameparams;
	};
	struct list_head list_entry;
	enum mtk_isp_scp_ipi_type type;
};

struct mtk_cam_dev_stat_event_data {
	__u32 frame_seq_no;
	__u32 meta0_vb2_index;
	__u32 meta1_vb2_index;
	__u32 irq_status_mask;
	__u32 dma_status_mask;
};

struct mtk_isp_queue_job {
	struct list_head list_entry;
	struct list_head list_buf;
	unsigned int request_fd;
	unsigned int frame_seq_no;
};

struct isp_clk_struct {
	int num_clks;
	struct clk_bulk_data *clk_list;
};

struct isp_device {
	struct device *dev;
	void __iomem *regs;
	int irq;
	spinlock_t spinlock_irq; /* ISP reg setting integrity */
	unsigned int current_frame;
	unsigned int meta0_vb2_index;
	unsigned int meta1_vb2_index;
	u8 sof_count;
	u8 isp_hw_module;
};

struct mtk_isp_p1_ctx {
	struct isp_queue composer_txlist;
	struct isp_thread composer_tx_thread;
	atomic_t cmd_queued;
	struct mutex composer_tx_lock; /* isp composer work protection */

	struct isp_thread composer_rx_thread;
	struct mtk_isp_scp_p1_cmd composer_evts[COMPOSRE_EVENT_BUF_SIZE];
	atomic_t composer_evts_start;
	atomic_t composer_evts_end;
	spinlock_t composer_evts_lock; /* SCP events protection */
	/* increase after ipi */
	atomic_t ipi_occupied;
	/* increase after frame enqueue */
	atomic_t composing_frame;
	/* current composed frame id */
	atomic_t composed_frame_id;

	struct isp_queue p1_enqueue_list;

	struct isp_thread isp_deque_thread;
	struct mtk_cam_dev_stat_event_data irq_event_datas[IRQ_DATA_BUF_SIZE];
	atomic_t irq_data_start;
	atomic_t irq_data_end;
	spinlock_t irq_dequeue_lock; /* ISP frame dequeuq protection */

	dma_addr_t scp_mem_pa;
	dma_addr_t scp_mem_iova;
	struct sg_table sgtable;

	/* increase after open, decrease when close */
	atomic_t isp_user_cnt;
	/* frame sequence number, increase per en-queue*/
	int frame_seq_no;
	unsigned int isp_hw_module;
	unsigned int isp_raw_path;
	unsigned int enable_dma_ports;

	void (*composer_deinit_donecb)(void *isp_ctx);

	struct list_head list;
};

struct isp_p1_device {
	struct platform_device *pdev;

	/* for SCP driver  */
	struct platform_device *scp_pdev;
	struct rproc *rproc_handle;

	struct mtk_isp_p1_ctx isp_ctx;
	struct isp_clk_struct isp_clk;
	struct mtk_cam_dev cam_dev;
	struct isp_device isp_devs[ISP_DEV_NODE_NUM];
};

static inline struct isp_p1_device *
p1_ctx_to_dev(const struct mtk_isp_p1_ctx *__p1_ctx)
{
	return container_of(__p1_ctx, struct isp_p1_device, isp_ctx);
}

static inline struct isp_p1_device *get_p1_device(struct device *dev)
{
	return ((struct isp_p1_device *)dev_get_drvdata(dev));
}

int isp_composer_init(struct mtk_isp_p1_ctx *isp_ctx);
int isp_composer_hw_init(struct mtk_isp_p1_ctx *isp_ctx);
void isp_composer_meta_config(struct mtk_isp_p1_ctx *isp_ctx,
			      unsigned int dma);
void isp_composer_hw_config(struct mtk_isp_p1_ctx *isp_ctx,
			    struct p1_config_param *config_param);
void isp_composer_stream(struct mtk_isp_p1_ctx *isp_ctx, int on);
void isp_composer_hw_deinit(struct mtk_isp_p1_ctx *isp_ctx,
			    void (*donecb)(void *data));
void isp_composer_enqueue(struct mtk_isp_p1_ctx *isp_ctx,
			  void *data,
			  enum mtk_isp_scp_ipi_type type);

/**
 * mtk_isp_open - open isp driver and initialize related resources.
 *
 * @dev:	isp device.
 *
 */
int mtk_isp_open(struct device *dev);

/**
 * mtk_isp_release - release isp driver and related resources.
 *
 * @dev:	isp device.
 *
 */
int mtk_isp_release(struct device *dev);

/**
 * mtk_isp_config - output image & meta data configuration.
 *
 * @dev:	isp device.
 *
 */
int mtk_isp_config(struct device *dev);

/**
 * mtk_isp_req_enqueue - enqueue a frame bundle (per-frame basis) to ISP driver.
 *
 * @dev:	isp device.
 * @frameparamsbase: pointer to &struct mtk_cam_dev_start_param.
 *
 */
int mtk_isp_req_enqueue(struct device *dev,
			struct mtk_cam_dev_start_param *frameparamsbase);

/**
 * mtk_isp_enqueue - enqueue a single frame to ISP driver
 * for non-per-frame DMA.
 *
 * @dev:	isp device.
 * @buffer: pointer to &struct mtk_cam_dev_buffer.
 *
 */
int mtk_isp_enqueue(struct device *dev,
		    unsigned int dma_idx,
		    struct mtk_cam_dev_buffer *buffer);
#endif /*__CAMERA_ISP_H*/
