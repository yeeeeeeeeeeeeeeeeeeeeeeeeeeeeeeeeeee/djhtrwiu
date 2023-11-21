// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#include <linux/debugfs.h>
#include <linux/fs.h>
#include <linux/io.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/uaccess.h>

#include "apu-pwr.h"

#define DEBUG_MAX_ARGS_NUM	5
#define TURBO_BOOST_VAL		100

static struct dentry *apu_power_debugfs;

static const char * const pll_name[] = {
	"PLL_CONN",
	"PLL_RV33",
	"PLL_VPU",
	"PLL_MDLA"
};
static const char * const buck_name[] = {
	"BUCK_VAPU",
	"BUCK_VSRAM",
	"BUCK_VCORE"
};
static const char * const cluster_name[] = {
	"ACX0",
	"RCX"
};

static void limit_opp_to_all_devices(struct apu_power *apupwr, int opp)
{
	int c_id, d_id;

	for (c_id = 0 ; c_id < CLUSTER_NUM ; c_id++)
		for (d_id = 0 ; d_id < DEVICE_NUM ; d_id++)
			apu_power_limit_opp(apupwr, opp, opp, opp, opp,
					    OPP_LIMIT_DEBUG);
}

static void plat_dump_boost_mapping(struct seq_file *s,
				    enum dvfs_device_id dvfs_dev_id)
{
	struct apu_power *apupwr = (struct apu_power *)s->private;
	struct tiny_dvfs_opp_tbl *opp_tbl = apupwr->opp_tbl;
	int i, begin, end;
	enum apu_clksrc_id apu_clksrc_id;
	int delta = 0;
	int *step = NULL;
	int opp_min_idx = 0;
	static const char * const dev_name[] = {"VPU", "DLA"};

	if (!opp_tbl || !opp_tbl->tbl_size)
		return;

	switch (dvfs_dev_id) {
	case DVFS_DEV_VPU:
		apu_clksrc_id = PLL_VPU;
		break;
	case DVFS_DEV_DLA:
		apu_clksrc_id = PLL_DLA;
		break;
	default:
		return;
	}

	step = kzalloc(sizeof(int)*opp_tbl->tbl_size, GFP_KERNEL);
	if (!step)
		return;

	opp_min_idx = opp_tbl->tbl_size - 1;
	delta = opp_tbl->opp[0].pll_freq[apu_clksrc_id] -
			opp_tbl->opp[opp_min_idx].pll_freq[apu_clksrc_id];
	if (delta <= 0)
		delta = 1;

	for (i = 0; i <= opp_min_idx; i++) {
		step[i] = opp_tbl->opp[i].pll_freq[apu_clksrc_id] -
			  opp_tbl->opp[opp_min_idx].pll_freq[apu_clksrc_id];
		if (step[i] > delta)
			step[i] = delta;
	}

	for (i = 0; i <= opp_min_idx; i++)
		step[i] = (step[i] * 100 / delta);

	seq_printf(s, "devfs dev %s\n", dev_name[dvfs_dev_id]);
	for (i = 0, begin = TURBO_BOOST_VAL; i < opp_min_idx + 1; i++) {
		end = step[i];
		if (begin <= end)
			begin = end;
		seq_printf(s, "opp%d : boost %d ~ %d (%d)\n",
					i, begin, end, step[i]);
		begin = step[i] - 1;
	}

	kfree(step);
}

static int apu_power_show_opp_tbl(struct seq_file *s, void *unused)
{
	struct apu_power *apupwr = (struct apu_power *)s->private;
	struct tiny_dvfs_opp_tbl *opp_tbl = apupwr->opp_tbl;
	int size, i, j;

	if (!opp_tbl)
		return -EINVAL;

	size = opp_tbl->tbl_size;

	/* first line */
	seq_printf(s, "\n| # | %s |", buck_name[0]);
	for (i = 0 ; i < PLL_NUM ; i++)
		seq_printf(s, " %s |", pll_name[i]);
	seq_puts(s, "\n");

	for (i = 0 ; i < size ; i++) {
		seq_printf(s, "| %d |   %d  |", i, opp_tbl->opp[i].vapu);

		for (j = 0 ; j < PLL_NUM ; j++)
			seq_printf(s, "  %07d |", opp_tbl->opp[i].pll_freq[j]);
		seq_puts(s, "\n");
	}

	seq_puts(s, "\n");
	for (i = DVFS_DEV_VPU; i < DVFS_DEV_NUM; i++)
		plat_dump_boost_mapping(s, i);
	seq_puts(s, "\n");

	return 0;
}

