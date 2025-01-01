// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2020 MediaTek Inc.
 */

#include <linux/spinlock.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/io.h>

#include "mtk_vcp_reg.h"
#include "mtk_vcp_rproc.h"

void vcp_enable_irqs(void)
{
	int i = 0;

	tasklet_enable(&vcp_A_irq0_tasklet);

	for (i = 0; i < vcp_mboxdev.count; i++)
		enable_irq(vcp_mboxdev.info_table[i].irq_num);

	enable_irq(vcpcfg.irq0);

	pr_info("[VCP] VCP IRQ enabled\n");
}

void vcp_disable_irqs(void)
{
	int i = 0;

	disable_irq(vcpcfg.irq0);

	for (i = 0; i < vcp_mboxdev.count; i++)
		disable_irq(vcp_mboxdev.info_table[i].irq_num);

	tasklet_disable(&vcp_A_irq0_tasklet);

	pr_info("[VCP] VCP IRQ disabled\n");
}

static inline void vcp_wdt_clear(uint32_t coreid)
{
	coreid == 0 ? writel(B_WDT_IRQ, R_CORE0_WDT_IRQ) :
	writel(B_WDT_IRQ, R_CORE1_WDT_IRQ);
}

void wait_vcp_ready_to_reboot(enum vcp_core_id core_id)
{
	int retry = 0;
	unsigned long C0_H0 = CORE_RDY_TO_REBOOT;
	unsigned long C0_H1 = CORE_RDY_TO_REBOOT;
	unsigned long C1_H0 = CORE_RDY_TO_REBOOT;
	unsigned long C1_H1 = CORE_RDY_TO_REBOOT;
	unsigned int C0_status = 0xFF, C1_status = 0xFF;

	/* clr after VCP side INT trigger,
	 * or VCP may lost INT max wait = 1000ms
	 */
	for (retry = VCP_AWAKE_TIMEOUT; retry > 0; retry--) {
		switch (core_id) {
		case VCP_ID:
			C0_H0 = readl(VCP_GPR_C0_H0_REBOOT);
			if (vcpcfg.twohart[VCP_ID])
				C0_H1 = readl(VCP_GPR_C0_H1_REBOOT);
			break;
		case MMUP_ID:
			if (vcpcfg.core_nums == 2) {
				C1_H0 = readl(VCP_GPR_C1_H0_REBOOT);
				if (vcpcfg.twohart[MMUP_ID])
					C1_H1 = readl(VCP_GPR_C1_H1_REBOOT);
			}
			break;
		case VCP_CORE_TOTAL:
		default:
			C0_H0 = readl(VCP_GPR_C0_H0_REBOOT);
			if (vcpcfg.twohart[VCP_ID])
				C0_H1 = readl(VCP_GPR_C0_H1_REBOOT);

			if (vcpcfg.core_nums == 2) {
				C1_H0 = readl(VCP_GPR_C1_H0_REBOOT);
				if (vcpcfg.twohart[MMUP_ID])
					C1_H1 = readl(VCP_GPR_C1_H1_REBOOT);
			}
			break;
		}

		if ((C0_H0 == CORE_RDY_TO_REBOOT) && (C0_H1 == CORE_RDY_TO_REBOOT)
			&& (C1_H0 == CORE_RDY_TO_REBOOT) && (C1_H1 == CORE_RDY_TO_REBOOT))
			break;
		udelay(1);
	}

	if (retry == 0) {
		C0_status = readl(R_CORE0_STATUS);
		if (vcpcfg.core_nums == 2)
			C1_status = readl(R_CORE1_STATUS);

		pr_notice("[VCP] wakeup timeout C0 H0:0x%lx H1:0x%lx C1 H0:0x%lx H1:0x%lx Status: 0x%x 0x%x\n",
			C0_H0, C0_H1, C1_H0, C1_H1, C0_status, C1_status);
	}

	udelay(10);
}
EXPORT_SYMBOL_GPL(wait_vcp_ready_to_reboot);

/*
 * handler for wdt irq for vcp
 * dump vcp register
 */
static void vcp_A_wdt_handler(struct tasklet_struct *t)
{
	unsigned int reg0;
	unsigned int reg1;

	reg0 = readl(R_CORE0_WDT_IRQ);
	reg1 = vcpcfg.core_nums == 2 ? readl(R_CORE1_WDT_IRQ) : 0;

	pr_notice("[VCP] %s trigger wdt (%x,%x)\n", reg1?"MMUP":"VCP", reg1, reg0);

	if (readl(VCP_GPR_DEBUG_HINT) & B_SERR) {
		pr_notice("[VCP] Serror detected dump !\n");
		/* Call debug dump */
	}

	wait_vcp_ready_to_reboot(VCP_CORE_TOTAL);
	if (reg0)
		vcp_wdt_clear(0);
	if (reg1)
		vcp_wdt_clear(1);

	enable_irq(t->data);
}

DECLARE_TASKLET(vcp_A_irq0_tasklet, vcp_A_wdt_handler);

/*
 * dispatch vcp irq
 * reset vcp and generate exception if needed
 * @param irq:      irq id
 * @param dev_id:   should be NULL
 */
irqreturn_t vcp_A_irq_handler(int irq, void *dev_id)
{
	disable_irq_nosync(irq);
	if (likely(irq == vcpcfg.irq0))
		tasklet_schedule(&vcp_A_irq0_tasklet);

	return IRQ_HANDLED;
}

