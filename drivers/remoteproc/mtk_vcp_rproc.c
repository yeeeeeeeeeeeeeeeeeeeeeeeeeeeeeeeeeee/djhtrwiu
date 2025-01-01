// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2020 MediaTek Inc.
 */

#include <linux/device.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/vmalloc.h>
#include <linux/slab.h>
#include <linux/poll.h>         /* needed by poll */
#include <linux/mutex.h>
#include <linux/sched.h>
#include <linux/interrupt.h>
#include <linux/suspend.h>
#include <linux/timer.h>
#include <linux/notifier.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/of_fdt.h>
#include <linux/of_platform.h>
#include <linux/ioport.h>
#include <linux/io.h>
#include <linux/iommu.h>
#include <linux/dma-mapping.h>
#include <linux/pm_runtime.h>
#include <linux/delay.h>
#include <linux/remoteproc.h>
#include <soc/mediatek/smi.h>
#include <linux/rpmsg/mtk_rpmsg.h>
#include <linux/rpmsg/mtk_vcp_rpmsg.h>

#include "mtk_vcp_reg.h"
#include "mtk_vcp_rproc.h"
#include "mtk_vcp_ipi_table.h"
#include "remoteproc_internal.h"

#if IS_ENABLED(CONFIG_OF_RESERVED_MEM)
#include <linux/of_reserved_mem.h>
#include <linux/dma-heap.h>
#include <uapi/linux/dma-heap.h>
#include <linux/dma-buf.h>
#endif

/* vcp ready timeout definition */
#define VCP_READY_TIMEOUT_MS 800

/* vcp ipi message buffer */
uint32_t slp_ipi_ack_data;
uint32_t msg_vcp_ready0;
uint32_t msg_vcp_ready1;

/* vcp ready status for notify*/
static bool vcp_ready[VCP_CORE_TOTAL];
DEFINE_MUTEX(vcp_ready_mutex);

int pwclkcnt;
bool is_suspending;

/*vcp awake variable*/
int vcp_awake_counts[VCP_CORE_TOTAL];

struct vcp_work_struct vcp_sys_reset_work;
struct wakeup_source *vcp_reset_lock;

DEFINE_SPINLOCK(vcp_reset_spinlock);

phys_addr_t vcp_mem_base_iova;
phys_addr_t vcp_mem_logger_iova;
uint32_t vcp_mem_size;
uint32_t vcp_mem_logger_size;
struct mtk_vcpcfg vcpcfg;

static struct workqueue_struct *vcp_workqueue;

static struct vcp_work_struct vcp_A_notify_work[VCP_CORE_TOTAL];
static BLOCKING_NOTIFIER_HEAD(mmup_notifier_list);
static BLOCKING_NOTIFIER_HEAD(vcp_notifier_list);

static const int vcp_reserve_mblock_remap[] = {
	VCP_RTOS_MEM_ID,
	VDEC_MEM_ID,
	VENC_MEM_ID,
	VCP_A_LOGGER_MEM_ID,
};

static struct vcp_reserve_mblock vcp_reserve_mblock[] = {
	{
		.num = VCP_RTOS_MEM_ID,
		.start_phys = 0x0,
		.start_iova = 0x0,
		.start_virt = 0x0,
		.size = 0x0,
	},
	{
		.num = VDEC_MEM_ID,
		.start_phys = 0x0,
		.start_iova = 0x0,
		.start_virt = 0x0,
		.size = 0x0,
	},
	{
		.num = VENC_MEM_ID,
		.start_phys = 0x0,
		.start_iova = 0x0,
		.start_virt = 0x0,
		.size = 0x0,
	},
	{
		.num = VCP_A_LOGGER_MEM_ID,
		.start_phys = 0x0,
		.start_iova = 0x0,
		.start_virt = 0x0,
		.size = 0x0,
	},
};

/*vcp feature list*/
struct vcp_feature_tb feature_table[NUM_FEATURE_ID] = {
	{
		.feature    = RTOS_FEATURE_ID,
		.core_id    = VCP_CORE_TOTAL,
		.enable     = 0,
		.sys_id     = VCPSYS_CORE0,
	},
	{
		.feature    = VDEC_FEATURE_ID,
		.core_id    = VCP_ID,
		.enable     = 0,
		.sys_id     = VCPSYS_CORE0,
	},
	{
		.feature    = VENC_FEATURE_ID,
		.core_id    = VCP_ID,
		.enable     = 0,
		.sys_id     = VCPSYS_CORE0,
	},
	{
		.feature    = MMDVFS_MMUP_FEATURE_ID,
		.core_id    = MMUP_ID,
		.enable	    = 0,
		.sys_id     = VCPSYS_CORE0,
	},
	{
		.feature    = MMDVFS_VCP_FEATURE_ID,
		.core_id    = VCP_ID,
		.enable	    = 0,
		.sys_id     = VCPSYS_CORE0,
	},
};

static DEFINE_MUTEX(vcp_pw_clk_mutex);
static DEFINE_MUTEX(vcp_A_notify_mutex);
static DEFINE_MUTEX(vcp_feature_mutex);

DEFINE_SPINLOCK(vcp_awake_spinlock);

struct device *vcp_io_devs[VCP_IOMMU_DEV_NUM];
struct device *vcp_power_devs;

/**
 * vcp_get() - get a reference to VCP.
 *
 * @pdev:	the platform device of the module requesting VCP platform
 *		device for using VCP API.
 *
 * Return: Return NULL if failed.  otherwise reference to VCP.
 **/
struct mtk_vcp_device *vcp_get(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *vcp_node;
	struct platform_device *vcp_pdev;

	vcp_node = of_parse_phandle(dev->of_node, "mediatek,vcp", 0);
	if (!vcp_node) {
		dev_err(dev, "can't get VCP node\n");
		return NULL;
	}

	vcp_pdev = of_find_device_by_node(vcp_node);
	of_node_put(vcp_node);

	if (WARN_ON(!vcp_pdev)) {
		dev_err(dev, "VCP pdev failed\n");
		return NULL;
	}

	return platform_get_drvdata(vcp_pdev);
}
EXPORT_SYMBOL_GPL(vcp_get);

/**
 * vcp_put() - "free" the VCP
 *
 * @scp:	mtk_vcp_device structure from vcp_put().
 **/
void vcp_put(struct mtk_vcp_device *vcp)
{
	put_device(vcp->dev);
}
EXPORT_SYMBOL_GPL(vcp_put);

struct mtk_ipi_device *vcp_get_ipidev(struct mtk_vcp_device *vcp)
{
	return &vcp_ipidev;
}
EXPORT_SYMBOL_GPL(vcp_get_ipidev);

/*
 * @return: true if vcp is ready for running tasks
 */
static bool is_vcp_ready_by_coreid(enum vcp_core_id core_id)
{

	switch (core_id) {
	case VCP_ID:
		return vcp_ready[VCP_ID];
	case MMUP_ID:
		if (vcpcfg.core_nums == 2)
			return vcp_ready[MMUP_ID];
		else
			return vcp_ready[VCP_ID];
	case VCP_CORE_TOTAL:
	default:
		if (vcpcfg.core_nums == 2) {
			if (vcp_ready[MMUP_ID] == true && vcp_ready[VCP_ID] == true)
				return true;
			else
				return false;
		} else
			return vcp_ready[VCP_ID];
	}
}

static enum vcp_core_id get_core_by_feature(enum feature_id id)
{
	int i = 0;

	for (i = 0; i < NUM_FEATURE_ID; i++) {
		if (feature_table[i].feature == id)
			return feature_table[i].core_id;
	}

	pr_info("[VCP] %s unsupported feature id %d\n",
			__func__, id);

	return VCP_ID;
}

static bool is_vcp_ready(enum feature_id id)
{
	enum vcp_core_id core_id = get_core_by_feature(id);

	return is_vcp_ready_by_coreid(core_id);
}