static int apu_power_show_curr_status(struct seq_file *s, void *unused)
{
	struct apu_power *apupwr = (struct apu_power *)s->private;
	struct apu_power_curr_info info;
	struct rpc_status_dump cluster_dump[CLUSTER_NUM + 1];
	int i;

	memset(&cluster_dump, 0, sizeof(struct rpc_status_dump));
	memcpy(&info, &apupwr->curr_info, sizeof(struct apu_power_curr_info));

	seq_puts(s, "\n");

	for (i = 0 ; i < PLL_NUM ; i++) {
		seq_printf(s, "%s: opp %d , %d(kHz)\n",
			   pll_name[i],
			   info.pll_opp[i],
			   info.pll_freq[i]);
	}

	for (i = 0 ; i < BUCK_NUM ; i++) {
		seq_printf(s, "%s: opp %d , %d(mV)\n",
			   buck_name[i],
			   info.buck_opp[i],
			   info.buck_volt[i]);
	}

	/* ACX */
	for (i = 0 ; i < CLUSTER_NUM ; i++) {
		apu_power_dump_rpc_status(apupwr, i, &cluster_dump[i]);
		seq_printf(s, "%s: rpc_status 0x%08x , conn_cg 0x%08x\n",
			   cluster_name[i],
			   cluster_dump[i].rpc_reg_status,
			   cluster_dump[i].conn_reg_status);
	}

	/* RCX */
	apu_power_dump_rpc_status(apupwr, RCX, &cluster_dump[CLUSTER_NUM]);
	seq_printf(s,
		   "%s: rpc_status 0x%08x , conn_cg 0x%08x vcore_cg 0x%08x\n",
		   cluster_name[CLUSTER_NUM],
		   cluster_dump[CLUSTER_NUM].rpc_reg_status,
		   cluster_dump[CLUSTER_NUM].conn_reg_status,
		   cluster_dump[CLUSTER_NUM].vcore_reg_status);
	seq_puts(s, "\n");

	return 0;
}

static int apu_power_dbg_set_parameter(struct apu_power *apupwr,
				       int param, int argc, int *args)
{
	int ret = 0, i;
	struct device *dev = apupwr->dev;
	struct apupwr_rpmsg_data rpmsg_data;

	for (i = 0 ; i < argc ; i++) {
		if (args[i] < -1 || args[i] >= INT_MAX) {
			dev_dbg(dev, "%s: invalid args[%d]=%d\n",
				__func__, i, args[i]);
			return -EINVAL;
		}
	}

	memset(&rpmsg_data, 0, sizeof(struct apupwr_rpmsg_data));

	switch (param) {
	case APUPWR_DBG_DEV_CTL:
		ret = (argc == 3) ? 0 : -EINVAL;
		if (ret)
			goto err_param_num;

		rpmsg_data.cmd = APUPWR_DEV_CTL;
		rpmsg_data.data0 = args[0]; /* cluster_id */
		rpmsg_data.data1 = args[1]; /* device_id */
		rpmsg_data.data2 = args[2]; /* pwr on/off */
		apu_power_tx_send(apupwr, &rpmsg_data, 100);
		break;
	case APUPWR_DBG_DEV_SET_OPP:
		ret = (argc == 3) ? 0 : -EINVAL;
				if (ret)
			goto err_param_num;

		rpmsg_data.cmd = APUPWR_DEV_SET_OPP;
		rpmsg_data.data0 = args[0]; /* cluster_id */
		rpmsg_data.data1 = args[1]; /* device_id */
		rpmsg_data.data2 = args[2]; /* opp */
		apu_power_tx_send(apupwr, &rpmsg_data, 100);
		break;
	case APUPWR_DBG_DVFS_DEBUG:
		ret = (argc == 1) ? 0 : -EINVAL;
		if (ret)
			goto err_param_num;

		limit_opp_to_all_devices(apupwr, args[0]);
		break;
	case APUPWR_DBG_DUMP_OPP_TBL:
		ret = (argc == 1) ? 0 : -EINVAL;
		if (ret)
			goto err_param_num;

		rpmsg_data.cmd = APUPWR_DUMP_OPP_TBL;
		rpmsg_data.data0 = args[0]; /* pseudo data */
		apu_power_tx_send(apupwr, &rpmsg_data, 100);
		break;
	case APUPWR_DBG_CURR_STATUS:
		ret = (argc == 1) ? 0 : -EINVAL;
		if (ret)
			goto err_param_num;

		rpmsg_data.cmd = APUPWR_CURR_STATUS;
		rpmsg_data.data0 = args[0]; /* pseudo data */
		apu_power_tx_send(apupwr, &rpmsg_data, 100);
		break;
	case APUPWR_DBG_PROFILING:
		ret = (argc == 2) ? 0 : -EINVAL;
		if (ret)
			goto err_param_num;

		rpmsg_data.cmd = APUPWR_PWR_PROFILING;
		/* 0:clean, 1:result, 2:allow bit, 3:allow bitmask */
		rpmsg_data.data0 = args[0];
		/* value of allow bit/bitmask */
		rpmsg_data.data1 = args[1]; /* allow bitmask */
		apu_power_tx_send(apupwr, &rpmsg_data, 100);
		break;
	case APUPWR_DBG_DPIDLE_SKIP:
		ret = (argc == 1) ? 0 : -EINVAL;
		if (ret)
			goto err_param_num;

		rpmsg_data.cmd = APUPWR_DPIDLE_SKIP;
		rpmsg_data.data0 = args[0]; /* 0: disable 1: enable */
		apu_power_tx_send(apupwr, &rpmsg_data, 100);
		break;
	default:
		dev_dbg(dev, "%s: unsupport pwr param(%d)\n", __func__, param);
		ret = -EINVAL;
		break;
	}

	return ret;
err_param_num:
	dev_dbg(dev, "%s: invalid param num(%d)\n", __func__, argc);
	return ret;
}

