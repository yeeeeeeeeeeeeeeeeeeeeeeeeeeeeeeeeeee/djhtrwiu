/*
 * Copyright (c) 2020 MediaTek Inc.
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
#include <drm/drmP.h>
#include <linux/debugfs.h>
#include <linux/fs.h>
#include <linux/of_address.h>
#include <linux/of_device.h>
#include <linux/uaccess.h>
#include <video/videomode.h>
#include "mtk_drm_ddp_comp.h"
#include "mtk_drm_debug.h"

#define BUF_SIZE 4096
#define MAX_BUF 50

#define MTK_DRM_DBG_CHK_PTR(ptr, msg)			\
	if (unlikely(!ptr)) {				\
		mtk_drm_err("invalid %s %d\n", msg, __LINE__);	\
		return;					\
	}

#define INIT_TABLE(_name, _reg_pa, _dump_reg, _dump_size, _pipe) {	\
	.name = _name,				\
	.reg_pa = _reg_pa,			\
	.dump_reg = _dump_reg,			\
	.dump_size = _dump_size,		\
	.pipe = _pipe,				\
}

#define INIT_REG(_offset, _name) {	\
	.offset = _offset,		\
	.name = _name,			\
}

#ifndef DDP_STR_CONVERT
#define DDP_STR_CONVERT(p, val, base, action)			\
do {								\
	int ret = 0;						\
	const char *tmp;					\
	tmp = strsep(p, ",");					\
	if (tmp == NULL)					\
		break;						\
	if (strcmp(#base, "int") == 0)				\
		ret = kstrtoint(tmp, 0, (int *)val);		\
	else if (strcmp(#base, "uint") == 0)			\
		ret = kstrtouint(tmp, 0, (u32 *)val);	\
	else if (strcmp(#base, "ul") == 0)			\
		ret = kstrtoul(tmp, 0, (unsigned long *)val);	\
	if (ret != 0) {						\
		pr_info("[ERROR] strtoul return error: %d\n"	\
			"  file : %s, line : %d\n",		\
			ret, __FILE__, __LINE__);		\
		action;						\
	}							\
} while (0)
#endif

struct mtk_drm_dbg_reg_def {
	u32 offset;
	const char *name;
};

struct mtk_drm_dbg_table {
	const char *name;
	void __iomem *reg_va;
	struct mtk_drm_dbg_reg_def *dump_reg;
	u32 dump_size;
	u32 reg_pa;
	u32 pipe;
};

struct mtk_drm_dbg_data {
	struct mtk_drm_dbg_table *table;
	struct platform_device *pdev;
	u32 size;
};

char read_buf[BUF_SIZE];
u32 mtk_ovl_bg_clr_enable;

u32 drm_dbg_buf_idx;
u32 drm_dbg_dump_frame_idx;
char drm_dbg_dump_folder_name[100] = "/tmp/disp";
u32 drm_dbg_dump_frame_enable;
struct mtk_drm_dbg_buf_info drm_dbg_buf[MAX_BUF];

static char STR_HELP[] =
	"\n"
	"USAGE\n"
	"        echo [ACTION]... > mtkdrm\n"
	"\n"
	"ACTION\n"
	"\n"
	"        dump:\n"
	"             dump all hw registers\n"
	"\n"
	"        regw:addr=val\n"
	"             write hw register\n"
	"\n"
	"        regr:addr\n"
	"             read hw register\n";

struct mtk_drm_dbg_table mt8183_dbg_table[] = {
	INIT_TABLE("mmsys", 0x14000000, NULL, 0, (BIT(0) | BIT(1))),
	INIT_TABLE("disp_ovl0", 0x14008000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_ovl0_2l", 0x14009000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_ovl1_2l", 0x1400a000, NULL, 0, BIT(1)),
	INIT_TABLE("disp_rdma0", 0x1400b000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_rdma1", 0x1400c000, NULL, 0, BIT(1)),
	INIT_TABLE("disp_color0", 0x1400e000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_ccorr0", 0x1400f000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_aal0", 0x14010000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_gamma0", 0x14011000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_dither0", 0X14012000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_dsi0", 0x14014000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_dpi0", 0x14015000, NULL, 0, BIT(1)),
	INIT_TABLE("disp_mutex", 0x14016000, NULL, 0, (BIT(0) | BIT(1))),
};

struct mtk_drm_dbg_data mt8183_dbg_data = {
	.table = mt8183_dbg_table,
	.size = ARRAY_SIZE(mt8183_dbg_table),
};

struct mtk_drm_dbg_data *dbg_data;

static void mtk_drm_dbg_dump_info(void)
{
	struct mtk_drm_dbg_data *data = dbg_data;
	struct mtk_drm_dbg_table *table;
	u32 i;

	MTK_DRM_DBG_CHK_PTR(data, "data");

	table = data->table;

	for (i = 0; i < data->size; i++) {
		if (table[i].reg_va != NULL)
			mtk_drm_dbg("i %2d %16s reg 0x%p 0x%X\n",
				i,
				table[i].name,
				table[i].reg_va,
				table[i].reg_pa);
	}
}

static void mtk_drm_dbg_dump_comp_reg(struct mtk_drm_dbg_table *comp,
				      u32 len,
				      u32 offset)
{
	u32 i;
	u32 reg_pa;
	void __iomem *reg_va;

	MTK_DRM_DBG_CHK_PTR(comp, "comp");

	reg_va = comp->reg_va;
	reg_pa = comp->reg_pa;

	mtk_drm_dbg("dump comp %s len 0x%X offset 0x%X\n",
		    comp->name, len, offset);

	for (i = 0; i < len; i += 0x10) {
		mtk_drm_dbg("0x%08lX | 0x%08X 0x%08X 0x%08X 0x%08X\n",
			    reg_pa + i + offset,
			    readl(reg_va + offset + i),
			    readl(reg_va + offset + i + 0x4),
			    readl(reg_va + offset + i + 0x8),
			    readl(reg_va + offset + i + 0xc));
	}
}

static void mtk_drm_dbg_dump_comp(struct mtk_drm_dbg_table *comp)
{
	u32 i;
	u32 value;
	void __iomem *base = comp->reg_va;

	mtk_drm_dbg("=== %s Status size %d ===\n", comp->name, comp->dump_size);

	for (i = 0; i < comp->dump_size; i++) {
		value = readl(base + comp->dump_reg[i].offset);
		mtk_drm_dbg("%s: 0x%08x\n", comp->dump_reg[i].name, value);
	}
}

static struct mtk_drm_dbg_table *mtk_drm_dbg_find_comp(char *name)
{
	struct mtk_drm_dbg_data *data = dbg_data;
	struct mtk_drm_dbg_table *table = data->table;
	u32 size = data->size;
	u32 i;

	for (i = 0; i < size; i++) {
		if (!strcmp(name, table[i].name))
			return &table[i];
	}

	mtk_drm_err("can not find out comp %s\n", name);

	return 0;
}

static struct mtk_drm_dbg_table *mtk_drm_dbg_find_comp_with_pa(u32 addr)
{
	struct mtk_drm_dbg_data *data = dbg_data;
	struct mtk_drm_dbg_table *table = data->table;
	u32 size = data->size;
	u32 i;

	for (i = 0; i < size; i++) {
		if (table[i].reg_pa == (addr & 0xfffff000))
			return &table[i];
	}

	mtk_drm_err("can not find out comp with addr 0x%x\n", addr);

	return 0;
}

static int mtk_drm_dbg_open(struct inode *inode, struct file *file)
{
	file->private_data = inode->i_private;
	return 0;
}

static u32 mtk_drm_dbg_read_reg(u32 addr)
{
	u32 value = 0;
	u32 offset;
	struct mtk_drm_dbg_table *table;

	table = mtk_drm_dbg_find_comp_with_pa(addr);
	if (!table || !table->reg_va)
		return value;

	offset = addr - table->reg_pa;

	value = readl(table->reg_va + offset);

	mtk_drm_dbg(
		"read comp %s 0x%X = 0x%X done\n",
		table->name,
		addr,
		value);

	return value;
}

static void mtk_drm_dbg_write_reg(u32 addr, u32 value)
{
	struct mtk_drm_dbg_table *table;
	u32 offset;
	u32 org_val;

	table = mtk_drm_dbg_find_comp_with_pa(addr);
	if (!table || !table->reg_va)
		return;

	offset = addr - table->reg_pa;

	org_val = readl(table->reg_va + offset);

	writel(value, table->reg_va + offset);

	mtk_drm_dbg("write comp %s 0x%X = 0x%X -> 0x%X(0x%X) done\n",
		table->name,
		addr,
		org_val,
		value,
		readl(table->reg_va + offset));
}

static void mtk_drm_dbg_enable_dsi_pattern(u32 enable, u32 pattern)
{
	struct mtk_drm_dbg_table *table;
	u32 reg_pa;
	u32 val = 0x200040;
	u32 pat_val_offset = 0x178;
	u32 pat_en_offset = 0x17c;

	table = mtk_drm_dbg_find_comp("disp_dsi0");
	if (!table || !table->reg_va)
		return;

	mtk_drm_dbg("enable %d pattern 0x%x\n", enable, pattern);

	reg_pa = table->reg_pa;

	mtk_drm_dbg_write_reg(reg_pa + pat_val_offset, pattern);

	if (!enable)
		val = 0x200000;
	mtk_drm_dbg_write_reg(reg_pa + pat_en_offset, val);
}

static void mtk_drm_dbg_ovl_reset(u32 id)
{
	u32 reg_pa;
	u32 reset_offset = 0x14;
	struct mtk_drm_dbg_table *table;
	char *name;

	if (id == 0)
		name = "disp_ovl0";
	else if (id == 1)
		name = "disp_ovl0_2l";
	else
		name = "disp_ovl1_2l";

	table = mtk_drm_dbg_find_comp(name);
	if (!table || !table->reg_va)
		return;

	reg_pa = table->reg_pa;

	mtk_drm_dbg("reset ovl %s\n", name);

	mtk_drm_dbg_write_reg(reg_pa + reset_offset, 1);
	mtk_drm_dbg_write_reg(reg_pa + reset_offset, 0);
}

static void mtk_drm_dbg_set_ovl_bg_clr(u32 clr)
{
	struct mtk_drm_dbg_table *table;
	u32 reg_pa;
	u32 pat_val_offset = 0x28;
	u32 layer_en_offset = 0x2c;

	table = mtk_drm_dbg_find_comp("disp_ovl0");
	if (!table || !table->reg_va)
		return;

	reg_pa = table->reg_pa;

	mtk_drm_dbg("set bg clr 0x%X\n", clr);

	mtk_drm_dbg_write_reg(reg_pa + pat_val_offset, clr);

	if (clr >= 1)
		mtk_ovl_bg_clr_enable = 1;
	else
		mtk_ovl_bg_clr_enable = 0;

	mtk_drm_dbg_write_reg(reg_pa + layer_en_offset, !mtk_ovl_bg_clr_enable);

	mtk_drm_dbg_ovl_reset(0);
}

static struct mtk_drm_dbg_buf_info *mtk_drm_dbg_find_buf_with(dma_addr_t dma_addr)
{
	u32 idx;
	struct mtk_drm_dbg_buf_info *buf_info = NULL;

	for (idx = 0; idx <= MAX_BUF; idx++) {
		buf_info = &drm_dbg_buf[idx];

		if (buf_info->dma_addr == dma_addr)
			break;
	}

	return buf_info;
}

static void mtk_drm_dbg_dump_buf_info(void)
{
	u32 idx;
	struct mtk_drm_dbg_buf_info *buf_info = NULL;

	for (idx = 0; idx <= MAX_BUF; idx++) {
		buf_info = &drm_dbg_buf[idx];

		if (buf_info->kvaddr) {
			mtk_drm_dbg("find %d buf cookie 0x%px dma_addr 0x%x size %zu\n",
				    idx, buf_info->kvaddr, buf_info->dma_addr,
				    buf_info->size);
		}
	}
}

ssize_t mtk_drm_dbg_write_file(char *file_name, char *buff, uint32_t len)
{
	mm_segment_t fs;
	struct file *fp = NULL;
	ssize_t file_size;
	int ret;

	fs = get_fs();
	set_fs(KERNEL_DS);
	fp = filp_open(file_name,
		O_RDWR | O_CREAT | O_TRUNC, 0644);

	if (IS_ERR(fp)) {
		mtk_drm_err("open file %s fail %p \n", file_name, fp);
		set_fs(fs);
		return 0;
	}

	/* write data */
	file_size = vfs_write(fp, buff, len, &fp->f_pos);

	ret = filp_close(fp, NULL);

	set_fs(fs);

	return file_size;
}

