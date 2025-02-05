// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/fs.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/uaccess.h>
#include <linux/string.h>
#include <linux/slab.h>
#include <linux/io.h>
#include <linux/regmap.h>
#include <linux/file.h>

#if IS_ENABLED(CONFIG_DEBUG_FS)
#include <linux/debugfs.h>
#endif
#if IS_ENABLED(CONFIG_PROC_FS)
#include <linux/proc_fs.h>
#endif
#include "mtk_edp_debug.h"

#define	MTK_EDP_DEBUG_PROC_PATH		"/proc/mtk_edpdbg"
#define MTK_EDP_DEBUG_SYS_PATH		"/sys/kernel/debug/mtk_edpdbg"
#define	MAX_DEBUGFS_SIZE 512

struct mtk_edp_debug_info {
	char *name;
	uint8_t index;
};

enum mtk_edp_debug_index {
	eDP_DEBUG_HDCP      = 0,
	eDP_DEBUG_PHY       = 1,
	eDP_DEBUG_PATTERN   = 2,
	eDP_DEBUG_MAX
};

static struct mtk_edp_debug_info edp_info[eDP_DEBUG_MAX] = {
	{"hdcp", eDP_DEBUG_HDCP},
	{"phy", eDP_DEBUG_PHY},
	{"pattern", eDP_DEBUG_PATTERN},
};

enum mtk_edp_pattern_index {
	PATTERN_D10_2      = 0,
	PATTERN_CP2520       = 1,
	PATTERN_TPS3          = 2,
	PATTERN_TPS4	      = 3,
	eDP_PATTERN_MAX
};

static struct mtk_edp_debug_info pattern_info[eDP_PATTERN_MAX] = {
	{"d10.2", PATTERN_D10_2},
	{"cp2520", PATTERN_CP2520},
	{"tps3", PATTERN_TPS3},
	{"tps4", PATTERN_TPS4},
};

static const struct regmap_config edp_phyd_regmap_config = {
    .reg_bits = 32,
    .val_bits = 32,
    .reg_stride = 4,
};

static void __iomem *edp_base = NULL;
static struct regmap *edp_regmap;
static void __iomem *edp_mac_base = NULL;
static struct regmap *edp_mac_regmap;
static void __iomem *edp_intf0_base = NULL;
static struct regmap *edp_intf0_regmap;

static unsigned int mtk_edp_debug_reg_read(unsigned int reg_addr)
{
	unsigned int reg_value = 0;
	int ret = 0 ;

	eDPTXMSG("%s %x\n", __func__, reg_addr);
	if (reg_addr >= EDP_PHY_ADDRESS && reg_addr < EDP_PHY_ADDRESS + EDP_PHY_SIZE) {
		ret = regmap_read(edp_regmap, (reg_addr - EDP_PHY_ADDRESS), &reg_value);
	} else if (reg_addr >= VDO0_DP_INTF0_BASE && reg_addr < VDO0_DP_INTF0_BASE + VDO0_DP_INTF0_SIZE) {
		ret = regmap_read(edp_intf0_regmap, (reg_addr - VDO0_DP_INTF0_BASE), &reg_value);
	} else {
		pr_info("Failed reg addr 0x%x\n", reg_addr);
		return -EINVAL;
	}

	if (ret) {
		pr_info("Failed to read reg 0x%x %d\n", reg_addr, ret);
	}

	return reg_value;
}

