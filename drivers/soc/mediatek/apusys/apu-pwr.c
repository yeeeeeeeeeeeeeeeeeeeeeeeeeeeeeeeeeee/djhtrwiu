// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#include <linux/device.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>
#include <linux/soc/mediatek/mtk_apu_secure.h>

#include "apu-pwr.h"

#define USER_MAX_OPP_VAL	0    /* fastest speed user can specify */
#define VAPU_DEF_VOLT		(opp_tbl->opp[0].vapu)
#define VSRAM_CON_SAFE_VOLT	750000
#define VSRAM_CON_SAFE_VOLT_H	800000
#define VSRAM_DEF_VOLT	((VAPU_DEF_VOLT > VSRAM_CON_SAFE_VOLT) ? \
			 VSRAM_CON_SAFE_VOLT_H : VSRAM_CON_SAFE_VOLT)

struct plat_cfg_data {
	uint8_t aging_flag: 4,
		hw_id: 4;
	uint8_t fix_volt;
	uint16_t freq[4];
};

struct drv_cfg_data {
	int8_t log_level;
	int8_t dvfs_debounce;    /* debounce unit: ms */
	int8_t disable_hw_meter; /* 1: disable hw meter read volt/freq */
};

/* reg_name need to 1-1 mapping DTS's name */
static const char * const reg_name[APUPW_MAX_REGS] = {
	"sys_spm", "apu_rcx", "apu_vcore", "apu_md32_mbox",
	"apu_rpc", "apu_pcu", "apu_ao_ctl", "apu_pll", "apu_acc",
	"apu_are0", "apu_are1", "apu_are2",
	"apu_acx0", "apu_acx0_rpc_lite",
};
static struct platform_device *this_pdev;
static int apu_power_func_sel;

static int check_pwr_data(struct apu_power *apupwr)
{
	if (!apupwr->plat_data) {
		dev_err(apupwr->dev, "%s: no platform data\n", __func__);
		return -ENODEV;
	}
	return 0;
}

static uint32_t apusys_pwr_smc_call(struct device *dev, uint32_t smc_id,
				    uint32_t a2)
{
	struct arm_smccc_res res;

	arm_smccc_smc(MTK_SIP_APUSYS_CONTROL, smc_id,
			a2, 0, 0, 0, 0, 0, &res);
	if (((int) res.a0) < 0)
		dev_info(dev, "%s: smc call %d return error(%ld)\n",
				__func__,
				smc_id, res.a0);
	return res.a0;
}

static void apu_power_limit_opp_with_type(struct apu_power *apupwr,
			     		  struct aputop_func_param aputop,
			     		  enum apu_opp_limit_type type)
{
	int vpu_max, vpu_min, dla_max, dla_min;

	vpu_max = aputop.param1;
	vpu_min = aputop.param2;
	dla_max = aputop.param3;
	dla_min = aputop.param4;

	apu_power_limit_opp(apupwr, vpu_max, vpu_min, dla_max, dla_min, type);
}

static void apu_power_dump_res(struct device *dev)
{
	struct apu_power *apupwr = dev_get_drvdata(dev);
	int vapu = 0, vapu_en = 0;
	int vsram = 0, vsram_en = 0;
	struct regulator *vapu_reg_id = apupwr->vapu_reg_id;
	struct regulator *vsram_reg_id = apupwr->vsram_reg_id;

	if (vapu_reg_id) {
		vapu = regulator_get_voltage(vapu_reg_id);
		vapu_en = regulator_is_enabled(vapu_reg_id);
	}

	if (vsram_reg_id) {
		vsram = regulator_get_voltage(vsram_reg_id);
		vsram_en = regulator_is_enabled(vsram_reg_id);
	}

	dev_info(dev, "%s vapu:%u(en:%d) vsram:%u(en:%d)\n",
		 __func__, vapu, vapu_en, vsram, vsram_en);

	apu_power_dump_rpc_status(apupwr, RCX, NULL);
	apu_power_dump_rpc_status(apupwr, ACX0, NULL);
}