static void mtk_drm_dbg_dump_cur_frame(void)
{
	struct mtk_drm_dbg_table *table;
	struct mtk_drm_dbg_buf_info *buf_info;
	u32 cur_addr;
	u32 addr_offset = 0xf40;

	table = mtk_drm_dbg_find_comp("disp_ovl0");
	if (!table || !table->reg_va)
		return;

	cur_addr = readl(table->reg_va + addr_offset);

	mtk_drm_dbg_dump_buf_info();

	mtk_drm_dbg("cur frame addr 0x%X\n", cur_addr);

	buf_info = mtk_drm_dbg_find_buf_with((dma_addr_t)cur_addr);
	if (buf_info) {
		mtk_drm_dbg_write_file("/tmp/disp/cur_frame.bin", buf_info->kvaddr, buf_info->size);
	}
}

static int mtk_drm_dbg_process_cmd(char *cmd)
{
	char *np, *opt;

	printk("dbg cmd: %s\n", cmd);
	opt = strsep(&cmd, " ");

	memset(read_buf, 0, BUF_SIZE);

	if (strncmp(opt, "regr:", 5) == 0) {
		char *p = (char *)opt + 5;
		u32 addr = 0;

		DDP_STR_CONVERT(&p, &addr, uint, goto errcode);

		mtk_drm_dbg_read_reg(addr);
	} else if (strncmp(opt, "regw:", 5) == 0) {
		char *p = (char *)opt + 5;
		u32 addr = 0, val = 0;

		DDP_STR_CONVERT(&p, &addr, uint, goto errcode);

		DDP_STR_CONVERT(&p, &val, uint, goto errcode);

		mtk_drm_dbg_write_reg(addr, val);
	} else if (strncmp(opt, "dump_comp:", 10) == 0) {
		char *p = (char *)opt + 10;
		char name[16];
		u32 len = 0x100;
		u32 offset = 0x0;
		struct mtk_drm_dbg_table *comp;

		np = strsep(&p, ",");
		sscanf(np, "%s", name);

		DDP_STR_CONVERT(&p, &len, uint, goto errcode);

		DDP_STR_CONVERT(&p, &offset, uint, goto errcode);

		comp = mtk_drm_dbg_find_comp(name);

		mtk_drm_dbg_dump_comp_reg(comp, len, offset);

	} else if (strncmp(opt, "dump_path:", 10) == 0) {
		char *p = (char *)opt + 10;
		u32 pipe = 0;

		DDP_STR_CONVERT(&p, &pipe, uint, goto errcode);

		mtk_drm_dbg_dump_path(pipe);

	} else if (strncmp(opt, "dump_frame:", 11) == 0) {
		char *p = (char *)opt + 11;
		u32 dump_frame = 0;

		DDP_STR_CONVERT(&p, &dump_frame, uint, goto errcode);

		mtk_drm_dbg_dump_cur_frame();

	} else if (strncmp(opt, "dump_disp:", 10) == 0) {
		char *p = (char *)opt + 10;
		u32 dump_frame_enable = 0;

		DDP_STR_CONVERT(&p, &dump_frame_enable, uint, goto errcode);

		drm_dbg_dump_frame_enable = dump_frame_enable;
		if (dump_frame_enable) {
			np = strsep(&p, ",");
			if (np) {
				char udisc_name[16];
				sscanf(np, "%s", udisc_name);
				snprintf(drm_dbg_dump_folder_name, 100, "/media/removable/%s/disp", udisc_name);
			}

			mtk_drm_dbg("dump folder name %s\n", drm_dbg_dump_folder_name);
		}

		drm_dbg_dump_frame_idx = 0;

		mtk_drm_dbg("set dump frame enable %d\n", dump_frame_enable);

	} else if (strncmp(opt, "dsi_pt:", 7) == 0) {
		char *p = (char *)opt + 7;
		u32 enable = 0, pattern = 0;

		DDP_STR_CONVERT(&p, &enable, uint, goto errcode);

		if (enable)
			DDP_STR_CONVERT(&p, &pattern, uint, goto errcode);

		mtk_drm_dbg_enable_dsi_pattern(enable, pattern);

	} else if (strncmp(opt, "ovl_bg:", 7) == 0) {
		char *p = (char *)opt + 7;
		u32 clr = 0;

		DDP_STR_CONVERT(&p, &clr, uint, goto errcode);

		mtk_drm_dbg_set_ovl_bg_clr(clr);

	} else {
		goto errcode;
	}

	return 0;

errcode:
	printk("opt %s cmd %s ", opt, cmd);
	printk("invalid dbg command %s\n", STR_HELP);
	return -1;
}