static void mtk_edp_debug_reg_write(unsigned int reg_addr, unsigned int val)
{
	int ret = 0;
	eDPTXMSG("%s %x %x\n", __func__, reg_addr, val);
	if (reg_addr >= EDP_PHY_ADDRESS && reg_addr < EDP_PHY_ADDRESS + EDP_PHY_SIZE) {
		eDPTXMSG("%s %x %x\n", __func__, (reg_addr - EDP_PHY_ADDRESS), val);
		ret = regmap_write(edp_regmap, (reg_addr - EDP_PHY_ADDRESS), val);
	} else if (reg_addr >= VDO0_DP_INTF0_BASE && reg_addr < VDO0_DP_INTF0_BASE + VDO0_DP_INTF0_SIZE) {
		eDPTXMSG("%s %x %x\n", __func__, reg_addr - VDO0_DP_INTF0_BASE, val);
		ret = regmap_write(edp_intf0_regmap, (reg_addr - VDO0_DP_INTF0_BASE), val);
	} else {
		pr_info("Failed write addr 0x%x\n", reg_addr);
	}

	if (ret) {
		pr_info("Failed to write reg 0x%x %d\n", reg_addr, ret);
	}
}

static int set_lane_count(int lane_count) {
	switch (lane_count) {
		case 1:
			return 0x1 << 0;
		case 2:
			return 0x3 << 0;
		case 4:
			return 0xF << 0;
		default:
			pr_info("[eDPTX] Lane count set error\n");
			return -EINVAL;
	}
}

static uint32_t get_link_rate(int link_rate) {
	switch (link_rate) {
		case 1620:
			return BIT_RATE_RBR;
		case 2700:
			return BIT_RATE_HBR;
		case 5400:
			return BIT_RATE_HBR2;
		case 8100:
			pr_info("[eDPTX] Link rate set error\n");
			pr_info("[eDPTX] 8189 not support HDR3\n");
			return -EINVAL;
		default:
			pr_info("[eDPTX] Link rate set error\n");
			return -EINVAL;
	}
}

static uint8_t get_swing_level(int swing_level) {
	switch (swing_level) {
		case 0:
			return 0x0;
		case 1:
			return 0x1;
		case 2:
			return 0x2;
		case 3:
			return 0x3;
		default:
			pr_info("[eDPTX] Swing level set error\n");
			return -EINVAL;
	}
}

static uint8_t get_pre_emphasis(int pre_emphasis) {
	switch (pre_emphasis) {
		case 0:
			return 0x0;
		case 1:
			return 0x1;
		case 2:
			return 0x2;
		case 3:
			return 0x3;
		default:
			pr_info("[eDPTX] Pre-emphasis set error\n");
			return -EINVAL;
	}
}

static uint32_t get_pattern_type(int pattern_type) {
	switch (pattern_type) {
		case PATTERN_D10_2:
			return 0x10e4;
		case PATTERN_CP2520:
			return 0x1;
		case PATTERN_TPS3:
			return 0x40e4;
		case PATTERN_TPS4:
			return 0x80e4;
		default:
			pr_info("[eDPTX] Pattern type set error\n");
			return -EINVAL;
	}
}