static int apu_power_init_opp_table(struct device *dev)
{
	static const char * const pll_name[] = {"PLL_CONN", "PLL_RV33",
						"PLL_VPU", "PLL_DLA"};
	static const char * const buck_name[] = {"BUCK_VAPU",
						 "BUCK_VSRAM",
						 "BUCK_VCORE"};
	struct apu_power *apupwr = dev_get_drvdata(dev);
	struct tiny_dvfs_opp_tbl *opp_tbl = apupwr->opp_tbl;
	struct of_phandle_iterator it;
	struct device_node *np, *child_np;
	int i, j;
	int ret = 0;
	int opp_num = 0, opp_idx = 0, pll_idx = 0;
	int volt = 0;
	uint64_t freq = 0;
	char buf[128] = {0};

	of_for_each_phandle(&it, ret, dev->of_node, "operating-points-v2",
			    NULL, 0) {
		np = of_node_get(it.node);
		if (!np) {
			dev_dbg(dev, "%s: failed to get apu opp tbl\n",
				__func__);
			return -EINVAL;
		}

		if (!opp_tbl) {
			opp_num = of_get_child_count(np);
			opp_tbl = devm_kzalloc(dev, sizeof(*opp_tbl) +
				  opp_num * sizeof(struct tiny_dvfs_opp_entry),
				  GFP_KERNEL);
			if (!opp_tbl)
				return -ENOMEM;

			opp_tbl->tbl_size = opp_num;
			apupwr->opp_tbl = opp_tbl;
		}

		opp_idx = 0;
		do {
			child_np = of_get_next_available_child(np, child_np);
			if (!child_np)
				continue;

			of_property_read_u64(child_np, "opp-hz", &freq);
			of_property_read_u32(child_np, "opp-microvolt",
						&volt);

			if (opp_tbl->opp[opp_idx].vapu == 0) {
				opp_tbl->opp[opp_idx].vapu = volt;
			} else if (opp_tbl->opp[opp_idx].vapu < volt) {
				dev_info(dev, "%s: opp[%d] volt mismatch (%d, %d)\n",
					 __func__, opp_idx,
					 opp_tbl->opp[opp_idx].vapu,
					 volt);
			}

			do_div(freq, 1000); /* HZ to KHZ */
			opp_tbl->opp[opp_idx].pll_freq[pll_idx] = \
				(uint32_t)freq;

			dev_info(dev, "%s: opp[%d] pll[%d] freq = %lld\n",
				 __func__, opp_idx, pll_idx, freq);

			opp_idx++;
		} while (child_np);

		pll_idx++;
		of_node_put(np);
	}

	if (!opp_tbl)
		return 0;

	/* first line */
	ret = sprintf(buf, "| # | %s |", buck_name[0]);
	if (ret < 0)
		dev_dbg(dev, "%s: snprintf fail\n", __func__);

	for (i = 0; i < PLL_NUM; i++) {
		ret = sprintf(buf + strlen(buf), " %s |", pll_name[i]);
		if (ret < 0)
			dev_dbg(dev, "%s: snprintf fail\n", __func__);
	}
	pr_info("%s\n", buf);

	for (i = 0; i < opp_tbl->tbl_size; i++) {
		buf[0] = 0;
		ret = sprintf(buf + strlen(buf),
			"| %d |   %d  |", i, opp_tbl->opp[i].vapu);
		if (ret < 0)
			dev_dbg(dev, "%s: snprintf fail\n", __func__);

		for (j = 0; j < PLL_NUM; j++) {
			ret = sprintf(buf + strlen(buf),
				"  %07d |", opp_tbl->opp[i].pll_freq[j]);
			if (ret < 0)
				dev_dbg(dev, "%s: snprintf fail\n", __func__);
		}

		pr_info("%s\n", buf);
	}

	return 0;
}