/*
 * register apps notification
 * NOTE: this function may be blocked
 * and should not be called in interrupt context
 * @param nb:   notifier block struct
 */
static void vcp_A_register_notify(enum feature_id id,
								  struct notifier_block *nb)
{
	enum vcp_core_id core_id = get_core_by_feature(id);

	mutex_lock(&vcp_A_notify_mutex);
	switch (core_id) {
	case VCP_ID:
		blocking_notifier_chain_register(&vcp_notifier_list, nb);
		pr_debug("[VCP] feature %d register vcp notify callback\n", id);
		if (is_vcp_ready_by_coreid(VCP_ID))
			nb->notifier_call(nb, VCP_EVENT_READY, NULL);
		break;
	case MMUP_ID:
		blocking_notifier_chain_register(&mmup_notifier_list, nb);
		pr_debug("[VCP] feature %d register mmup notify callback\n", id);
		if (is_vcp_ready_by_coreid(MMUP_ID))
			nb->notifier_call(nb, VCP_EVENT_READY, NULL);
		break;
	default:
		break;
	}
	mutex_unlock(&vcp_A_notify_mutex);
}

/*
 * unregister apps notification
 * NOTE: this function may be blocked
 * and should not be called in interrupt context
 * @param nb:     notifier block struct
 */
static void vcp_A_unregister_notify(enum feature_id id,
									struct notifier_block *nb)
{
	enum vcp_core_id core_id = get_core_by_feature(id);

	mutex_lock(&vcp_A_notify_mutex);
	switch (core_id) {
	case VCP_ID:
		blocking_notifier_chain_unregister(&vcp_notifier_list, nb);
		pr_debug("[VCP] feature %d unregister vcp notify callback\n", id);
		break;
	case MMUP_ID:
		blocking_notifier_chain_unregister(&mmup_notifier_list, nb);
		pr_debug("[VCP] feature %d unregister mmup notify callback\n", id);
		break;
	default:
		break;
	}
	mutex_unlock(&vcp_A_notify_mutex);
}

struct device *vcp_get_io_device(enum VCP_IOMMU_DEV io_num)
{
	return ((io_num >= VCP_IOMMU_DEV_NUM) ? NULL:vcp_io_devs[io_num]);
}
/*
 * apps notification
 */
void vcp_extern_notify(enum vcp_core_id core_id, enum VCP_NOTIFY_EVENT notify_status)
{
	pr_debug("[VCP] core id %d %s %d +\n", core_id, __func__, notify_status);
	switch (core_id) {
	case VCP_ID:
		blocking_notifier_call_chain(&vcp_notifier_list, notify_status, NULL);
		break;
	case MMUP_ID:
		blocking_notifier_call_chain(&mmup_notifier_list, notify_status, NULL);
		break;
	default:
		break;
	}
	pr_debug("[VCP] core id %d %s %d -\n", core_id, __func__, notify_status);
}

/*
 * reset awake counter
 */
void vcp_reset_awake_counts(void)
{
	int i;

	/* vcp ready static flag initialise */
	for (i = 0; i < VCP_CORE_TOTAL ; i++)
		vcp_awake_counts[i] = 0;
}

static void vcp_wait_awake_count(void)
{
	int i = 0;
	unsigned long spin_flags;

	while (vcp_awake_counts[VCP_ID] != 0 || vcp_awake_counts[MMUP_ID] != 0) {
		i += 1;
		mdelay(1);
		if (i > 200) {
			pr_info("wait vcp_awake_counts timeout %d %d\n",
				vcp_awake_counts[VCP_ID], vcp_awake_counts[MMUP_ID]);
			break;
		}
	}

	spin_lock_irqsave(&vcp_awake_spinlock, spin_flags);
	vcp_reset_awake_counts();
	spin_unlock_irqrestore(&vcp_awake_spinlock, spin_flags);
}

void vcp_schedule_work(struct vcp_work_struct *vcp_ws)
{
	/* for pm disable wait ready, no power check*/
	if (!vcp_workqueue)
		pr_notice("[VCP] vcp_workqueue is NULL\n");
	else
		queue_work(vcp_workqueue, &vcp_ws->work);
}

/*
 * callback function for work struct
 * notify apps to start their tasks
 * or generate an exception according to flag
 * NOTE: this function may be blocked
 * and should not be called in interrupt context
 * @param ws:   work struct
 */
static void vcp_A_notify_ws(struct work_struct *ws)
{
	struct vcp_work_struct *sws =
		container_of(ws, struct vcp_work_struct, work);
	enum vcp_core_id core_id = sws->flags;

	if (core_id < VCP_CORE_TOTAL) {
		mutex_lock(&vcp_ready_mutex);
		vcp_ready[core_id] = 1;
		mutex_unlock(&vcp_ready_mutex);

		mutex_lock(&vcp_A_notify_mutex);

		vcp_extern_notify(core_id, VCP_EVENT_READY);
		mutex_unlock(&vcp_A_notify_mutex);

		/*clear reset status and unlock wake lock*/
		pr_notice("[VCP] %s core id %u ready\n", __func__, core_id);
	} else
		pr_notice("[VCP] %s wrong core id %u\n", __func__, core_id);
}

/*
 * mark notify flag to 1 to notify apps to start their tasks
 */
static void vcp_A_set_ready(enum vcp_core_id core_id)
{
	if (core_id < VCP_CORE_TOTAL) {
		vcp_A_notify_work[core_id].flags = core_id;
		vcp_schedule_work(&vcp_A_notify_work[core_id]);
	}
}

/*
 * handle notification from vcp
 * mark vcp is ready for running tasks
 * It is important to call vcp_ram_dump_init() in this IPI handler. This
 * timing is necessary to ensure that the region_info has been initialized.
 * @param id:   ipi id
 * @param prdata: ipi handler parameter
 * @param data: ipi data
 * @param len:  length of ipi data
 */
static int vcp_A_ready_ipi_handler(unsigned int id, void *prdata, void *data,
				    unsigned int len)
{
	switch (id) {
	case IPI_IN_VCP_READY_0:
		if (!is_vcp_ready_by_coreid(VCP_ID))
			vcp_A_set_ready(VCP_ID);
		break;
	case IPI_IN_VCP_READY_1:
		if (!is_vcp_ready_by_coreid(MMUP_ID))
			vcp_A_set_ready(MMUP_ID);
		break;
	default:
		break;
	}

	return 0;
}


unsigned int is_vcp_suspending(void)
{
	return is_suspending;
}

uint32_t vcp_wait_ready_sync(void)
{
	int i = 0;
	int j = 0;

	while (!is_vcp_ready_by_coreid(VCP_CORE_TOTAL)) {
		i += 5;
		mdelay(5);
		if (i > VCP_SYNC_TIMEOUT_MS) {
			for (j = 0; j < NUM_FEATURE_ID; j++)
				if (feature_table[j].enable)
					pr_info("[VCP] feat. id %d cnt %d\n",
						feature_table[j].feature, feature_table[j].enable);
			break;
		}
	}

	return i;
}