static int mtk_edp_set_pattern_config(int ssc_enable, int pattern_type, int lane_count,
					int link_rate, int swing_level, int pre_emphasis)
{
	uint32_t val_lane_count = set_lane_count(lane_count);
	uint32_t val_link_rate = get_link_rate(link_rate);
	uint8_t val_swing_level = get_swing_level(swing_level);
	uint8_t val_pre_emphasis = get_pre_emphasis(pre_emphasis);
	uint32_t val_pattern_type = get_pattern_type(pattern_type);

	if (val_lane_count == -EINVAL || val_link_rate == -EINVAL ||
		val_swing_level == -EINVAL || val_pre_emphasis == -EINVAL ||
		val_pattern_type == -EINVAL) {
		return -EINVAL;
	}

	regmap_update_bits(edp_regmap, MTK_DP_PHY_DIG_TX_CTL_0, 0xF0, ((1 << lane_count) - 1) << 4);
	pr_info("bincai link rate=%x\n", val_link_rate);
	regmap_write(edp_regmap, MTK_DP_PHY_DIG_BIT_RATE, val_link_rate);

	pr_notice("[shuijing] lane=%d swing=%d val_swing_level=%d pre=%d pattern_type=%d val_pattern_type=0x%x \n",
		lane_count, swing_level, val_swing_level, val_pre_emphasis, pattern_type, val_pattern_type);
	if (lane_count >= 1) {
		pr_notice("[shuijing]1 lane=%d swing=%d pre=%d  \n", lane_count, val_swing_level, val_pre_emphasis);

		regmap_update_bits(edp_regmap, PHYD_DIG_LAN0_OFFSET + MTK_DRIVING_FORCE, 0x6, val_swing_level << 1);
		regmap_update_bits(edp_regmap, PHYD_DIG_LAN0_OFFSET + MTK_DRIVING_FORCE, 0x60, val_pre_emphasis << 5);
		regmap_update_bits(edp_regmap, PHYD_DIG_LAN0_OFFSET + MTK_DRIVING_FORCE, 0x11, 0x11);
		if (lane_count >= 2) {
			pr_notice("[shuijing]2 lane=%d swing=%d pre=%d  \n", lane_count, val_swing_level, val_pre_emphasis);

			regmap_update_bits(edp_regmap, PHYD_DIG_LAN1_OFFSET + MTK_DRIVING_FORCE, 0x6, val_swing_level << 1);
			regmap_update_bits(edp_regmap, PHYD_DIG_LAN1_OFFSET + MTK_DRIVING_FORCE, 0x60, val_pre_emphasis << 5);
			regmap_update_bits(edp_regmap, PHYD_DIG_LAN1_OFFSET + MTK_DRIVING_FORCE, 0x11, 0x11);
			if (lane_count == 4) {
				pr_notice("[shuijing]3 lane=%d swing=%d pre=%d  \n", lane_count, val_swing_level, val_pre_emphasis);

				regmap_update_bits(edp_regmap, PHYD_DIG_LAN2_OFFSET + MTK_DRIVING_FORCE, 0x6, val_swing_level << 1);
				regmap_update_bits(edp_regmap, PHYD_DIG_LAN2_OFFSET + MTK_DRIVING_FORCE, 0x60, val_pre_emphasis << 5);
				regmap_update_bits(edp_regmap, PHYD_DIG_LAN3_OFFSET + MTK_DRIVING_FORCE, 0x6, val_swing_level << 1);
				regmap_update_bits(edp_regmap, PHYD_DIG_LAN3_OFFSET + MTK_DRIVING_FORCE, 0x60, val_pre_emphasis << 5);
				regmap_update_bits(edp_regmap, PHYD_DIG_LAN2_OFFSET + MTK_DRIVING_FORCE, 0x11, 0x11);
				regmap_update_bits(edp_regmap, PHYD_DIG_LAN3_OFFSET + MTK_DRIVING_FORCE, 0x11, 0x11);
			}	
		}
	}

	/* SSC */
		regmap_update_bits(edp_regmap, MTK_DP_PHY_DIG_PLL_CTL_1,
						   TPLL_SSC_EN, ssc_enable ? 0 : TPLL_SSC_EN);
	pr_notice("[bincai] pattern_type=%d %x\n", pattern_type,val_pattern_type);

	switch (pattern_type) {
			case PATTERN_D10_2:
				pr_notice("[shuijing]PATTERN_D10_2 pattern_type=%d  \n", pattern_type);
				regmap_write(edp_mac_regmap, MTK_eDP_TRANS_P0_3478, 0);
				regmap_write(edp_mac_regmap, MTK_eDP_TRANS_P0_3440, 0);
				regmap_update_bits(edp_mac_regmap, MTK_eDP_TRANS_4P_3580, 0xf <<8, 0 << 8);
				regmap_write(edp_mac_regmap, MTK_eDP_TRANS_P0_3400, val_pattern_type);
				break;
			case PATTERN_CP2520:
				pr_notice("[shuijing]PATTERN_CP2520 pattern_type=%d  \n", pattern_type);
				regmap_write(edp_mac_regmap, MTK_eDP_TRANS_P0_3400, 0xe4);
				regmap_write(edp_mac_regmap, MTK_eDP_TRANS_P0_3440, val_lane_count);
				regmap_write(edp_mac_regmap, MTK_eDP_TRANS_P0_3478, val_pattern_type);
				break;
			case PATTERN_TPS3:
				pr_notice("[shuijing]PATTERN_TPS3 pattern_type=%d  \n", pattern_type);
				regmap_write(edp_mac_regmap, MTK_eDP_TRANS_P0_3478, 0);
				regmap_write(edp_mac_regmap, MTK_eDP_TRANS_P0_3440, 0);
				regmap_write(edp_mac_regmap, MTK_eDP_TRANS_P0_3400, val_pattern_type);
				break;
			case PATTERN_TPS4:
				pr_notice("[shuijing]PATTERN_TPS4 pattern_type=%d  \n", pattern_type);
				regmap_write(edp_mac_regmap, MTK_eDP_TRANS_P0_3478, 0);
				regmap_write(edp_mac_regmap, MTK_eDP_TRANS_P0_3440, 0);
				regmap_write(edp_mac_regmap, MTK_eDP_TRANS_P0_3400, val_pattern_type);
				break;
			default:
				pr_info("[eDPTX] Pattern type set error\n");
				break;
	}

	return 0;
}