static int apu_power_dbg_show(struct seq_file *s, void *unused)
{
	struct apu_power *apupwr = (struct apu_power *)s->private;
	int ret = 0;
	int args[1] = {0};
	enum apupwr_rpmsg_cmd cmd = get_curr_rpmsg_cmd(apupwr);

	switch (cmd) {
	case APUPWR_DUMP_OPP_TBL:
		apu_power_dbg_set_parameter(apupwr,
					    APUPWR_DBG_DUMP_OPP_TBL, 1, args);
		ret = apu_power_show_opp_tbl(s, unused);
		break;
	case APUPWR_CURR_STATUS:
		apu_power_dbg_set_parameter(apupwr,
					    APUPWR_DBG_CURR_STATUS, 1, args);
		ret = apu_power_show_curr_status(s, unused);
		break;
	default:
		break;
	}

	return ret;
}

static int apu_power_dbg_open(struct inode *inode, struct file *file)
{
	return single_open(file, apu_power_dbg_show, inode->i_private);
}

static ssize_t apu_power_dbg_write(struct file *flip,
				   const char __user *buffer,
				   size_t count, loff_t *f_pos)
{
	struct apu_power *apupwr = file_inode(flip)->i_private;
	char *tmp, *token, *cursor;
	int ret, i, param;
	unsigned int args[DEBUG_MAX_ARGS_NUM];

	tmp = kzalloc(count + 1, GFP_KERNEL);
	if (!tmp)
		return -ENOMEM;

	ret = copy_from_user(tmp, buffer, count);
	if (ret) {
		dev_err(apupwr->dev, "copy_from_user failed, ret=%d\n", ret);
		goto out;
	}

	tmp[count] = '\0';
	cursor = tmp;

	/* parse a command */
	token = strsep(&cursor, " ");
	if (!strcmp(token, "device_ctl"))
		param = APUPWR_DBG_DEV_CTL;
	else if (!strcmp(token, "device_set_opp"))
		param = APUPWR_DBG_DEV_SET_OPP;
	else if (!strcmp(token, "dvfs_debug"))
		param = APUPWR_DBG_DVFS_DEBUG;
	else if (!strcmp(token, "dump_opp_tbl"))
		param = APUPWR_DBG_DUMP_OPP_TBL;
	else if (!strcmp(token, "curr_status"))
		param = APUPWR_DBG_CURR_STATUS;
	else if (!strcmp(token, "pwr_profiling"))
		param = APUPWR_DBG_PROFILING;
	else if (!strcmp(token, "dpidle_skip"))
		param = APUPWR_DBG_DPIDLE_SKIP;
	else {
		ret = -EINVAL;
		dev_err(apupwr->dev, "no power param[%s]!\n", token);
		goto out;
	}

	/* parse arguments */
	for (i = 0;
	     i < DEBUG_MAX_ARGS_NUM && (token = strsep(&cursor, " ")); i++) {
		ret = kstrtoint(token, 10, &args[i]);
		if (ret) {
			dev_err(apupwr->dev, "fail to parse args[%d]\n", i);
			goto out;
		}
	}

	apu_power_dbg_set_parameter(apupwr, param, i, args);
	ret = count;
out:
	kfree(tmp);
	return ret;
}

static const struct file_operations aputop_dbg_fops = {
	.open = apu_power_dbg_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
	.write = apu_power_dbg_write,
};

void apu_power_debugfs_init(struct device *dev)
{
	struct apu_power *apupwr = dev_get_drvdata(dev);

	apupwr->dbg_root = NULL;
	apu_power_debugfs = debugfs_create_dir("apu_power",
					       apupwr->dbg_root);
	if (IS_ERR_OR_NULL(apu_power_debugfs)) {
		dev_err(apupwr->dev, "failed to create debug dir.\n");
		apu_power_debugfs = NULL;
	}

	debugfs_create_file("power", (0644),
			    apu_power_debugfs, apupwr, &aputop_dbg_fops);
}

void apu_power_debugfs_exit(void)
{
	debugfs_remove_recursive(apu_power_debugfs);
}