static ssize_t mtk_drm_dbg_write(struct file *file, const char __user *ubuf,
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

	mtk_drm_dbg_process_cmd(str_buf);

	return ret;
}

static const struct file_operations mtk_drm_dbg_fops = {
	.write = mtk_drm_dbg_write,
	.open = mtk_drm_dbg_open,
};

static void mtk_drm_dbg_create_node(void)
{
	struct dentry *dbgfs =
	    debugfs_create_file("mtkdrm", S_IFREG | S_IRUGO |
				S_IWUSR | S_IWGRP, NULL, NULL,
				&mtk_drm_dbg_fops);

	if (IS_ERR(dbgfs))
		return;

	return;
}

void mtk_drm_dbg_dump_path(u32 pipe)
{
	struct mtk_drm_dbg_data *data = dbg_data;
	struct mtk_drm_dbg_table *table;
	struct mtk_drm_dbg_table *comp;
	u32 i;

	MTK_DRM_DBG_CHK_PTR(data, "data");

	table = data->table;
	MTK_DRM_DBG_CHK_PTR(table, "table");

	mtk_drm_dbg("pipe %d %d\n", pipe, data->size);

	mtk_drm_dbg_dump_info();

	mtk_drm_dbg_dump_comp_reg(&table[0], 0x040, 0x100);
	mtk_drm_dbg_dump_comp_reg(&table[0], 0x040, 0x100);
	mtk_drm_dbg_dump_comp_reg(&table[0], 0x040, 0x800);
	mtk_drm_dbg_dump_comp_reg(&table[0], 0x040, 0x800);

	for (i = 0; i < data->size; i++) {
		comp = &table[i];
		if (!(comp->pipe & (1 << pipe)))
			continue;

		mtk_drm_dbg_dump_comp_reg(comp, 0x100, 0x000);
		mtk_drm_dbg_dump_comp_reg(comp, 0x100, 0x000);
		mtk_drm_dbg_dump_comp(comp);
	}

	mtk_drm_dbg("done!\n");
}

