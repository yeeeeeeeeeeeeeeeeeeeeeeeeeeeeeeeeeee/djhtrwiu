/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (C) 2020 MediaTek Inc.
 */

#ifndef __MTK_VCP_RPROC_H__
#define __MTK_VCP_RPROC_H__

#include <linux/arm-smccc.h>
#include <linux/firmware.h>
#include <linux/notifier.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/soc/mediatek/mtk_sip_svc.h>
#include <linux/remoteproc.h>
#include <linux/remoteproc/mtk_vcp_public.h>

/* vcp image memory static iova */
#define IMG_MEMORY_STATIC_IOVA		(0x180600000)

/* vcp config reg. definition*/
#define VCP_TCM_SIZE		(vcpcfg.sram_size)
#define VCP_TCM			(vcpcfg.sram)

/* vcp platform configs*/
#define VCP_RESERVED_MEM                 (1)
#define VCP_AWAKE_TIMEOUT 1000000
#define PIN_OUT_C_SIZE_SLEEP_0           2
#define PIN_OUT_SIZE_TEST_0              3
#define PIN_OUT_C_SIZE_SLEEP_1           2
#define PIN_OUT_SIZE_TEST_1              3

#define VCPSYS_CORE0                     0
#define VCPSYS_CORE1                     1

#define ROUNDUP(a, b)		        (((a) + ((b)-1)) & ~((b)-1))
#define VCP_PACK_IOVA(addr)     ((uint32_t)((addr) | (((addr) >> 32) & 0xF)))
#define VCP_UNPACK_IOVA(addr)   \
	((uint64_t)(addr & 0xFFFFFFF0) | (((uint64_t)(addr) & 0xF) << 32))


/* vcp Core ID definition */
enum vcp_core_id {
	VCP_ID          = 0,
	MMUP_ID         = 1,
	VCP_CORE_TOTAL  = 2,
};

enum mtk_ipi_dev {
	IPI_DEV_VCP = 0,
	IPI_DEV_MMUP,
	IPI_DEV_TOTAL,
};

/* vcp notify event */
enum VCP_NOTIFY_EVENT {
	VCP_EVENT_READY = 0,
	VCP_EVENT_STOP,
	VCP_EVENT_SUSPEND,
	VCP_EVENT_RESUME,
};

/* vcp kernel smc server id */
enum mtk_tinysys_vcp_kernel_op {
	MTK_TINYSYS_VCP_KERNEL_OP_RESET_SET = 0,
	MTK_TINYSYS_VCP_KERNEL_OP_RESET_RELEASE,
	MTK_TINYSYS_VCP_KERNEL_OP_COLD_BOOT_VCP,
	MTK_TINYSYS_MMUP_KERNEL_OP_RESET_SET,
	MTK_TINYSYS_MMUP_KERNEL_OP_RESET_RELEASE,
	MTK_TINYSYS_MMUP_KERNEL_OP_SET_L2TCM_OFFSET,
	MTK_TINYSYS_MMUP_KERNEL_OP_SET_FW_SIZE,
	MTK_TINYSYS_MMUP_KERNEL_OP_COLD_BOOT_MMUP,
	MTK_TINYSYS_VCP_KERNEL_OP_NUM,
};

enum {
	SLP_WAKE_LOCK = 0,
	SLP_WAKE_UNLOCK,
	SLP_STATUS_DBG,
	SLP_SUSPEND,
	SLP_RESUME,
};

struct slp_ctrl_data {
	uint32_t feature;
	uint32_t cmd;
};

struct mtk_vcpcfg {
	void __iomem *sram;
	void __iomem *cfg;
	void __iomem *mbox_base;
	void __iomem *mbox_init;
	void __iomem *cfg_core;
	void __iomem *vcp_vlp_ao_rsvd7;
	int irq0;
	unsigned int core_nums;
	unsigned int twohart[VCP_CORE_TOTAL];
	unsigned int sram_size;
	phys_addr_t sram_phys;
	bool auto_boot;
};

struct mtk_vcp_of_cluster {
	void __iomem *reg_base;
	void __iomem *mbox_base;
	void __iomem *mbox_init;
	void __iomem *cfg_core;
};

/* vcp work struct definition*/
struct vcp_work_struct {
	struct work_struct work;
	unsigned int flags;
	unsigned int id;
};

struct vcp_reserve_mblock {
	enum vcp_reserve_mem_id_t num;
	phys_addr_t start_phys;
	phys_addr_t start_iova;
	void __iomem *start_virt;
	u32 size;
};

struct vcp_feature_tb {
	uint32_t feature;
	enum vcp_core_id core_id;
	uint32_t enable;
	uint32_t sys_id; /* run at which subsys? */
};

struct vcp_region_info_st {
	uint32_t ap_loader_start; /* store loader addr[35:32] in addr[3:0] */
	uint32_t ap_loader_size;
	uint32_t ap_firmware_start; /* store firmware addr[35:32] in addr[3:0] */
	uint32_t ap_firmware_size;
	uint32_t ap_dram_start; /* store dram img addr[35:32] in addr[3:0] */
	uint32_t ap_dram_size;
	uint32_t ap_dram_backup_start; /* store backup dram img addr[35:32] in addr[3:0] */
	/*
	 * This is the size of the structure.
	 * It can act as a version number if entries can only be
	 * added to (not deleted from) the structure.
	 * It should be the first entry of the structure, but for
	 * compatibility reason, it is appended here.
	 */
	uint32_t struct_size;
	uint32_t l2tcm_offset;
	uint32_t TaskContext_ptr;
	uint32_t vcpctl;
	uint32_t regdump_start;
	uint32_t regdump_size;
	uint32_t ap_params_start;
	uint32_t sramlog_buf_offset;
	uint32_t sramlog_end_idx_offset;
	uint32_t sramlog_buf_maxlen;
	uint32_t ap_loader_start_pa;
	uint32_t coredump_offset;
	uint32_t coredump_dram_offset;
};

/* vcp helper varriable */
extern struct mtk_vcpcfg vcpcfg;
extern struct mtk_mbox_device vcp_mboxdev;
extern struct mtk_ipi_device vcp_ipidev;
extern struct mtk_mbox_info *vcp_mbox_info;
extern struct mtk_mbox_pin_send *vcp_mbox_pin_send;
extern struct mtk_mbox_pin_recv *vcp_mbox_pin_recv;

extern unsigned int is_vcp_suspending(void);

/* APIs to lock vcp and make vcp awaken */
extern int vcp_awake_lock(void *_vcp_id);
extern int vcp_awake_unlock(void *_vcp_id);

/* vcp loader */
int mtk_vcp_load(struct rproc *rproc, const struct firmware *fw);

/* vcp irq */
extern void vcp_enable_irqs(void);
extern void vcp_disable_irqs(void);
extern irqreturn_t vcp_A_irq_handler(int irq, void *dev_id);
extern void wait_vcp_ready_to_reboot(enum vcp_core_id core_id);

extern spinlock_t vcp_awake_spinlock;
extern struct tasklet_struct vcp_A_irq0_tasklet;

#endif
