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

static int mtk_dsi_debug_open(struct inode *inode, struct file *file)
{
	file->private_data = inode->i_private;
	return 0;
}

static ssize_t mtk_dsi_debug_read(struct file *file, char __user *ubuf,
				   size_t count, loff_t *ppos)
{
	return simple_read_from_buffer(ubuf, count, ppos, HELP_INFO_DSI,
				       strlen(HELP_INFO_DSI));
}

extern void __iomem *ext_mipitx_regs;
extern void __iomem *ext_dsi_regs;
extern void __iomem *ext_config_regs;

struct mtk_drm_debugfs_table {
        int comp_id;
        char name[8];
        void __iomem *reg;
        unsigned int reg_base;
};

#define REC_SIZE 10
struct mtk_drm_debugfs_table gdrm_disp_table[REC_SIZE] = {
        { DDP_COMPONENT_OVL0, "OVL0 ", },
        { DDP_COMPONENT_COLOR0, "COLOR0 ", },
        { DDP_COMPONENT_CCORR, "CCORR0 ",  },
        { DDP_COMPONENT_AAL, "AAL0 ", },
        { DDP_COMPONENT_GAMMA, "GAMMA0 ",  },
        { DDP_COMPONENT_DITHER, "DITHER0 ",  },
        { DDP_COMPONENT_RDMA0, "RDMA0 ",  },
        { DDP_COMPONENT_CONFIG, "CONFIG ", },
        { DDP_COMPONENT_MUTEX, "MUTEX ",  },
        {-1,},
};

void mtk_drm_dump_info(struct mtk_drm_debugfs_table *reg_range)
{
        unsigned int idx;
        for (idx = 0; idx < REC_SIZE; idx++) {
                if (reg_range[idx].comp_id != -1)
                        printk("comp %02d %8s reg 0x%p 0x%X",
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
                        printk("init %d %s reg 0x%p 0x%X",
                                reg_range[idx].comp_id,
                                reg_range[idx].name,
                                reg_range[idx].reg,
                                reg_range[idx].reg_base);
                }
        }
}


void mtk_drm_debugfs_init(struct mtk_drm_private *priv)
{
        unsigned int idx;
        unsigned int idy;
        enum mtk_ddp_comp_id comp_id;
        const enum mtk_ddp_comp_id *path = priv->data->main_path;
        unsigned int path_len = priv->data->main_len;
        struct mtk_drm_debugfs_table *reg_range = gdrm_disp_table;
        struct resource res;
        void __iomem *reg;
        unsigned int reg_base;

        for (idx = 0; idx < path_len; idx++) {
                if (path[idx] == DDP_COMPONENT_PWM0
                        || path[idx] == DDP_COMPONENT_PWM1)
                        break;
                comp_id = path[idx];

                for (idy = 0; idy < REC_SIZE; idy++) {
                        if (comp_id == reg_range[idy].comp_id) {
                                reg_range[idy].reg = priv->ddp_comp[comp_id]->regs;
                                reg_range[idy].reg_base = priv->ddp_comp[comp_id]->regs_base;
                        }
                }
        }

        mtk_drm_debugfs_init_table(DDP_COMPONENT_CONFIG,
                priv->config_regs, priv->config_regs_base);

        reg = of_iomap(priv->mutex_node, 0);
        of_address_to_resource(priv->mutex_node, 0, &res);
        reg_base = res.start;
        mtk_drm_debugfs_init_table(DDP_COMPONENT_MUTEX,
                reg, reg_base);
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

        for (idx = 0; idx < REC_SIZE; idx++) {
                if (comp_id == reg_range[idx].comp_id)  {
                        addr = reg_range[idx].reg_base;
                        regs_base = reg_range[idx].reg;

                        printk("dump comp %d %s len 0x%X",
                                comp_id,
                                reg_range[idx].name, len);

                        for (idy = 0; idy < len; idy += 0x10) {
                                printk("0x%08lX | 0x%08X 0x%08X 0x%08X 0x%08X",
                                addr + idy,
                                readl(regs_base + offset + idy),
                                readl(regs_base + offset + idy + 0x4),
                                readl(regs_base + offset + idy + 0x8),
                                readl(regs_base + offset + idy + 0xc));
                        }
                }
        }
}


