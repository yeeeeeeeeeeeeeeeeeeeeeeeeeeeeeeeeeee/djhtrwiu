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

#include "mtk_cam-scp.h"
#include "mtk_cam-v4l2-util.h"

#define CAM_A_MAX_WIDTH			3328
#define CAM_A_MAX_HEIGHT		2496
#define CAM_B_MAX_WIDTH			5376
#define CAM_B_MAX_HEIGHT		4032

#define CAM_MIN_WIDTH			80
#define CAM_MIN_HEIGHT			60

#define IMG_MAX_WIDTH			CAM_B_MAX_WIDTH
#define IMG_MAX_HEIGHT			CAM_B_MAX_HEIGHT
#define IMG_MIN_WIDTH			CAM_MIN_WIDTH
#define IMG_MIN_HEIGHT			CAM_MIN_HEIGHT

#define RRZ_MAX_WIDTH			CAM_B_MAX_WIDTH
#define RRZ_MAX_HEIGHT			CAM_B_MAX_HEIGHT
#define RRZ_MIN_WIDTH			CAM_MIN_WIDTH
#define RRZ_MIN_HEIGHT			CAM_MIN_HEIGHT

#define R_IMGO				BIT(0)
#define R_RRZO				BIT(1)
#define R_AAO				BIT(3)
#define R_AFO				BIT(4)
#define R_LCSO				BIT(5)
#define R_PDO				BIT(6)
#define R_LMVO				BIT(7)
#define R_FLKO				BIT(8)
#define R_RSSO				BIT(9)
#define R_PSO				BIT(10)

#define CQ_BUFFER_COUNT			3
#define IRQ_DATA_BUF_SIZE		4
#define CQ_ADDRESS_OFFSET		0x640

#define ISP_COMPOSING_MAX_NUM		4
#define ISP_FRAME_COMPOSING_MAX_NUM	3

#define IRQ_STAT_STR	"cam%c, SOF_%d irq(0x%x), " \
			"dma(0x%x), frame_num(%d)/cq_num(%d), " \
			"fbc1(0x%x), fbc2(0x%x)\n"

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

/* State for struct mtk_isp_p1_ctx: composer_state */
enum  {
	SCP_ON = 0,
	SCP_OFF
};

enum {
	IMG_FMT_UNKNOWN		= 0x0000,
	IMG_FMT_BAYER8		= 0x2200,
	IMG_FMT_BAYER10,
	IMG_FMT_BAYER12,
	IMG_FMT_BAYER14,
	IMG_FMT_FG_BAYER8,
	IMG_FMT_FG_BAYER10,
	IMG_FMT_FG_BAYER12,
	IMG_FMT_FG_BAYER14,
};

enum {
	RAW_PXL_ID_B = 0,
	RAW_PXL_ID_GB,
	RAW_PXL_ID_GR,
	RAW_PXL_ID_R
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
	enum mtk_isp_scp_type type;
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

/*
 * struct isp_device - the ISP device information
 *
 * @dev: Pointer to struct device
 * @regs: Camera ISP base register address
 * @spinlock_irq: Used to protect register read/write data
 * @current_frame: The sequence number of processing frame
 * @meta0_vb2_index: Meta0 vb2 buffer index, set when SOF
 * @meta1_vb2_index: Meta1 vb2 buffer index, set when SOF
 * @sof_count: The accumulated SOF counter
 * @isp_hw_module: Identity camera A or B
 *
 */
struct isp_device {
	struct device *dev;
	void __iomem *regs;
	spinlock_t spinlock_irq; /* ISP reg setting integrity */
	unsigned int current_frame;
	unsigned int meta0_vb2_index;
	unsigned int meta1_vb2_index;
	u8 sof_count;
	u8 isp_hw_module;
};

/*
 * struct mtk_isp_p1_ctx - the ISP device information
 *
 * @composer_txlist: Queue for SCP TX data including SCP_ISP_CMD & SCP_ISP_FRAME
 * @composer_tx_thread: TX Thread for SCP data tranmission
 * @cmd_queued: The number of SCP_ISP_CMD commands will be sent
 * @ipi_occupied: The total number of SCP TX data has beent sent
 * @scp_state: The state of SCP control
 * @composing_frame: The total number of SCP_ISP_FRAME has beent sent
 * @composed_frame_id: The ack. frame sequence by SCP
 * @composer_deinit_thread: The de-initialized thread
 * @p1_enqueue_list: Queue for ISP frame buffers
 * @isp_deque_thread: Thread for handling ISP frame buffers dequeue
 * @irq_event_datas: Ring buffer for struct mtk_cam_dev_stat_event_data data
 * @irq_data_start: Start index of irq_event_datas ring buffer
 * @irq_data_end: End index of irq_event_datas ring buffer
 * @irq_dequeue_lock: Lock to protect irq_event_datas ring buffer
 * @scp_mem_pa: DMA address for SCP device
 * @scp_mem_iova: DMA address for ISP HW DMA devices
 * @frame_seq_no: Sequence number for ISP frame buffer
 * @isp_hw_module: Active camera HW module
 * @num_clks: The number of driver's clock
 * @clk_list: The list of clock data
 * @lock: Lock to protect context operations
 *
 */
struct mtk_isp_p1_ctx {
	struct isp_queue composer_txlist;
	struct isp_thread composer_tx_thread;
	atomic_t cmd_queued;
	atomic_t ipi_occupied;
	atomic_t scp_state;
	atomic_t composing_frame;
	atomic_t composed_frame_id;
	struct isp_thread composer_deinit_thread;
	struct isp_queue p1_enqueue_list;
	struct isp_thread isp_deque_thread;
	struct mtk_cam_dev_stat_event_data irq_event_datas[IRQ_DATA_BUF_SIZE];
	atomic_t irq_data_start;
	atomic_t irq_data_end;
	spinlock_t irq_dequeue_lock; /* ISP frame dequeuq protection */
	dma_addr_t scp_mem_pa;
	dma_addr_t scp_mem_iova;
	int frame_seq_no;
	unsigned int isp_hw_module;
	unsigned int isp_raw_path;
	unsigned int num_clks;
	struct clk_bulk_data *clk_list;
	struct mutex lock; /* Protect context operations */
};

struct isp_p1_device {
	struct platform_device *pdev;
	struct platform_device *scp_pdev;
	struct rproc *rproc_handle;
	struct mtk_isp_p1_ctx isp_ctx;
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

int mtk_isp_power_init(struct mtk_cam_dev *cam_dev);
int mtk_isp_power_release(struct device *dev);
int mtk_isp_config(struct device *dev);
void mtk_isp_req_enqueue(struct device *dev, struct media_request *req);
void mtk_isp_enqueue(struct device *dev, unsigned int dma_port,
		     struct mtk_cam_dev_buffer *buffer);
void mtk_isp_req_flush_buffers(struct device *dev);

#endif /*__CAMERA_ISP_H*/
