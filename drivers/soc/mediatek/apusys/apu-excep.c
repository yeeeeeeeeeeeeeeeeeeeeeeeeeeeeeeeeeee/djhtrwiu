// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/workqueue.h>

#include "apu.h"

#define TBUF_DBG_SEL (0x84)
#define TBUF_DBG_DAT3 (0x94)

#define DBG_EN (0x0)
#define DBG_MODE (0x4)
#define DBG_INSTR (0x10)
#define DBG_INSTR_WR (0x14)
#define DBG_WDATA (0x18)
#define DBG_WDATA_WR (0x1c)
#define DBG_RDATA (0x20)
#define DBG_READY (0x24)

#define DBG_DATA_REG_INSTR (0x800)
#define DBG_ADDR_REG_INSTR (0x801)
#define DBG_INSTR_REG_INSTR (0x802)
#define DBG_STATUS_REG_INSTR (0x803)

#define DBG_REQUEST_INSTR (0x811)
#define DBG_RESUME_INSTR (0x812)
#define DBG_RESET_INSTR (0x813)
#define DBG_STEP_INSTR (0x814)
#define DBG_EXECUTE_INSTR (0x815)
#define DBG_READ_PM (0x840)
#define DBG_READ_DM (0x842)
#define DBG_ATTACH_INSTR (0x900)
#define DBG_DEATTACH_INSTR (0x901)

static const u32 taskcontext[] = {
	0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, /* GPR */
	0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
	0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
	0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
	0x0, /* PC */
	0x0, /* SP */
	0x300, 0x341, 0x301, 0x315, 0x7c0, 0xb00, 0xc01, 0xb02, /* CSR */
	0xb80, 0xc81, 0xb82, 0xbc0, 0xbd0, 0xf11, 0xf12, 0xf13,
	0xf14, 0xfc1, 0xfc2, 0xfc3, 0xfc4, 0x5c0, 0x5d0, 0x5d1,
	0x5d2, 0x5d3, 0x5d4, 0x5d5, 0x5d6, 0x5d7, 0x5d8, 0x5d9,
	0x5da, 0x5db, 0x5dc, 0x5dd, 0x5de, 0x5df, 0x5e0, 0x5e1,
	0x5e2, 0x5e3, 0x5e4, 0x5e5, 0x5e6, 0x5e7, 0x5e8, 0x5e9,
	0x5ea, 0x5eb, 0x5ec, 0x5ed, 0x5ee, 0x5ef, 0x5f0, 0x5f1,
	0x5f2, 0x5f3, 0x5f4, 0x5f5, 0x5f6, 0x5f7, 0x302, 0x303,
	0x304, 0x344, 0x9c0, 0x9dc, 0x9dd, 0x9de, 0x9df, 0x9e0,
	0x9e1, 0x9e2, 0x9e3, 0x9e4, 0x9e5, 0x9e6, 0x9e7, 0x9e8,
	0x9e9, 0x9ea, 0x9eb, 0x9ec, 0x9ed, 0x9ee, 0x9ef, 0x9f0,
	0x9f1, 0x9f2, 0x9f3, 0x9f4, 0x9f5, 0x9f6, 0x9f7, 0x9f8,
	0x9f9, 0x9fa, 0x9fb, 0x9fc, 0x9fd, 0x9fe, 0x9ff, 0x7d0,
	0x7d1, 0x7d2, 0x7d3, 0x7d4, 0x7d8, 0x7d9, 0x7da, 0x7db,
	0x340, 0x342, 0x343, 0x7c5, 0x7c6,
};

#define COREDUMP_SIZE (round_up(sizeof(struct apu_coredump), PAGE_SIZE))

static void apu_do_tcmdump(struct mtk_apu *apu)
{
	struct apu_coredump *coredump =
		(struct apu_coredump *)apu->coredump_buf;

	memcpy(coredump->tcmdump, (char *)apu->md32_tcm, TCM_SIZE);
}

static void apu_do_ramdump(struct mtk_apu *apu)
{
	struct apu_coredump *coredump =
		(struct apu_coredump *)apu->coredump_buf;

	/* first 128kB is only for bootstrap */
	memcpy(coredump->ramdump,
	       (char *)apu->code_buf + DRAM_DUMP_OFFSET, DRAM_DUMP_SIZE);
}