static void mtk_dsi_dump_reg(unsigned long addr,
                             void __iomem *regs_base,
                             unsigned int len)
{
        unsigned int idx = 0;

        printk("dsi dump reg: addr 0x%p 0x%p 0x%08X len %X",
                (void *)addr, regs_base, readl(regs_base), len);
        printk("regs_base 0x%p 0x%p 0x%p 0x%p",
                regs_base,
                regs_base + 0x4,
                regs_base + 0x8,
                regs_base + 0xC);
        for (idx = 0; idx < len; idx += 0x10) {
                printk("0x%08lX | 0x%08X 0x%08X 0x%08X 0x%08X", addr + idx,
                        readl(regs_base + idx),
                        readl(regs_base + idx + 0x4),
                        readl(regs_base + idx + 0x8),
                        readl(regs_base + idx + 0xc));
        }
}

static int mtk_dsi_process_cmd(char *cmd)
{
	char *np, *opt;

	printk("dbg cmd: %s\n", cmd);
	opt = strsep(&cmd, " ");

        if (strncmp(opt, "regr:", 5) == 0) {
		char *p = (char *)opt + 5;
		unsigned long addr;
                unsigned long len = 0x100;

		if (kstrtoul(p, 16, &addr))
			goto errcode;

		if ((addr & 0x10010000) == 0x10010000)
			printk("mipitx Read register 0x%08lX: 0x%08X\n", addr, readl(ext_mipitx_regs + addr - 0x10010000));
		else if ((addr & 0x1400c000) == 0x1400c000) {
			printk("dsi Read register 0x%08lX: 0x%08X\n", addr, readl(ext_dsi_regs + addr - 0x1400c000));
                        mtk_dsi_dump_reg(addr, (ext_dsi_regs + addr - 0x1400c000), len);
                }
		else if ((addr & 0x14000000) == 0x14000000) {
			printk("mmsys Read register 0x%08lX: 0x%08X\n", addr, readl(ext_config_regs + addr - 0x14000000));
			printk("mmsys base 0x%p 0x%p\n", ext_config_regs, (ext_config_regs + addr - 0x14000000));
                        mtk_dsi_dump_reg(addr, (ext_config_regs + addr - 0x14000000), len);
                }
		else
			goto errcode;
	} else if (strncmp(opt, "regw:", 5) == 0) {
		char *p = (char *)opt + 5;
		unsigned long addr, val;

		np = strsep(&p, "=");
		if (kstrtoul(np, 16, &addr))
			goto errcode;

		if (p == NULL)
			goto errcode;

		np = strsep(&p, "=");
		if (kstrtoul(np, 16, &val))
			goto errcode;

		if ((addr & 0x10010000) == 0x10010000)
			writel(val, ext_mipitx_regs + addr - 0x1001000);
		else if ((addr & 0x1400c000) == 0x1400c000)
			writel(val, ext_dsi_regs + addr - 0x1400c000);
		else if ((addr & 0x14000000) == 0x14000000)
			writel(val, ext_config_regs + addr - 0x14000000);
		else
			goto errcode;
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

                        writel(pattern, ext_dsi_regs + 0x178);
                        writel(0x200040, ext_dsi_regs + 0x17c);
                } else
                        writel(0x200000, ext_dsi_regs + 0x17c);

	} else if (strncmp(opt, "dump_comp:", 10) == 0) {
		char *p = (char *)opt + 10;
		unsigned long comp_id;
		unsigned long len = 0x100;
		unsigned long offset = 0x0;

                np = strsep(&p, ",");
                if (kstrtoul(np, 10, &comp_id)) {
                        printk("get comp_id fail 0x%X", comp_id);
			goto errcode;
                 }

                if (comp_id >= DDP_COMPONENT_ID_MAX) {
                        printk("comp_id %d error", comp_id);
                        goto errcode;
                }

                if (p == NULL)
                        printk("use default len 0x%X ", len);

		np = strsep(&p, ",");
		if (kstrtoul(np, 16, &len)) {
                        len = 0x100;
                        printk("get default len 0x%X ", len);
                }

                if (p == NULL)
                        printk("use default offset 0x%X ", offset);

                np = strsep(&p, ",");
                if (kstrtoul(np, 16, &offset)){
                        offset = 0x0;
                        printk("get default offset 0x%X ", offset);
                }

                printk("dump comp_id %d len 0x%X offset 0x%X ", comp_id,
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