void vcp_wait_suspend_resume(bool suspend)
{
	int timeout = 50000; /* max wait 0.5s */

	if (suspend) {
		writel(B_CORE0_SUSPEND, AP_R_GPR2);
		writel(B_CORE1_SUSPEND, AP_R_GPR3);
		writel(0x87654321, R_CORE0_GENERAL_REG0);
		writel(0x87654321, R_CORE1_GENERAL_REG0);
		if (!readl(AP_R_GPR2) || !readl(AP_R_GPR3)) {
			pr_notice("[VCP] [%s] AP_R_GPR2/3 is null %x %x %x %x flag %x %x\n",
				suspend ? "suspend" : "resume",
				readl(AP_R_GPR2), readl(AP_R_GPR3),
				readl(R_CORE0_GENERAL_REG0), readl(R_CORE1_GENERAL_REG0),
				readl(R_GPR2_CFGREG_SEC), readl(R_GPR3_CFGREG_SEC));
		}
		writel(B_GIPC4_SETCLR_3, R_GIPC_IN_SET);
	} else {
		writel(B_CORE0_RESUME, AP_R_GPR2);
		writel(B_CORE1_RESUME, AP_R_GPR3);
		writel(0x12345678, R_CORE0_GENERAL_REG0);
		writel(0x12345678, R_CORE1_GENERAL_REG0);
		if (!readl(AP_R_GPR2) || !readl(AP_R_GPR3)) {
			pr_notice("[VCP] [%s] AP_R_GPR2/3 is null %x %x %x %x flag %x %x\n",
				suspend ? "suspend" : "resume",
				readl(AP_R_GPR2), readl(AP_R_GPR3),
				readl(R_CORE0_GENERAL_REG0), readl(R_CORE1_GENERAL_REG0),
				readl(R_GPR2_CFGREG_SEC), readl(R_GPR3_CFGREG_SEC));
		}
		writel(B_GIPC4_SETCLR_3, R_GIPC_IN_SET);
	}

	while (--timeout) {
		if (suspend && (readl(R_GPR3_CFGREG_SEC) & (VCP_AP_SUSPEND))
			&& (readl(R_GPR2_CFGREG_SEC) & (MMUP_AP_SUSPEND)))
			break;
		else if (!suspend && !(readl(R_GPR3_CFGREG_SEC) & (VCP_AP_SUSPEND))
			&& !(readl(R_GPR2_CFGREG_SEC) & (MMUP_AP_SUSPEND)))
			break;

		udelay(10);
	}
	if (timeout <= 0) {
		pr_notice("[VCP] vcp %s timeout GPIC 0x%x 0x%x 0x%x 0x%x flag 0x%x 0x%x\n",
			suspend ? "suspend" : "resume",
			readl(R_GIPC_IN_SET), readl(R_GIPC_IN_CLR),
			readl(AP_R_GPR2), readl(AP_R_GPR3),
			readl(R_GPR2_CFGREG_SEC), readl(R_GPR3_CFGREG_SEC));
	}
}

void vcp_wait_core_stop_timeout(enum vcp_core_id core_id)
{
	uint32_t core0_halt = 1, core1_halt = 1;
	uint32_t core0_axi = 0, core1_axi = 0;
	uint32_t core0_status = 0, core1_status = 0;
	uint32_t status = 0;

	/* make sure vcp is in idle state */
	int timeout = 50000; /* max wait 0.5s */

	while (--timeout) {
		switch (core_id) {
		case VCP_ID:
			core0_status = readl(R_CORE0_STATUS);
			status = (vcpcfg.twohart[VCP_ID] ? (B_CORE_GATED | B_HART0_HALT | B_HART1_HALT) :
				(B_CORE_GATED | B_HART0_HALT));
			core0_halt = ((core0_status & status) == status);
			core0_axi = core0_status & (B_CORE_AXIS_BUSY);
			break;
		case MMUP_ID:
			if (vcpcfg.core_nums == 2) {
				core1_status = readl(R_CORE1_STATUS);
				status = (vcpcfg.twohart[MMUP_ID] ?
					(B_CORE_GATED | B_HART0_HALT | B_HART1_HALT) :
					(B_CORE_GATED | B_HART0_HALT));
				core1_halt = ((core1_status & status) == status);
				core1_axi = core1_status & (B_CORE_AXIS_BUSY);
			}
			break;
		case VCP_CORE_TOTAL:
		default:
			core0_status = readl(R_CORE0_STATUS);
			status = (vcpcfg.twohart[VCP_ID] ? (B_CORE_GATED | B_HART0_HALT | B_HART1_HALT) :
				(B_CORE_GATED | B_HART0_HALT));
			core0_halt = ((core0_status & status) == status);
			core0_axi = core0_status & (B_CORE_AXIS_BUSY);

			if (vcpcfg.core_nums == 2) {
				core1_status = readl(R_CORE1_STATUS);
				status = (vcpcfg.twohart[MMUP_ID] ?
					(B_CORE_GATED | B_HART0_HALT | B_HART1_HALT) :
					(B_CORE_GATED | B_HART0_HALT));
				core1_halt = ((core1_status & status) == status);
				core1_axi = core1_status & (B_CORE_AXIS_BUSY);
			}
			break;
		}

		pr_debug("[VCP] debug CORE_STATUS vcp: 0x%x, 0x%x\n",
			core0_status, core1_status);

		if (core0_halt && core1_halt && (!core0_axi) && (!core1_axi)) {
			pr_notice("[VCP] core idle 0x%x, 0x%x GPIC 0x%x flag 0x%x\n",
				core0_status, core1_status,
				readl(R_GIPC_IN_SET), readl(R_GPR3_CFGREG_SEC));
			/* VCP stops any activities
			 * and parks at wfi
			 */
			break;
		}
		udelay(10);
	}

	if (timeout == 0) {
		pr_notice("[VCP] reset timeout, still reset vcp: 0x%x, 0x%x\n",
			core0_status, core1_status);
	}
}

void vcp_wait_rdy_bit(bool rdy)
{
	int timeout = 50000; /* max wait 0.5s */

	if (!IS_ERR((void const *) vcpcfg.vcp_vlp_ao_rsvd7)) {
		while (--timeout) {
			if (rdy && (readl(VLP_AO_RSVD7) & (READY_BIT)))
				break;
			else if (!rdy && !(readl(VLP_AO_RSVD7) & (READY_BIT)))
				break;

			udelay(10);
		}
		if (timeout <= 0)
			pr_notice("[VCP] wait vcp %s timeout 0x%x\n",
				rdy ? "set rdy bit" : "clr rdy bit", readl(VLP_AO_RSVD7));
	}
}

/*
 * reset vcp and create a timer waiting for vcp notify
 * apps to stop their tasks if needed
 * generate error if reset fail
 * NOTE: this function may be blocked
 *       and should not be called in interrupt context
 * @param reset:    bit[0-3]=0 for vcp enable, =1 for reboot
 *                  bit[4-7]=0 for All, =1 for vcp_A, =2 for vcp_B
 * @return:         0 if success
 */
int reset_vcp(void)
{
	struct arm_smccc_res res;
	uint32_t timeout = VCP_READY_TIMEOUT_MS * 10;

	if (vcpcfg.core_nums == 2) {
		/* write vcp reserved memory address/size to GRP1/GRP2
		 * to let vcp setup MPU
		 */
		writel((unsigned int)VCP_PACK_IOVA(vcp_mem_base_iova),
			DRAM_RESV_ADDR_REG_MMUP);
		writel((unsigned int)vcp_mem_size, DRAM_RESV_SIZE_REG_MMUP);
		writel((unsigned int)VCP_PACK_IOVA(vcp_mem_logger_iova),
			DRAM_RESV_LOGGER_REG_MMUP);

		/* To do: fix 33 smc */
		arm_smccc_smc(MTK_SIP_TINYSYS_VCP_CONTROL,
			MTK_TINYSYS_MMUP_KERNEL_OP_RESET_RELEASE,
			1, 0, 0, 0, 0, 0, &res);

		while (!is_vcp_ready_by_coreid(MMUP_ID)) {
			if (timeout == 0) {
				pr_notice("[VCP] MMUP_ID bootup timeout. Stop vcp booting\n");
				return -1;
			}
			timeout--;
			usleep_range(100, 200);
		}
	}

	timeout = VCP_READY_TIMEOUT_MS * 10;

	/* write vcp reserved memory address/size to GRP1/GRP2
	 * to let vcp setup MPU
	 */
	writel((unsigned int)VCP_PACK_IOVA(vcp_mem_base_iova),
		DRAM_RESV_ADDR_REG_VCP);
	writel((unsigned int)vcp_mem_size, DRAM_RESV_SIZE_REG_VCP);
	writel((unsigned int)VCP_PACK_IOVA(vcp_mem_logger_iova + vcp_mem_logger_size),
		DRAM_RESV_LOGGER_REG_VCP);

	arm_smccc_smc(MTK_SIP_TINYSYS_VCP_CONTROL,
		MTK_TINYSYS_VCP_KERNEL_OP_RESET_RELEASE,
		1, 0, 0, 0, 0, 0, &res);

	while (!is_vcp_ready_by_coreid(VCP_ID)) {
		if (timeout == 0) {
			pr_notice("[VCP] VCP_ID bootup timeout. Stop vcp booting\n");
			return -1;
		}
		timeout--;
		usleep_range(100, 200);
	}

	pr_notice("[VCP] %s: boot done\n", __func__);

	return 0;
}