static void dbg_apb_dw(struct mtk_apu *apu, u32 dbg_reg, u32 val)
{
	unsigned long flags;

	spin_lock_irqsave(&apu->reg_lock, flags);
	iowrite32(dbg_reg, apu->md32_debug_apb + DBG_INSTR);
	iowrite32(0x1, apu->md32_debug_apb + DBG_INSTR_WR);
	iowrite32(val, apu->md32_debug_apb + DBG_WDATA);
	iowrite32(0x1, apu->md32_debug_apb + DBG_WDATA_WR);
	spin_unlock_irqrestore(&apu->reg_lock, flags);
}

static void dbg_apb_iw(struct mtk_apu *apu, u32 dbg_cmd)
{
	unsigned long flags;

	spin_lock_irqsave(&apu->reg_lock, flags);
	iowrite32(dbg_cmd, apu->md32_debug_apb + DBG_INSTR);
	iowrite32(0x1, apu->md32_debug_apb + DBG_INSTR_WR);
	spin_unlock_irqrestore(&apu->reg_lock, flags);
}

static u32 dbg_apb_dr(struct mtk_apu *apu, u32 dbg_reg)
{
	unsigned long flags;
	u32 ret;

	spin_lock_irqsave(&apu->reg_lock, flags);
	iowrite32(dbg_reg, apu->md32_debug_apb + DBG_INSTR);
	iowrite32(0x1, apu->md32_debug_apb + DBG_INSTR_WR);
	ret = ioread32(apu->md32_debug_apb + DBG_RDATA);
	spin_unlock_irqrestore(&apu->reg_lock, flags);

	return ret;
}

static u32 dbg_read_csr(struct mtk_apu *apu, u32 csr_id)
{
	dbg_apb_dw(apu, DBG_INSTR_REG_INSTR, 0x2473 | (csr_id << 20));
	dbg_apb_iw(apu, DBG_EXECUTE_INSTR);
	dbg_apb_dw(apu, DBG_INSTR_REG_INSTR, 0x7DF41073);
	dbg_apb_iw(apu, DBG_EXECUTE_INSTR);

	return dbg_apb_dr(apu, DBG_DATA_REG_INSTR);
}

