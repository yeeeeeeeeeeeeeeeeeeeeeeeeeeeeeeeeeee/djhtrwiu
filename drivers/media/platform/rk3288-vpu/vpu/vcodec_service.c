/* driver/media/platform/rk3288-vpu/vpu/common/vcodec_service.c
 *
 * Copyright (C) 2010 ROCKCHIP, Inc.
 * author: chenhengming chm@rock-chips.com
 *         Alpha Lin Alpha.Lin@rock-chips.com
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/fs.h>
#include <linux/ioport.h>
#include <linux/miscdevice.h>
#include <linux/mm.h>
#include <linux/poll.h>
#include <linux/platform_device.h>
#include <linux/sched.h>
#include <linux/slab.h>
/*#include <linux/wakelock.h>*/
#include <linux/cdev.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/sizes.h>
/*#include <linux/rockchip/cpu.h>
#include <linux/rockchip/cru.h>*/
#include <asm/dma-iommu.h>
#include <asm/cacheflush.h>
#include <linux/uaccess.h>

#if defined(CONFIG_ION_ROCKCHIP)
#include <linux/rockchip_ion.h>
#endif

#include <linux/dma-buf.h>
#include <linux/dma-contiguous.h>

#if defined(CONFIG_ROCKCHIP_IOMMU) & defined(CONFIG_ION_ROCKCHIP)
#define CONFIG_VCODEC_MMU
#endif

#ifdef CONFIG_VCODEC_MMU
#include <linux/rockchip/iovmm.h>
#include <linux/rockchip/sysmmu.h>
#include <linux/dma-buf.h>
#endif

#ifdef CONFIG_DEBUG_FS
#include <linux/debugfs.h>
#endif

#if defined(CONFIG_ARCH_RK319X)
#include <mach/grf.h>
#endif

#include "include/vpu_def.h"
#include "vcodec_service.h"

#define HEVC_SIM_ENABLE		0
#define VCODEC_CLOCK_ENABLE	0
#define ENABLE_FUSE_CHECK	0

enum VPU_HW_ID {
	VPU_DEC_ID_9190 = 0x6731,
	VPU_ID_8270 = 0x8270,
	VPU_ID_4831 = 0x4831,
	HEVC_ID = 0x6867,
};

enum VPU_HW_TYPE_E {
	VPU_DEC_TYPE_9190 = 0,
	VPU_ENC_TYPE_8270 = 0x100,
	VPU_ENC_TYPE_4831,
};

enum VPU_FREQ {
	VPU_FREQ_200M,
	VPU_FREQ_266M,
	VPU_FREQ_300M,
	VPU_FREQ_400M,
	VPU_FREQ_500M,
	VPU_FREQ_600M,
	VPU_FREQ_DEFAULT,
	VPU_FREQ_BUT,
};

struct VPU_HW_INFO_E {
	enum VPU_HW_ID hw_id;
	unsigned long hw_addr;
	unsigned long enc_offset;
	unsigned long enc_reg_num;
	unsigned long enc_io_size;
	unsigned long dec_offset;
	unsigned long dec_reg_num;
	unsigned long dec_io_size;
};

#define VPU_SERVICE_SHOW_TIME			0

#if VPU_SERVICE_SHOW_TIME
static struct timeval enc_start, enc_end;
static struct timeval dec_start, dec_end;
static struct timeval pp_start, pp_end;
#endif

#define MHZ					(1000*1000)

#define REG_NUM_9190_DEC			(60)
#define REG_NUM_9190_PP				(41)
#define REG_NUM_9190_DEC_PP			(REG_NUM_9190_DEC \
						+REG_NUM_9190_PP)

#define REG_NUM_DEC_PP				(REG_NUM_9190_DEC \
						+REG_NUM_9190_PP)

#define REG_NUM_ENC_8270			(96)
#define REG_SIZE_ENC_8270			(0x200)
#define REG_NUM_ENC_4831			(164)
#define REG_SIZE_ENC_4831			(0x400)

#define REG_NUM_HEVC_DEC			(68)

#define SIZE_REG(reg)				((reg)*4)

static struct VPU_HW_INFO_E vpu_hw_set[] = {
	[0] = {
		.hw_id = VPU_ID_8270,
		.hw_addr = 0,
		.enc_offset = 0x0,
		.enc_reg_num = REG_NUM_ENC_8270,
		.enc_io_size = REG_NUM_ENC_8270 * 4,
		.dec_offset = REG_SIZE_ENC_8270,
		.dec_reg_num = REG_NUM_9190_DEC_PP,
		.dec_io_size = REG_NUM_9190_DEC_PP * 4,
	},
	[1] = {
		.hw_id = VPU_ID_4831,
		.hw_addr = 0,
		.enc_offset = 0x0,
		.enc_reg_num = REG_NUM_ENC_4831,
		.enc_io_size = REG_NUM_ENC_4831 * 4,
		.dec_offset = REG_SIZE_ENC_4831,
		.dec_reg_num = REG_NUM_9190_DEC_PP,
		.dec_io_size = REG_NUM_9190_DEC_PP * 4,
	},
	[2] = {
		.hw_id = HEVC_ID,
		.hw_addr = 0,
		.dec_offset = 0x0,
		.dec_reg_num = REG_NUM_HEVC_DEC,
		.dec_io_size = REG_NUM_HEVC_DEC * 4,
	},
};

#define DEC_INTERRUPT_REGISTER			1
#define PP_INTERRUPT_REGISTER			60
#define ENC_INTERRUPT_REGISTER			1

#define DEC_INTERRUPT_BIT			0x100
#define DEC_BUFFER_EMPTY_BIT			0x4000
#define PP_INTERRUPT_BIT			0x100
#define ENC_INTERRUPT_BIT			0x1

#define HEVC_DEC_INT_RAW_BIT			0x200
#define HEVC_DEC_STR_ERROR_BIT			0x4000
#define HEVC_DEC_BUS_ERROR_BIT			0x2000
#define HEVC_DEC_BUFFER_EMPTY_BIT		0x10000

#define VPU_REG_EN_ENC				14
#define VPU_REG_ENC_GATE			2
#define VPU_REG_ENC_GATE_BIT			(1<<4)

#define VPU_REG_EN_DEC				1
#define VPU_REG_DEC_GATE			2
#define VPU_REG_DEC_GATE_BIT			(1<<10)
#define VPU_REG_EN_PP				0
#define VPU_REG_PP_GATE				1
#define VPU_REG_PP_GATE_BIT			(1<<8)
#define VPU_REG_EN_DEC_PP			1
#define VPU_REG_DEC_PP_GATE			61
#define VPU_REG_DEC_PP_GATE_BIT			(1<<8)

#if defined(CONFIG_VCODEC_MMU)
static u8 addr_tbl_vpu_h264dec[] = {
	12, 13, 14, 15, 16, 17, 18, 19, 20, 21,
	22, 23, 24, 25, 26, 27, 28, 29, 40, 41
};

static u8 addr_tbl_vpu_vp8dec[] = {
	10, 12, 13, 14, 18, 19, 27, 40
};

static u8 addr_tbl_vpu_vp6dec[] = {
	12, 13, 14, 18, 27, 40
};

static u8 addr_tbl_vpu_vc1dec[] = {
	12, 13, 14, 15, 16, 17, 27, 41
};

static u8 addr_tbl_vpu_jpegdec[] = {
	12, 40, 66, 67
};

static u8 addr_tbl_vpu_defaultdec[] = {
	12, 13, 14, 15, 16, 17, 40, 41
};

static u8 addr_tbl_vpu_enc[] = {
	5, 6, 7, 8, 9, 10, 11, 12, 13, 51
};

static u8 addr_tbl_hevc_dec[] = {
	4, 6, 7, 10, 11, 12, 13, 14, 15, 16, 17,
	18, 19, 20, 21, 22, 23, 24, 42, 43
};
#endif

enum VPU_DEC_FMT {
	VPU_DEC_FMT_H264,
	VPU_DEC_FMT_MPEG4,
	VPU_DEC_FMT_H263,
	VPU_DEC_FMT_JPEG,
	VPU_DEC_FMT_VC1,
	VPU_DEC_FMT_MPEG2,
	VPU_DEC_FMT_MPEG1,
	VPU_DEC_FMT_VP6,
	VPU_DEC_FMT_RV,
	VPU_DEC_FMT_VP7,
	VPU_DEC_FMT_VP8,
	VPU_DEC_FMT_AVS,
	VPU_DEC_FMT_SVC,
	VPU_DEC_FMT_VC2,
	VPU_DEC_FMT_MVC,
	VPU_DEC_FMT_THEORA,
	VPU_DEC_FMT_RES
};

/**
 * struct for process session which connect to vpu
 *
 * @author ChenHengming (2011-5-3)
 */
struct vcodec_session {
	enum VPU_CLIENT_TYPE type;
	/* a linked list of data so we can access them for debugging */
	struct list_head list_session;
	/* a linked list of register data waiting for process */
	struct list_head waiting;
	/* a linked list of register data in processing */
	struct list_head running;
	/* a linked list of register data processed */
	struct list_head done;
	wait_queue_head_t wait;
	pid_t pid;
	atomic_t task_running;
	int uid;
};

/**
 * struct for process register set
 *
 * @author ChenHengming (2011-5-4)
 */
struct vcodec_reg {
	enum VPU_CLIENT_TYPE type;
	enum VPU_FREQ freq;
	struct vcodec_session *session;
	/* link to vpu service session */
	struct list_head session_link;
	/* link to register set list */
	struct list_head status_link;
	unsigned long size;
#if defined(CONFIG_VCODEC_MMU)
	struct list_head mem_region_list;
#endif
	unsigned long *reg;
};

struct vcodec_device {
	atomic_t irq_count_codec;
	atomic_t irq_count_pp;
	unsigned long iobaseaddr;
	unsigned int iosize;
	u32 *hwregs;
};

enum vcodec_device_id {
	VCODEC_DEVICE_ID_VPU,
	VCODEC_DEVICE_ID_HEVC
};

struct vcodec_mem_region {
	struct list_head srv_lnk;
	struct list_head reg_lnk;
	struct list_head session_lnk;
	/* virtual address for iommu */
	unsigned long iova;
	unsigned long len;
	struct ion_handle *hdl;
};

struct vcodec_srv_inf {
	/*struct wake_lock wake_lock;*/
	struct delayed_work power_off_work;
	/* mutex for access working queue */
	struct mutex lock;
	/* link to link_reg in struct vcodec_reg */
	struct list_head waiting;
	/* link to link_reg in struct vcodec_reg */
	struct list_head running;
	/* link to link_reg in struct vcodec_reg */
	struct list_head done;
	/* link to list_session in struct vcodec_session */
	struct list_head session;
	atomic_t total_running;
	bool enabled;
	struct vcodec_reg *reg_codec;
	struct vcodec_reg *reg_pproc;
	struct vcodec_reg *reg_resev;
	struct vpu_dec_conf dec_config;
	struct vpu_hw_enc_config_t enc_config;
	struct VPU_HW_INFO_E *hw_info;
	unsigned long reg_size;
	bool auto_freq;
	bool bug_dec_addr;
	atomic_t freq_status;