static int vcp_enable_pm_clk(enum feature_id id)
{
	int ret = 0;
	struct slp_ctrl_data ipi_data;

	mutex_lock(&vcp_pw_clk_mutex);
	while (is_suspending) {
		pr_notice("[VCP] %s blocked %d %d\n", __func__, pwclkcnt, is_suspending);
		mutex_unlock(&vcp_pw_clk_mutex);
		usleep_range(10000, 20000);
		mutex_lock(&vcp_pw_clk_mutex);
	}

	if (pwclkcnt == 0) {
		vcp_enable_irqs();

		if (!is_vcp_ready_by_coreid(VCP_CORE_TOTAL)) {
			if (reset_vcp()) {
				mutex_unlock(&vcp_pw_clk_mutex);
				return -1;
			}
		}
	}
	pwclkcnt++;
	if (id != RTOS_FEATURE_ID) {
		ipi_data.cmd = SLP_WAKE_LOCK;
		ipi_data.feature = id;
		ret = vcp_ipi_send_compl(&vcp_ipidev, IPI_OUT_C_SLEEP_0,
					&ipi_data, PIN_OUT_C_SIZE_SLEEP_0, 500);
	}
	mutex_unlock(&vcp_pw_clk_mutex);
	return ret;
}

static int vcp_disable_pm_clk(enum feature_id id)
{
	int ret = 0;
	int i = 0;
	struct slp_ctrl_data ipi_data;

	mutex_lock(&vcp_pw_clk_mutex);
	while (is_suspending) {
		pr_notice("[VCP] %s blocked %d %d\n", __func__, pwclkcnt, is_suspending);
		mutex_unlock(&vcp_pw_clk_mutex);
		usleep_range(10000, 20000);
		mutex_lock(&vcp_pw_clk_mutex);
	}

	pr_notice("[VCP] %s id %d entered %d ready %d %d\n", __func__, id,
		pwclkcnt, is_vcp_ready_by_coreid(VCP_ID), is_vcp_ready_by_coreid(MMUP_ID));

	if (id != RTOS_FEATURE_ID) {
		ipi_data.cmd = SLP_WAKE_UNLOCK;
		ipi_data.feature = id;
		ret = vcp_ipi_send_compl(&vcp_ipidev, IPI_OUT_C_SLEEP_0,
					&ipi_data, PIN_OUT_C_SIZE_SLEEP_0, 500);
		if (ret < 0)
			pr_warn("[%s]vcp_ipi_send_compl failed. ret %d\n", __func__, ret);
	}
	pwclkcnt--;

	if (pwclkcnt <= 0) {
		for (i = 0; i < NUM_FEATURE_ID; i++)
			pr_info("[%s]Check feature id %d enable cnt %d\n",
				__func__, feature_table[i].feature, feature_table[i].enable);
		pwclkcnt = 0;
	}
	mutex_unlock(&vcp_pw_clk_mutex);

	return 0;
}

static int vcp_pm_event(struct notifier_block *notifier,
						unsigned long pm_event, void *unused)
{
	uint32_t waitCnt = 0, i = 0;
	int ret;

	switch (pm_event) {
	case PM_SUSPEND_PREPARE:
		mutex_lock(&vcp_A_notify_mutex);
		vcp_extern_notify(VCP_ID, VCP_EVENT_SUSPEND);
		vcp_extern_notify(MMUP_ID, VCP_EVENT_SUSPEND);
		mutex_unlock(&vcp_A_notify_mutex);

		mutex_lock(&vcp_pw_clk_mutex);
		if (!IS_ERR((void const *) vcpcfg.vcp_vlp_ao_rsvd7))
			pr_notice("[VCP] PM_SUSPEND_PREPARE entered %d %d rdy %x\n",
				pwclkcnt, is_suspending, readl(VLP_AO_RSVD7));
		else
			pr_notice("[VCP] PM_SUSPEND_PREPARE entered %d %d\n",
				pwclkcnt, is_suspending);
		if ((!is_suspending) && pwclkcnt) {
			is_suspending = true;

			waitCnt = vcp_wait_ready_sync();
			flush_workqueue(vcp_workqueue);

			mutex_lock(&vcp_ready_mutex);
			for (i = 0; i < VCP_CORE_TOTAL ; i++)
				vcp_ready[i] = 0;
			mutex_unlock(&vcp_ready_mutex);

			vcp_wait_suspend_resume(1);

			vcp_wait_core_stop_timeout(VCP_CORE_TOTAL);
			vcp_wait_awake_count();

			ret = pm_runtime_put_sync(vcp_power_devs);
			if (ret)
				pr_notice("[VCP] %s: pm_runtime_put_sync %d\n",
						  __func__, ret);
			/* wait vcp clr rdy bit */
			vcp_wait_rdy_bit(0);
		}
		is_suspending = true;
		mutex_unlock(&vcp_pw_clk_mutex);

		pr_debug("[VCP] PM_SUSPEND_PREPARE ok, waitCnt=%u\n", waitCnt);
		return NOTIFY_OK;
	case PM_POST_SUSPEND:
		mutex_lock(&vcp_pw_clk_mutex);
		if (!IS_ERR((void const *) vcpcfg.vcp_vlp_ao_rsvd7))
			pr_notice("[VCP] PM_POST_SUSPEND entered %d %d rdy %x\n",
				pwclkcnt, is_suspending, readl(VLP_AO_RSVD7));
		else
			pr_notice("[VCP] PM_POST_SUSPEND entered %d %d\n",
				pwclkcnt, is_suspending);
		if (is_suspending && pwclkcnt) {
			ret = pm_runtime_get_sync(vcp_power_devs);
			if (ret)
				pr_notice("[VCP] %s: pm_runtime_get_sync %d\n",
						   __func__, ret);
			/* wait vcp set rdy bit */
			vcp_wait_rdy_bit(1);
			vcp_wait_suspend_resume(0);
		}
		is_suspending = false;
		mutex_unlock(&vcp_pw_clk_mutex);

		mutex_lock(&vcp_A_notify_mutex);
		vcp_extern_notify(MMUP_ID, VCP_EVENT_RESUME);
		vcp_extern_notify(VCP_ID, VCP_EVENT_RESUME);
		mutex_unlock(&vcp_A_notify_mutex);

		pr_debug("[VCP] PM_POST_SUSPEND ok, waitCnt=%u\n", waitCnt);
		return NOTIFY_OK;
	case PM_POST_HIBERNATION:
		pr_debug("[VCP] %s: PM_POST_HIBERNATION\n", __func__);
		return NOTIFY_DONE;
	}
	return NOTIFY_DONE;
}

static struct notifier_block vcp_pm_notifier_block = {
	.notifier_call = vcp_pm_event,
	.priority = 0,
};