static int apu_power_memmap_init(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct apu_power *apupwr = dev_get_drvdata(dev);
	struct resource *res;
	int idx;

	for (idx = 0; idx < APUPW_MAX_REGS; idx++) {
		/*
		 * devm_platform_ioremap_resource() can't be used here due to
		 * other apu drivers are using same registers.
		 */
		res = platform_get_resource_byname(pdev,
						   IORESOURCE_MEM,
						   reg_name[idx]);
		if (!res) {
			dev_err(dev, "%s: get resource \"%s\" fail\n",
				__func__, reg_name[idx]);
			return -ENXIO;
		}

		apupwr->phy_addr[idx] = res->start;
		apupwr->regs[idx] = devm_ioremap(dev, res->start,
						 resource_size(res));
		if (!apupwr->regs[idx]) {
			dev_err(dev, "%s: failed to ioremap resource \"%s\"\n",
				__func__, reg_name[idx]);
			return -ENOMEM;
		}

		dev_dbg(dev, "%s: ioremap %s (0x%llx) to 0x%p\n",
			__func__,
			reg_name[idx], res->start, apupwr->regs[idx]);
	}
	return 0;
}

static int apu_power_regul_init(struct device *dev)
{
	struct apu_power *apupwr = dev_get_drvdata(dev);
	struct tiny_dvfs_opp_tbl *opp_tbl = apupwr->opp_tbl;
	int ret = 0;

	apupwr->vapu_reg_id = devm_regulator_get_optional(dev, "vapu");
	if (IS_ERR(apupwr->vapu_reg_id)) {
		ret = PTR_ERR(apupwr->vapu_reg_id);
		if (ret != -EPROBE_DEFER)
			dev_err(dev, "%s: failed to get vapu regulator\n",
				__func__);
		return ret;
	}

	apupwr->vsram_reg_id = devm_regulator_get_optional(dev, "vsram");
	if (IS_ERR(apupwr->vsram_reg_id)) {
		ret = PTR_ERR(apupwr->vsram_reg_id);
		if (ret != -EPROBE_DEFER)
			dev_err(dev, "%s: failed to get vsram regulator\n",
				__func__);
		return ret;
	}

	/* set vsram/vapu to default voltage */
	regulator_set_voltage(apupwr->vsram_reg_id,
			      VSRAM_DEF_VOLT, VSRAM_DEF_VOLT);
	regulator_set_voltage(apupwr->vapu_reg_id,
			      VAPU_DEF_VOLT, VAPU_DEF_VOLT);
	return ret;
}

static void apu_power_register_init(struct device *dev)
{
	struct apu_power *apupwr = dev_get_drvdata(dev);
	struct tiny_dvfs_opp_tbl *opp_tbl = apupwr->opp_tbl;
	struct plat_cfg_data plat_cfg;
	uint32_t reg_data, reg_offset;
	int i;

	memset(&plat_cfg, 0, sizeof(plat_cfg));

	/* get plat cfg */
	for (i = 0; i < PLL_NUM; i++)
		plat_cfg.freq[i] = opp_tbl->opp[0].pll_freq[i] / 1000;

	for (i = 1; i < opp_tbl->tbl_size; i++)
		if (opp_tbl->opp[0].vapu != opp_tbl->opp[i].vapu)
			break;
	plat_cfg.fix_volt = (i == opp_tbl->tbl_size) ? 1 : 0;

	/* init reg */
	reg_data = (plat_cfg.aging_flag & 0xf) | ((plat_cfg.hw_id & 0xf) << 4);
	writel(reg_data, apupwr->regs[apu_md32_mbox] + PLAT_CFG_SYNC_REG);

	reg_data = (plat_cfg.freq[0] & 0xFFFF) | \
		   ((plat_cfg.freq[1] & 0xFFFF) << 16);
	writel(reg_data, apupwr->regs[apu_md32_mbox] + OPP_SYNC_REG0);

	reg_data = (plat_cfg.freq[2] & 0xFFFF) | \
		   ((plat_cfg.freq[3] & 0xFFFF) << 16);
	writel(reg_data, apupwr->regs[apu_md32_mbox] + OPP_SYNC_REG1);

	reg_data = (plat_cfg.fix_volt & 0xF);
	writel(reg_data, apupwr->regs[apu_md32_mbox] + OPP_SYNC_REG2);

	for (i = 0; i < CLUSTER_NUM; i++) {
		apupwr->opp_lmt_tbl[i].opp_lmt_reg = ACX0_LIMIT_OPP_REG;
		memset(&apupwr->opp_lmt_tbl[i].dev_opp_lmt, -1,
		       sizeof(struct device_opp_limit));

		reg_offset = apupwr->opp_lmt_tbl[i].opp_lmt_reg;
		writel(0xffffffff, apupwr->regs[apu_md32_mbox] + reg_offset);
	}

	writel(0x0, apupwr->regs[apu_md32_mbox] + DRV_CFG_SYNC_REG);
	writel(0x0, apupwr->regs[apu_md32_mbox] + PLAT_CFG_SYNC_REG);
	writel(0x0, apupwr->regs[apu_md32_mbox] + OPP_SYNC_REG0);
	writel(0x0, apupwr->regs[apu_md32_mbox] + OPP_SYNC_REG1);
	writel(0x0, apupwr->regs[apu_md32_mbox] + OPP_SYNC_REG2);
}