#if IS_ENABLED(CONFIG_DEBUG_FS)
static struct dentry *mtkedp_dbgfs;
#endif
#if IS_ENABLED(CONFIG_PROC_FS)
static struct proc_dir_entry *mtkedp_procfs;
#endif
static uint8_t g_dbgIndex = eDP_DEBUG_MAX;

static void mtk_edp_debug_pattern_process(const char *opt) {
	uint8_t i = 0;
	uint8_t ret = 0;
	uint8_t ssc_enable = 0;
	uint32_t pattern_type = 0;
	uint8_t lane_count = 0;
	uint32_t link_rate = 0;
	uint8_t swing_level = 0;
	uint8_t pre_emphasis = 0;
	char *token, *key, *p_rest, *rest;

	rest = kstrdup(opt, GFP_KERNEL);
	if (!rest) {
		eDPTXERR("Memory allocation failed for rest\n");
		return;
	}

	p_rest = rest;
	eDPTXMSG("%s\n", rest);
	token = strsep(&rest, " ");
	if (!token || !rest) {
		eDPTXERR("test pattern_type Invalid1\n");
		goto err;
	}

	key = strsep(&token, ":");
	if (key == NULL || token == NULL) {
		eDPTXERR("test pattern_type Invalid2\n");
		goto err;
	}

	if (strncasecmp(key, "pattern_type", 12)) {
		eDPTXERR("test pattern_type Invalid 3\n");
		goto err;
	}

	for (i = 0; i < eDP_PATTERN_MAX; i++) {
		if (!strncasecmp(token, pattern_info[i].name, strlen(pattern_info[i].name))) {
			pattern_type = pattern_info[i].index;
			break;
		}
	}

	while ((token = strsep(&rest, " "))) {
		uint32_t value;
		char *key_tmp = strsep(&token, ":");
		char *value_str = token;

		if (key_tmp == NULL || value_str == NULL) {
			pr_info("Invalid option format\n");
			goto err;
		}

		value = (uint32_t)simple_strtoul(value_str, NULL, 10);
		if (!strncasecmp(key_tmp, "ssc_enable", 10))
			ssc_enable = value;
		else if (!strncasecmp(key_tmp, "lane_count", 10))
			lane_count = value;
		else if (!strncasecmp(key_tmp, "link_rate", 9))
			link_rate = value;
		else if (!strncasecmp(key_tmp, "swing_level", 11))
			swing_level = value;
		else if (!strncasecmp(key_tmp, "pre_emphasis", 12))
			pre_emphasis = value;

		if (!rest)
			break;
	}

	ret = mtk_edp_set_pattern_config(ssc_enable, pattern_type, lane_count,
										link_rate, swing_level, pre_emphasis);
	if (ret)
		eDPTXERR("Set pattern config fail, ret=%d\n", ret);

	kfree(p_rest);
	return;
err:
	kfree(p_rest);
	return;
}

