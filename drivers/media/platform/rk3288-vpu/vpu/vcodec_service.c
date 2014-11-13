/*
 * Rockchip RK3288 VPU codec service driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Alpha Lin <Alpha.Lin@rock-chips.com>
 *	Herman Chen <herman.chen@rock-chips.com>
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/init.h>
#include <linux/slab.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mm.h>
#include <linux/platform_device.h>
#include <linux/sizes.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <asm/dma-iommu.h>
#include <linux/uaccess.h>

#include <linux/dma-buf.h>
#include <linux/dma-contiguous.h>

#include "vcodec_service.h"

enum VPU_HW_ID {
	VPU_DEC_ID_9190 = 0x6731,
	VPU_ID_8270 = 0x8270,
	VPU_ID_4831 = 0x4831,
};

enum VPU_HW_TYPE_E {
	VPU_DEC_TYPE_9190 = 0,
	VPU_ENC_TYPE_8270 = 0x100,
	VPU_ENC_TYPE_4831,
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
};

#define DEC_INTERRUPT_REGISTER			1
#define PP_INTERRUPT_REGISTER			60
#define ENC_INTERRUPT_REGISTER			1

#define DEC_INTERRUPT_BIT			0x100
#define DEC_BUFFER_EMPTY_BIT			0x4000
#define PP_INTERRUPT_BIT			0x100
#define ENC_INTERRUPT_BIT			0x1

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
	struct vcodec_session *session;
	/* link to vpu service session */
	struct list_head session_link;
	/* link to register set list */
	struct list_head status_link;
	unsigned long size;
	unsigned long *reg;
};

struct vcodec_device {
	atomic_t irq_count_codec;
	atomic_t irq_count_pp;
	unsigned long iobaseaddr;
	unsigned int iosize;
	u32 *hwregs;
};

struct vcodec_srv_inf {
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
	struct VPU_HW_INFO_E *hw_info;
	unsigned long reg_size;

	struct clk *aclk_vcodec;
	struct clk *hclk_vcodec;
	struct clk *clk_core;
	struct clk *clk_cabac;

	int irq_dec;
	int irq_enc;

	struct vcodec_device enc_dev;
	struct vcodec_device dec_dev;

	struct device *dev;

	u32 irq_status;

	atomic_t uid;
	struct delayed_work simulate_work;
};

/* debugfs root directory for all device (vpu, hevc). */
static struct vcodec_srv_inf *g_vpu_service  = NULL;

#define VCODEC_POWER_OFF_DELAY		(4 * HZ)	/* 4s */
#define VCODEC_TIMEOUT_DELAY		(2 * HZ)	/* 2s */
#define VCODEC_SIMULATE_DELAY		msecs_to_jiffies(15)

static int vcodec_get_clk(struct vcodec_srv_inf *psrv)
{
	psrv->aclk_vcodec = devm_clk_get(psrv->dev, "aclk_vcodec");
	if (IS_ERR(psrv->aclk_vcodec)) {
		dev_err(psrv->dev, "failed on clk_get aclk_vcodec\n");
		goto err_get_clk;
	}

	psrv->hclk_vcodec = devm_clk_get(psrv->dev, "hclk_vcodec");
	if (IS_ERR(psrv->hclk_vcodec)) {
		dev_err(psrv->dev, "failed on clk_get hclk_vcodec\n");
		goto err_get_clk;
	}

	return 0;
err_get_clk:
	return -EINVAL;
}

static void vpu_reset(struct vcodec_srv_inf *psrv)
{
#if defined(CONFIG_ARCH_RK30)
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

	pr_info("%s: power off...", dev_name(psrv->dev));
	udelay(10);

	clk_disable_unprepare(psrv->hclk_vcodec);
	clk_disable_unprepare(psrv->aclk_vcodec);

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
	/* TODO: auto power off after power on
	static ktime_t last;
	ktime_t now = ktime_get();
	if (ktime_to_ns(ktime_sub(now, last)) > NSEC_PER_SEC) {
		cancel_delayed_work_sync(&pservice->power_off_work);
		vcodec_queue_power_off_work(pservice);
		last = now;
	} */
	if (pservice->enabled)
		return;

	pservice->enabled = true;
	pr_info("%s: power on\n", dev_name(pservice->dev));

	clk_prepare_enable(pservice->aclk_vcodec);
	clk_prepare_enable(pservice->hclk_vcodec);

	udelay(10);
}