void apu_power_dump_rpc_status(struct apu_power *apupwr,
			       enum t_acx_id id, struct rpc_status_dump *dump)
{
	struct device *dev = apupwr->dev;
	uint32_t status1, status2, status3;

	if (id == ACX0) {
		status1 = readl(apupwr->regs[apu_acx0_rpc_lite]
				+ APU_RPC_INTF_PWR_RDY);
		status2 = readl(apupwr->regs[apu_acx0] + APU_ACX_CONN_CG_CON);
		dev_info(dev,
			 "%s: (ACX0) APU_RPC_INTF_PWR_RDY:0x%08x APU_ACX_CONN_CG_CON:0x%08x\n",
			 __func__, status1, status2);
	} else { /* RCX */
		status1 = readl(apupwr->regs[apu_rpc] + APU_RPC_INTF_PWR_RDY);
		status2 = readl(apupwr->regs[apu_vcore] + APU_VCORE_CG_CON);
		status3 = readl(apupwr->regs[apu_rcx] + APU_RCX_CG_CON);
		dev_info(dev,
			 "%s: (RCX) APU_RPC_INTF_PWR_RDY:0x%08x APU_VCORE_CG_CON:0x%08x APU_RCX_CG_CON:0x%08x\n",
			 __func__, status1, status2, status3);
	}

	if (!IS_ERR_OR_NULL(dump)) {
		dump->rpc_reg_status = status1;
		dump->conn_reg_status = status2;
		if (id == RCX)
			dump->vcore_reg_status = status3;
	}
}

static inline int over_range_check(struct tiny_dvfs_opp_tbl *opp_tbl, int opp)
{
	/* treat opp -1 as a special hint regard to unlimit opp */
	if (opp == -1)
		return -1;
	else if (opp < USER_MAX_OPP_VAL)
		return USER_MAX_OPP_VAL;
	else if (opp > opp_tbl->tbl_size - 1)
		return opp_tbl->tbl_size - 1;
	else
		return opp;
}

void apu_power_limit_opp(struct apu_power *apupwr,
			 int vpu_max, int vpu_min, int dla_max, int dla_min,
			 enum apu_opp_limit_type type)
{
	int i;
	unsigned int reg_data;
	unsigned int reg_offset;

	vpu_max = over_range_check(apupwr->opp_tbl, vpu_max);
	vpu_min = over_range_check(apupwr->opp_tbl, vpu_min);
	dla_max = over_range_check(apupwr->opp_tbl, dla_max);
	dla_min = over_range_check(apupwr->opp_tbl, dla_min);