extern void mtk_edp_aux_read_test(u32 count);
static void mtk_edp_process_dbg_opt(const char *opt) {
	int i = 0;
	char *rest, *token, *key, *ptemp;

	pr_notice("[eDPTX] shuijing debugfs %s\n", __func__);

	rest = kstrdup(opt, GFP_KERNEL);
	if (!rest) {
		eDPTXERR("Memory allocation failed for rest\n");
		return;
	}

	ptemp = rest;
	token = strsep(&rest, " ");
	if (token == NULL || rest == NULL) {
		eDPTXERR("opt Invalid: no token found\n");
		goto err;
	}
	pr_notice("[eDPTX] shuijing 1 %s\n", __func__);

	if (!strncasecmp(token, "reg_write", 9)) {
		unsigned int reg, val;
		pr_notice("[eDPTX] shuijing 2 %s\n", __func__);
		if (sscanf(rest, "%x %x", &reg, &val)!= 2) {
			eDPTXERR("Invalid reg_write format\n");
			goto err;
		}
		mtk_edp_debug_reg_write(reg, val);
	} else if (!strncasecmp(token, "reg_read", 8)) {
		unsigned int reg_addr;
		unsigned int data;
		pr_notice("[eDPTX] shuijing 3 %s\n", __func__);
		if (sscanf(rest, "%x", &reg_addr)!= 1) {
			eDPTXERR("Invalid reg_read format\n");
			goto err;
		}
		data = mtk_edp_debug_reg_read(reg_addr);
		pr_info("[eDPTX] reg_add:%x value:%x\n", reg_addr, data);
	} else if (!strncasecmp(token, "aux_read", 8)) {
		u32 count;

		pr_notice("[eDPTX] shuijing aux_read %s\n", __func__);
		if (sscanf(rest, "%x", &count) != 1) {
			eDPTXERR("Invalid aux_read count\n");
			goto err;
		}
		mtk_edp_aux_read_test(count);
	} else {
	pr_notice("[eDPTX] shuijing 4 %s\n", __func__);
		key = strsep(&token, ":");
		if (key) {
			if (!strncasecmp(key, "test", 4)) {
				for (i = 0; i < eDP_DEBUG_MAX; i++) {
					if (!strncasecmp(token, edp_info[i].name, strlen(edp_info[i].name))) {
						g_dbgIndex = edp_info[i].index;
						break;
					}
				}

				switch (g_dbgIndex) {
					case eDP_DEBUG_HDCP:
						break;
					case eDP_DEBUG_PHY:
						break;
					case eDP_DEBUG_PATTERN:
						mtk_edp_debug_pattern_process(rest);
						break;
					default:
						eDPTXERR("Invalid debug index %d\n", g_dbgIndex);
						break;
				}
			}
		} else {
			eDPTXERR(" opt Invalid: key doesn't match 'keywords'\n");
			goto err;
		}
	}

	kfree(ptemp);
	return;

err:
	kfree(ptemp);
}

static int mtk_edp_debug_open(struct inode *inode, struct file *file)
{
	file->private_data = inode->i_private;

	return 0;
}

static ssize_t mtk_edp_debug_read(struct file *file, char __user *ubuf,
	size_t count, loff_t *ppos)
{
	int ret = 0;
	char *buffer;

	eDPTXMSG("%s\n", __func__);
	buffer = kmalloc(PAGE_SIZE/8, GFP_KERNEL);
	if (!buffer)
        return -ENOMEM;

	kfree(buffer);
	return ret;
}

