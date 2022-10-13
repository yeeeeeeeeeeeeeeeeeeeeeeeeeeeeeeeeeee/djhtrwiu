// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/module.h>
#include <linux/of_fdt.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/of_address.h>
#include <linux/soc/mediatek/mtk_sip_svc.h> /* for SMC ID table */
#include <linux/arm-smccc.h>
#include <linux/fs.h>
#include <linux/seq_file.h>
#include <linux/proc_fs.h>
#include "dfd.h"
#include "plat_dfd.h"

static struct dfd_drv *drv;
const struct plt_cfg_dfd cfg_dfd;

/* return -1 for error indication */
int dfd_setup(int version)
{
	int ret = 0;
	int dfd_doe;
	struct arm_smccc_res res;

	if (drv && (drv->enabled == 1) && (drv->base_addr > 0)) {
		/* check support or not first */
		if (check_dfd_support() == 0) {
			pr_notice("DFD is not supported.\n");
			return -1;
		}

		if (drv->mem_reserve && drv->cachedump_en) {
			dfd_doe = DFD_CACHE_DUMP_ENABLE;
			if (drv->l2c_trigger)
				dfd_doe |= DFD_PARITY_ERR_TRIGGER;

			if (version == DFD_EXTENDED_DUMP)
				arm_smccc_smc(MTK_SIP_KERNEL_DFD,
					DFD_SMC_MAGIC_SETUP,
					(u64) drv->base_addr,
					drv->chain_length, dfd_doe,
					0, 0, 0, &res);
			else
				arm_smccc_smc(MTK_SIP_KERNEL_DFD,
					DFD_SMC_MAGIC_SETUP,
					(u64) drv->base_addr,
					drv->chain_length, 0, 0, 0, 0, &res);
		} else {
			arm_smccc_smc(MTK_SIP_KERNEL_DFD, DFD_SMC_MAGIC_SETUP,
				(u64) drv->base_addr, drv->chain_length,
				0, 0, 0, 0, &res);
		}

		if (res.a0 < 0) {
			pr_err("DFD setup failed. ret = %lu\n", res.a0);
			return res.a0;
		}

		return ret;
	}

	pr_notice("DFD is disabled\n");
	return -2;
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
	if (!drv)
		return -ENOMEM;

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

		if (of_property_read_u32(dev_node, "dfd,base_addr", &val))
			drv->base_addr = 0;
		else
			drv->base_addr = val;

		if (of_property_read_u32(dev_node, "dfd,base_addr_msb", &val))
			drv->base_addr_msb = 0;
		else
			drv->base_addr_msb = val;
	} else
		return -ENODEV;

	/* for cachedump enable */
	dev_node = of_find_compatible_node(NULL, NULL,
		"mediatek,dfd_cache");
	if (dev_node) {
		if (of_property_read_u32(dev_node, "mediatek,enabled", &val))
			drv->cachedump_en = 0;
		else
			drv->cachedump_en = val;

		if (drv->cachedump_en) {
			if (!of_property_read_u32(dev_node,
				"mediatek,rg_dfd_timeout", &val))
				drv->rg_dfd_timeout = val;
			if (!of_property_read_u32(dev_node,
				"mediatek,l2c_trigger", &val))
				drv->l2c_trigger = val;
		}
	}

	if (drv->enabled == 0)
		return 0;

	infra_node = of_find_compatible_node(NULL, NULL,
			"mediatek,infracfg_ao");
	if (infra_node) {
		void __iomem *infra = of_iomap(infra_node, 0);

		if (infra && drv->base_addr_msb) {
			infra += dfd_infra_base();
			writel(readl(infra)
				| (drv->base_addr_msb >> dfd_ap_addr_offset()),
				infra);
		}
	}

	entry = proc_create("dfd_dump", 0444, NULL, &dfd_dump_file_ops);
	if (!entry) {
		pr_err("dfd_dump: failed to create proc entry\n");
	}

	return dfd_setup(0);
}
module_init(dfd_init);

static void dfd_exit(void)
{
}
module_exit(dfd_exit);

MODULE_DESCRIPTION("MediaTek DFD Driver");
MODULE_LICENSE("GPL v2");