	for (i = 0 ; i < CLUSTER_NUM ; i++) {
		apupwr->opp_lmt_tbl[i].dev_opp_lmt.vpu_max = vpu_max & 0x3f;
		apupwr->opp_lmt_tbl[i].dev_opp_lmt.vpu_min = vpu_min & 0x3f;
		apupwr->opp_lmt_tbl[i].dev_opp_lmt.dla_max = dla_max & 0x3f;
		apupwr->opp_lmt_tbl[i].dev_opp_lmt.dla_min = dla_min & 0x3f;
		apupwr->opp_lmt_tbl[i].dev_opp_lmt.lmt_type = type & 0xff;

		reg_data = 0x0;
		reg_data = (((vpu_max & 0x3f) << 0) |	/* [5:0] */
			    ((vpu_min & 0x3f) << 6) |	/* [11:6] */
			    ((dla_max & 0x3f) << 12) |	/* [17:12] */
			    ((dla_min & 0x3f) << 18) |	/* [23:18] */
			    ((type & 0xff) << 24));	/* dedicate 1 byte */

		reg_offset = apupwr->opp_lmt_tbl[i].opp_lmt_reg;

		writel(reg_data, apupwr->regs[apu_md32_mbox] + reg_offset);
	}

}

static int apu_power_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct apu_power *apupwr;
	int ret = 0;

	apupwr = devm_kzalloc(dev, sizeof(struct apu_power), GFP_KERNEL);
	if (!apupwr)
		return -ENOMEM;

	platform_set_drvdata(pdev, apupwr);

	apupwr->dev = dev;
	apupwr->plat_data = device_get_match_data(dev);
	if (check_pwr_data(apupwr))
		return -ENODEV;

	dev_info(dev, "%s: %s probe\n",
		 __func__, apupwr->plat_data->plat_name);

	this_pdev = pdev;
	mutex_init(&apupwr->apu_power_cb_mtx);

	/* memmap */
	ret = apu_power_memmap_init(pdev);
	if (ret)
		goto err_exit;

	/* prepare dvfs tbl */
	ret = apu_power_init_opp_table(dev);
	if (ret)
		goto err_exit;

	/* prepare regs */
	apu_power_register_init(dev);

	/* prepare regulators */
	ret = apu_power_regul_init(dev);
	if (ret)
		goto err_exit;

	/* debugfs */
	apu_power_debugfs_init(dev);

	/* init remote ipi channel */
	ret = apu_power_ipi_init(dev);
	if (ret) {
		dev_err(dev, "failed to rpmsg channel\n");
		goto err_ipi_init;
	}

	pm_runtime_enable(dev);

	apu_power_dump_res(dev);

	return 0;

err_ipi_init:
	apu_power_ipi_exit(dev);
	apu_power_debugfs_exit();
err_exit:
	return ret;
}

static int apu_power_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct apu_power *apupwr = dev_get_drvdata(dev);

	if (check_pwr_data(apupwr))
		return -ENODEV;

	pm_runtime_disable(dev);
	apu_power_ipi_exit(dev);
	apu_power_debugfs_exit();

	return 0;
}

