/*
 * Copyright (C) 2016 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See http://www.gnu.org/licenses/gpl-2.0.html for more details.
 */

#include <linux/module.h>
#include <linux/of_fdt.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/of_address.h>
#include <linux/fs.h>
#include <linux/seq_file.h>
#include <linux/proc_fs.h>
#include <linux/arm-smccc.h>

#include "dfd.h"
#include "dfd_platform.h"

static struct dfd_drv *drv;
const struct plt_cfg_dfd cfg_dfd;

/* return -1 for error indication */
int dfd_setup(void)
{
	struct arm_smccc_res res;

	if (drv && (drv->enabled == 1) && (drv->base_addr > 0)) {
		/* check support or not first */
		if (check_dfd_support() == 0) {
			pr_err("dfd not support\n");
			return -1;
		}

		mtk_dbgtop_dfd_count_en(1);
		mtk_dbgtop_dfd_therm1_dis(1);
		mtk_dbgtop_dfd_therm2_dis(0);
		mtk_dbgtop_dfd_timeout(drv->rg_dfd_timeout,0);

		arm_smccc_smc(MTK_SIP_KERNEL_DFD,
			DFD_SMC_MAGIC_SETUP,
			(u64) drv->base_addr, drv->chain_length, 0, 0, 0, 0,  &res);

		pr_info("dfd_setup done\n");
		return 0;
	} else {
		pr_err("dfd not enabled or base_addr not set\n");
		return -1;
	}
}

int dfd_get(void **data)
{
	unsigned int i;
	unsigned long paddr;
	void *vaddr;
	int len = 0;

	if (data == NULL)
		return 0;

	*data = NULL;

	//if (dfd_internal_dump_check_triggered_or_not()) {
	if(1) {
		paddr = drv->base_addr;
		/* check pa */
		if (paddr == 0) {
			pr_err("[dfd] pa is invalid -> skip\npa = 0x%llx\n",
			        paddr);
			return 0;
		}

		vaddr = ioremap_wc(paddr, cfg_dfd.buffer_length);
		if (vaddr) {
			pr_info("[dfd] pa = 0x%lx, va = 0x%p, length = 0x%lx\n",
				paddr, vaddr, cfg_dfd.buffer_length);

			*data = vaddr;

			//pr_err("dump buffer first\n");
			//for (i = 0; i <= 20; ++i)
				//pr_err("%c\n", *(char *)(*data + i));

			/* insert chip id */
			for (i = 0; i <= 7; ++i)
				*(char *)(*data + cfg_dfd.chip_id_offset + i) = cfg_dfd.chip_id[i];
			len = cfg_dfd.buffer_length;
		} else {
			pr_err("[dfd] ioremap fail\n");
		}

	}

	return len;
}

static int dfd_data_show(struct seq_file *m, void *v)
{
	char *buf = NULL;
	int len = 0;

	/* Save dfd buffer */
	len = dfd_get((void **)&buf);

	if (buf != NULL) {
		if (len > 0) {
			seq_write(m, buf, len);
		}
	}
	return 0;
}

static int dfd_dump_file_open(struct inode *inode, struct file *file)
{
        return single_open(file, dfd_data_show, inode->i_private);
}


#if 0
static const struct file_operations  dfd_dump_file_ops = {
        .owner = THIS_MODULE,
        .open = dfd_dump_file_open,
        .read = seq_read,
        .llseek = seq_lseek,
        .release = single_release,
};
#endif


static const struct proc_ops dfd_dump_file_ops = {
	.proc_open = dfd_dump_file_open,
	.proc_read = seq_read,
	.proc_lseek = seq_lseek,
	.proc_release = single_release,
};


static int __init dfd_init(void)
{
	struct device_node *dev_node, *infra_node;
	unsigned int val;
	struct proc_dir_entry *entry;

	drv = kzalloc(sizeof(struct dfd_drv), GFP_KERNEL);
	if (!drv) {
		pr_err("dfd_init kzalloc fail\n");
		return -ENOMEM;
	}

	/* get dfd settings */
	dev_node = of_find_compatible_node(NULL, NULL, "mediatek,dfd");
	if (dev_node) {
		if (of_property_read_u32(dev_node, "mediatek,enabled", &val))
			drv->enabled = 0;
		else
			drv->enabled = val;

		if (of_property_read_u32(dev_node,
					"mediatek,chain_length", &val))
			drv->chain_length = 0;
		else
			drv->chain_length = val;

		if (of_property_read_u32(dev_node,
					"mediatek,rg_dfd_timeout", &val))
			drv->rg_dfd_timeout = 0;
		else
			drv->rg_dfd_timeout = val;

		if (of_property_read_u32(dev_node,
					"dfd,base_addr_msb", &val))
			drv->base_addr_msb = 0;
		else
			drv->base_addr_msb = val;

		if (of_property_read_u32(dev_node,
				"dfd,base_addr", &val))
			return -ENODEV;
		else
			drv->base_addr = val;

		pr_info("dfd_init: from dts: base_addr_msb: 0x%x, base_addr: 0x%x\n",
			drv->base_addr_msb,  drv->base_addr);
	} else
		return -ENODEV;


	if (drv->enabled == 0) {
		pr_err("dfd not enabled\n");
		return 0;
	}

	infra_node = of_find_compatible_node(NULL, NULL,
			"mediatek,mt8195-infracfg_ao");
	if (infra_node) {
		void __iomem *infra = of_iomap(infra_node, 0);

		if (infra && drv->base_addr_msb) {
			pr_err("dfd: infra before: 0x%x\n", readl(infra));
			//infra += dfd_infra_base();
			infra += 0x390;
			writel(readl(infra)
				| (drv->base_addr_msb >> dfd_ap_addr_offset()),
				infra);
			pr_err("dfd: infra after: 0x%x\n", readl(infra));
		}
	}

	entry = proc_create("dfd_dump", 0444, NULL, &dfd_dump_file_ops);
	if (!entry) {
		pr_err("dfd_dump: failed to create proc entry\n");
	}
	dfd_setup();

	return 0;
}

late_initcall(dfd_init);