	struct clk *aclk_vcodec;
	struct clk *hclk_vcodec;
	struct clk *clk_core;
	struct clk *clk_cabac;
	struct clk *pd_video;

	int irq_dec;
	int irq_enc;

	struct vcodec_device enc_dev;
	struct vcodec_device dec_dev;

	struct device *dev;

	struct cdev cdev;
	dev_t dev_t;
	struct class *cls;
	struct device *child_dev;

	struct dentry *debugfs_dir;
	struct dentry *debugfs_file_regs;

	u32 irq_status;
#if defined(CONFIG_VCODEC_MMU)
	struct ion_client *ion_client;
	struct list_head mem_region_list;
	struct device *mmu_dev;
#endif

	enum vcodec_device_id dev_id;

	atomic_t uid;
	struct delayed_work simulate_work;
};

/* debugfs root directory for all device (vpu, hevc). */
static struct dentry *parent;
static struct vcodec_srv_inf *g_vpu_service;
static struct vcodec_srv_inf *g_hevc_service;

#ifdef CONFIG_DEBUG_FS
static int vcodec_debugfs_init(void);
static void vcodec_debugfs_exit(void);
static struct dentry *vcodec_debugfs_create_device_dir(char *dirname,
	struct dentry *parent);
static int debug_vcodec_open(struct inode *inode, struct file *file);

static const struct file_operations debug_vcodec_fops = {
	.open = debug_vcodec_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
};
#endif

#define VCODEC_POWER_OFF_DELAY		(4 * HZ)	/* 4s */
#define VCODEC_TIMEOUT_DELAY		(2 * HZ)	/* 2s */
#define VCODEC_SIMULATE_DELAY		msecs_to_jiffies(15)

static int vcodec_get_clk(struct vcodec_srv_inf *psrv)
{
#if VCODEC_CLOCK_ENABLE
	do {
		psrv->aclk_vcodec = devm_clk_get(psrv->dev, "aclk_vcodec");
		if (IS_ERR(psrv->aclk_vcodec)) {
			dev_err(psrv->dev, "failed on clk_get aclk_vcodec\n");
			break;
		}

		psrv->hclk_vcodec = devm_clk_get(psrv->dev, "hclk_vcodec");
		if (IS_ERR(psrv->hclk_vcodec)) {
			dev_err(psrv->dev, "failed on clk_get hclk_vcodec\n");
			break;
		}

		if (psrv->dev_id == VCODEC_DEVICE_ID_HEVC) {
			psrv->clk_core = devm_clk_get(psrv->dev, "clk_core");
			if (IS_ERR(psrv->clk_core)) {
				dev_err(psrv->dev,
					"failed on clk_get clk_core\n");
				break;
			}

			psrv->clk_cabac = devm_clk_get(psrv->dev, "clk_cabac");
			if (IS_ERR(psrv->clk_cabac)) {
				dev_err(psrv->dev,
					"failed on clk_get clk_cabac\n");
				break;
			}

			psrv->pd_video = devm_clk_get(psrv->dev, "pd_hevc");
			if (IS_ERR(psrv->pd_video)) {
				dev_err(psrv->dev,
					"failed on clk_get pd_hevc\n");
				break;
			}
		} else {
			psrv->pd_video = devm_clk_get(psrv->dev, "pd_video");
			if (IS_ERR(psrv->pd_video)) {
				dev_err(psrv->dev,
					"failed on clk_get pd_video\n");
				break;
			}
		}

		return 0;
	} while (0);

	return -1;
#else
	return 0;
#endif
}

static void vcodec_put_clk(struct vcodec_srv_inf *psrv)
{
#if VCODEC_CLOCK_ENABLE
	if (psrv->pd_video)
		devm_clk_put(psrv->dev, psrv->pd_video);

	if (psrv->aclk_vcodec)
		devm_clk_put(psrv->dev, psrv->aclk_vcodec);

	if (psrv->hclk_vcodec)
		devm_clk_put(psrv->dev, psrv->hclk_vcodec);

	if (psrv->dev_id == VCODEC_DEVICE_ID_HEVC) {
		if (psrv->clk_core)
			devm_clk_put(psrv->dev, psrv->clk_core);

		if (psrv->clk_cabac)
			devm_clk_put(psrv->dev, psrv->clk_cabac);
	}
#endif
}

static void vpu_reset(struct vcodec_srv_inf *psrv)
{
#if defined(CONFIG_ARCH_RK29)
	clk_disable(aclk_ddr_vepu);
	cru_set_soft_reset(SOFT_RST_CPU_VODEC_A2A_AHB, true);
	cru_set_soft_reset(SOFT_RST_DDR_VCODEC_PORT, true);
	cru_set_soft_reset(SOFT_RST_VCODEC_AHB_BUS, true);
	cru_set_soft_reset(SOFT_RST_VCODEC_AXI_BUS, true);
	mdelay(10);
	cru_set_soft_reset(SOFT_RST_VCODEC_AXI_BUS, false);
	cru_set_soft_reset(SOFT_RST_VCODEC_AHB_BUS, false);
	cru_set_soft_reset(SOFT_RST_DDR_VCODEC_PORT, false);
	cru_set_soft_reset(SOFT_RST_CPU_VODEC_A2A_AHB, false);
	clk_enable(aclk_ddr_vepu);
#elif defined(CONFIG_ARCH_RK30)
	pmu_set_idle_request(IDLE_REQ_VIDEO, true);
	cru_set_soft_reset(SOFT_RST_CPU_VCODEC, true);
	cru_set_soft_reset(SOFT_RST_VCODEC_NIU_AXI, true);
	cru_set_soft_reset(SOFT_RST_VCODEC_AHB, true);
	cru_set_soft_reset(SOFT_RST_VCODEC_AXI, true);
	mdelay(1);
	cru_set_soft_reset(SOFT_RST_VCODEC_AXI, false);
	cru_set_soft_reset(SOFT_RST_VCODEC_AHB, false);
	cru_set_soft_reset(SOFT_RST_VCODEC_NIU_AXI, false);
	cru_set_soft_reset(SOFT_RST_CPU_VCODEC, false);
	pmu_set_idle_request(IDLE_REQ_VIDEO, false);
#endif
	psrv->reg_codec = NULL;
	psrv->reg_pproc = NULL;
	psrv->reg_resev = NULL;
}

static void reg_deinit(struct vcodec_srv_inf *pservice,
	struct vcodec_reg *reg);
static void vcodec_service_session_clear(struct vcodec_srv_inf *psrv,
	struct vcodec_session *session)
{
	struct vcodec_reg *reg, *n;
	list_for_each_entry_safe(reg, n, &session->waiting, session_link) {
		reg_deinit(psrv, reg);
	}
	list_for_each_entry_safe(reg, n, &session->running, session_link) {
		reg_deinit(psrv, reg);
	}
	list_for_each_entry_safe(reg, n, &session->done, session_link) {
		reg_deinit(psrv, reg);
	}
}

static void vpu_service_dump(struct vcodec_srv_inf *psrv)
{
	int running;
	struct vcodec_reg *reg, *reg_tmp;
	struct vcodec_session *session, *session_tmp;

	running = atomic_read(&psrv->total_running);
	pr_info("total_running %d\n", running);

	pr_info("reg_codec 0x%.8x\n", (unsigned int)psrv->reg_codec);
	pr_info("reg_pproc 0x%.8x\n", (unsigned int)psrv->reg_pproc);
	pr_info("reg_resev 0x%.8x\n", (unsigned int)psrv->reg_resev);

	list_for_each_entry_safe(session, session_tmp, &psrv->session,
				 list_session) {
		pr_info("session pid %d type %d:\n", session->pid,
			session->type);
		running = atomic_read(&session->task_running);
		pr_info("task_running %d\n", running);
		list_for_each_entry_safe(reg, reg_tmp, &session->waiting,
					 session_link) {
			pr_info("waiting register set 0x%.8x\n",
				(unsigned int)reg);
		}
		list_for_each_entry_safe(reg, reg_tmp, &session->running,
					 session_link) {
			pr_info("running register set 0x%.8x\n",
				(unsigned int)reg);
		}
		list_for_each_entry_safe(reg, reg_tmp, &session->done,
					 session_link) {
			pr_info("done    register set 0x%.8x\n",
				(unsigned int)reg);
		}
	}
}

static void vcodec_service_power_off(struct vcodec_srv_inf *psrv)
{
	int total_running;
	if (!psrv->enabled)
		return;

	psrv->enabled = false;
	total_running = atomic_read(&psrv->total_running);
	if (total_running) {
		pr_alert("alert: power off when %d task running!!\n",
			 total_running);
		mdelay(50);
		pr_alert("alert: delay 50 ms for running task\n");
		vpu_service_dump(psrv);
	}
#if defined(CONFIG_VCODEC_MMU)
	if (psrv->mmu_dev)
		iovmm_deactivate(psrv->dev);
#endif

	pr_info("%s: power off...", dev_name(psrv->dev));
	udelay(10);
#if VCODEC_CLOCK_ENABLE
	clk_disable_unprepare(psrv->pd_video);
	clk_disable_unprepare(psrv->hclk_vcodec);
	clk_disable_unprepare(psrv->aclk_vcodec);
	if (psrv->dev_id == VCODEC_DEVICE_ID_HEVC) {
		clk_disable_unprepare(psrv->clk_core);
		clk_disable_unprepare(psrv->clk_cabac);
	}
#endif
	/*wake_unlock(&psrv->wake_lock);*/
	pr_info("done\n");
}

static inline void vcodec_queue_power_off_work(struct vcodec_srv_inf *psrv)
{
	queue_delayed_work(system_nrt_wq, &psrv->power_off_work,
			   VCODEC_POWER_OFF_DELAY);
}

static void vcodec_power_off_work(struct work_struct *work_s)
{
	struct delayed_work *dlwork =
	    container_of(work_s, struct delayed_work, work);
	struct vcodec_srv_inf *pservice =
	    container_of(dlwork, struct vcodec_srv_inf, power_off_work);

	if (mutex_trylock(&pservice->lock)) {
		vcodec_service_power_off(pservice);
		mutex_unlock(&pservice->lock);
	} else {
		/* Come back later if the device is busy... */
		vcodec_queue_power_off_work(pservice);
	}
}

static void vcodec_service_power_on(struct vcodec_srv_inf *pservice)
{
	static ktime_t last;
	ktime_t now = ktime_get();
	if (ktime_to_ns(ktime_sub(now, last)) > NSEC_PER_SEC) {
		cancel_delayed_work_sync(&pservice->power_off_work);
		vcodec_queue_power_off_work(pservice);
		last = now;
	}
	if (pservice->enabled)
		return;

	pservice->enabled = true;
	pr_info("%s: power on\n", dev_name(pservice->dev));

#if VCODEC_CLOCK_ENABLE
	clk_prepare_enable(pservice->aclk_vcodec);
	clk_prepare_enable(pservice->hclk_vcodec);

	if (pservice->dev_id == VCODEC_DEVICE_ID_HEVC) {
		clk_prepare_enable(pservice->clk_core);
		clk_prepare_enable(pservice->clk_cabac);
	}

	clk_prepare_enable(pservice->pd_video);
#endif

#if defined(CONFIG_ARCH_RK319X)
	/* select aclk_vepu as vcodec clock source. */
#define BIT_VCODEC_SEL  (1<<7)
	writel_relaxed(readl_relaxed(RK319X_GRF_BASE + GRF_SOC_CON1) |
		       (BIT_VCODEC_SEL) | (BIT_VCODEC_SEL << 16),
		       RK319X_GRF_BASE + GRF_SOC_CON1);
#endif

	udelay(10);
	/*wake_lock(&pservice->wake_lock);*/

#if defined(CONFIG_VCODEC_MMU)
	if (pservice->mmu_dev)
		iovmm_activate(pservice->dev);
#endif
}