static struct vcodec_reg *reg_init(struct vcodec_srv_inf *psrv,
	struct vcodec_session *session, void *src, unsigned long size)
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
	reg->reg = (unsigned long *)&reg[1];
	INIT_LIST_HEAD(&reg->session_link);
	INIT_LIST_HEAD(&reg->status_link);

	memcpy(&reg->reg[0], src, size);

	mutex_lock(&psrv->lock);
	list_add_tail(&reg->status_link, &psrv->waiting);
	list_add_tail(&reg->session_link, &session->waiting);
	mutex_unlock(&psrv->lock);

	return reg;
}

static void reg_deinit(struct vcodec_srv_inf *psrv, struct vcodec_reg *reg)
{
	list_del_init(&reg->session_link);
	list_del_init(&reg->status_link);
	if (reg == psrv->reg_codec)
		psrv->reg_codec = NULL;
	if (reg == psrv->reg_pproc)
		psrv->reg_pproc = NULL;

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
	case VPU_ENC: {
		pservice->reg_codec = NULL;
		reg_copy_from_hw(reg, pservice->enc_dev.hwregs,
				 pservice->hw_info->enc_reg_num);
		irq_reg = ENC_INTERRUPT_REGISTER;
	} break;
	case VPU_DEC: {
		int reg_len = REG_NUM_9190_DEC;
		pservice->reg_codec = NULL;
		reg_copy_from_hw(reg, pservice->dec_dev.hwregs,
				 reg_len);
		irq_reg = DEC_INTERRUPT_REGISTER;
		break;
	}
	case VPU_PP: {
		pservice->reg_pproc = NULL;
		reg_copy_from_hw(reg,
				 pservice->dec_dev.hwregs +
				 PP_INTERRUPT_REGISTER,
				 REG_NUM_9190_PP);
		pservice->dec_dev.hwregs[PP_INTERRUPT_REGISTER] = 0;
	} break;
	case VPU_DEC_PP: {
		pservice->reg_codec = NULL;
		pservice->reg_pproc = NULL;
		reg_copy_from_hw(reg, pservice->dec_dev.hwregs,
				 REG_NUM_9190_DEC_PP);
		pservice->dec_dev.hwregs[PP_INTERRUPT_REGISTER] = 0;
	} break;
	default: {
		pr_err("err: copy reg from hw with unknown type %d\n",
		       reg->type);
	} break;
	}

	if (irq_reg != -1)
		reg->reg[irq_reg] = pservice->irq_status;

	atomic_sub(1, &reg->session->task_running);
	atomic_sub(1, &pservice->total_running);
	wake_up(&reg->session->wait);
}

static void reg_copy_to_hw(struct vcodec_srv_inf *pservice,
	struct vcodec_reg *reg)
{
	int i;
	u32 *src = (u32 *)&reg->reg[0];
	atomic_add(1, &pservice->total_running);
	atomic_add(1, &reg->session->task_running);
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
	} break;
	case VPU_DEC: {
		u32 *dst = (u32 *)pservice->dec_dev.hwregs;

		pservice->reg_codec = reg;

		for (i = REG_NUM_9190_DEC - 1; i > VPU_REG_DEC_GATE; i--)
			dst[i] = src[i];

		dsb();

		dst[VPU_REG_DEC_GATE] = src[VPU_REG_DEC_GATE] |
					VPU_REG_DEC_GATE_BIT;
		dst[VPU_REG_EN_DEC] = src[VPU_REG_EN_DEC];

		dsb();
		dmb();
	} break;
	case VPU_PP: {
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
	} break;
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
	} break;
	default: {
		pr_err("error: unsupport session type %d", reg->type);
		atomic_sub(1, &pservice->total_running);
		atomic_sub(1, &reg->session->task_running);
	} break;
	}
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
		} break;
		case VPU_DEC:{
			if (NULL == psrv->reg_codec)
				can_set = 1;
		} break;
		case VPU_PP:{
			if (NULL == psrv->reg_codec) {
				if (NULL == psrv->reg_pproc)
					can_set = 1;
			} else {
				if (VPU_DEC == psrv->reg_codec->type &&
				    NULL == psrv->reg_pproc)
					can_set = 1;
			}
		} break;
		case VPU_DEC_PP:{
			if ((NULL == psrv->reg_codec) &&
			    (NULL == psrv->reg_pproc))
				can_set = 1;
		} break;
		default:{
			pr_info("undefined reg type %d\n", reg->type);
		} break;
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
		memcpy(dst, &reg->reg[0], psrv->hw_info->enc_io_size);
	} break;
	case VPU_DEC:{
		int reg_len = REG_NUM_9190_DEC;
		memcpy(dst, &reg->reg[0], SIZE_REG(reg_len));
	} break;
	case VPU_PP:{
		memcpy (dst, &reg->reg[0], SIZE_REG(REG_NUM_9190_PP));
	} break;
	case VPU_DEC_PP:{
		memcpy(dst, &reg->reg[0], SIZE_REG(REG_NUM_9190_DEC_PP));
	} break;
	default:{
		ret = -EFAULT;
		pr_err("error: copy reg to user with unknown type %d\n",
		       reg->type);
	} break;
	}
	reg_deinit(psrv, reg);
	return ret;
}