static ssize_t mtk_edp_debug_write(struct file *file, const char __user *ubuf,
	size_t count, loff_t *ppos)
{
	size_t ret;
	char cmd_buffer[MAX_DEBUGFS_SIZE];
	char *cmd = cmd_buffer;

	ret = count;
	if (count > MAX_DEBUGFS_SIZE)
		count = MAX_DEBUGFS_SIZE;

	if (copy_from_user(cmd_buffer, ubuf, count) != 0ULL)
		return -EFAULT;

	cmd_buffer[count] = '\0';

	eDPTXMSG("mtkedp_dbg cmd is  %s\n", cmd_buffer);
	mtk_edp_process_dbg_opt(cmd);

	return count;
}

static const struct file_operations edp_debug_fops = {
	.read = mtk_edp_debug_read,
	.write = mtk_edp_debug_write,
	.open = mtk_edp_debug_open,
};

static const struct proc_ops edp_debug_proc_fops = {
	.proc_read = mtk_edp_debug_read,
	.proc_write = mtk_edp_debug_write,
	.proc_open = mtk_edp_debug_open,
};

int  mtk_edp_debugfs_init(void)
{
	eDPTXMSG("%s\n", __func__);
	pr_notice("[eDPTX] shuijing debugfs %s\n", __func__);

	edp_base = ioremap(EDP_PHY_ADDRESS, EDP_PHY_SIZE);
	if (!edp_base) {
		pr_info("[eDPTX] Failed to ioremap memory eDP\n");
		return -EIO;
	}

	edp_mac_base = ioremap(EDP_MAC_ADDRESS, EDP_MAC_SIZE);
	if (!edp_mac_base) {
		pr_info("[eDPTX] Failed to ioremap memory eDP MAC\n");
		return -EIO;
	}

	edp_intf0_base = ioremap(VDO0_DP_INTF0_BASE, VDO0_DP_INTF0_SIZE);
	if (!edp_intf0_base) {
		pr_info("[eDPTX] Failed to ioremap memory DP_INTF\n");
		return -EIO;
	}

	edp_regmap = regmap_init_mmio(NULL, edp_base, &edp_phyd_regmap_config);
	if (IS_ERR(edp_regmap)) {
		iounmap(edp_base);
		return PTR_ERR(edp_regmap);
	}

	edp_mac_regmap = regmap_init_mmio(NULL, edp_mac_base, &edp_phyd_regmap_config);
	if (IS_ERR(edp_mac_regmap)) {
		iounmap(edp_mac_base);
		return PTR_ERR(edp_mac_regmap);
	}

	edp_intf0_regmap = regmap_init_mmio(NULL, edp_intf0_base, &edp_phyd_regmap_config);
	if (IS_ERR(edp_intf0_regmap)) {
		iounmap(edp_intf0_base);
		return PTR_ERR(edp_intf0_regmap);
	}

#if IS_ENABLED(CONFIG_DEBUG_FS)
	mtkedp_dbgfs = debugfs_create_file("mtk_edpdbg", 0640,
		NULL, NULL, &edp_debug_fops);
	if (! mtkedp_dbgfs)
		return -ENOMEM;
#endif
#if IS_ENABLED(CONFIG_PROC_FS)
	mtkedp_procfs = proc_create("mtk_edpdbg", 0640, NULL,
		&edp_debug_proc_fops);
	if (!mtkedp_procfs)
		return -ENOMEM;
#endif

	return 0;
}

void  mtk_edp_debugfs_deinit(void)
{
	eDPTXMSG("%s\n", __func__);
#if IS_ENABLED(CONFIG_DEBUG_FS)
	debugfs_remove(mtkedp_dbgfs);
	mtkedp_dbgfs = NULL;
#endif
#if IS_ENABLED(CONFIG_PROC_FS)
	if (mtkedp_procfs) {
		proc_remove(mtkedp_procfs);
		mtkedp_procfs = NULL;
	}
#endif

	regmap_exit(edp_regmap);
	iounmap(edp_base);
	regmap_exit(edp_mac_regmap);
	iounmap(edp_mac_base);
	regmap_exit(edp_intf0_regmap);
	iounmap(edp_intf0_base);
}