static inline bool reg_check_rmvb_wmv(struct vcodec_reg *reg)
{
	unsigned long type = (reg->reg[3] & 0xF0000000) >> 28;
	return (type == 8) || (type == 4);
}

static inline bool reg_check_interlace(struct vcodec_reg *reg)
{
	unsigned long type = (reg->reg[3] & (1 << 23));
	return type > 0;
}

static inline enum VPU_DEC_FMT reg_check_fmt(struct vcodec_reg *reg)
{
	enum VPU_DEC_FMT type =
	    (enum VPU_DEC_FMT)((reg->reg[3] & 0xF0000000) >> 28);
	return type;
}

static inline int reg_probe_width(struct vcodec_reg *reg)
{
	int width_in_mb = reg->reg[4] >> 23;
	return width_in_mb * 16;
}

#if defined(CONFIG_VCODEC_MMU)
static int vcodec_bufid_to_iova(struct vcodec_srv_inf *psrv, u8 *tbl,
				int size, struct vcodec_reg *reg)
{
	int i;
	int usr_fd = 0;
	int offset = 0;

	if (tbl == NULL || size <= 0) {
		dev_err(psrv->dev, "input arguments invalidate\n");
		return -1;
	}

	vcodec_service_power_on(psrv);

	for (i = 0; i < size; i++) {
		struct ion_handle *hdl;
		int ret;
		struct vcodec_mem_region *mem_region;

		usr_fd = reg->reg[tbl[i]] & 0x3FF;

		if (tbl[i] == 41 && psrv->hw_info->hw_id != HEVC_ID &&
		    (reg->type == VPU_DEC || reg->type == VPU_DEC_PP))
			/* special for vpu dec num 41 regitster */
			offset = reg->reg[tbl[i]] >> 10 << 4;
		else
			offset = reg->reg[tbl[i]] >> 10;

		if (usr_fd == 0)
			return 0;

		hdl = ion_import_dma_buf(psrv->ion_client, usr_fd);
		if (IS_ERR(hdl)) {
			dev_err(psrv->dev,
				"import dma-buf from fd %d failed, reg[%d]\n",
				usr_fd, tbl[i]);
			return PTR_ERR(hdl);
		}

		mem_region =
		    kzalloc(sizeof(struct vcodec_mem_region),
			    GFP_KERNEL);

		if (mem_region == NULL) {
			dev_err(psrv->dev,
				"alloc memory for iommu mem region failed\n");
			ion_free(psrv->ion_client, hdl);
			return -1;
		}

		mem_region->hdl = hdl;

		ret = ion_map_iommu(psrv->dev, psrv->ion_client,
				    mem_region->hdl, &mem_region->iova,
				    &mem_region->len);
		if (ret < 0) {
			dev_err(psrv->dev, "ion map iommu failed\n");
			kfree(mem_region);
			ion_free(psrv->ion_client, hdl);
			return ret;
		}
		reg->reg[tbl[i]] = mem_region->iova + offset;
		INIT_LIST_HEAD(&mem_region->reg_lnk);
		list_add_tail(&mem_region->reg_lnk,
			      &reg->mem_region_list);
	}
	return 0;
}

static int vcodec_reg_address_translate(struct vcodec_srv_inf *pservice,
					struct vcodec_reg *reg)
{
	enum VPU_HW_ID hw_id;
	u8 *tbl;
	int size = 0;

	hw_id = pservice->hw_info->hw_id;

	if (hw_id == HEVC_ID) {
		tbl = addr_tbl_hevc_dec;
		size = sizeof(addr_tbl_hevc_dec);
	} else {
		if (reg->type == VPU_DEC || reg->type == VPU_DEC_PP) {
			switch (reg_check_fmt(reg)) {
			case VPU_DEC_FMT_H264:
				{
					tbl = addr_tbl_vpu_h264dec;
					size = sizeof(addr_tbl_vpu_h264dec);
					break;
				}
			case VPU_DEC_FMT_VP8:
			case VPU_DEC_FMT_VP7:
				{
					tbl = addr_tbl_vpu_vp8dec;
					size = sizeof(addr_tbl_vpu_vp8dec);
					break;
				}

			case VPU_DEC_FMT_VP6:
				{
					tbl = addr_tbl_vpu_vp6dec;
					size = sizeof(addr_tbl_vpu_vp6dec);
					break;
				}
			case VPU_DEC_FMT_VC1:
				{
					tbl = addr_tbl_vpu_vc1dec;
					size = sizeof(addr_tbl_vpu_vc1dec);
					break;
				}

			case VPU_DEC_FMT_JPEG:
				{
					tbl = addr_tbl_vpu_jpegdec;
					size = sizeof(addr_tbl_vpu_jpegdec);
					break;
				}
			default:
				tbl = addr_tbl_vpu_defaultdec;
				size = sizeof(addr_tbl_vpu_defaultdec);
				break;
			}
		} else if (reg->type == VPU_ENC) {
			tbl = addr_tbl_vpu_enc;
			size = sizeof(addr_tbl_vpu_enc);
		}
	}

	if (size != 0) {
		int ret = 0;
		struct timeval trans_start, trans_end;
		do_gettimeofday(&trans_start);
		ret = vcodec_bufid_to_iova(pservice, tbl, size, reg);
		do_gettimeofday(&trans_end);

		/*printk("trans task: %ld ms\n",
		   (trans_end.tv_sec  - trans_start.tv_sec)  * 1000 +
		   (trans_end.tv_usec - trans_start.tv_usec) / 1000); */

		return ret;
	} else {
		return -1;
	}
}
#endif

static struct vcodec_reg *reg_init(struct vcodec_srv_inf *psrv,
	struct vcodec_session *session, void __user *src, unsigned long size)
{
	struct vcodec_reg *reg =
	    kmalloc(sizeof(struct vcodec_reg) + psrv->reg_size, GFP_KERNEL);
	if (NULL == reg) {
		pr_err("error: kmalloc fail in reg_init\n");
		return NULL;
	}

	if (size > psrv->reg_size) {
		pr_warn("warn:vpu reg size %lu larger than hwreg size %lu\n",
			size, psrv->reg_size);
		size = psrv->reg_size;
	}
	reg->session = session;
	reg->type = session->type;

	reg->size = size;
	reg->freq = VPU_FREQ_DEFAULT;
	reg->reg = (unsigned long *)&reg[1];
	INIT_LIST_HEAD(&reg->session_link);
	INIT_LIST_HEAD(&reg->status_link);

#if defined(CONFIG_VCODEC_MMU)
	if (psrv->mmu_dev)
		INIT_LIST_HEAD(&reg->mem_region_list);
#endif

	if (copy_from_user(&reg->reg[0], (void __user *)src, size)) {
		pr_err("error: copy_from_user failed in reg_init\n");
		kfree(reg);
		return NULL;
	}
#if defined(CONFIG_VCODEC_MMU)
	if (psrv->mmu_dev && 0 > vcodec_reg_address_translate(psrv, reg)) {
		pr_err("error: translate reg address failed\n");
		kfree(reg);
		return NULL;
	}
#endif

	mutex_lock(&psrv->lock);
	list_add_tail(&reg->status_link, &psrv->waiting);
	list_add_tail(&reg->session_link, &session->waiting);
	mutex_unlock(&psrv->lock);

	if (psrv->auto_freq) {
		/*if (!soc_is_rk2928g()) */{
			if (reg->type == VPU_DEC || reg->type == VPU_DEC_PP) {
				if (reg_check_rmvb_wmv(reg)) {
					reg->freq = VPU_FREQ_200M;
				} else if (reg_check_fmt(reg) ==
					   VPU_DEC_FMT_H264) {
					if (reg_probe_width(reg) > 3200)
						/*raise frequency for 4k avc.*/
						reg->freq = VPU_FREQ_500M;
				} else {
					if (reg_check_interlace(reg))
						reg->freq = VPU_FREQ_400M;
				}
			}
			if (reg->type == VPU_PP)
				reg->freq = VPU_FREQ_400M;
		}
	}

	return reg;
}

static void reg_deinit(struct vcodec_srv_inf *psrv, struct vcodec_reg *reg)
{
#if defined(CONFIG_VCODEC_MMU)
	struct vcodec_mem_region *mem_region = NULL, *n;
#endif

	list_del_init(&reg->session_link);
	list_del_init(&reg->status_link);
	if (reg == psrv->reg_codec)
		psrv->reg_codec = NULL;
	if (reg == psrv->reg_pproc)
		psrv->reg_pproc = NULL;

#if defined(CONFIG_VCODEC_MMU)
	/* release memory region attach to this registers table. */
	if (psrv->mmu_dev) {
		list_for_each_entry_safe(mem_region, n, &reg->mem_region_list,
					 reg_lnk) {
			/*ion_unmap_iommu(pservice->dev,
			  pservice->ion_client, mem_region->hdl); */
			ion_free(psrv->ion_client, mem_region->hdl);
			list_del_init(&mem_region->reg_lnk);
			kfree(mem_region);
		}
	}
#endif

	kfree(reg);
}

static void reg_from_wait_to_run(struct vcodec_srv_inf *pservice,
				 struct vcodec_reg *reg)
{
	list_del_init(&reg->status_link);
	list_add_tail(&reg->status_link, &pservice->running);

	list_del_init(&reg->session_link);
	list_add_tail(&reg->session_link, &reg->session->running);
}

static void reg_copy_from_hw(struct vcodec_reg *reg, u32 *src,
	u32 count)
{
	int i;
	u32 *dst = (u32 *)&reg->reg[0];
	for (i = 0; i < count; i++)
		*dst++ = *src++;
}

static void reg_from_run_to_done(struct vcodec_srv_inf *pservice,
	struct vcodec_reg *reg)
{
	int irq_reg = -1;

	list_del_init(&reg->status_link);
	list_add_tail(&reg->status_link, &pservice->done);

	list_del_init(&reg->session_link);
	list_add_tail(&reg->session_link, &reg->session->done);