void mtk_drm_dbg_init_table(void)
{
	u32 idx;
	struct mtk_drm_dbg_data *data = dbg_data;
	struct mtk_drm_dbg_table *table;
	struct mtk_drm_dbg_table *comp;

	table = data->table;

	for (idx = 0; idx < data->size; idx++) {
		comp = &table[idx];

		comp->reg_va = ioremap(comp->reg_pa, PAGE_SIZE);
	}

}

void mtk_drm_dbg_init(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;

	mtk_drm_dbg("%s\n", __func__);

	mtk_drm_dbg("dev %s node 0x%px parent %s node 0x%px\n",
		    dev_name(dev),
		    dev->of_node,
		    dev_name(dev->parent),
		    dev->parent->of_node);

	dbg_data = &mt8183_dbg_data;

	mtk_drm_dbg_init_table();

	mtk_drm_dbg_create_node();

	mtk_drm_dbg_dump_info();
}

void mtk_drm_dbg_record_buf_info(void *kvaddr, dma_addr_t dma_addr, size_t size)
{
	u32 idx;
	struct mtk_drm_dbg_buf_info *buf_info;

	for (idx = 0; idx <= MAX_BUF; idx++) {
		buf_info = &drm_dbg_buf[idx];

		if (buf_info->kvaddr == NULL) {
			buf_info->kvaddr = kvaddr;
			buf_info->dma_addr = dma_addr;
			buf_info->size = size;

			mtk_drm_dbg("cookie 0x%px dma_addr 0x%x size %zu record %d buf\n",
				    kvaddr, &dma_addr,
				    size, idx);

			drm_dbg_buf_idx++;
			break;
		}
	}

	if (idx >= MAX_BUF)
		mtk_drm_dbg("record overflow %d\n", idx);
}