static int set_apu_power_func_param(const char *buf,
				    const struct kernel_param *kp)
{
	struct apu_power *apupwr = platform_get_drvdata(this_pdev);
	struct device *dev = apupwr->dev;
	struct aputop_func_param aputop;
	struct drv_cfg_data cfg;
	uint32_t reg_data = 0x0;
	char dump_buf[32] = {0};
	int arg_cnt = 0;
	int ret = 0;

	if (check_pwr_data(apupwr))
		return -ENODEV;

	mutex_lock(&apupwr->apu_power_cb_mtx);

	memset(&aputop, 0, sizeof(struct aputop_func_param));
	arg_cnt = sscanf(buf, "%d %d %d %d %d", &aputop.func_id,
						&aputop.param1, &aputop.param2,
						&aputop.param3, &aputop.param4);

	if (arg_cnt > 5) {
		dev_err(dev, "%s:  invalid input: %s, arg_cnt(%d)\n",
			__func__, buf, arg_cnt);
		return -EINVAL;
	}

	dev_info(dev, "%s: (%d,%d,%d,%d,%d)\n", __func__, aputop.func_id,
					        aputop.param1, aputop.param2,
						aputop.param3, aputop.param4);

	switch (aputop.func_id) {
	case APUPWR_FUNC_PWR_OFF:
		pm_runtime_put_sync(apupwr->dev);
		break;
	case APUPWR_FUNC_PWR_ON:
		pm_runtime_get_sync(apupwr->dev);
		break;
	case APUPWR_FUNC_OPP_LIMIT_HAL:
		apu_power_limit_opp_with_type(apupwr, aputop, OPP_LIMIT_HAL);
		break;
	case APUPWR_FUNC_OPP_LIMIT_DBG:
		apu_power_limit_opp_with_type(apupwr, aputop, OPP_LIMIT_DEBUG);
		break;
	case APUPWR_FUNC_DUMP_REG:
		apu_power_dump_res(dev);

		memset(dump_buf, 0, sizeof(dump_buf));
		ret = snprintf(dump_buf, 32, "phys 0x%08x: ",
				(u32)(apupwr->phy_addr[apu_rpc]));
		if (ret <= 0)
			dev_dbg(dev, "%s: snprintf fail\n", __func__);
		print_hex_dump(KERN_ERR, dump_buf, DUMP_PREFIX_OFFSET, 16, 4,
				apupwr->regs[apu_rpc], 0x300, true);

		memset(dump_buf, 0, sizeof(dump_buf));
		ret = snprintf(dump_buf, 32, "phys 0x%08x: ",
				(u32)(apupwr->phy_addr[apu_pcu]));
		if (ret <= 0)
			dev_dbg(dev, "%s: snprintf fail\n", __func__);
		print_hex_dump(KERN_ERR, dump_buf, DUMP_PREFIX_OFFSET, 16, 4,
				apupwr->regs[apu_pcu], 0x100, true);

		apusys_pwr_smc_call(dev,
				    MTK_APUSYS_KERNEL_OP_APUSYS_PWR_DUMP, 0);
		break;
	case APUPWR_FUNC_DRV_CFG:
		cfg.log_level = aputop.param1 & 0xf;
		cfg.dvfs_debounce = aputop.param2 & 0xf;
		cfg.disable_hw_meter = aputop.param3 & 0xf;

		reg_data = cfg.log_level | (cfg.dvfs_debounce << 8) |
			   (cfg.disable_hw_meter << 16);

		writel(reg_data,
		       apupwr->regs[apu_md32_mbox] + DRV_CFG_SYNC_REG);
		break;
	case APUPWR_FUNC_IPI_TEST:
		apu_power_test_ipi_wakeup_apu(apupwr);
		break;
	default:
		dev_err(dev, "%s invalid func_id : %d\n",
			__func__, aputop.func_id);
		return -EINVAL;
	}
	mutex_unlock(&apupwr->apu_power_cb_mtx);

	return ret;
}

static int get_apu_power_func_param(char *buf, const struct kernel_param *kp)
{
	return snprintf(buf, 64, "apu_power_func_sel:%d\n", apu_power_func_sel);
}

static struct kernel_param_ops apu_power_func_ops = {
	.set = set_apu_power_func_param,
	.get = get_apu_power_func_param,
};
module_param_cb(apu_power_func_sel, &apu_power_func_ops,
		&apu_power_func_sel, 0644);
__MODULE_PARM_TYPE(apu_power_func_sel, "int");
MODULE_PARM_DESC(apu_power_func_sel, "trigger apu top func by parameter");

static const struct apupwr_plat_data mt8188_plat_data = {
	.plat_name             = "mt8188_apupwr",
};

static const struct of_device_id apu_power_of_match[] = {
	{ .compatible = "mediatek,mt8188-apu-power", .data = &mt8188_plat_data},
	{ /* end of list */ },
};
MODULE_DEVICE_TABLE(of, apu_power_of_match);

static struct platform_driver apu_power_driver = {
	.probe = apu_power_probe,
	.remove = apu_power_remove,
	.driver = {
		.name = "apusys_power",
		.of_match_table = of_match_ptr(apu_power_of_match),
	},
};

static int __init apu_power_drv_init(void)
{
	platform_driver_register(&apu_power_driver);
	return 0;
}

static void __exit apu_power_drv_exit(void)
{
	platform_driver_unregister(&apu_power_driver);
}

module_init(apu_power_drv_init);
module_exit(apu_power_drv_exit);
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("apu power driver");