phys_addr_t vcp_get_reserve_mem_phys(enum vcp_reserve_mem_id_t id)
{
	phys_addr_t base_addr = 0;

	if (id >= NUMS_MEM_ID)
		pr_notice("[VCP] no reserve memory for %d", id);
	else
		base_addr = vcp_reserve_mblock[id].start_phys;

	return base_addr;
}

phys_addr_t vcp_get_reserve_mem_iova(enum vcp_reserve_mem_id_t id)
{
	phys_addr_t base_addr = 0;

	if (id >= NUMS_MEM_ID)
		pr_notice("[VCP] no reserve memory for %d", id);
	else
		base_addr = vcp_reserve_mblock[id].start_iova;

	return base_addr;
}

void __iomem *vcp_get_reserve_mem_virt(enum vcp_reserve_mem_id_t id)
{
	void __iomem *base_addr = 0;

	if (id >= NUMS_MEM_ID)
		pr_notice("[VCP] no reserve memory for %d", id);
	else
		base_addr = (uint64_t)vcp_reserve_mblock[id].start_virt;

	return base_addr;
}

uint32_t vcp_get_reserve_mem_size(enum vcp_reserve_mem_id_t id)
{
	if (id >= 0U && id < NUMS_MEM_ID)
		return vcp_reserve_mblock[id].size;

	pr_notice("[VCP] no reserve memory for %d", id);
	return 0;
}

#if defined(CONFIG_OF)
static int vcp_reserve_memory_ioremap(struct mtk_vcp_device *vcp)
{
#define MEMORY_TBL_ELEM_NUM (2)
	unsigned int num = (unsigned int)(sizeof(vcp_reserve_mblock)
			/ sizeof(vcp_reserve_mblock[0]));
	enum vcp_reserve_mem_id_t id;
	unsigned int accumlate_memory_size = 0;
	unsigned int vcp_mem_num = 0;
	unsigned int i = 0, m_idx = 0, m_size = 0;
	int ret;
	struct device_node *rmem_node;
	struct reserved_mem *rmem;
	struct iommu_domain *domain;
	const char *mem_key;
	void __iomem *mblock_start_virt;
	phys_addr_t mblock_start_phys;
	phys_addr_t mblock_start_iova;
	uint32_t mblock_start_size, offset;

	if (num != NUMS_MEM_ID) {
		pr_notice("[VCP] number of entries of reserved memory %u / %u\n",
			  num, NUMS_MEM_ID);
		WARN_ON(1);
		return -1;
	}

	/* Get reserved image memory */
	ret = of_property_read_string(vcp->dev->of_node, "vcp-reserved-mem-key", &mem_key);
	if (ret) {
		dev_err(vcp->dev, "cannot find property\n");
		return -EINVAL;
	}

	rmem_node = of_find_compatible_node(NULL, NULL, mem_key);
	if (!rmem_node) {
		dev_err(vcp->dev, "no node for reserved memory\n");
		return -EINVAL;
	}

	rmem = of_reserved_mem_lookup(rmem_node);
	if (!rmem) {
		dev_err(vcp->dev, "cannot lookup reserved memory\n");
		return -EINVAL;
	}
	mblock_start_phys = (phys_addr_t)rmem->base;
	mblock_start_size = (uint32_t)rmem->size;
	mblock_start_virt = devm_ioremap(vcp->dev,
							mblock_start_phys, mblock_start_size);

	pr_notice("[VCP] reserved mem, phys(0x%llx), virt(%p), size(0x%x)\n",
		mblock_start_phys, mblock_start_virt, mblock_start_size);

	domain = iommu_get_domain_for_dev(vcp->dev);
	ret = iommu_map(domain, IMG_MEMORY_STATIC_IOVA, mblock_start_phys,
				mblock_start_size, IOMMU_READ | IOMMU_WRITE | IOMMU_PRIV, GFP_KERNEL);
	if (ret) {
		dev_err(vcp->dev, "%s iommu map fail, ret:%d.\n", __func__, ret);
		return -ret;
	}
	mblock_start_iova = IMG_MEMORY_STATIC_IOVA;

	/* Set reserved memory table */
	vcp_mem_num = of_property_count_u32_elems(vcp->dev->of_node, "vcp-mem-tbl")
		      / MEMORY_TBL_ELEM_NUM;
	if (vcp_mem_num <= 0) {
		pr_notice("[VCP] vcp-mem-tbl not found\n");
		vcp_mem_num = 0;
	}
	pr_info("[VCP] vcp-mem-tbl vcp_mem_num %d\n", vcp_mem_num);

	for (i = 0; i < vcp_mem_num; i++) {
		ret = of_property_read_u32_index(vcp->dev->of_node, "vcp-mem-tbl",
						 i * MEMORY_TBL_ELEM_NUM, &m_idx);
		if (ret) {
			dev_err(vcp->dev, "cannot get memory index(%d)\n", i);
			return -1;
		}

		ret = of_property_read_u32_index(vcp->dev->of_node, "vcp-mem-tbl",
						 (i * MEMORY_TBL_ELEM_NUM) + 1, &m_size);
		if (ret) {
			pr_notice("Cannot get memory size(%d)(%d)\n", i, m_idx);
			return -1;
		}

		if (m_idx >= NUMS_MEM_ID) {
			pr_notice("[VCP] skip unexpected index, %d\n", m_idx);
			continue;
		}

		vcp_reserve_mblock[m_idx].size = m_size;
		pr_info("@@@@ reserved: <%d  %d>\n", m_idx, m_size);
	}

	if (!vcp->dev) {
		pr_notice("[VCP] memory device is null\n");
		return -1;
	}

	accumlate_memory_size = 0;
	for (id = 0; id < NUMS_MEM_ID; id++) {
		if (vcp_reserve_mblock[id].size == 0)
			continue;

		accumlate_memory_size += vcp_reserve_mblock[id].size;
	}

	offset = 0;
	for (i = 0; i < ARRAY_SIZE(vcp_reserve_mblock_remap); i++) {
		id = vcp_reserve_mblock_remap[i];
		if (vcp_reserve_mblock[id].size == 0)
			continue;

		vcp_reserve_mblock[id].start_phys = mblock_start_phys + offset;
		vcp_reserve_mblock[id].start_iova = mblock_start_iova + offset;
		vcp_reserve_mblock[id].start_virt = mblock_start_virt + offset;
		offset += (phys_addr_t)vcp_reserve_mblock[id].size;

		pr_info("[VCP] [%d] iova:0x%llx, virt:%p, len:0x%x\n",
			  id, (uint64_t)vcp_reserve_mblock[id].start_iova,
			  vcp_reserve_mblock[id].start_virt,
			  vcp_reserve_mblock[id].size);
	}

	vcp_mem_base_iova = (phys_addr_t)mblock_start_iova;
	vcp_mem_size = (uint32_t)accumlate_memory_size;
	vcp_mem_logger_iova = (phys_addr_t)vcp_reserve_mblock[VCP_A_LOGGER_MEM_ID].start_iova;
	vcp_mem_logger_size = vcp_reserve_mblock[VCP_A_LOGGER_MEM_ID].size;

	return 0;
}
#endif

static int vcp_register_feature(enum feature_id id)
{
	uint32_t i;
	int ret = 0;

	if (id >= NUM_FEATURE_ID) {
		pr_info("[VCP][Warning] %s unsupported feature id %d\n",
			__func__, id);
		return -1;
	}
	mutex_lock(&vcp_feature_mutex);
	for (i = 0; i < NUM_FEATURE_ID; i++) {
		if (feature_table[i].feature == id)
			feature_table[i].enable++;
	}
	ret = vcp_enable_pm_clk(id);
	mutex_unlock(&vcp_feature_mutex);

	return ret;
}

