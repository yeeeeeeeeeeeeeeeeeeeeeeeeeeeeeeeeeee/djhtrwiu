/*
 * Copyright (c) 2014 MediaTek Inc.
 * Author: jitao shi <jitao.shi@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */
#include <linux/debugfs.h>
#include <linux/phy/phy.h>
#include <drm/drmP.h>
#include <drm/drm_mipi_dsi.h>
#include <linux/of_address.h>
#include <linux/of_device.h>
#include <linux/uaccess.h>
#include <video/videomode.h>
#include "mtk_drm_drv.h"
#include "mtk_drm_ddp_comp.h"

void __iomem *ext_mipitx_regs;
unsigned int mtk_ovl_layer_disable;
unsigned int mtk_ovl_layer_id;

#define BUF_SIZE 4096
char read_buf[BUF_SIZE] = "\0";

#define  HELP_INFO_DSI \
	"\n" \
	"USAGE\n" \
	"        echo [ACTION]... > mtk_hdmi\n" \
	"\n" \
	"ACTION\n" \
	"\n" \
	"        res=fmt:\n" \
	"             set hdmi output video format\n" \
	"        getedid:\n" \
	"             'echo getedid > mtk_hdmi' command get edid of sink\n"

#ifndef DDP_STR_CONVERT
#define DDP_STR_CONVERT(p, val, base, action)\
	do {			\
		int ret = 0;	\
		const char *tmp;	\
		tmp = strsep(p, ","); \
		if (tmp == NULL) \
			break; \
		if (strcmp(#base, "int") == 0)\
			ret = kstrtoint(tmp, 0, (int *)val); \
		else if (strcmp(#base, "uint") == 0)\
			ret = kstrtouint(tmp, 0, (unsigned int *)val); \
		else if (strcmp(#base, "ul") == 0)\
			ret = kstrtoul(tmp, 0, (unsigned long *)val); \
		if (ret != 0) {\
			pr_info("[ERROR]kstrtoint/kstrtouint/kstrtoul return error: %d\n" \
				"  file : %s, line : %d\n",		\
				ret, __FILE__, __LINE__);\
			action; \
		} \
	} while (0)
#endif

void mtk_drm_debug_printk(const char *format, ...)
{
	struct va_format vaf;
	va_list args;
	int ret;
	char tmp_buf[512] = "\0";

	va_start(args, format);
	vaf.fmt = format;
	vaf.va = &args;

	printk(KERN_ERR "%pV", &vaf);

	ret = sprintf(tmp_buf, "%pV", &vaf);
	if (ret <= 0L)
		printk("auto regr fail\n");

	strncat(read_buf, tmp_buf, sizeof(tmp_buf));

	va_end(args);
}

static int mtk_dsi_debug_open(struct inode *inode, struct file *file)
{
	file->private_data = inode->i_private;
	return 0;
}

static ssize_t mtk_dsi_debug_read(struct file *file, char __user *ubuf,
				   size_t count, loff_t *ppos)
{
	return simple_read_from_buffer(ubuf, count, ppos, read_buf,
				       strlen(read_buf));
}

struct mtk_drm_debugfs_table {
	int comp_id;
	char name[8];
	void __iomem *reg;
	unsigned int reg_base;
};

#define REC_SIZE 16
struct mtk_drm_debugfs_table gdrm_disp_table[REC_SIZE] = {
	{ DDP_COMPONENT_OVL0, "OVL0", },
	{ DDP_COMPONENT_OVL0_2L, "OVL0_2L", },
	{ DDP_COMPONENT_OVL1_2L, "OVL1_2L", },
	{ DDP_COMPONENT_COLOR0, "COLOR0", },
	{ DDP_COMPONENT_CCORR, "CCORR0",  },
	{ DDP_COMPONENT_AAL0, "AAL0", },
	{ DDP_COMPONENT_GAMMA, "GAMMA0",  },
	{ DDP_COMPONENT_DITHER, "DITHER0",  },
	{ DDP_COMPONENT_RDMA0, "RDMA0",  },
	{ DDP_COMPONENT_RDMA1, "RDMA1",  },
	{ DDP_COMPONENT_DSI0, "DSI0",  },
	{ DDP_COMPONENT_DPI0, "DPI0",  },
	{ DDP_COMPONENT_CONFIG, "CONFIG", },
	{ DDP_COMPONENT_MUTEX, "MUTEX",  },
	{ DDP_COMPONENT_SMI_LARB0, "LARB0",  },
	{-1,},
};

void mtk_drm_dump_info(struct mtk_drm_debugfs_table *reg_range)
{
	unsigned int idx;
	for (idx = 0; idx < REC_SIZE; idx++) {
		if (reg_range[idx].comp_id != -1)
			printk("idx %d comp %02d %8s reg 0x%llx 0x%X\n",
				idx,
				reg_range[idx].comp_id,
				reg_range[idx].name,
				reg_range[idx].reg,
				reg_range[idx].reg_base);
	}
}

void mtk_drm_debugfs_init_table(enum mtk_ddp_comp_id comp_id,
				void __iomem *reg,
				unsigned int reg_base)
{
	unsigned int idx;
	struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;

	for (idx = 0; idx < REC_SIZE; idx++) {
		if (reg_range[idx].comp_id == comp_id) {
			reg_range[idx].reg = reg;
			reg_range[idx].reg_base = reg_base;

			printk("init %d %s reg 0x%llx 0x%X\n",
				reg_range[idx].comp_id,
				reg_range[idx].name,
				reg_range[idx].reg,
				reg_range[idx].reg_base);
		}
	}
}

void mtk_drm_debugfs_init_table_with_comp(const char * compat,
					  enum mtk_ddp_comp_id comp_id)
{
	struct resource res;
	void __iomem *reg;
	unsigned int reg_base;
	struct device_node *node;

	node = of_find_compatible_node(NULL, NULL, compat);
	if (node) {
		reg = of_iomap(node, 0);
		of_address_to_resource(node, 0, &res);
		reg_base = res.start;
		mtk_drm_debugfs_init_table(comp_id, reg, reg_base);
	}
}


void mtk_drm_debugfs_init(struct mtk_drm_private *priv)
{
	unsigned int idx;
	unsigned int idy;
	enum mtk_ddp_comp_id comp_id;
	const enum mtk_ddp_comp_id *path = priv->data->main_path;
	const enum mtk_ddp_comp_id *ext_path = priv->data->ext_path;
	unsigned int path_len = priv->data->main_len;
	unsigned int ext_path_len = priv->data->ext_len;
	struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;
	struct resource res;
	void __iomem *reg;
	unsigned int reg_base;

	printk("%s\n", __func__);

	for (idx = 0; idx < path_len; idx++) {
		if (path[idx] == DDP_COMPONENT_PWM0
		|| path[idx] == DDP_COMPONENT_PWM1)
			break;

		comp_id = path[idx];

		printk("comp_id %d\n", comp_id);

		for (idy = 0; idy < REC_SIZE; idy++) {
			if (comp_id == reg_range[idy].comp_id) {
				reg_range[idy].reg =
				priv->ddp_comp[comp_id]->regs;
				reg_range[idy].reg_base =
				priv->ddp_comp[comp_id]->regs_base;
			}
		}
	}

	for (idx = 0; idx < ext_path_len; idx++) {
		comp_id = ext_path[idx];

		printk("comp_id %d\n", comp_id);
		for (idy = 0; idy < REC_SIZE; idy++) {
			if (comp_id == reg_range[idy].comp_id) {
				reg_range[idy].reg =
				priv->ddp_comp[comp_id]->regs;
				reg_range[idy].reg_base =
				priv->ddp_comp[comp_id]->regs_base;
			}
		}
	}

	mtk_drm_debugfs_init_table(DDP_COMPONENT_CONFIG,
				   priv->config_regs,
				   0x14000000);

	reg = of_iomap(priv->mutex_node, 0);
	of_address_to_resource(priv->mutex_node, 0, &res);
	reg_base = res.start;
	mtk_drm_debugfs_init_table(DDP_COMPONENT_MUTEX,
				   reg, reg_base);

	mtk_drm_debugfs_init_table_with_comp("mediatek,mt8183-smi-larb",
					     DDP_COMPONENT_SMI_LARB0);

	mtk_drm_dump_info(reg_range);
}

static void mtk_drm_dump_comp_reg(enum mtk_ddp_comp_id comp_id,
				  unsigned int len,
				  unsigned int offset)
{
	unsigned int idx;
	unsigned int idy;
	struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;
	unsigned long addr;
	void __iomem *regs_base;

	mtk_drm_dump_info(reg_range);

	for (idx = 0; idx < REC_SIZE; idx++) {
		if (comp_id == reg_range[idx].comp_id)  {
			addr = reg_range[idx].reg_base;
			regs_base = reg_range[idx].reg;

			mtk_drm_debug_printk("dump comp %d %s len 0x%X\n",
			comp_id,
			reg_range[idx].name, len);

			for (idy = 0; idy < len; idy += 0x10) {
				mtk_drm_debug_printk("0x%08lX | 0x%08X 0x%08X 0x%08X 0x%08X\n",
				addr + idy + offset,
				readl(regs_base + offset + idy),
				readl(regs_base + offset + idy + 0x4),
				readl(regs_base + offset + idy + 0x8),
				readl(regs_base + offset + idy + 0xc));
			}
		}
	}
}


static void mtk_dsi_write_reg(unsigned long addr, unsigned int value)
{
	unsigned int idx = 0;

	struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;

	mtk_drm_debug_printk("try to rewite reg 0x%X = 0x%X\n", addr, value);

	for (idx = 0; idx < REC_SIZE; idx++) {
		if (reg_range[idx].reg_base == (addr & 0xfffff000)) {
			mtk_drm_debug_printk("write comp %s reg va base 0x%llx 0x%X reg 0x%X = 0x%X\n",
			reg_range[idx].name,
			reg_range[idx].reg,
			reg_range[idx].reg_base,
			addr, value);

			if (reg_range[idx].reg)
				writel(value, reg_range[idx].reg + (addr - reg_range[idx].reg_base));
			else
				mtk_drm_debug_printk("invalid parameter\n");
		}
	}
}

static void mtk_ovl_set_bg_color(unsigned id, unsigned clr)
{
	unsigned ovl_reg;

	if (id == 0) {
		ovl_reg = 0x14008000;
		mtk_ovl_layer_id = DDP_COMPONENT_OVL0;
	}
	else {
		ovl_reg = 0x1400A000;
		mtk_ovl_layer_id = DDP_COMPONENT_OVL1_2L;
	}

	mtk_drm_debug_printk("%s ovl_id %d ovl_reg 0x%X\n", __func__, id, ovl_reg);

	mtk_dsi_write_reg(ovl_reg + 0x28, clr);

	if (clr >= 1)
		mtk_dsi_write_reg(ovl_reg + 0x2c, 0);
	else
		mtk_dsi_write_reg(ovl_reg + 0x2c, 1);
}

static void mtk_ovl_set_reset(unsigned id)
{
	unsigned ovl_reg;

	if (id == 0) {
		ovl_reg = 0x14008000;
	}
	else {
		ovl_reg = 0x1400A000;
	}

	printk("%s ovl_id %d ovl_reg 0x%X\n", __func__, id, ovl_reg);

	mtk_dsi_write_reg(ovl_reg + 0x14, 1);
	mtk_dsi_write_reg(ovl_reg + 0x14, 0);
}

static int mtk_dsi_process_cmd(char *cmd)
{
	char *np, *opt;

	printk("dbg cmd: %s\n", cmd);
	opt = strsep(&cmd, " ");

	memset(read_buf, 0, BUF_SIZE);

	if (strncmp(opt, "regr:", 5) == 0) {
		char *p = (char *)opt + 5;
		unsigned long addr;

		if (kstrtoul(p, 16, &addr))
			goto errcode;

		if ((addr & 0x10010000) == 0x10010000)
			printk("mipitx Read register 0x%08lX: 0x%08X\n", addr, readl(ext_mipitx_regs + addr - 0x10010000));
		else
			goto errcode;
	} else if (strncmp(opt, "regw:", 5) == 0) {
		char *p = (char *)opt + 5;
		unsigned long addr, val;
		struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;

		np = strsep(&p, "=");
		if (kstrtoul(np, 16, &addr)) {
			printk("get addr %s fail\n", addr);
			goto errcode;
		}

		if (p == NULL) {
			printk("end is null\n");
			goto errcode;
		}

		np = strsep(&p, "=");
		if (kstrtoul(np, 16, &val)) {
			printk("get val %s fail\n", val);
			goto errcode;
		}

		mtk_drm_debug_printk("write 0x%X = 0x%X\n", addr, val);
		mtk_drm_dump_info(reg_range);

		if ((addr >> 16) == 0x1001) {
			printk("write mipitx 0x%X = 0x%X\n", addr, val);
			writel(val, ext_mipitx_regs + addr - 0x1001000);
		} else if ((addr & 0x14000000) == 0x14000000) {
			mtk_drm_debug_printk("write ddp 0x%X = 0x%X\n", addr, val);
			mtk_dsi_write_reg(addr, val);
		} else {
			printk("unspport addr\n");
			goto errcode;
		}
	} else if (strncmp(opt, "dsi_pt:", 7) == 0) {
		char *p = (char *)opt + 7;
		unsigned long enable, pattern;

		np = strsep(&p, ",");
		if (kstrtoul(np, 16, &enable)) {
			enable = 0;
			printk("get enable fail 0x%X", enable);
		}

		printk("dsi enable 0x%X pattern", enable);

		if (enable) {
			np = strsep(&p, ",");
			if (kstrtoul(np, 16, &pattern)) {
				pattern = 0xff0000;
				printk("get pattern fail 0x%X", pattern);
			}

			printk("dsi pattern 0x%X", pattern);

			mtk_dsi_write_reg(0x1400c178, pattern);
			mtk_dsi_write_reg(0x1400c17c, 0x200040);
		} else
			mtk_dsi_write_reg(0x1400c17c, 0x200000);

	} else if (strncmp(opt, "ovl_bg:", 7) == 0) {
		char *p = (char *)opt + 7;
		unsigned int ovl_id;
		unsigned int disable;

		DDP_STR_CONVERT(&p, &ovl_id, uint, goto errcode);
		DDP_STR_CONVERT(&p, &disable, uint, goto errcode);

		mtk_ovl_layer_disable = disable;

		mtk_drm_debug_printk("set ovl %d disable 0x%X\n", ovl_id, disable);

		mtk_ovl_set_bg_color(ovl_id, disable);

	} else if (strncmp(opt, "ovl_rst:", 8) == 0) {
		char *p = (char *)opt + 8;
		unsigned int ovl_id;

		DDP_STR_CONVERT(&p, &ovl_id, uint, goto errcode);

		printk("set ovl %d reset\n", ovl_id);

		mtk_ovl_set_reset(ovl_id);

	} else if (strncmp(opt, "color:", 6) == 0) {
		char *p = (char *)opt + 6;
		unsigned long enable;
		unsigned long pattern = 0x920701;
		unsigned int pattern_reg = 0x1400e420;
		unsigned int idx = 2;
		void __iomem *reg;

		struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;

		if (kstrtoul(p, 16, &enable)) {
			enable = 0;
			printk("get enable fail 0x%X", enable);
		}

		if (enable)
			pattern = 0x920701;
		else
			pattern = 0;

		reg = reg_range[idx].reg + (pattern_reg - reg_range[idx].reg_base);

		printk("color %s 0x%llx 0x%llx 0x%X\n",
		reg_range[idx].name,
		reg_range[idx].reg,
		reg,
		reg_range[idx].reg_base);

		printk("color pattern enable 0x%X pattern 0x%X\n", enable, pattern);

		mtk_dsi_write_reg(pattern_reg, pattern);

	} else if (strncmp(opt, "dither:", 7) == 0) {
		char *p = (char *)opt + 7;
		unsigned long enable;
		unsigned long pattern0 = 0x2;
		unsigned long pattern1 = 0xfff0001;
		unsigned long pattern2 = 0xfff0fff;
		unsigned int pattern_reg0 = 0x14012020;
		unsigned int pattern_reg1 = 0x14012120;
		unsigned int pattern_reg2 = 0x14012124;
		unsigned int idx = 6;
		void __iomem *reg;

		struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;

		if (kstrtoul(p, 16, &enable)) {
			enable = 0;
			printk("get enable fail 0x%X", enable);
		}

		if (enable)
			pattern0 = 2;
		else
			pattern0 = 1;

		reg = reg_range[idx].reg + (pattern_reg0 - reg_range[idx].reg_base);

		printk("color %s 0x%llx 0x%llx 0x%X\n",
		reg_range[idx].name,
		reg_range[idx].reg,
		reg,
		reg_range[idx].reg_base);

		printk("color pattern enable 0x%X pattern 0x%X\n", enable, pattern0);

		mtk_dsi_write_reg(pattern_reg0, pattern0);
		mtk_dsi_write_reg(pattern_reg1, pattern1);
		mtk_dsi_write_reg(pattern_reg2, pattern2);

	} else if (strncmp(opt, "dump_comp:", 10) == 0) {
		char *p = (char *)opt + 10;
		unsigned long comp_id = DDP_COMPONENT_CONFIG;
		char comp_name[8];
		unsigned long len = 0x100;
		unsigned long offset = 0x0;
		unsigned int idx = 0;

		np = strsep(&p, ",");
		sscanf(np, "%s", comp_name);

		np = strsep(&p, ",");
		if (kstrtoul(np, 16, &len)) {
			len = 0x100;
			printk("get len fail 0x%X", len);
		}

		np = strsep(&p, ",");
		if (kstrtoul(np, 16, &offset)) {
			len = 0x100;
			printk("get offset fail 0x%X", offset);
		}

		mtk_drm_debug_printk("dump comp_name %s len 0x%X offset 0x%X\n", comp_name,
		len, offset);

		for (idx = 0; idx < REC_SIZE; idx++) {
			if (!strcmp(comp_name,gdrm_disp_table[idx].name)) {
				comp_id = gdrm_disp_table[idx].comp_id;
				printk("find comp %s id %d\n",
				comp_name, comp_id);
			}
		}

		mtk_drm_debug_printk("dump comp_id %d len 0x%X offset 0x%X\n", comp_id,
		len, offset);

		mtk_drm_dump_comp_reg(comp_id, len, offset);

	} else {
		goto errcode;
	}

	return 0;

errcode:
	printk("opt %s cmd %s ", opt, cmd);
	printk("invalid dbg command\n");
	return -1;
}

static ssize_t mtk_dsi_debug_write(struct file *file, const char __user *ubuf,
				    size_t count, loff_t *ppos)
{
	char str_buf[64];
	size_t ret;

	ret = count;
	memset(str_buf, 0, sizeof(str_buf));

	if (count > sizeof(str_buf))
		count = sizeof(str_buf);

	if (copy_from_user(str_buf, ubuf, count))
		return -EFAULT;

	str_buf[count] = 0;

	mtk_dsi_process_cmd(str_buf);

	return ret;
}

static const struct file_operations mtk_dsi_debug_fops = {
	.read = mtk_dsi_debug_read,
	.write = mtk_dsi_debug_write,
	.open = mtk_dsi_debug_open,
};

int mtk_drm_dsi_debugfs_init(void)
{
	struct dentry *debugfs =
	    debugfs_create_file("mtk_dsi", S_IFREG | S_IRUGO |
				S_IWUSR | S_IWGRP, NULL, NULL,
				&mtk_dsi_debug_fops);

	if (IS_ERR(debugfs))
		return PTR_ERR(debugfs);

	return 0;
}

void mtk_drm_dsi_debugfs_exit(void)
{
}