	switch (reg->type) {
	case VPU_ENC:
		{
			pservice->reg_codec = NULL;
			reg_copy_from_hw(reg, pservice->enc_dev.hwregs,
					 pservice->hw_info->enc_reg_num);
			irq_reg = ENC_INTERRUPT_REGISTER;
			break;
		}
	case VPU_DEC:
		{
			int reg_len =
			    pservice->hw_info->hw_id ==
			    HEVC_ID ? REG_NUM_HEVC_DEC : REG_NUM_9190_DEC;
			pservice->reg_codec = NULL;
			reg_copy_from_hw(reg, pservice->dec_dev.hwregs,
					 reg_len);
			irq_reg = DEC_INTERRUPT_REGISTER;
			break;
		}
	case VPU_PP:
		{
			pservice->reg_pproc = NULL;
			reg_copy_from_hw(reg,
					 pservice->dec_dev.hwregs +
					 PP_INTERRUPT_REGISTER,
					 REG_NUM_9190_PP);
			pservice->dec_dev.hwregs[PP_INTERRUPT_REGISTER] = 0;
			break;
		}
	case VPU_DEC_PP:
		{
			pservice->reg_codec = NULL;
			pservice->reg_pproc = NULL;
			reg_copy_from_hw(reg, pservice->dec_dev.hwregs,
					 REG_NUM_9190_DEC_PP);
			pservice->dec_dev.hwregs[PP_INTERRUPT_REGISTER] = 0;
			break;
		}
	default:
		{
			pr_err("err: copy reg from hw with unknown type %d\n",
			       reg->type);
			break;
		}
	}

	if (irq_reg != -1)
		reg->reg[irq_reg] = pservice->irq_status;

	atomic_sub(1, &reg->session->task_running);
	atomic_sub(1, &pservice->total_running);
	wake_up(&reg->session->wait);
}

static void vcodec_service_set_freq(struct vcodec_srv_inf *pservice,
	struct vcodec_reg *reg)
{
	enum VPU_FREQ curr = atomic_read(&pservice->freq_status);
	if (curr == reg->freq)
		return;
	atomic_set(&pservice->freq_status, reg->freq);
	switch (reg->freq) {
	case VPU_FREQ_200M:{
			clk_set_rate(pservice->aclk_vcodec, 200 * MHZ);
		}
		break;
	case VPU_FREQ_266M:{
			clk_set_rate(pservice->aclk_vcodec, 266 * MHZ);
		}
		break;
	case VPU_FREQ_300M:{
			clk_set_rate(pservice->aclk_vcodec, 300 * MHZ);
		}
		break;
	case VPU_FREQ_400M:{
			clk_set_rate(pservice->aclk_vcodec, 400 * MHZ);
		}
		break;
	case VPU_FREQ_500M:{
			clk_set_rate(pservice->aclk_vcodec, 500 * MHZ);
		}
		break;
	case VPU_FREQ_600M:{
			clk_set_rate(pservice->aclk_vcodec, 600 * MHZ);
		}
		break;
	default:{
			/*if (soc_is_rk2928g())
				clk_set_rate(pservice->aclk_vcodec, 400 * MHZ);
			else*/
				clk_set_rate(pservice->aclk_vcodec, 300 * MHZ);
		}
		break;
	}
}

#if HEVC_SIM_ENABLE
static void simulate_start(struct vcodec_srv_inf *pservice);
#endif
static void reg_copy_to_hw(struct vcodec_srv_inf *pservice,
	struct vcodec_reg *reg)
{
	int i;
	u32 *src = (u32 *)&reg->reg[0];
	atomic_add(1, &pservice->total_running);
	atomic_add(1, &reg->session->task_running);
	if (pservice->auto_freq)
		vcodec_service_set_freq(pservice, reg);
	switch (reg->type) {
	case VPU_ENC:{
			int enc_count = pservice->hw_info->enc_reg_num;
			u32 *dst = (u32 *)pservice->enc_dev.hwregs;

			pservice->reg_codec = reg;

			dst[VPU_REG_EN_ENC] = src[VPU_REG_EN_ENC] & 0x6;

			for (i = 0; i < VPU_REG_EN_ENC; i++)
				dst[i] = src[i];

			for (i = VPU_REG_EN_ENC + 1; i < enc_count; i++)
				dst[i] = src[i];

			dsb();

			dst[VPU_REG_ENC_GATE] =
			    src[VPU_REG_ENC_GATE] | VPU_REG_ENC_GATE_BIT;
			dst[VPU_REG_EN_ENC] = src[VPU_REG_EN_ENC];

#if VPU_SERVICE_SHOW_TIME
			do_gettimeofday(&enc_start);
#endif
		}
		break;
	case VPU_DEC:
		{
			u32 *dst = (u32 *)pservice->dec_dev.hwregs;

			pservice->reg_codec = reg;

			if (pservice->hw_info->hw_id != HEVC_ID) {
				for (i = REG_NUM_9190_DEC - 1;
				     i > VPU_REG_DEC_GATE; i--)
					dst[i] = src[i];
			} else {
				for (i = REG_NUM_HEVC_DEC - 1;
				     i > VPU_REG_EN_DEC; i--)
					dst[i] = src[i];
			}

			dsb();

			if (pservice->hw_info->hw_id != HEVC_ID) {
				dst[VPU_REG_DEC_GATE] =
				    src[VPU_REG_DEC_GATE] |
					VPU_REG_DEC_GATE_BIT;
				dst[VPU_REG_EN_DEC] = src[VPU_REG_EN_DEC];
			} else {
				dst[VPU_REG_EN_DEC] = src[VPU_REG_EN_DEC];
			}

			dsb();
			dmb();

#if VPU_SERVICE_SHOW_TIME
			do_gettimeofday(&dec_start);
#endif
		}
		break;
	case VPU_PP:
		{
			u32 *dst =
			    (u32 *)pservice->dec_dev.hwregs +
			    PP_INTERRUPT_REGISTER;
			pservice->reg_pproc = reg;

			dst[VPU_REG_PP_GATE] =
			    src[VPU_REG_PP_GATE] | VPU_REG_PP_GATE_BIT;

			for (i = VPU_REG_PP_GATE + 1; i < REG_NUM_9190_PP; i++)
				dst[i] = src[i];

			dsb();

			dst[VPU_REG_EN_PP] = src[VPU_REG_EN_PP];

#if VPU_SERVICE_SHOW_TIME
			do_gettimeofday(&pp_start);
#endif
		}
		break;
	case VPU_DEC_PP:{
			u32 *dst = (u32 *)pservice->dec_dev.hwregs;
			pservice->reg_codec = reg;
			pservice->reg_pproc = reg;

			for (i = VPU_REG_EN_DEC_PP + 1;
			     i < REG_NUM_9190_DEC_PP;
			     i++)
				dst[i] = src[i];

			dst[VPU_REG_EN_DEC_PP] = src[VPU_REG_EN_DEC_PP] | 0x2;
			dsb();

			dst[VPU_REG_DEC_PP_GATE] =
			    src[VPU_REG_DEC_PP_GATE] | VPU_REG_PP_GATE_BIT;
			dst[VPU_REG_DEC_GATE] =
			    src[VPU_REG_DEC_GATE] | VPU_REG_DEC_GATE_BIT;
			dst[VPU_REG_EN_DEC] = src[VPU_REG_EN_DEC];

#if VPU_SERVICE_SHOW_TIME
			do_gettimeofday(&dec_start);
#endif
		}
		break;
	default:
		{
			pr_err("error: unsupport session type %d", reg->type);
			atomic_sub(1, &pservice->total_running);
			atomic_sub(1, &reg->session->task_running);
			break;
		}
	}

#if HEVC_SIM_ENABLE
	if (pservice->hw_info->hw_id == HEVC_ID)
		simulate_start(pservice);
#endif
}

static void try_set_reg(struct vcodec_srv_inf *psrv)
{
	/* first get reg from reg list */
	if (!list_empty(&psrv->waiting)) {
		int can_set = 0;
		struct vcodec_reg *reg = list_entry(psrv->waiting.next,
						    struct vcodec_reg,
						    status_link);

		vcodec_service_power_on(psrv);

		switch (reg->type) {
		case VPU_ENC:{
				if ((NULL == psrv->reg_codec) &&
				    (NULL == psrv->reg_pproc))
					can_set = 1;
			}
			break;
		case VPU_DEC:{
				if (NULL == psrv->reg_codec)
					can_set = 1;
				if (psrv->auto_freq &&
				    (NULL != psrv->reg_pproc)) {
					can_set = 0;
				}
			}
			break;
		case VPU_PP:{
				if (NULL == psrv->reg_codec) {
					if (NULL == psrv->reg_pproc)
						can_set = 1;
				} else {
					if (VPU_DEC == psrv->reg_codec->type &&
					    NULL == psrv->reg_pproc)
						can_set = 1;
					/* can not charge frequency when vpu
					   is working */
					if (psrv->auto_freq)
						can_set = 0;
				}
			}
			break;
		case VPU_DEC_PP:{
				if ((NULL == psrv->reg_codec) &&
				    (NULL == psrv->reg_pproc))
					can_set = 1;
			}
			break;
		default:{
				pr_info("undefined reg type %d\n", reg->type);
			}
			break;
		}
		if (can_set) {
			reg_from_wait_to_run(psrv, reg);
			reg_copy_to_hw(psrv, reg);
		}
	}
}

static int return_reg(struct vcodec_srv_inf *psrv, struct vcodec_reg *reg,
	u32 *dst)
{
	int ret = 0;
	switch (reg->type) {
	case VPU_ENC:{
			if (copy_to_user
			    (dst, &reg->reg[0], psrv->hw_info->enc_io_size))
				ret = -EFAULT;
			break;
		}
	case VPU_DEC:{
			int reg_len =
			    psrv->hw_info->hw_id ==
			    HEVC_ID ? REG_NUM_HEVC_DEC : REG_NUM_9190_DEC;
			if (copy_to_user(dst, &reg->reg[0], SIZE_REG(reg_len)))
				ret = -EFAULT;
			break;
		}
	case VPU_PP:{
			if (copy_to_user
			    (dst, &reg->reg[0], SIZE_REG(REG_NUM_9190_PP)))
				ret = -EFAULT;
			break;
		}
	case VPU_DEC_PP:{
			if (copy_to_user
			    (dst, &reg->reg[0], SIZE_REG(REG_NUM_9190_DEC_PP)))
				ret = -EFAULT;
			break;
		}
	default:{
			ret = -EFAULT;
			pr_err("error: copy reg to user with unknown type %d\n",
			       reg->type);
			break;
		}
	}
	reg_deinit(psrv, reg);
	return ret;
}