static int vcp_deregister_feature(enum feature_id id)
{
	uint32_t i;
	int ret = 0;

	if (id >= NUM_FEATURE_ID) {
		pr_info("[VCP][Warning] %s unsupported feature id %d\n",
			__func__, id);
		return -1;
	}
	mutex_lock(&vcp_feature_mutex);
	for (i = 0; i < NUM_FEATURE_ID; i++) {
		if (feature_table[i].feature == id) {
			if (feature_table[i].enable == 0) {
				pr_info("[VCP][Warning] %s unbalanced feature id %d enable cnt %d\n",
					__func__, id, feature_table[i].enable);
				mutex_unlock(&vcp_feature_mutex);
				return -1;
			}
			feature_table[i].enable--;
		}
	}
	ret = vcp_disable_pm_clk(id);
	mutex_unlock(&vcp_feature_mutex);

	return ret;
}

/*
 * acquire vcp lock flag, keep vcp awake
 * @param vcp_core_id: vcp core id
 * return  0 :get lock success
 *        -1 :get lock timeout
 */
int vcp_awake_lock(void *_vcp_id)
{
	enum vcp_core_id core_id = (enum vcp_core_id) _vcp_id;
	unsigned long spin_flags;
	int *vcp_awake_count;

	if (core_id >= VCP_CORE_TOTAL) {
		pr_notice("%s: VCP ID >= VCP_CORE_TOTAL\n", __func__);
		return -1;
	}

	vcp_awake_count = (int *)&vcp_awake_counts[core_id];

	if (is_vcp_ready_by_coreid(core_id) == 0) {
		pr_notice("%s: %u not enabled\n", __func__, core_id);
		return -1;
	}

	/* vcp unlock awake */
	spin_lock_irqsave(&vcp_awake_spinlock, spin_flags);

	/* vcp lock awake success*/
	*vcp_awake_count = *vcp_awake_count + 1;

	spin_unlock_irqrestore(&vcp_awake_spinlock, spin_flags);

	return 0;
}

/*
 * release vcp awake lock flag
 * @param vcp_core_id: vcp core id
 * return  0 :release lock success
 *        -1 :release lock fail
 */
int vcp_awake_unlock(void *_vcp_id)
{
	enum vcp_core_id core_id = (enum vcp_core_id) _vcp_id;
	unsigned long spin_flags;
	int *vcp_awake_count;

	if (core_id >= VCP_CORE_TOTAL) {
		pr_notice("%s: VCP ID >= VCP_CORE_TOTAL\n", __func__);
		return -1;
	}

	vcp_awake_count = (int *)&vcp_awake_counts[core_id];

	if (is_vcp_ready_by_coreid(core_id) == 0) {
		pr_notice("%s: %u not enabled\n", __func__, core_id);
		return -1;
	}

	/* vcp unlock awake */
	spin_lock_irqsave(&vcp_awake_spinlock, spin_flags);
	if (*vcp_awake_count > 0)
		*vcp_awake_count = *vcp_awake_count - 1;
	else
		pr_notice("%s:%u awake_count=%d NOT SYNC!\n", __func__,
			core_id, *vcp_awake_count);

	/* spinlock context safe */
	spin_unlock_irqrestore(&vcp_awake_spinlock, spin_flags);

	return 0;
}

void vcp_awake_init(void)
{
	vcp_reset_awake_counts();
}

static int mtk_vcp_start(struct rproc *rproc)
{
	struct arm_smccc_res res;

	vcp_disable_irqs();
	arm_smccc_smc(MTK_SIP_TINYSYS_VCP_CONTROL,
		MTK_TINYSYS_VCP_KERNEL_OP_RESET_SET,
		1, 0, 0, 0, 0, 0, &res);

	/* core 1 */
	arm_smccc_smc(MTK_SIP_TINYSYS_VCP_CONTROL,
		MTK_TINYSYS_MMUP_KERNEL_OP_RESET_SET,
		1, 0, 0, 0, 0, 0, &res);

	if (vcp_register_feature(RTOS_FEATURE_ID) < 0) {
		pr_notice("[VCP] bootup fail\n");
		vcp_deregister_feature(RTOS_FEATURE_ID);
	} else
		pr_notice("[VCP] bootup successfully\n");

	pr_notice("[VCP] %s core0 status: 0x%x, core1 status: 0x%x\n",
		__func__, readl(R_CORE0_STATUS), readl(R_CORE1_STATUS));

	return 0;
}


static int mtk_vcp_prepare(struct rproc *rproc)
{
	int ret = 0;
	struct mtk_vcp_device *vcp = (struct mtk_vcp_device *)rproc->priv;

	vcpcfg.irq0 = platform_get_irq_byname(vcp->pdev, "wdt");
	if (vcpcfg.irq0 < 0)
		pr_info("[VCP] wdt irq not exist\n");
	else {
		pr_info("wdt %d\n", vcpcfg.irq0);
		ret = request_irq(vcpcfg.irq0, vcp_A_irq_handler,
						IRQF_TRIGGER_NONE, "VCP wdt", NULL);
		if (ret < 0)
			pr_info("[VCP] wdt require fail %d %d\n",
				vcpcfg.irq0, ret);
		else {
			vcp_A_irq0_tasklet.data = vcpcfg.irq0;
			ret = enable_irq_wake(vcpcfg.irq0);
			if (ret < 0)
				pr_info("[VCP] wdt wake fail:%d,%d\n",
					vcpcfg.irq0, ret);
		}
	}

	return 0;
}
static int mtk_vcp_unprepare(struct rproc *rproc)
{
	return 0;
}
static void *mtk_vcp_da_to_va(struct rproc *rproc, u64 da, size_t len, bool *is_iomem)
{
	struct mtk_vcp_device *vcp = rproc->priv;

	return vcp;
}
static int mtk_vcp_stop(struct rproc *rproc)
{
	return 0;
}
static const struct rproc_ops mtk_vcp_ops = {
	.start		= mtk_vcp_start,
	.stop		= mtk_vcp_stop,
	.load		= mtk_vcp_load,
	.prepare	= mtk_vcp_prepare,
	.unprepare	= mtk_vcp_unprepare,
	.da_to_va	= mtk_vcp_da_to_va,
};

static int vcp_register_ipi(struct platform_device *pdev, u32 id,
			    ipi_handler_t handler, void *priv)
{
	struct mtk_vcp_device *vcp;
	struct rpmsg_channel_info *chinfo = NULL;

	vcp = platform_get_drvdata(pdev);
	if (!vcp)
		return -ENXIO;
	if (id == VCP_IPI_NS_SERVICE) {
		chinfo = kzalloc(sizeof(*chinfo), GFP_KERNEL);
		if (!chinfo)
			return -ENOMEM;
		snprintf(chinfo->name, RPMSG_NAME_SIZE, "%s", dev_name(vcp->dev));
		handler(chinfo, sizeof(*chinfo) - sizeof(u32), priv);
		chinfo->dst = RPMSG_ADDR_ANY;
		vcp->ipi_dev->chinfo = chinfo;
	}

	return 0;
}

static void vcp_unregister_ipi(struct platform_device *pdev, u32 id)
{
	struct mtk_vcp_device *vcp = platform_get_drvdata(pdev);

	vcp_mbox_ipi_unregister(vcp->ipi_dev, id);
}

static int vcp_send_ipi(struct platform_device *pdev, u32 id, void *buf,
			u32 len, u32 wait)
{
	struct mtk_vcp_device *vcp = platform_get_drvdata(pdev);

	if (!vcp || !vcp->ipi_dev)
		return -EINVAL;

	return vcp_mbox_send(vcp->ipi_dev, id, buf, len, wait);
}

static struct mtk_rpmsg_info mtk_vcp_rpmsg_info = {
	.send_ipi = vcp_send_ipi,
	.register_ipi = vcp_register_ipi,
	.unregister_ipi = vcp_unregister_ipi,
	.ns_ipi_id = VCP_IPI_NS_SERVICE,
};

