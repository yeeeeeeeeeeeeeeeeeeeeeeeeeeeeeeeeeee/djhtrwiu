/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2025 MediaTek Inc.
 */

#ifndef MTK_APU_RPROC_H
#define MTK_APU_RPROC_H

#include <linux/firmware.h>
#include <linux/mailbox_client.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/remoteproc.h>
#include <linux/remoteproc/mtk_apu.h>
#include <linux/remoteproc/mtk_apu_config.h>
#include <linux/remoteproc/mtk_apu_hw_logger.h>
#include <linux/timer.h>
#include <linux/types.h>
#include <linux/workqueue.h>

#include "mtk_apu_ipi_config.h"

#define MBOX_HOST_CONFIG_ADDR (0x48)

#define CONFIG_SIZE		(round_up(sizeof(struct mtk_apu_config_v1), PAGE_SIZE))
#define DRAM_OFFSET		(0x00000UL)
#define TCM_OFFSET		(0x4d000000UL)
#define CODE_BUF_DA		(DRAM_OFFSET)
#define MTK_APU_SEC_FW_IOVA	(0x200000UL)
#define MDLA_RESERVE_MEM_SZ	(0x10000)

#define MIN_DTIME		(0)
#define MAX_DTIME		(10000)

struct mtk_apu;

struct mtk_apu_hw_ops {
	int (*init)(struct mtk_apu *apu);
	int (*exit)(struct mtk_apu *apu);
	int (*start)(struct mtk_apu *apu);
	int (*setup)(struct mtk_apu *apu);
	int (*stop)(struct mtk_apu *apu);
	int (*mtk_apu_memmap_init)(struct mtk_apu *apu);
	void (*mtk_apu_memmap_remove)(struct mtk_apu *apu);
	int (*power_on_off)(struct mtk_apu *apu, u32 id, u32 on, u32 off);

	int (*suspend)(struct mtk_apu *apu);
	int (*resume)(struct mtk_apu *apu);
};

struct mtk_apu_plat_config {
	uint64_t up_code_buf_sz;
	uint64_t up_coredump_buf_sz;
	uint64_t regdump_buf_sz;
	uint64_t mdla_coredump_buf_sz;
	uint64_t mvpu_coredump_buf_sz;
	uint64_t mvpu_sec_coredump_buf_sz;
	uint64_t up_tcm_sz;
	uint64_t ce_coredump_buf_sz;
};

struct mtk_apu_flag {
	bool auto_boot;
	bool bypass_iommu;
	bool debug_log_on;
	bool fast_on_off;
	bool infra_wa;
	bool kernel_load_image;
	bool map_iova;
	bool preload_firmware;
	bool secure_boot;
	bool secure_coredump;
	bool smmu_support;
};

struct mtk_apu_platdata {
	struct mtk_apu_flag flags;
	struct mtk_apu_plat_config config;
	struct mtk_apu_hw_ops ops;
	char *fw_name;
};

struct mtk_apu {
	struct rproc *rproc;
	struct platform_device *pdev;
	struct device *dev;
	void __iomem *md32_tcm;
	void __iomem *apu_infra_hwsem;
	void __iomem *apu_sec_mem_base;
	int wdt_irq_number;
	spinlock_t reg_lock;

	struct apusys_secure_info_t *apusys_sec_info;
	phys_addr_t apusys_sec_mem_start;
	size_t apusys_sec_mem_size;

	/* Buffer to place execution area */
	void __iomem *code_buf;
	dma_addr_t code_da;

	/* hw_logger */
	struct mtk_apu_hw_logger *hw_logger_data;

	/* mailbox */
	struct mbox_client cl;
	struct mbox_chan *ch;

	/* Buffer to place config area */
	struct mtk_apu_config_v1 *conf_buf;
	dma_addr_t conf_da;

	/* to synchronize boot status of remote processor */
	struct mtk_apu_run run;

	/* to prevent multiple ipi_send run concurrently */
	struct mutex send_lock;
	struct mutex power_lock;
	struct mutex forbid_ipi_lock;
	spinlock_t usage_cnt_lock;
	struct mtk_apu_ipi_desc ipi_desc[MTK_APU_IPI_MAX];
	u32 ipi_id;
	bool ipi_id_ack[MTK_APU_IPI_MAX]; /* per-ipi ack */
	bool ipi_inbound_locked;
	bool bypass_pwr_off_chk;
	wait_queue_head_t ack_wq; /* for waiting for ipi ack */
	bool forbid_ipi_send; /* Forbid ipi sending request when system want to suspend */

	/* ipi share buffer */
	dma_addr_t recv_buf_da;
	struct mtk_share_obj *recv_buf;
	dma_addr_t send_buf_da;
	struct mtk_share_obj *send_buf;
	struct mtk_ipi_task ipi_task;

	struct rproc_subdev *rpmsg_subdev;

	const struct mtk_apu_platdata *platdata;

	/* timesync workqueue */
	struct work_struct timesync_work;
	struct workqueue_struct *timesync_workq;

	uint32_t up_code_buf_sz;
	uint32_t local_pwr_ref_cnt;
	uint32_t ipi_pwr_ref_cnt[MTK_APU_IPI_MAX];

	/* reserved memory */
	phys_addr_t resv_mem_pa;
	void __iomem *resv_mem_va;

	/* delay power off */
	struct timer_list power_off_timer;
	uint64_t cur_dtime_ts;

	struct regmap_field *config_regmap_field;

	const struct firmware *fw;
	struct platform_device *power_pdev;

	bool is_under_lp_scp_recovery_flow;

	unsigned int tx_serial_no;
	unsigned int rx_serial_no;
	unsigned int temp_buf[MTK_APU_SHARE_BUFFER_SIZE / 4];
	int current_ipi_handler_id;
};

extern const struct mtk_apu_platdata mt8196_platdata;

int mtk_apu_exception_init(struct platform_device *pdev, struct mtk_apu *apu);
void mtk_apu_exception_exit(struct platform_device *pdev, struct mtk_apu *apu);
void mtk_apu_init_mdw_dtime_setting(void (*update_power_dtime)(int dtime));
uint32_t mtk_apu_rv_smc_call(struct device *dev, uint32_t smc_id, uint32_t a2);
struct regmap *mtk_apu_get_mbox_regmap(struct device_node *node);
int mtk_apu_config_setup(struct mtk_apu *apu);
void mtk_apu_config_remove(struct mtk_apu *apu);
int mtk_apu_mem_init(struct mtk_apu *apu);
int mtk_apu_timesync_init(struct mtk_apu *apu);
void mtk_apu_timesync_remove(struct mtk_apu *apu);
void mtk_apu_init_mdw_dev(struct device *dev);

#endif /* MTK_APU_RPROC_H */