static long vpu_service_ioctl(struct file *filp, unsigned int cmd,
	unsigned long arg)
{
	struct vcodec_srv_inf *pservice =
	    container_of(filp->f_dentry->d_inode->i_cdev, struct vcodec_srv_inf,
			 cdev);
	struct vcodec_session *session =
	    (struct vcodec_session *)filp->private_data;
	if (NULL == session)
		return -EINVAL;

	switch (cmd) {
	case VPU_IOC_SET_CLIENT_TYPE:
		{
			session->type = (enum VPU_CLIENT_TYPE)arg;
			break;
		}
	case VPU_IOC_GET_HW_FUSE_STATUS:{
			struct vpu_req req;
			if (copy_from_user(&req, (void __user *)arg,
					   sizeof(struct vpu_req))) {
				pr_err("error: copy_from_user failed\n");
				return -EFAULT;
			}
			if (VPU_ENC != session->type) {
				unsigned long len =
					sizeof(struct vpu_dec_conf);
				if (copy_to_user((void __user *)req.req,
						 &pservice->dec_config,
						 len)) {
					pr_err("err: copy_to_user failed %d\n",
					       session->type);
					return -EFAULT;
				}
			} else {
				unsigned long len =
					sizeof(struct vpu_hw_enc_config_t);
				if (copy_to_user((void __user *)req.req,
						 &pservice->enc_config,
						 len)) {
					pr_err("err: copy_to_user failed %d\n",
					       session->type);
					return -EFAULT;
				}
			}

			break;
		}
	case VPU_IOC_SET_REG:
		{
			struct vpu_req req;
			struct vcodec_reg *reg;
			if (copy_from_user(&req,
					   (void __user *)arg,
					   sizeof(struct vpu_req))) {
				pr_err("error: copy_from_user failed\n");
				return -EFAULT;
			}
			reg =
			    reg_init(pservice, session, (void __user *)req.req,
				     req.size);
			if (NULL == reg) {
				return -EFAULT;
			} else {
				mutex_lock(&pservice->lock);
				try_set_reg(pservice);
				mutex_unlock(&pservice->lock);
			}

			break;
		}
	case VPU_IOC_GET_REG:
		{
			struct vpu_req req;
			struct vcodec_reg *reg;
			int ret;
			if (copy_from_user(&req, (void __user *)arg,
					   sizeof(struct vpu_req))) {
				pr_err("error: copy_from_user failed\n");
				return -EFAULT;
			}

			ret = wait_event_timeout(session->wait,
						 !list_empty
						 (&session->done),
						 VCODEC_TIMEOUT_DELAY);
			if (!list_empty(&session->done)) {
				if (ret < 0) {
					pr_info("pid %d wait task sucess",
						session->pid);
					pr_err("WARN: but wait_event ret %d\n",
					       ret);
				}
				ret = 0;
			} else {
				if (unlikely(ret < 0)) {
					pr_err("err: pid %d waittask ret %d\n",
					       session->pid, ret);
				} else if (0 == ret) {
					pr_err("TIMEOUT when\n");
					pr_err("pid %d wait %d taskdone\n",
					       session->pid,
					       atomic_read
						(&session->task_running));
					ret = -ETIMEDOUT;
				}
			}
			if (ret < 0) {
				int task_running =
				    atomic_read(&session->task_running);
				mutex_lock(&pservice->lock);
				vpu_service_dump(pservice);
				if (task_running) {
					atomic_set
					    (&session->task_running, 0);
					atomic_sub(task_running,
						   &pservice->total_running);
					pr_info("%d task is running",
						task_running);
					pr_info(" but not return,");
					pr_info(" reset hardware...");
					vpu_reset(pservice);
					pr_info("done\n");
				}
				vcodec_service_session_clear(pservice,
							     session);
				mutex_unlock(&pservice->lock);
				return ret;
			}

			mutex_lock(&pservice->lock);
			reg =
			    list_entry(session->done.next, struct vcodec_reg,
				       session_link);
			return_reg(pservice, reg, req.req);
			mutex_unlock(&pservice->lock);
			break;
		}
	case VPU_IOC_PROBE_IOMMU_STATUS:{
			int iommu_enable = 0;

#if defined(CONFIG_VCODEC_MMU)
			iommu_enable = pservice->mmu_dev ? 1 : 0;
#endif

			if (copy_to_user
			    ((void __user *)arg, &iommu_enable, sizeof(int))) {
				pr_err("error: VPU_IOC_PROBE_IOMMU_STATUS");
				pr_err(" copy_to_user failed\n");
				return -EFAULT;
			}
			break;
		}
	default:{
			pr_err("error: unknow vpu service ioctl cmd %x\n", cmd);
			break;
		}
	}

	return 0;
}

static int vpu_service_check_hw(struct vcodec_srv_inf *p, unsigned long hw_addr)
{
	int ret = -EINVAL, i = 0;
	u32 *tmp = (u32 *)ioremap_nocache(hw_addr, 0x4);
	u32 enc_id = *tmp;

#if HEVC_SIM_ENABLE
	/* temporary, hevc driver test. */
	if (strncmp(dev_name(p->dev), "hevc_service", strlen("hevc_service")) ==
	    0) {
		p->hw_info = &vpu_hw_set[2];
		return 0;
	}
#endif

	enc_id = (enc_id >> 16) & 0xFFFF;
	pr_info("checking hw id %x\n", enc_id);
	p->hw_info = NULL;
	for (i = 0; i < ARRAY_SIZE(vpu_hw_set); i++) {
		if (enc_id == vpu_hw_set[i].hw_id) {
			p->hw_info = &vpu_hw_set[i];
			ret = 0;
			break;
		}
	}
	iounmap((void *)tmp);
	return ret;
}

static int vpu_service_open(struct inode *inode, struct file *filp)
{
	struct vcodec_srv_inf *pservice =
	    container_of(inode->i_cdev, struct vcodec_srv_inf, cdev);
	struct vcodec_session *session = kmalloc(sizeof(struct vcodec_session),
						 GFP_KERNEL);
	if (NULL == session) {
		pr_err("error: unable to allocate memory for vpu_session.");
		return -ENOMEM;
	}

	session->type = VPU_TYPE_BUTT;
	session->pid = current->pid;
	INIT_LIST_HEAD(&session->waiting);
	INIT_LIST_HEAD(&session->running);
	INIT_LIST_HEAD(&session->done);
	INIT_LIST_HEAD(&session->list_session);
	init_waitqueue_head(&session->wait);
	atomic_set(&session->task_running, 0);
	mutex_lock(&pservice->lock);
	list_add_tail(&session->list_session, &pservice->session);
	filp->private_data = (void *)session;
	mutex_unlock(&pservice->lock);

	pr_debug("dev opened\n");
	return nonseekable_open(inode, filp);
}

static int vpu_service_release(struct inode *inode, struct file *filp)
{
	struct vcodec_srv_inf *pservice =
	    container_of(inode->i_cdev, struct vcodec_srv_inf, cdev);
	int task_running;
	struct vcodec_session *session =
	    (struct vcodec_session *)filp->private_data;
	if (NULL == session)
		return -EINVAL;

	task_running = atomic_read(&session->task_running);
	if (task_running) {
		pr_err("error: vpu_service session %d", session->pid);
		pr_err(" still has %d task running when closing\n",
		       task_running);
		msleep(50);
	}
	wake_up(&session->wait);

	mutex_lock(&pservice->lock);
	/* remove this filp from the asynchronusly notified filp's */
	list_del_init(&session->list_session);
	vcodec_service_session_clear(pservice, session);
	kfree(session);
	filp->private_data = NULL;
	mutex_unlock(&pservice->lock);

	pr_debug("dev closed\n");
	return 0;
}

static const struct file_operations vpu_service_fops = {
	.unlocked_ioctl = vpu_service_ioctl,
	.open = vpu_service_open,
	.release = vpu_service_release,
	/*.fasync       = vpu_service_fasync, */
};

static irqreturn_t vdpu_irq(int irq, void *dev_id);
static irqreturn_t vdpu_isr(int irq, void *dev_id);
static irqreturn_t vepu_irq(int irq, void *dev_id);
static irqreturn_t vepu_isr(int irq, void *dev_id);
static void get_hw_info(struct vcodec_srv_inf *pservice);

#if HEVC_SIM_ENABLE
static void simulate_work(struct work_struct *work_s)
{
	struct delayed_work *dlwork =
	    container_of(work_s, struct delayed_work, work);
	struct vcodec_srv_inf *pservice =
	    container_of(dlwork, struct vcodec_srv_inf, simulate_work);
	struct vcodec_device *dev = &pservice->dec_dev;

	if (!list_empty(&pservice->running)) {
		atomic_add(1, &dev->irq_count_codec);
		vdpu_isr(0, (void *)pservice);
	} else {
		/* simulate_start(pservice); */
		pr_err("empty running queue\n");
	}
}

static void simulate_init(struct vcodec_srv_inf *pservice)
{
	INIT_DELAYED_WORK(&pservice->simulate_work, simulate_work);
}

static void simulate_start(struct vcodec_srv_inf *pservice)
{
	cancel_delayed_work_sync(&pservice->power_off_work);
	queue_delayed_work(system_nrt_wq, &pservice->simulate_work,
			   VCODEC_SIMULATE_DELAY);
}
#endif

#if defined(CONFIG_ROCKCHIP_IOMMU)
static int vcodec_iommu_attach_device(struct vcodec_srv_inf *psrv)
{
	struct dma_iommu_mapping *mapping;
	struct device *dev = psrv->dev;
	int ret;

	mapping = arm_iommu_create_mapping(&platform_bus_type, 0x10000000,
					   SZ_1G);
	if (IS_ERR(mapping)) {
		ret = PTR_ERR(mapping);
		return ret;
	}

	/*ret = dma_set_mask_and_coherent(dev, DMA_BIT_MASK(32));
	if (ret)
		goto err_release_mapping;*/
	dma_set_coherent_mask(dev, DMA_BIT_MASK(32));
	dma_set_max_seg_size(dev, 0xffffffffu);

	ret = arm_iommu_attach_device(dev, mapping);
	if (ret)
		goto err_release_mapping;

	return 0;

err_release_mapping:
	arm_iommu_release_mapping(dev->archdata.mapping);
	return ret;
}

static int vcodec_iommu_init(struct vcodec_srv_inf *psrv)
{
	struct device *dev = psrv->dev;
	struct device_node *np = dev->of_node;
	struct platform_device *pd;
	int count;
	int ret;
	struct of_phandle_args args;

	/* Each VPU must have exactly one iommu node, with no args */
	count = of_count_phandle_with_args(np, "iommus", "#iommu-cells");
	if (count != 1) {
		dev_err(dev, "of_count_phandle_with_args(%s) => %d\n",
			np->full_name, count);
		return -EINVAL;
	}

	ret = of_parse_phandle_with_args(np, "iommus", "#iommu-cells", 0,
					 &args);
	if (ret) {
		dev_err(dev, "of_parse_phandle_with_args(%s) => %d\n",
			np->full_name, ret);
		return ret;
	}
	if (args.args_count != 0) {
		dev_err(dev, "incorrect number of iommu params found for %s (found %d, expected 0)\n",
			args.np->full_name, args.args_count);
		return -EINVAL;
	}

	pd = (struct platform_device *)of_find_device_by_node(args.np);
	of_node_put(args.np);
	if (!pd) {
		dev_err(dev, "iommu %s not found\n", args.np->full_name);
		return -EPROBE_DEFER;
	}

	dev->archdata.iommu = &pd->dev;

	ret = vcodec_iommu_attach_device(psrv);
	if (ret) {
		dev_err(dev, "failed to attach to drm dma mapping, %d\n", ret);
		return ret;
	}

	return 0;
}

static void vcodec_iommu_cleanup(struct vcodec_srv_inf *psrv)
{
	struct device *dev = psrv->dev;
	arm_iommu_detach_device(dev);
	arm_iommu_release_mapping(dev->archdata.mapping);
}
#endif