static void apu_coredump_work_func(struct work_struct *work)
{
	unsigned long flags;
	int i, j;
	struct mtk_apu *apu = container_of(work, struct mtk_apu, coredump_work);
	struct device *dev = apu->dev;
	struct mtk_apu_hw_ops *hw_ops = &apu->platdata->ops;
	struct apu_coredump *coredump =
		(struct apu_coredump *)apu->coredump_buf;
	u32 pc, lr, sp;
	u32 reg_dump[REG_SIZE / sizeof(u32)];
	u32 tbuf_dump[TBUF_SIZE / sizeof(u32)];
	u32 tbuf_cur_ptr;
	u32 status, data, timeout;
	u32 val;
	u32 *ptr;

	/* bypass AP coredump flow if wdt timeout
	 * is triggered by uP exception
	 */
	if (apu->conf_buf->ramdump_type == 0x1)
		return;

	pc = ioread32(apu->md32_sysctrl + MD32_MON_PC);
	lr = ioread32(apu->md32_sysctrl + MD32_MON_LR);
	sp = ioread32(apu->md32_sysctrl + MD32_MON_SP);
	reg_dump[0] = REG_SIZE;
	reg_dump[1] = lr;
	reg_dump[2] = sp;
	reg_dump[32] = pc;
	reg_dump[33] = sp;

	apu_do_tcmdump(apu);
	apu_do_ramdump(apu);

	tbuf_cur_ptr = (ioread32(apu->md32_sysctrl + MD32_STATUS) >> 16 & 0x7);
	for (i = 0; i < 8; i++) {
		spin_lock_irqsave(&apu->reg_lock, flags);
		iowrite32(tbuf_cur_ptr, apu->md32_sysctrl + TBUF_DBG_SEL);
		spin_unlock_irqrestore(&apu->reg_lock, flags);
		if (tbuf_cur_ptr > 0)
			tbuf_cur_ptr--;
		else
			tbuf_cur_ptr = 7;
		for (j = 0; j < 4; j++) {
			tbuf_dump[i * 4 + j] =
				ioread32(apu->md32_sysctrl +
					TBUF_DBG_DAT3 - j * 4);
		}
	}
	memcpy(coredump->tbufdump, tbuf_dump, sizeof(tbuf_dump));

	spin_lock_irqsave(&apu->reg_lock, flags);

	/* ungate md32 cg for debug apb connection */
	if (hw_ops->cg_ungating)
		hw_ops->cg_ungating(apu);

	/* set DBG_EN */
	iowrite32(0x1, apu->md32_debug_apb + DBG_EN);
	/* set DBG MODE */
	iowrite32(0x0, apu->md32_debug_apb + DBG_MODE);
	spin_unlock_irqrestore(&apu->reg_lock, flags);
	/* ATTACH */
	dbg_apb_iw(apu, DBG_ATTACH_INSTR);
	/* REQUEST */
	dbg_apb_iw(apu, DBG_REQUEST_INSTR);
	/* Read DBG STATUS Register */
	status = dbg_apb_dr(apu, DBG_STATUS_REG_INSTR);

	dev_info(dev, "%s: status = 0x%x\n", __func__, status);

	timeout = 0;
	/* Check if RV33 go into DEBUG mode */
	while ((status & 0x1) != 0x1) {
		usleep_range(10, 15);
		/* Read DBG STATUS Register */
		status = dbg_apb_dr(apu, DBG_STATUS_REG_INSTR);
		if (timeout++ > 100000) {
			dev_info(dev, "%s: timeout\n", __func__);
			break;
		}
	}

	if ((status & 0x1) == 0x1) {
		reg_dump[0] = REG_SIZE;
		/* Read GPRs */
		for (i = 1; i < 32; i++) {
			val = 0x7DF01073 | ((u32)i << 15);
			dbg_apb_dw(apu, DBG_INSTR_REG_INSTR, val);
			dbg_apb_iw(apu, DBG_EXECUTE_INSTR);
			reg_dump[i] = dbg_apb_dr(apu, DBG_DATA_REG_INSTR);
		}

		/* Read CSRs */
		for (i = 34; i < REG_SIZE / sizeof(u32); i++)
			reg_dump[i] = dbg_read_csr(apu, taskcontext[i]);
	}

	if ((status & 0x1) == 0x1) { /* Read Cache Data */
		dbg_apb_dw(apu, DBG_ADDR_REG_INSTR, DRAM_DUMP_OFFSET);
		ptr = (u32 *)coredump->ramdump;
		/* read one word per loop */
		for (i = 0; i < DRAM_DUMP_SIZE / sizeof(u32); i++) {
			dbg_apb_iw(apu, DBG_READ_DM);
			data = dbg_apb_dr(apu, DBG_DATA_REG_INSTR);
			ptr[i] = data;
		}

	 /* freeze md32 by gating cg */
	if (hw_ops->cg_gating)
		hw_ops->cg_gating(apu);

	if (hw_ops->rv_cachedump)
		hw_ops->rv_cachedump(apu);

	memcpy(coredump->regdump, reg_dump, sizeof(reg_dump));
	dsb(SY); /* may take lots of time */
}

	dev_info(dev, "%s: done\n", __func__);
}

int apu_coredump_init(struct mtk_apu *apu)
{
	struct device *dev = apu->dev;
	int ret = 0;

	apu->coredump_buf = dma_alloc_coherent(apu->dev, COREDUMP_SIZE,
					       &apu->coredump_da, GFP_KERNEL);
	if (!apu->coredump_buf || apu->coredump_da == 0) {
		dev_info(dev, "%s: dma_alloc_coherent fail\n", __func__);
		return -ENOMEM;
	}
	memset(apu->coredump_buf, 0, sizeof(struct apu_coredump));

	/* Set dump addr in mbox */
	apu->conf_buf->ramdump_offset = apu->coredump_da;

	/* Set coredump type(AP dump by default) */
	apu->conf_buf->ramdump_type = 0;

	INIT_WORK(&apu->coredump_work, apu_coredump_work_func);

	return ret;
}

void apu_coredump_remove(struct mtk_apu *apu)
{
	cancel_work_sync(&apu->coredump_work);
	dma_free_coherent(apu->dev, COREDUMP_SIZE, apu->coredump_buf,
			  apu->coredump_da);
}