void mtk_drm_dbg_remove_buf_info(void *kvaddr, dma_addr_t dma_addr)
{
	u32 idx;
	struct mtk_drm_dbg_buf_info *buf_info;

	for (idx = 0; idx <= MAX_BUF; idx++) {
		buf_info = &drm_dbg_buf[idx];

		if (buf_info->kvaddr == kvaddr &&
		    buf_info->dma_addr == dma_addr) {
			buf_info->kvaddr = NULL;
			buf_info->dma_addr = 0;
			buf_info->size = 0;

			mtk_drm_dbg("cookie 0x%px dma_addr 0x%x remove %d buf\n",
				    kvaddr, &dma_addr, idx);

			drm_dbg_buf_idx--;
			break;
		}
	}

	if (idx >= MAX_BUF)
		mtk_drm_dbg("record overflow %d\n", idx);
}

void mtk_drm_dbg_dump_frame(dma_addr_t cur_addr)
{
	struct mtk_drm_dbg_buf_info *buf_info;

	if (!drm_dbg_dump_frame_enable)
		return;

	buf_info = mtk_drm_dbg_find_buf_with(cur_addr);
	if (buf_info) {
		char file_name[100];
		u32 frame_idx = drm_dbg_dump_frame_idx++;
		ssize_t frame_size;

		snprintf(file_name, 100, "%s/frame_%08d.bin",
			 drm_dbg_dump_folder_name, frame_idx);

		frame_size = mtk_drm_dbg_write_file(file_name, buf_info->kvaddr, buf_info->size);

		if (frame_size < buf_info->size) {
			/* drm_dbg_dump_frame_idx = 0; */
			mtk_drm_dbg("disc is full, write frame from 1st one again\n");
		} else {
			mtk_drm_dbg("write frame %s cookie %px addr 0x%x size %zu %zu\n",
			    file_name, buf_info->kvaddr, &buf_info->dma_addr,
			    buf_info->size, frame_size);
		}
	}
}