int vcodec_hw_probe(struct platform_device *pdev)
{
	int ret = 0;
	struct resource *res = NULL;
	struct device *dev = &pdev->dev;
	void __iomem *regs = NULL;
	struct device_node *np = pdev->dev.of_node;
	struct vcodec_srv_inf *psrv =
	    devm_kzalloc(dev, sizeof(struct vcodec_srv_inf), GFP_KERNEL);
	char *prop = (char *)dev_name(dev);

	pr_info("probe device %s\n", dev_name(dev));

	of_property_read_string(np, "name", (const char **)&prop);
	dev_set_name(dev, prop);

	psrv->dev_id = VCODEC_DEVICE_ID_VPU;

	/*wake_lock_init(&psrv->wake_lock, WAKE_LOCK_SUSPEND, "vpu");*/
	INIT_LIST_HEAD(&psrv->waiting);
	INIT_LIST_HEAD(&psrv->running);
	INIT_LIST_HEAD(&psrv->done);
	INIT_LIST_HEAD(&psrv->session);
	mutex_init(&psrv->lock);
	psrv->reg_codec = NULL;
	psrv->reg_pproc = NULL;
	atomic_set(&psrv->total_running, 0);
	psrv->enabled = false;
	psrv->dev = dev;

	if (0 > vcodec_get_clk(psrv))
		goto err;

	INIT_DELAYED_WORK(&psrv->power_off_work, vcodec_power_off_work);

	vcodec_service_power_on(psrv);

	mdelay(1);

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);

	regs = devm_ioremap_resource(psrv->dev, res);
	if (IS_ERR(regs)) {
		ret = PTR_ERR(regs);
		goto err;
	}

	ret = vpu_service_check_hw(psrv, res->start);
	if (ret < 0) {
		dev_err(psrv->dev, "error: hw info check failed\n");
		goto err;
	}
	/* define regs address. */
	psrv->dec_dev.iobaseaddr = res->start + psrv->hw_info->dec_offset;
	psrv->dec_dev.iosize = psrv->hw_info->dec_io_size;

	psrv->dec_dev.hwregs =
	    (u32 *)((u8 *)regs + psrv->hw_info->dec_offset);

	psrv->reg_size = psrv->dec_dev.iosize;

	if (psrv->hw_info->hw_id != HEVC_ID) {

		psrv->enc_dev.iobaseaddr =
		    res->start + psrv->hw_info->enc_offset;
		psrv->enc_dev.iosize = psrv->hw_info->enc_io_size;

		psrv->reg_size =
		    psrv->reg_size >
		    psrv->enc_dev.iosize ? psrv->reg_size : psrv->
		    enc_dev.iosize;

		psrv->enc_dev.hwregs =
		    (u32 *)((u8 *)regs + psrv->hw_info->enc_offset);

		psrv->irq_enc = platform_get_irq_byname(pdev, "irq_enc");
		if (psrv->irq_enc < 0) {
			dev_err(psrv->dev, "cannot find IRQ encoder\n");
			ret = -ENXIO;
			goto err;
		}

		ret =
		    devm_request_threaded_irq(psrv->dev, psrv->irq_enc,
					      vepu_irq, vepu_isr, 0,
					      dev_name(psrv->dev),
					      (void *)psrv);
		if (ret) {
			dev_err(psrv->dev, "error: can't request vepu irq %d\n",
				psrv->irq_enc);
			goto err;
		}
	}

	psrv->irq_dec = platform_get_irq_byname(pdev, "irq_dec");
	if (psrv->irq_dec < 0) {
		dev_err(psrv->dev, "cannot find IRQ decoder\n");
		ret = -ENXIO;
		goto err;
	}

	ret =
	    devm_request_threaded_irq(psrv->dev, psrv->irq_dec, vdpu_irq,
				      vdpu_isr, 0, dev_name(psrv->dev),
				      (void *)psrv);
	if (ret) {
		dev_err(psrv->dev, "error: can't request vdpu irq %d\n",
			psrv->irq_dec);
		goto err;
	}

	atomic_set(&psrv->dec_dev.irq_count_codec, 0);
	atomic_set(&psrv->dec_dev.irq_count_pp, 0);
	atomic_set(&psrv->enc_dev.irq_count_codec, 0);
	atomic_set(&psrv->enc_dev.irq_count_pp, 0);

#if defined(CONFIG_ROCKCHIP_IOMMU)
	ret = vcodec_iommu_init(psrv);
	if (IS_ERR(ERR_PTR(ret)))
		goto err;
#endif

	/*platform_set_drvdata(pdev, psrv);*/
	g_vpu_service = psrv;

	vcodec_service_power_off(psrv);

	return 0;
err:
	vcodec_service_power_off(psrv);
	vcodec_put_clk(psrv);
	/*wake_lock_destroy(&psrv->wake_lock);*/

	if (res)
		devm_release_mem_region(&pdev->dev, res->start,
					resource_size(res));

	if (psrv->irq_enc > 0)
		devm_free_irq(&pdev->dev, psrv->irq_enc, (void *)psrv);

	if (psrv->irq_dec > 0)
		devm_free_irq(&pdev->dev, psrv->irq_dec, (void *)psrv);

	devm_kfree(dev, psrv);

	return -EPROBE_DEFER;
}

void vcodec_hw_remove(struct platform_device *pdev)
{
	struct resource *res;
	struct vcodec_srv_inf *psrv = g_vpu_service;
	vcodec_iommu_cleanup(psrv);

	unregister_chrdev_region(psrv->dev_t, 1);

	devm_free_irq(&pdev->dev, psrv->irq_enc, (void *)&psrv->enc_dev);
	devm_free_irq(&pdev->dev, psrv->irq_dec, (void *)&psrv->dec_dev);
	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	devm_release_mem_region(&pdev->dev, res->start, resource_size(res));
	vcodec_put_clk(psrv);
	devm_kfree(&pdev->dev, psrv);
}