static void vcp_add_rpmsg_subdev(struct mtk_vcp_device *vcp)
{
	vcp->rpmsg_subdev =
		mtk_rpmsg_create_rproc_subdev(to_platform_device(vcp->dev),
					      &mtk_vcp_rpmsg_info);
	if (!vcp->rpmsg_subdev)
		dev_err(vcp->dev, "create rpmsg subdev failed");
	else
		vcp->rpmsg_subdev->prepare(vcp->rpmsg_subdev);
}

static void vcp_remove_rpmsg_subdev(struct mtk_vcp_device *vcp)
{
	if (vcp->rpmsg_subdev) {
		vcp->rpmsg_subdev->unprepare(vcp->rpmsg_subdev);
		rproc_remove_subdev(vcp->rproc, vcp->rpmsg_subdev);
		mtk_rpmsg_destroy_rproc_subdev(vcp->rpmsg_subdev);
		vcp->rpmsg_subdev = NULL;
	}
}
static int vcp_core_init(struct platform_device *pdev,
						  struct mtk_vcp_of_cluster *vcp_cluster)

{

	int ret = 0;

	of_property_read_u32(pdev->dev.of_node, "twohart", &vcpcfg.twohart[VCP_ID]);
	if (!vcpcfg.twohart[VCP_ID])
		dev_info(&pdev->dev, "%s, twohart not found\n", __func__);

	pr_info("%s, twohart = %d\n", __func__, vcpcfg.twohart[VCP_ID]);

	return ret;
}
static int mmup_core_init(struct platform_device *pdev,
						  struct mtk_vcp_of_cluster *vcp_cluster)

{

	int ret = 0;

	of_property_read_u32(pdev->dev.of_node, "twohart", &vcpcfg.twohart[MMUP_ID]);
	if (!vcpcfg.twohart[MMUP_ID])
		dev_info(&pdev->dev, "%s, twohart not found\n", __func__);

	pr_info("%s, twohart = %d\n", __func__, vcpcfg.twohart[MMUP_ID]);

	return ret;
}
static bool vcp_is_single_core(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *np = dev_of_node(dev);
	struct device_node *child;
	uint32_t num_cores = 0;

	for_each_available_child_of_node(np, child) {
		num_cores++;
	}
	vcpcfg.core_nums = num_cores;

	return num_cores < VCP_CORE_TOTAL ? true : false;
}

static int vcp_add_single_core(struct platform_device *pdev,
							   struct mtk_vcp_of_cluster *vcp_cluster)
{
	return 0;
}

static int vcp_add_multi_core(struct platform_device *pdev,
							  struct mtk_vcp_of_cluster *vcp_cluster)
{
	struct resource *res;
	struct device *dev = &pdev->dev;
	struct device_node *np = dev_of_node(dev);
	struct device_node *child;
	struct platform_device *cpdev;
	struct device_link	*link;
	struct device_node	*smi_node;
	struct platform_device	*psmi_com_dev;
	struct mtk_vcp_device *vcp;
	struct rproc *rproc;
	const struct mtk_vcp_of_data *vcp_of_data;
	const char *fw_name = "mediatek/mt8196/vcp.img";
	uint32_t core_id = 0;
	int ret = 0;

	vcp_of_data = of_device_get_match_data(dev);
	rproc = devm_rproc_alloc(dev, np->name, &mtk_vcp_ops, fw_name, sizeof(struct mtk_vcp_device));
	if (!rproc)
		return dev_err_probe(dev, -ENOMEM, "unable to allocate remoteproc\n");

	vcp  = rproc->priv;
	vcp->rproc = rproc;
	vcp->pdev = pdev;
	vcp->dev = dev;
	vcp->data = vcp_of_data;
	vcp->ipi_dev = &vcp_ipidev;
	vcp->vcp_cluster = vcp_cluster;

	rproc->auto_boot = true;
	rproc->sysfs_read_only = true;
	platform_set_drvdata(pdev, vcp);
	vcp_add_rpmsg_subdev(vcp);

	pm_runtime_enable(dev);

	/* VCP iommu devices */
	vcp_io_devs[0] = dev;
	vcp_power_devs = dev;

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "sram");
	vcpcfg.sram = devm_ioremap_resource(dev, res);
	if (IS_ERR(vcpcfg.sram))
		return dev_err_probe(dev, PTR_ERR(vcpcfg.sram),
			"Failed to parse and map sram memory\n");
	vcpcfg.sram_size = (unsigned int)resource_size(res);
	vcpcfg.sram_phys = res->start;
	vcpcfg.cfg_core = vcp_cluster->cfg_core;
	vcpcfg.cfg = vcp_cluster->reg_base;
	vcpcfg.mbox_base = vcp_cluster->mbox_base;
	vcpcfg.mbox_init = vcp_cluster->mbox_init;

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "vcp_vlp_ao_rsvd7");
	vcpcfg.vcp_vlp_ao_rsvd7 = devm_ioremap_resource(dev, res);
	if (IS_ERR(vcpcfg.vcp_vlp_ao_rsvd7))
		return dev_err_probe(dev, PTR_ERR(vcpcfg.vcp_vlp_ao_rsvd7),
			"Failed to parse and map vcp_vlp_ao_rsvd7 memory\n");

	for_each_available_child_of_node(np, child) {
		if (of_device_is_compatible(child, "mediatek,vcp-core")) {
			cpdev = of_find_device_by_node(child);
			if (!cpdev) {
				ret = -ENODEV;
				dev_err(dev, "Not found platform device for core %d\n", core_id);
				return ret;
			}
			ret = vcp_core_init(cpdev, vcp_cluster);
		} else if (of_device_is_compatible(child, "mediatek,mmup-core")) {
			cpdev = of_find_device_by_node(child);
			if (!cpdev) {
				ret = -ENODEV;
				dev_err(dev, "Not found platform device for core %d\n", core_id);
				return ret;
			}
			ret = mmup_core_init(cpdev, vcp_cluster);
		}
		core_id++;
	}

	if (vcp_ipi_table_init(vcpcfg.mbox_base, vcpcfg.mbox_init, 5, &vcp_mboxdev, pdev))
		return -ENODEV;

	vcp_mbox_pin_send = vcp_mboxdev.pin_send_table;
	vcp_mbox_pin_recv = vcp_mboxdev.pin_recv_table;

	ret = vcp_ipi_device_register(vcp->ipi_dev, VCP_IPI_COUNT, pdev, &vcp_mboxdev);
	if (ret) {
		pr_notice("[VCP] ipi_dev_register fail, ret %d\n", ret);
		return ret;
	}

#if VCP_RESERVED_MEM && defined(CONFIG_OF)
	/*vcp resvered memory*/
	ret = vcp_reserve_memory_ioremap(vcp);
	if (ret) {
		pr_notice("[VCP]vcp_reserve_memory_ioremap failed ret = %d\n", ret);
		return ret;
	}
#endif
	/* device link to SMI for Dram iommu */
	smi_node = of_parse_phandle(dev->of_node, "mediatek,smi", 0);
	psmi_com_dev = of_find_device_by_node(smi_node);
	if (psmi_com_dev) {
		link = device_link_add(dev, &psmi_com_dev->dev,
				DL_FLAG_STATELESS | DL_FLAG_PM_RUNTIME);
		pr_debug("[VCP] device link to %s\n", dev_name(&psmi_com_dev->dev));
		if (!link) {
			dev_info(dev, "Unable to link Dram %s.\n",
				dev_name(&psmi_com_dev->dev));
			ret = -EINVAL;
			return ret;
		}
	}

	/* device link to SMI for SLB/Infra */
	smi_node = of_parse_phandle(dev->of_node, "mediatek,smi", 1);
	psmi_com_dev = of_find_device_by_node(smi_node);
	if (psmi_com_dev) {
		link = device_link_add(dev, &psmi_com_dev->dev,
				DL_FLAG_STATELESS | DL_FLAG_PM_RUNTIME);
		pr_debug("[VCP] device link to %s\n", dev_name(&psmi_com_dev->dev));
		if (!link) {
			dev_info(dev, "Unable to link SLB/Infra %s.\n",
				dev_name(&psmi_com_dev->dev));
			ret = -EINVAL;
			return ret;
		}
	}

	pm_runtime_get_sync(dev);

	ret = rproc_add(rproc);
	if (ret)
		goto err;

	pr_info("[VCP] %s done\n", __func__);

	return ret;