static int vpu_service_check_hw(struct vcodec_srv_inf *p, void __iomem* hw_addr)
{
	int ret = -EINVAL, i = 0;
	u32 enc_id = *((u32 *)hw_addr);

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
	return ret;
}

static irqreturn_t vdpu_irq(int irq, void *dev_id);
static irqreturn_t vdpu_isr(int irq, void *dev_id);
static irqreturn_t vepu_irq(int irq, void *dev_id);
static irqreturn_t vepu_isr(int irq, void *dev_id);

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

	ret = vcodec_get_clk(psrv);
	if (ret)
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

	ret = vpu_service_check_hw(psrv, regs);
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

	psrv->enc_dev.iobaseaddr = res->start + psrv->hw_info->enc_offset;
	psrv->enc_dev.iosize = psrv->hw_info->enc_io_size;

	psrv->reg_size = psrv->reg_size >
	    psrv->enc_dev.iosize ? psrv->reg_size : psrv-> enc_dev.iosize;

	psrv->enc_dev.hwregs = (u32 *)((u8 *)regs + psrv->hw_info->enc_offset);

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
	pr_info("vcodec_iommu_init\n");
	ret = vcodec_iommu_init(psrv);
	if (IS_ERR(ERR_PTR(ret)))
		goto err;
#endif

	/* TODO: vpu service structure need to be link to v4l2 private data
	platform_set_drvdata(pdev, psrv);*/
	g_vpu_service = psrv;

	vcodec_service_power_off(psrv);

	pr_info("all done\n");
	return 0;
err:
	vcodec_service_power_off(psrv);
	return -EPROBE_DEFER;
}

void vcodec_hw_remove(struct platform_device *pdev)
{
	struct vcodec_srv_inf *psrv = g_vpu_service;

	/* iommu cleanup need to be done when power domain is on */
	vcodec_service_power_on(psrv);

#if defined(CONFIG_ROCKCHIP_IOMMU)
	pr_info("vcodec_iommu_cleanup\n");
	vcodec_iommu_cleanup(psrv);
#endif

	vcodec_service_power_off(psrv);
	g_vpu_service = NULL;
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
		writel(irq_status & (~DEC_INTERRUPT_BIT | DEC_BUFFER_EMPTY_BIT),
		       dev->hwregs + DEC_INTERRUPT_REGISTER);
		atomic_add(1, &dev->irq_count_codec);
	}

	irq_status = readl(dev->hwregs + PP_INTERRUPT_REGISTER);
	if (irq_status & PP_INTERRUPT_BIT) {
		pr_debug("vdpu_isr pp  %x\n", irq_status);
		/* clear pp IRQ */
		writel(irq_status & (~DEC_INTERRUPT_BIT),
		       dev->hwregs + PP_INTERRUPT_REGISTER);
		atomic_add(1, &dev->irq_count_pp);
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
		atomic_sub(1, &dev->irq_count_codec);
		if (NULL == pservice->reg_codec)
			pr_err("error: dec isr with no task waiting\n");
		else
			reg_from_run_to_done(pservice, pservice->reg_codec);
	}

	if (atomic_read(&dev->irq_count_pp)) {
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

int vcodec_set_reg(struct memory_area *regs, int work_session)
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

	reg = reg_init(pservice, session, regs->data, regs->size);
	if (NULL == reg) {
		return -EFAULT;
	} else {
		mutex_lock(&pservice->lock);
		try_set_reg(pservice);
		mutex_unlock(&pservice->lock);
	}

	return 0;
}

int vcodec_get_reg(struct memory_area *regs, int work_session)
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
		return_reg(pservice, reg, regs->data);
	} else {
		pr_err("done queue empty\n");
	}
	mutex_unlock(&pservice->lock);

	return 0;
}