static void get_hw_info(struct vcodec_srv_inf *psrv)
{
	struct vpu_dec_conf *dec = &psrv->dec_config;
	struct vpu_hw_enc_config_t *enc = &psrv->enc_config;
	u32 config_reg;
	u32 asic_id;

	psrv->auto_freq = false;

	if (psrv->dev_id != VCODEC_DEVICE_ID_VPU)
		return;

	dec->regs_len = psrv->hw_info->dec_reg_num * sizeof(u32);

	config_reg = psrv->dec_dev.hwregs[VPU_DEC_HWCFG0];
	asic_id = psrv->dec_dev.hwregs[0];

	dec->h264_support = (config_reg >> DWL_H264_E) & 0x3U;
	dec->jpeg_support = (config_reg >> DWL_JPEG_E) & 0x01U;
	if (dec->jpeg_support && ((config_reg >> DWL_PJPEG_E) & 0x01U))
		dec->jpeg_support = JPEG_PROGRESSIVE;
	dec->mpeg4_support = (config_reg >> DWL_MPEG4_E) & 0x3U;
	dec->vc1_support = (config_reg >> DWL_VC1_E) & 0x3U;
	dec->mpeg2_support = (config_reg >> DWL_MPEG2_E) & 0x01U;
	dec->sorenson_spark_support =
	    (config_reg >> DWL_SORENSONSPARK_E) & 0x01U;
	dec->ref_buf_support = (config_reg >> DWL_REF_BUFF_E) & 0x01U;
	dec->vp6_support = (config_reg >> DWL_VP6_E) & 0x01U;

	/*if (!soc_is_rk3190() && !soc_is_rk3288())
		dec->max_dec_pic_width = config_reg & 0x07FFU;
	else*/
		dec->max_dec_pic_width = 4096;

	/* 2nd _config register */
	config_reg = psrv->dec_dev.hwregs[VPU_DEC_HWCFG1];
	if (dec->ref_buf_support) {
		if ((config_reg >> DWL_REF_BUFF_ILACE_E) & 0x01U)
			dec->ref_buf_support |= 2;
		if ((config_reg >> DWL_REF_BUFF_DOUBLE_E) & 0x01U)
			dec->ref_buf_support |= 4;
	}
	dec->custom_mpeg4_support = (config_reg >> DWL_MPEG4_CUSTOM_E) & 0x01U;
	dec->vp7_support = (config_reg >> DWL_VP7_E) & 0x01U;
	dec->vp8_support = (config_reg >> DWL_VP8_E) & 0x01U;
	dec->avs_support = (config_reg >> DWL_AVS_E) & 0x01U;

	/* JPEG xtensions */
	if (((asic_id >> 16) >= 0x8190U) || ((asic_id >> 16) == 0x6731U))
		dec->jpege_support = (config_reg >> DWL_JPEG_EXT_E) & 0x01U;
	else
		dec->jpege_support = JPEG_EXT_NOT_SUPPORTED;

	if (((asic_id >> 16) >= 0x9170U) || ((asic_id >> 16) == 0x6731U))
		dec->rv_support = (config_reg >> DWL_RV_E) & 0x03U;
	else
		dec->rv_support = RV_NOT_SUPPORTED;

	dec->mvc_support = (config_reg >> DWL_MVC_E) & 0x03U;

	if (dec->ref_buf_support && (asic_id >> 16) == 0x6731U) {
		/* enable HW support for offset */
		dec->ref_buf_support |= 8;
	}
	/* invalidate fuse register value in rk319x vpu and following. */
#if ENABLE_FUSE_CHECK
	if (!soc_is_rk3190() && !soc_is_rk3288()) {
		struct vpu_hw_fuse_status_t hw_fuse_sts;
		/* _decoder fuse configuration */
		u32 fuse_reg = psrv->dec_dev.hwregs[VPU_DEC_HW_FUSE_CFG];

		hw_fuse_sts.h264_support_fuse =
		    (fuse_reg >> DWL_H264_FUSE_E) & 0x01U;
		hw_fuse_sts.mpeg4_support_fuse =
		    (fuse_reg >> DWL_MPEG4_FUSE_E) & 0x01U;
		hw_fuse_sts.mpeg2_support_fuse =
		    (fuse_reg >> DWL_MPEG2_FUSE_E) & 0x01U;
		hw_fuse_sts.sorenson_spark_support_fuse =
		    (fuse_reg >> DWL_SORENSONSPARK_FUSE_E) & 0x01U;
		hw_fuse_sts.jpeg_support_fuse =
		    (fuse_reg >> DWL_JPEG_FUSE_E) & 0x01U;
		hw_fuse_sts.vp6_support_fuse =
		    (fuse_reg >> DWL_VP6_FUSE_E) & 0x01U;
		hw_fuse_sts.vc1_support_fuse =
		    (fuse_reg >> DWL_VC1_FUSE_E) & 0x01U;
		hw_fuse_sts.jpeg_prog_support_fuse =
		    (fuse_reg >> DWL_PJPEG_FUSE_E) & 0x01U;
		hw_fuse_sts.rv_support_fuse =
		    (fuse_reg >> DWL_RV_FUSE_E) & 0x01U;
		hw_fuse_sts.avs_support_fuse =
		    (fuse_reg >> DWL_AVS_FUSE_E) & 0x01U;
		hw_fuse_sts.vp7_support_fuse =
		    (fuse_reg >> DWL_VP7_FUSE_E) & 0x01U;
		hw_fuse_sts.vp8_support_fuse =
		    (fuse_reg >> DWL_VP8_FUSE_E) & 0x01U;
		hw_fuse_sts.custom_mpeg4_support_fuse =
		    (fuse_reg >> DWL_CUSTOM_MPEG4_FUSE_E) & 0x01U;
		hw_fuse_sts.mvc_support_fuse =
		    (fuse_reg >> DWL_MVC_FUSE_E) & 0x01U;

		/* check max. decoder output width */

		if (fuse_reg & 0x8000U)
			hw_fuse_sts.max_dec_pic_width_fuse = 1920;
		else if (fuse_reg & 0x4000U)
			hw_fuse_sts.max_dec_pic_width_fuse = 1280;
		else if (fuse_reg & 0x2000U)
			hw_fuse_sts.max_dec_pic_width_fuse = 720;
		else if (fuse_reg & 0x1000U)
			hw_fuse_sts.max_dec_pic_width_fuse = 352;
		else		/* remove warning */
			hw_fuse_sts.max_dec_pic_width_fuse = 352;

		hw_fuse_sts.ref_buf_support_fuse =
		    (fuse_reg >> DWL_REF_BUFF_FUSE_E) & 0x01U;

		/* _pp configuration */
		config_reg = psrv->dec_dev.hwregs[VPU_PP_HW_SYNTH_CFG];

		if ((config_reg >> DWL_PP_E) & 0x01U) {
			dec->pp_support = 1;
			dec->max_pp_out_pic_width = config_reg & 0x07FFU;
			/*p_hw_cfg->pp_config
			   = (config_reg >> DWL_CFG_E) & 0x0FU; */
			dec->pp_config = config_reg;
		} else {
			dec->pp_support = 0;
			dec->max_pp_out_pic_width = 0;
			dec->pp_config = 0;
		}

		/* check the HW versio */
		if (((asic_id >> 16) >= 0x8190U) ||
		    ((asic_id >> 16) == 0x6731U)) {
			/* _pp configuration */
			config_reg = psrv->dec_dev.hwregs[VPU_DEC_HW_FUSE_CFG];

			if ((config_reg >> DWL_PP_E) & 0x01U) {
				/* pp fuse configuration */
				u32 fuse_reg_pp =
				    psrv->dec_dev.hwregs[VPU_PP_HW_FUSE_CFG];

				if ((fuse_reg_pp >> DWL_PP_FUSE_E) & 0x01U) {
					uint32_t *max_width =
					    &hw_fuse_sts.
						max_pp_out_pic_width_fuse;
					hw_fuse_sts.pp_support_fuse = 1;
					/* check max. pp output width */
					if (fuse_reg_pp & 0x8000U)
						*max_width = 1920;
					else if (fuse_reg_pp & 0x4000U)
						*max_width = 1280;
					else if (fuse_reg_pp & 0x2000U)
						*max_width = 720;
					else if (fuse_reg_pp & 0x1000U)
						*max_width = 352;
					else
						*max_width = 352;
					hw_fuse_sts.pp_config_fuse =
					    fuse_reg_pp;
				} else {
					hw_fuse_sts.pp_support_fuse = 0;
					hw_fuse_sts.max_pp_out_pic_width_fuse =
					    0;
					hw_fuse_sts.pp_config_fuse = 0;
				}
			} else {
				hw_fuse_sts.pp_support_fuse = 0;
				hw_fuse_sts.max_pp_out_pic_width_fuse = 0;
				hw_fuse_sts.pp_config_fuse = 0;
			}

			if (dec->max_dec_pic_width >
			    hw_fuse_sts.max_dec_pic_width_fuse)
				dec->max_dec_pic_width =
				    hw_fuse_sts.max_dec_pic_width_fuse;
			if (dec->max_pp_out_pic_width >
			    hw_fuse_sts.max_pp_out_pic_width_fuse)
				dec->max_pp_out_pic_width =
				    hw_fuse_sts.max_pp_out_pic_width_fuse;
			if (!hw_fuse_sts.h264_support_fuse)
				dec->h264_support = H264_NOT_SUPPORTED;
			if (!hw_fuse_sts.mpeg4_support_fuse)
				dec->mpeg4_support = MPEG4_NOT_SUPPORTED;
			if (!hw_fuse_sts.custom_mpeg4_support_fuse)
				dec->custom_mpeg4_support =
				    MPEG4_CUSTOM_NOT_SUPPORTED;
			if (!hw_fuse_sts.jpeg_support_fuse)
				dec->jpeg_support = JPEG_NOT_SUPPORTED;
			if ((dec->jpeg_support == JPEG_PROGRESSIVE) &&
			    !hw_fuse_sts.jpeg_prog_support_fuse)
				dec->jpeg_support = JPEG_BASELINE;
			if (!hw_fuse_sts.mpeg2_support_fuse)
				dec->mpeg2_support = MPEG2_NOT_SUPPORTED;
			if (!hw_fuse_sts.vc1_support_fuse)
				dec->vc1_support = VC1_NOT_SUPPORTED;
			if (!hw_fuse_sts.vp6_support_fuse)
				dec->vp6_support = VP6_NOT_SUPPORTED;
			if (!hw_fuse_sts.vp7_support_fuse)
				dec->vp7_support = VP7_NOT_SUPPORTED;
			if (!hw_fuse_sts.vp8_support_fuse)
				dec->vp8_support = VP8_NOT_SUPPORTED;
			if (!hw_fuse_sts.pp_support_fuse)
				dec->pp_support = PP_NOT_SUPPORTED;

			/* check the pp config vs fuse status */
			if ((dec->pp_config & 0xFC000000) &&
			    ((hw_fuse_sts.pp_config_fuse & 0xF0000000) >> 5)) {
				u32 de_interlace =
				    ((dec->pp_config & PP_DEINTERLACING)
				     >> 25);
				u32 alpha_blend =
				    ((dec->pp_config & PP_ALPHA_BLENDING)
				     >> 24);
				u32 de_interlace_fuse =
				    (((hw_fuse_sts.pp_config_fuse >> 5) &
				      PP_DEINTERLACING) >> 25);
				u32 alpha_blend_fuse =
				    (((hw_fuse_sts.pp_config_fuse >> 5) &
				      PP_ALPHA_BLENDING) >> 24);

				if (de_interlace && !de_interlace_fuse)
					dec->pp_config &= 0xFD000000;
				if (alpha_blend && !alpha_blend_fuse)
					dec->pp_config &= 0xFE000000;
			}
			if (!hw_fuse_sts.sorenson_spark_support_fuse)
				dec->sorenson_spark_support =
				    SORENSON_SPARK_NOT_SUPPORTED;
			if (!hw_fuse_sts.ref_buf_support_fuse)
				dec->ref_buf_support = REF_BUF_NOT_SUPPORTED;
			if (!hw_fuse_sts.rv_support_fuse)
				dec->rv_support = RV_NOT_SUPPORTED;
			if (!hw_fuse_sts.avs_support_fuse)
				dec->avs_support = AVS_NOT_SUPPORTED;
			if (!hw_fuse_sts.mvc_support_fuse)
				dec->mvc_support = MVC_NOT_SUPPORTED;
		}
	}
#endif

	config_reg = psrv->enc_dev.hwregs[63];
	enc->max_encoded_width = config_reg & ((1 << 11) - 1);
	enc->h264_enabled = (config_reg >> 27) & 1;
	enc->mpeg4_enabled = (config_reg >> 26) & 1;
	enc->jpeg_enabled = (config_reg >> 25) & 1;
	enc->vs_enabled = (config_reg >> 24) & 1;
	enc->rgb_enabled = (config_reg >> 28) & 1;
	/*enc->bus_type = (config_reg >> 20) & 15; */
	/*enc->synthesis_language = (config_reg >> 16) & 15; */
	/*enc->bus_width = (config_reg >> 12) & 15; */
	enc->reg_size = psrv->reg_size;
	enc->reserv[0] = 0;
	enc->reserv[1] = 0;

	/*psrv->auto_freq = soc_is_rk2928g() || soc_is_rk2928l() ||
	    soc_is_rk2926() || soc_is_rk3288();
	if (psrv->auto_freq) {
		pr_info("vpu_service set to auto frequency mode\n");
		atomic_set(&psrv->freq_status, VPU_FREQ_BUT);
	}
	psrv->bug_dec_addr = cpu_is_rk30xx();*/
}

static irqreturn_t vdpu_irq(int irq, void *dev_id)
{
	struct vcodec_srv_inf *pservice = (struct vcodec_srv_inf *)dev_id;
	struct vcodec_device *dev = &pservice->dec_dev;
	u32 raw_status;
	u32 irq_status = raw_status =
	    readl(dev->hwregs + DEC_INTERRUPT_REGISTER);

	pr_debug("dec_irq\n");

	if (irq_status & DEC_INTERRUPT_BIT) {
		pr_debug("dec_isr dec %x\n", irq_status);
		if ((irq_status & 0x40001) == 0x40001) {
			do {
				irq_status =
				    readl(dev->hwregs + DEC_INTERRUPT_REGISTER);
			} while ((irq_status & 0x40001) == 0x40001);
		}

		/* clear dec IRQ */
		if (pservice->hw_info->hw_id != HEVC_ID) {
			writel(irq_status &
			       (~DEC_INTERRUPT_BIT | DEC_BUFFER_EMPTY_BIT),
			       dev->hwregs + DEC_INTERRUPT_REGISTER);
		} else {
			writel(0, dev->hwregs + DEC_INTERRUPT_REGISTER);
		}
		atomic_add(1, &dev->irq_count_codec);
	}

	if (pservice->hw_info->hw_id != HEVC_ID) {
		irq_status = readl(dev->hwregs + PP_INTERRUPT_REGISTER);
		if (irq_status & PP_INTERRUPT_BIT) {
			pr_debug("vdpu_isr pp  %x\n", irq_status);
			/* clear pp IRQ */
			writel(irq_status & (~DEC_INTERRUPT_BIT),
			       dev->hwregs + PP_INTERRUPT_REGISTER);
			atomic_add(1, &dev->irq_count_pp);
		}
	}

	pservice->irq_status = raw_status;

	return IRQ_WAKE_THREAD;
}

static irqreturn_t vdpu_isr(int irq, void *dev_id)
{
	struct vcodec_srv_inf *pservice = (struct vcodec_srv_inf *)dev_id;
	struct vcodec_device *dev = &pservice->dec_dev;

	mutex_lock(&pservice->lock);
	if (atomic_read(&dev->irq_count_codec)) {
#if VPU_SERVICE_SHOW_TIME
		do_gettimeofday(&dec_end);
		pr_info("dec task: %ld ms\n",
			(dec_end.tv_sec - dec_start.tv_sec) * 1000 +
			(dec_end.tv_usec - dec_start.tv_usec) / 1000);
#endif
		atomic_sub(1, &dev->irq_count_codec);
		if (NULL == pservice->reg_codec)
			pr_err("error: dec isr with no task waiting\n");
		else
			reg_from_run_to_done(pservice, pservice->reg_codec);
	}

	if (atomic_read(&dev->irq_count_pp)) {
#if VPU_SERVICE_SHOW_TIME
		do_gettimeofday(&pp_end);
		pr_info("pp  task: %ld ms\n",
			(pp_end.tv_sec - pp_start.tv_sec) * 1000 +
			(pp_end.tv_usec - pp_start.tv_usec) / 1000);
#endif

		atomic_sub(1, &dev->irq_count_pp);
		if (NULL == pservice->reg_pproc)
			pr_err("error: pp isr with no task waiting\n");
		else
			reg_from_run_to_done(pservice, pservice->reg_pproc);
	}
	try_set_reg(pservice);
	mutex_unlock(&pservice->lock);
	return IRQ_HANDLED;
}