err:
	vcp_remove_rpmsg_subdev(vcp);

	return ret;

}

static int vcp_cluster_init(struct platform_device *pdev,
							struct mtk_vcp_of_cluster *vcp_cluster)
{
	int ret;

	if (vcp_is_single_core(pdev))
		ret = vcp_add_single_core(pdev, vcp_cluster);
	else
		ret = vcp_add_multi_core(pdev, vcp_cluster);

	return ret;
}

static int vcp_device_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mtk_vcp_of_cluster *vcp_cluster;
	int ret;

	vcp_cluster = devm_kzalloc(dev, sizeof(*vcp_cluster), GFP_KERNEL);
	if (!vcp_cluster)
		return -ENOMEM;

	vcp_cluster->reg_base = devm_platform_ioremap_resource_byname(pdev, "cfg");
	if (IS_ERR(vcp_cluster->reg_base))
		return dev_err_probe(dev, PTR_ERR(vcp_cluster->reg_base),
							 "Failed to parse and map cfg memory\n");

	vcp_cluster->mbox_base = devm_platform_ioremap_resource_byname(pdev, "mbox_base");
	if (IS_ERR(vcp_cluster->mbox_base))
		return dev_err_probe(dev, PTR_ERR(vcp_cluster->mbox_base),
							 "Failed to parse and map mbox_base memory\n");

	vcp_cluster->mbox_init = devm_platform_ioremap_resource_byname(pdev, "mbox_init");
	if (IS_ERR(vcp_cluster->mbox_init))
		return dev_err_probe(dev, PTR_ERR(vcp_cluster->mbox_init),
							 "Failed to parse and map mbox_init memory\n");

	vcp_cluster->cfg_core = devm_platform_ioremap_resource_byname(pdev, "cfg_core");
	if (IS_ERR(vcp_cluster->cfg_core))
		return dev_err_probe(dev, PTR_ERR(vcp_cluster->cfg_core),
							 "Failed to parse and map cfg_core memory\n");

	ret = devm_of_platform_populate(dev);
	if (ret)
		return dev_err_probe(dev, ret, "Failed to populate platform devices\n");

	ret = vcp_cluster_init(pdev, vcp_cluster);
	if (ret)
		return ret;

	return 0;
}

static int vcp_device_remove(struct platform_device *pdev)
{
	struct mtk_vcp_device *vcp = platform_get_drvdata(pdev);

	vcp_remove_rpmsg_subdev(vcp);
	pm_runtime_disable(&pdev->dev);

	rproc_del(vcp->rproc);
	kfree(vcp_mbox_info);
	vcp_mbox_info = NULL;
	kfree(vcp_mbox_pin_recv);
	vcp_mbox_pin_recv = NULL;
	kfree(vcp_mbox_pin_send);
	vcp_mbox_pin_send = NULL;

	return 0;
}

static void vcp_device_shutdown(struct platform_device *pdev)
{
	int i;

	mutex_lock(&vcp_ready_mutex);
	for (i = 0; i < VCP_CORE_TOTAL ; i++)
		vcp_ready[i] = 0;
	mutex_unlock(&vcp_ready_mutex);

	mutex_lock(&vcp_A_notify_mutex);
	vcp_extern_notify(VCP_ID, VCP_EVENT_STOP);
	vcp_extern_notify(MMUP_ID, VCP_EVENT_STOP);
	mutex_unlock(&vcp_A_notify_mutex);

	// trigger halt isr to change spm control power
	writel(GIPC_VCP_HART0_SHUT, R_GIPC_IN_SET);
	if (vcpcfg.core_nums == 2) {
		wait_vcp_ready_to_reboot(VCP_ID);
		writel(GIPC_MMUP_SHUT, R_GIPC_IN_SET);
	}
	pr_notice("[VCP] %s done\n", __func__);
}

static const struct mtk_vcp_of_data mt8196_of_data = {
	.vcp_is_ready = is_vcp_ready,
	.vcp_register_notify = vcp_A_register_notify,
	.vcp_unregister_notify = vcp_A_unregister_notify,
	.vcp_get_mem_phys = vcp_get_reserve_mem_phys,
	.vcp_get_mem_iova = vcp_get_reserve_mem_iova,
	.vcp_get_mem_virt = vcp_get_reserve_mem_virt,
	.vcp_get_mem_size = vcp_get_reserve_mem_size,
	.vcp_get_io_device = vcp_get_io_device,
};

static const struct of_device_id vcp_of_ids[] = {
	{ .compatible = "mediatek,vcp", .data = &mt8196_of_data},
	{}
};
MODULE_DEVICE_TABLE(of, vcp_of_ids);

static struct platform_driver mtk_vcp_device = {
	.probe = vcp_device_probe,
	.remove = vcp_device_remove,
	.shutdown = vcp_device_shutdown,
	.driver = {
		.name = "mtk-vcp",
		.owner = THIS_MODULE,
		.of_match_table = of_match_ptr(vcp_of_ids),
	},
};

/*
 * driver initialization entry point
 */
static int __init vcp_init(void)
{
	int ret = 0;
	int i = 0;

	/* vcp ready static flag initialise */
	for (i = 0; i < VCP_CORE_TOTAL ; i++)
		vcp_ready[i] = 0;

	/* vco io device initialise */
	for (i = 0; i < VCP_IOMMU_DEV_NUM; i++)
		vcp_io_devs[i] = NULL;
	vcp_power_devs = NULL;

	if (platform_driver_register(&mtk_vcp_device)) {
		pr_err("[VCP] vcp probe fail\n");
		return -ENODEV;
	}

	vcp_awake_init();
	vcp_workqueue = create_singlethread_workqueue("VCP_WQ");
	if (!vcp_workqueue)
		pr_info("[VCP] vcp_workqueue create fail\n");

	for (i = 0; i < VCP_CORE_TOTAL; i++)
		INIT_WORK(&vcp_A_notify_work[i].work, vcp_A_notify_ws);

	vcp_mbox_ipi_register(&vcp_ipidev, IPI_OUT_C_SLEEP_0,
		NULL, NULL, &slp_ipi_ack_data);

	vcp_mbox_ipi_register(&vcp_ipidev, IPI_IN_VCP_READY_0,
			(void *)vcp_A_ready_ipi_handler, NULL, &msg_vcp_ready0);

	vcp_mbox_ipi_register(&vcp_ipidev, IPI_IN_VCP_READY_1,
		(void *)vcp_A_ready_ipi_handler, NULL, &msg_vcp_ready1);

	ret = register_pm_notifier(&vcp_pm_notifier_block);
	if (ret)
		pr_notice("[VCP] failed to register PM notifier %d\n", ret);

	is_suspending = false;
	pwclkcnt = 0;

	return ret;
}

/*
 * driver exit point
 */
static void __exit vcp_exit(void)
{
	free_irq(vcpcfg.irq0, NULL);

	flush_workqueue(vcp_workqueue);
	destroy_workqueue(vcp_workqueue);

	platform_driver_unregister(&mtk_vcp_device);
}

module_init(vcp_init);
module_exit(vcp_exit);

MODULE_DESCRIPTION("MEDIATEK Module VCP driver");
MODULE_AUTHOR("Mediatek");
MODULE_IMPORT_NS(DMA_BUF);
MODULE_LICENSE("GPL");