static irqreturn_t vepu_irq(int irq, void *dev_id)
{
	struct vcodec_srv_inf *pservice = (struct vcodec_srv_inf *)dev_id;
	struct vcodec_device *dev = &pservice->enc_dev;
	u32 irq_status = readl(dev->hwregs + ENC_INTERRUPT_REGISTER);

	pr_debug("vepu_irq irq status %x\n", irq_status);

#if VPU_SERVICE_SHOW_TIME
	do_gettimeofday(&enc_end);
	pr_info("enc task: %ld ms\n",
		(enc_end.tv_sec - enc_start.tv_sec) * 1000 +
		(enc_end.tv_usec - enc_start.tv_usec) / 1000);
#endif

	if (likely(irq_status & ENC_INTERRUPT_BIT)) {
		/* clear enc IRQ */
		writel(irq_status & (~ENC_INTERRUPT_BIT),
		       dev->hwregs + ENC_INTERRUPT_REGISTER);
		atomic_add(1, &dev->irq_count_codec);
	}

	pservice->irq_status = irq_status;

	return IRQ_WAKE_THREAD;
}

static irqreturn_t vepu_isr(int irq, void *dev_id)
{
	struct vcodec_srv_inf *pservice = (struct vcodec_srv_inf *)dev_id;
	struct vcodec_device *dev = &pservice->enc_dev;

	mutex_lock(&pservice->lock);
	if (atomic_read(&dev->irq_count_codec)) {
		atomic_sub(1, &dev->irq_count_codec);
		if (NULL == pservice->reg_codec)
			pr_err("error: enc isr with no task waiting\n");
		else
			reg_from_run_to_done(pservice, pservice->reg_codec);
	}
	try_set_reg(pservice);
	mutex_unlock(&pservice->lock);
	return IRQ_HANDLED;
}

int vcodec_create_session()
{
	struct vcodec_srv_inf *pservice = g_vpu_service;
	struct vcodec_session *session = kzalloc(sizeof(struct vcodec_session),
						 GFP_KERNEL);
	if (NULL == session) {
		pr_err("error: unable to allocate memory for vpu_session.");
		return -ENOMEM;
	}

	session->type = VPU_TYPE_BUTT;
	session->pid = current->pid;
	INIT_LIST_HEAD(&session->waiting);
	INIT_LIST_HEAD(&session->running);
	INIT_LIST_HEAD(&session->done);
	INIT_LIST_HEAD(&session->list_session);
	init_waitqueue_head(&session->wait);
	atomic_set(&session->task_running, 0);
	mutex_lock(&pservice->lock);
	list_add_tail(&session->list_session, &pservice->session);
	mutex_unlock(&pservice->lock);

	atomic_inc(&pservice->uid);
	session->uid = atomic_read(&pservice->uid);

	pr_debug("dev opened\n");
	return session->uid;
}

int vcodec_reclaim_session(int work_session)
{
	struct vcodec_srv_inf *pservice = g_vpu_service;
	int task_running;
	struct vcodec_session *session = NULL, *session_tmp;

	list_for_each_entry_safe(session, session_tmp, &pservice->session,
				 list_session) {
		if (session->uid == work_session)
			break;
	}

	if (NULL == session || session->uid != work_session) {
		pr_err("could find session with uid %d\n", work_session);
		return -EINVAL;
	}

	task_running = atomic_read(&session->task_running);
	if (task_running) {
		pr_err("error: vcodec_service session %d ", session->pid);
		pr_err("still has %d task running when closing\n",
		       task_running);
		msleep(50);
	}
	wake_up(&session->wait);

	mutex_lock(&pservice->lock);
	/* remove this filp from the asynchronusly notified filp's */
	list_del_init(&session->list_session);
	vcodec_service_session_clear(pservice, session);
	kfree(session);

	mutex_unlock(&pservice->lock);

	pr_debug("dev closed\n");
	return 0;
}

void vcodec_set_client_type(int type, int work_session)
{
	struct vcodec_srv_inf *pservice = g_vpu_service;
	struct vcodec_session *session = NULL, *session_tmp;

	list_for_each_entry_safe(session, session_tmp, &pservice->session,
				 list_session) {
		if (session->uid == work_session)
			break;
	}

	if (NULL == session || session->uid != work_session) {
		pr_err("could find session with uid %d\n", work_session);
		return;
	}

	session->type = (enum VPU_CLIENT_TYPE) type;
}

int vcodec_set_reg(struct vpu_req *req, int work_session)
{
	struct vcodec_srv_inf *pservice = g_vpu_service;
	struct vcodec_reg *reg;
	struct vcodec_session *session = NULL, *session_tmp;

	list_for_each_entry_safe(session, session_tmp, &pservice->session,
				 list_session) {
		if (session->uid == work_session)
			break;
	}

	if (NULL == session || session->uid != work_session) {
		pr_err("could find session with uid %d\n", work_session);
		return -EINVAL;
	}

	reg = reg_init(pservice, session, req->req, req->size);
	if (NULL == reg) {
		return -EFAULT;
	} else {
		mutex_lock(&pservice->lock);
		try_set_reg(pservice);
		mutex_unlock(&pservice->lock);
	}

	return 0;
}

int vcodec_get_reg(struct vpu_req *req, int work_session)
{
	struct vcodec_srv_inf *pservice = g_vpu_service;
	struct vcodec_reg *reg;
	struct vcodec_session *session = NULL, *session_tmp;
	int ret = 0;

	list_for_each_entry_safe(session, session_tmp, &pservice->session,
				 list_session) {
		if (session->uid == work_session)
			break;
	}

	if (NULL == session || session->uid != work_session) {
		pr_err("could find session with uid %d\n", work_session);
		return -EINVAL;
	}

	ret =
	    wait_event_timeout(session->wait, !list_empty(&session->done),
			       VCODEC_TIMEOUT_DELAY);
	if (!list_empty(&session->done)) {
		if (ret < 0) {
			pr_err("warning: pid %d wait task sucess ",
			       session->pid);
			pr_err("but wait_evernt ret %d\n", ret);
		}
		ret = 0;
	} else {
		if (unlikely(ret < 0)) {
			pr_err("error: pid %d wait task ret %d\n", session->pid,
			       ret);
		} else if (0 == ret) {
			pr_err("error: pid %d wait %d task done timeout\n",
			       session->pid,
			       atomic_read(&session->task_running));
			ret = -ETIMEDOUT;
		}
	}

	if (ret < 0) {
		int task_running = atomic_read(&session->task_running);
		mutex_lock(&pservice->lock);
		vpu_service_dump(pservice);
		if (task_running) {
			atomic_set(&session->task_running, 0);
			atomic_sub(task_running, &pservice->total_running);
			pr_info("%d task is running but not return\n",
				task_running);
			pr_info("reset hardware...");
			vpu_reset(pservice);
			pr_info("done\n");
		}
		vcodec_service_session_clear(pservice, session);
		mutex_unlock(&pservice->lock);
		return ret;
	}

	mutex_lock(&pservice->lock);
	if (!list_empty(&session->done)) {
		reg =
		    list_entry(session->done.next, struct vcodec_reg,
			       session_link);
		return_reg(pservice, reg, req->req);
	} else {
		pr_err("done queue empty\n");
	}
	mutex_unlock(&pservice->lock);

	return 0;
}

int vcodec_get_hwcfg(struct vpu_req *req, int work_session)
{
	struct vcodec_srv_inf *pservice = g_vpu_service;
	struct vcodec_session *session = NULL, *session_tmp;

	list_for_each_entry_safe(session, session_tmp, &pservice->session,
				 list_session) {
		if (session->uid == work_session)
			break;
	}

	if (NULL == session || session->uid != work_session) {
		pr_err("could find session with uid %d\n", work_session);
		return -EINVAL;
	}

	if (VPU_ENC != session->type) {
		memcpy((void *)req->req, &pservice->dec_config,
		       sizeof(struct vpu_dec_conf));
	} else {
		memcpy((void *)req->req, &pservice->enc_config,
		       sizeof(struct vpu_hw_enc_config_t));
	}

	return 0;
}

#ifdef CONFIG_DEBUG_FS
#include <linux/seq_file.h>

static int vcodec_debugfs_init()
{
	parent = debugfs_create_dir("vcodec", NULL);
	if (!parent)
		return -1;

	return 0;
}

static void vcodec_debugfs_exit()
{
	debugfs_remove(parent);
}

static struct dentry *vcodec_debugfs_create_device_dir(char *dirname,
						       struct dentry *parent)
{
	return debugfs_create_dir(dirname, parent);
}

static int debug_vcodec_show(struct seq_file *s, void *unused)
{
	struct vcodec_srv_inf *pservice = s->private;
	unsigned int i, n;
	struct vcodec_reg *reg, *reg_tmp;
	struct vcodec_session *session, *session_tmp;

	mutex_lock(&pservice->lock);
	vcodec_service_power_on(pservice);
	if (pservice->hw_info->hw_id != HEVC_ID) {
		seq_puts(s, "\nENC _registers:\n");
		n = pservice->enc_dev.iosize >> 2;
		for (i = 0; i < n; i++) {
			seq_printf(s, "\tswreg%d = %08X\n", i,
				   readl(pservice->enc_dev.hwregs + i));
		}
	}
	seq_puts(s, "\nDEC _registers:\n");
	n = pservice->dec_dev.iosize >> 2;
	for (i = 0; i < n; i++)
		seq_printf(s, "\tswreg%d = %08X\n", i,
			   readl(pservice->dec_dev.hwregs + i));

	seq_puts(s, "\nvpu service status:\n");
	list_for_each_entry_safe(session, session_tmp, &pservice->session,
				 list_session) {
		seq_printf(s, "session pid %d type %d:\n", session->pid,
			   session->type);
		/*seq_puts(s, "waiting reg set %d\n"); */
		list_for_each_entry_safe(reg, reg_tmp, &session->waiting,
					 session_link) {
			seq_puts(s, "waiting register set\n");
		}
		list_for_each_entry_safe(reg, reg_tmp, &session->running,
					 session_link) {
			seq_puts(s, "running register set\n");
		}
		list_for_each_entry_safe(reg, reg_tmp, &session->done,
					 session_link) {
			seq_puts(s, "done    register set\n");
		}
	}
	mutex_unlock(&pservice->lock);

	return 0;
}

static int debug_vcodec_open(struct inode *inode, struct file *file)
{
	return single_open(file, debug_vcodec_show, inode->i_private);
}

#endif
