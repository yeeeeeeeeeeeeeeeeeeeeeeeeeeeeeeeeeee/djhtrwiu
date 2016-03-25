/*
 * MTK_EMI driver
 *
 * Copyright (C) 2012 Mediatek, Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/module.h>
#include <linux/kallsyms.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/pm_wakeup.h>
#include <linux/pm_qos.h>
#include <asm/uaccess.h>
#include <linux/vmalloc.h>
#include <linux/memblock.h>
#include <linux/sched.h>
#include <linux/delay.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/clk.h>
#include <linux/io.h>
#include <linux/timer.h>
#include <linux/jiffies.h>
#include <linux/regulator/consumer.h>
#include <linux/platform_device.h>
#include <linux/suspend.h>
#include <linux/soc/mediatek/mtk-sip.h>
#include <asm/div64.h>
#include <mtk-emi.h>

#define mcGET_FIELD(var, mask, pos)     (((var) & (mask)) >> (pos))
#define MMDVFS_MMCLOCK_NOTIFICATION
/**************************************
 * Config and Parameter
 **************************************/
#define TIME_5SEC_IN_MS 5000
#define X_ms 100
#define Y_steps (2000/X_ms)
#define BW_THRESHOLD 3000
#define BW_THRESHOLD_MAX 9000
#define BW_THRESHOLD_MIN 1000

#define SPM_DDR_HIGH_SPEED	(1U << 12)
#define SPM_DDR_LOW_SPEED	0

#define DRAM_WINDOW_SHIFT_MAX	80

#define FDDR_S1_KHZ		1866000
#define FDDR_E1_S1_KHZ	1792000
#define FDDR_S2_KHZ		1600000

#define FAXI_S1_KHZ		273000		/* MUX_1 */
#define FAXI_S2_KHZ		208000		/* MUX_2 */

#define FMM_S1_KHZ		400000		/* FH */
#define FMM_S2_KHZ		317000		/* FH */

#define FVENC_S1_KHZ		494000		/* FH */
#define FVENC_S2_KHZ		324000		/* FH */

#define FVDEC_S1_KHZ		494000		/* FH */
#define FVDEC_S2_KHZ		324000		/* FH */

#define DVFS_CMD_SETTLE_US	5	/* (PWRAP->1.5us->PMIC->10mv/1us) * 2 */
#define VCORE_PRECESION_UV	6250

/*======== declare ==========*/

static void __iomem *VCORE_DVFS_ACCESS_BASE_ADDR;
static void __iomem *DDRPHY_BASE_ADDR;
static void __iomem *APMIXEDSYS_BASE_ADDR;
static void __iomem *EMI_BASE_ADDR;
static void __iomem *TOPCKGEN_BASE_ADDR;

unsigned long long last_time_ns;
long long LastWordAllCount = 0;
int boost_enable = 0;
int boost_counter = 0;
int bw_threshold = 0;
int fliper_enabled = 0;
int fliper_debug = 0;
int pp_index = 1 << Y_steps;

/*======== struct declare ==========*/

struct pwr_ctrl {
	/* for framework */
	u8 fliper_en;
	u8 vcore_dvs;
	u8 ddr_dfs;
	u8 axi_dfs;
	u8 lv_autok_trig;		/* META-FT check this to enable LV AutoK */
	u8 sdio_lv_check;
	u8 sdio_lock;
	u8 test_sim_ignore;
	u32 test_sim_prot;		/* RILD pass info to avoid pausing LTE */
	u32 boost;

	/* for Vcore control */
	u8 sdio_trans_pause;
	u8 dma_dummy_read;
	u32 curr_vcore;

	/* for Freq control */
#ifdef MMDVFS_MMCLOCK_NOTIFICATION
	u8 mm_notify;
#endif
	u32 curr_ddr_khz;
	u32 curr_axi_khz;
	u32 curr_mm_khz;
	u32 curr_venc_khz;
	u32 curr_vdec_khz;
};

static struct pwr_ctrl vcorefs_ctrl = {
	.fliper_en		= 1,
	.vcore_dvs		= 1,
	.ddr_dfs		= 1,
	.axi_dfs		= 1,
	.sdio_trans_pause	= 1,
	.dma_dummy_read		= 1,
	.boost			=0,
	.curr_vcore		= VCORE_1_P_125,
#ifdef MMDVFS_MMCLOCK_NOTIFICATION
	.mm_notify		= 1,
#endif
	.curr_ddr_khz		= FDDR_S1_KHZ,
	.curr_axi_khz		= FAXI_S1_KHZ,
	.curr_mm_khz		= FMM_S1_KHZ,
	.curr_venc_khz		= FVENC_S1_KHZ,
	.curr_vdec_khz		= FVDEC_S1_KHZ,
};

struct regulator *reg_vcore_dvfs = NULL;	/* 0x027A */
static struct wakeup_source *ws;
struct pm_qos_request qos_request;

/*======== dram releate ==========*/

u32 Round_Operation(u32 A, u32 B)
{
	u32 temp;

	if (B == 0)
	{
		return 0xffffffff;
	}

	temp = A/B;

	if ((A-temp*B) >= ((temp+1)*B-A))
	{
		return (temp+1);
	}
	else
	{
		return temp;
	}
}

u32 DramOperateDataRate(void)
{
	u32 u4value1, u4value2, MPLL_POSDIV, MPLL_PCW, MPLL_FOUT;
	u32 MEMPLL_FBKDIV, MEMPLL_FOUT;

	u4value1 = (*(volatile unsigned int *)(APMIXEDSYS_BASE_ADDR+0x0280));
	u4value2 = mcGET_FIELD(u4value1, 0x00000070, 4);
	if (u4value2 == 0)
	{
		MPLL_POSDIV = 1;
	}
	else if (u4value2 == 1)
	{
		MPLL_POSDIV = 2;
	}
	else if (u4value2 == 2)
	{
		MPLL_POSDIV = 4;
	}
	else if (u4value2 == 3)
	{
		MPLL_POSDIV = 8;
	}
	else
	{
		MPLL_POSDIV = 16;
	}

	u4value1 = (*(volatile unsigned int *)(APMIXEDSYS_BASE_ADDR+0x0284));
	MPLL_PCW = mcGET_FIELD(u4value1, 0x001fffff, 0);

	MPLL_FOUT = 26/1*MPLL_PCW;
	MPLL_FOUT = Round_Operation(MPLL_FOUT, MPLL_POSDIV*28); // freq*16384

	u4value1= (*(volatile unsigned int *)(DDRPHY_BASE_ADDR+0x0614));;
	MEMPLL_FBKDIV = mcGET_FIELD(u4value1, 0x007f0000, 16);

	MEMPLL_FOUT = MPLL_FOUT*1*4*(MEMPLL_FBKDIV+1);
	MEMPLL_FOUT = Round_Operation(MEMPLL_FOUT, 16384);

	//mcSHOW_DBG_MSG(("MPLL_POSDIV=%d, MPLL_PCW=0x%x, MPLL_FOUT=%d, MEMPLL_FBKDIV=%d, MEMPLL_FOUT=%d\n", MPLL_POSDIV, MPLL_PCW, MPLL_FOUT, MEMPLL_FBKDIV, MEMPLL_FOUT));

	return MEMPLL_FOUT;
}

void dummy_read_for_vcorefs(int loops)
{
	int i , j;
	unsigned int dummy_read_value;

	for (j = 0 ; j < loops ; j++) {
		for (i = 0 ; i < 100 ; i++)
			dummy_read_value = *(volatile unsigned int *)(VCORE_DVFS_ACCESS_BASE_ADDR + 0xe50);

		for (i = 0 ; i < 100 ; i++)
			dummy_read_value = *(volatile unsigned int *)(VCORE_DVFS_ACCESS_BASE_ADDR + 0xf50);

		for (i = 0 ; i < 100 ; i++)
			dummy_read_value = *(volatile unsigned int *)(VCORE_DVFS_ACCESS_BASE_ADDR + 0x1050);

		for (i = 0 ; i < 100 ; i++)
			dummy_read_value = *(volatile unsigned int *)(VCORE_DVFS_ACCESS_BASE_ADDR + 0x1150);
	}
}
EXPORT_SYMBOL(dummy_read_for_vcorefs);

/* ============ emi bm ===============*/
void BM_Init(void)
{
	/* make sure BW limiter enable counts BW for each master*/
	if (readl(EMI_ARBA) & 0x00008000) {
		writel(readl(EMI_ARBA) &
		~0x00008000, EMI_ARBA);
	}

	if (readl(EMI_ARBC) & 0x00008000) {
		writel(readl(EMI_ARBC) &
		~0x00008000, EMI_ARBC);
	}

	if (readl(EMI_ARBD) & 0x00008000) {
		writel(readl(EMI_ARBD) &
		~0x00008000, EMI_ARBD);
	}

	if (readl(EMI_ARBE) & 0x00008000) {
		writel(readl(EMI_ARBE) &
		~0x00008000, EMI_ARBE);
	}
	if (readl(EMI_ARBF) & 0x00008000) {
		writel(readl(EMI_ARBF) &
		~0x00008000, EMI_ARBF);
	}

	if (readl(EMI_ARBG) & 0x00008000) {
		writel(readl(EMI_ARBG) &
		~0x00008000, EMI_ARBG);
	}

	if (readl(EMI_ARBH) & 0x00008000) {
		writel(readl(EMI_ARBH) &
		~0x00008000, EMI_ARBH);
	}
}

void BM_Enable(const unsigned int enable)
{
	const unsigned int value = readl(EMI_BMEN);

	writel((value & ~(BUS_MON_PAUSE | BUS_MON_EN)) |
	(enable ? BUS_MON_EN : 0), EMI_BMEN);
}

void BM_Pause(void)
{
	unsigned int value = readl(EMI_BMEN);

	writel(value | BUS_MON_PAUSE, EMI_BMEN);
}

unsigned int BM_IsOverrun(void)
{
	/*
	 * return 0 if EMI_BCNT(bus cycle counts)
	 * or EMI_WACT(total word counts) is overrun,
	 * otherwise return an !0 value
	 */
	const unsigned int value = readl(EMI_BMEN);

	return value & BC_OVERRUN;
}

long long BM_GetWordAllCount(void)
{
	unsigned int word_all_count;

	word_all_count = readl(EMI_WACT);

	if (BM_IsOverrun() && (word_all_count == 0xFFFFFFFF))
		return BM_ERR_OVERRUN;
	else
		return word_all_count;
}

int BM_GetEmiDcm(void)
{
	return readl(EMI_CONM) >> 24;
}

int BM_SetEmiDcm(const unsigned int setting)
{
	unsigned int value;

	value = readl(EMI_CONM);
	writel((value & 0x00FFFFFF) | (setting << 24), EMI_CONM);

	return BM_REQ_OK;
}

unsigned long long get_mem_bw(void)
{
	unsigned long long throughput;
	long long WordAllCount;
	unsigned long long current_time_ns, time_period_ns;
	int count;
	long long value;
	int emi_dcm_disable;

	emi_dcm_disable = BM_GetEmiDcm();

	current_time_ns = sched_clock();
	time_period_ns = current_time_ns - last_time_ns;

	/* disable_infra_dcm(); */
	BM_SetEmiDcm(0xff);	/* disable EMI dcm */

	/* get throughput */
	BM_Pause();
	WordAllCount = BM_GetWordAllCount();

	if (WordAllCount == 0) {
		LastWordAllCount = 0;
	} else if (WordAllCount == BM_ERR_OVERRUN) {
		pr_err("[get_mem_bw] BM_ERR_OVERRUN\n");
		WordAllCount = 0;
		LastWordAllCount = 0;
		BM_Enable(0);	/* stop EMI monitors will reset all counters */
		BM_Enable(1);	/* start EMI monitor counting */
	}

	WordAllCount -= LastWordAllCount;
	throughput = (WordAllCount * 8 * 1000);

	if (time_period_ns >= 0xFFFFFFFF) { /* uint32_t overflow */
		do_div(time_period_ns, 10000000);
		do_div(throughput, 10000000);
		pr_err("[get_mem_bw] time_period_ns overflow lst\n");

		if (time_period_ns >= 0xFFFFFFFF) { /* uint32_t overflow */
			do_div(time_period_ns, 1000);
			do_div(throughput, 1000);
			pr_err("[get_mem_bw] time_period_ns overflow 2nd\n");
		}
	}

	do_div(throughput, time_period_ns);

	/* stopping EMI monitors will reset all counters */
	BM_Enable(0);

	value = BM_GetWordAllCount();
	count = 100;
	if ((value != 0) && (value > 0xB0000000)) {
		do {
			value = BM_GetWordAllCount();
			if (value != 0) {
				count--;
				BM_Enable(1);
				BM_Enable(0);
			} else
				break;

		} while (count > 0);
	}
	LastWordAllCount = value;

	/* start EMI monitor counting */
	BM_Enable(1);
	last_time_ns = sched_clock();

	/* restore_infra_dcm();*/
	BM_SetEmiDcm(emi_dcm_disable);
	//pr_err("[DVFS fliper] emi bandwidth is %llu.\n", throughput);

	return throughput;
}


/* ============ dvs ===============*/
static u32 get_vcore(void)
{
	u32 vcore_volt = 0;
	u32 vcore_pmic = 0;

	if (regulator_is_enabled(reg_vcore_dvfs)) {
		pr_err("[DVFS fliper] In get_vcore, regulator is enabled.\n");
		vcore_volt = regulator_get_voltage(reg_vcore_dvfs);
		vcore_pmic = vcore_uv_to_pmic(vcore_volt);
		pr_err("[DVFS fliper] In get_vcore, vcore_volt is %d, vcore_pmic is 0x%x.\n", vcore_volt, vcore_pmic);
	}
	pr_err("[DVFS fliper] leave get_vcore now.\n");

	return vcore_pmic;
}

static void __update_vcore(struct pwr_ctrl *pwrctrl, int steps)
{
	int vcore_curr_uv;

	vcore_curr_uv = vcore_pmic_to_uv(pwrctrl->curr_vcore);
	
	/*pr_err("[DVFS fliper] In update_vcore, prepare set voltage.\n");*/
	regulator_set_voltage(reg_vcore_dvfs, vcore_curr_uv,
		VCORE_1_P_125_UV+ VCORE_PRECESION_UV - 1);

	/*pr_err("[DVFS fliper] In update_vcore, prepare dma dummy read.\n");*/
	if (pwrctrl->dma_dummy_read)
		dummy_read_for_vcorefs(80);	/* for DQS gating window tracking */
	else
		udelay(DVFS_CMD_SETTLE_US);
	/*pr_err("[DVFS fliper] In update_vcore, leave update_vcore now.\n");*/

}

static void set_vcore(struct pwr_ctrl *pwrctrl, u32 tar_vcore)
{
	int steps, vcore_step, i;

	steps = abs(tar_vcore - pwrctrl->curr_vcore); /*20 steps */
	vcore_step = (tar_vcore >= pwrctrl->curr_vcore ? 1 : -1);
	pr_err("[DVFS fliper] In set vcore: steps = %d, vcore_step = %d.\n", steps, vcore_step);

	for (i = 0; i < steps; i++) {
		pwrctrl->curr_vcore += vcore_step;
		__update_vcore(pwrctrl, steps);
	}
	pr_err("[DVFS fliper] In set vcore: vcore update loop done.\n");
}

static int set_vcore_mode(struct pwr_ctrl *pwrctrl, int mode)
{
	int tar_vcore;

	switch (mode) {
	case 0:
		tar_vcore = VCORE_1_P_125;
		break;
	case 1:
		tar_vcore = VCORE_1_P_0;
		break;
	default:
		pr_err("[DVFS fliper] Incorrect vcore mode\n");
		return -1;
	}

	pr_err("[DVFS fliper] target mode is %d.\n", mode);

	pwrctrl->curr_vcore = get_vcore();
	pr_err("[DVFS fliper] before dvs: curr_vcore = 0x%x, tar_vcore = 0x%x.\n", pwrctrl->curr_vcore, tar_vcore);

	if (pwrctrl->curr_vcore >= VCORE_INVALID)
		return -1;

	if (tar_vcore == pwrctrl->curr_vcore)
		return 0;

	if (!pwrctrl->vcore_dvs)
		return 0;

	pr_err("[DVFS fliper] sdio prepare for vcore change.\n");


	sdio_prepare_for_vcore_change();
	pr_err("[DVFS fliper] set vcore begin.\n");
	set_vcore(pwrctrl, tar_vcore);
	pr_err("[DVFS fliper] set vcore done.\n");
	pwrctrl->curr_vcore = get_vcore();
	pr_err("[DVFS fliper] after dvs: curr_vcore = 0x%x\n", pwrctrl->curr_vcore);

	sdio_notified_for_vcore_changed(vcore_pmic_to_uv(pwrctrl->curr_vcore));

	return 0;
}


/* ============ fliper ===============*/

int do_dvfs_for_performance(struct pwr_ctrl *pwrctrl)
{
	pm_qos_add_request(&qos_request, PM_QOS_CPU_DMA_LATENCY, 0);
	__pm_stay_awake(ws); 
	
	/*dvs*/
	pr_err("[DVFS fliper] Trigger dvfs performance step 1 -> high vcore.\n");
	if (pwrctrl->vcore_dvs)
		set_vcore_mode(pwrctrl, pf_mode);

	/*dfs*/
	pr_err("[DVFS fliper] Trigger dvfs performance step 2 -> high freq.\n");
	if (pwrctrl->ddr_dfs) {
		writel(readl(TOPCKGEN_BASE_ADDR+0x0090)&(~(0x08000)), (TOPCKGEN_BASE_ADDR+0x0090));
		mtk_sip_simple_call(MTK_SIP_CHANGE_DRAM_SPEED_REG, SPM_DDR_HIGH_SPEED, 0, 0);
		writel(readl(TOPCKGEN_BASE_ADDR+0x0090)|0x08000, (TOPCKGEN_BASE_ADDR+0x0090));
	}
	
	pr_err("[DVFS fliper] In dvfs performance mode now, unlock wakelock.\n");

	__pm_relax(ws);
	pm_qos_remove_request(&qos_request);

	return 0;
}

int do_dvfs_for_low_power(struct pwr_ctrl *pwrctrl)
{
	pm_qos_add_request(&qos_request, PM_QOS_CPU_DMA_LATENCY, 0);
	__pm_stay_awake(ws);

	/*dfs*/
	pr_err("[DVFS fliper] Trigger dvfs low power step 1 -> low freq.\n");
	if (pwrctrl->ddr_dfs) {
		writel(readl(TOPCKGEN_BASE_ADDR+0x0090)&(~(0x08000)), (TOPCKGEN_BASE_ADDR+0x0090));
		mtk_sip_simple_call(MTK_SIP_CHANGE_DRAM_SPEED_REG, SPM_DDR_LOW_SPEED, 0, 0);
		writel(readl(TOPCKGEN_BASE_ADDR+0x0090)|0x08000, (TOPCKGEN_BASE_ADDR+0x0090));
	}

	/*dvs*/
	pr_err("[DVFS fliper] Trigger dvfs low power step 2 -> low vcore.\n");

	if (pwrctrl->vcore_dvs)
		set_vcore_mode(pwrctrl, lp_mode);

	pr_err("[DVFS fliper] In dvfs low power mode now, unlock wakelock.\n");

	__pm_relax(ws);
	pm_qos_remove_request(&qos_request);

	return 0;
}

int do_dvfs_for_low_power_cb(struct pwr_ctrl *pwrctrl)
{
	pm_qos_add_request(&qos_request, PM_QOS_CPU_DMA_LATENCY, 0);

	/*dfs*/
	pr_err("[DVFS fliper] Trigger dvfs low power step 1 -> low freq.\n");
	if (pwrctrl->ddr_dfs) {
		writel(readl(TOPCKGEN_BASE_ADDR+0x0090)&(~(0x08000)), (TOPCKGEN_BASE_ADDR+0x0090));
		mtk_sip_simple_call(MTK_SIP_CHANGE_DRAM_SPEED_REG, SPM_DDR_LOW_SPEED, 0, 0);
		writel(readl(TOPCKGEN_BASE_ADDR+0x0090)|0x08000, (TOPCKGEN_BASE_ADDR+0x0090));
	}

	/*dvs*/
	pr_err("[DVFS fliper] Trigger dvfs low power step 2 -> low vcore.\n");

	if (pwrctrl->vcore_dvs)
		set_vcore_mode(pwrctrl, lp_mode);

	pr_err("[DVFS fliper] In dvfs low power mode now, unlock wakelock.\n");

	pm_qos_remove_request(&qos_request);

	return 0;
}

static void mt_power_pef_transfer(void);
static DEFINE_TIMER(mt_pp_transfer_timer, (void *)mt_power_pef_transfer, 0, 0);

static void mt_power_pef_transfer_work(void);
static DECLARE_WORK(mt_pp_work, (void *) mt_power_pef_transfer_work);

static void mt_power_pef_transfer_work(void)
{
	unsigned long long emi_bw = 0;
	unsigned long long t1, t2;
	int perf_mode = -1;
	int ret;

	t1 = 0;
	t2 = 0;

	/*  Get EMI bandwidth*/
	//pr_err("[DVFS fliper] fliper transfer work.\n");

	emi_bw = get_mem_bw();

	if (emi_bw > bw_threshold)
		perf_mode = 1;

	//pr_err("[DVFS fliper] pp_index = %d.\n", pp_index);


	if (perf_mode == 1) {
		if (pp_index == 0) {
			ret = do_dvfs_for_performance(&vcorefs_ctrl);
			pr_err("[DVFS fliper] flip to high mode done, emi bw is %llu\n", emi_bw);
		}
		pp_index = 1 << Y_steps;
	} else {
		if (pp_index == 1) {
			ret = do_dvfs_for_low_power(&vcorefs_ctrl);
			pr_err("[DVFS fliper] flip to low mode, emi bw is %llu\n", emi_bw);
		}
		pp_index = pp_index >> 1;
	}

	if (fliper_debug == 1)
		pr_err("[DVFS fliper] Rate:count:mode %6llu:%4d :%llu ns\n",
		emi_bw, pp_index, t2-t1);

	//pr_err("[DVFS fliper] leave fliper transfer work, pp_index = %d.\n", pp_index);

}


static void enable_fliper(void)
{
	if (vcorefs_ctrl.fliper_en) {
		mod_timer(&mt_pp_transfer_timer, jiffies + msecs_to_jiffies(X_ms));
		fliper_enabled = 1;
		pr_err("[DVFS fliper] fliper enabled.\n");
	} else
		pr_err("[DVFS fliper] fliper is forced disabled by cmd.\n");

}
static void disable_fliper(void)
{
	fliper_enabled = 0;
	pr_err("[DVFS fliper] fliper disable ---\n");
	del_timer(&mt_pp_transfer_timer);
}

static void mt_power_pef_transfer(void)
{
	mod_timer(&mt_pp_transfer_timer, jiffies + msecs_to_jiffies(X_ms));
	schedule_work(&mt_pp_work);
}


static int fliper_pm_callback(struct notifier_block *nb,
		unsigned long action, void *ptr)
{
	switch (action) {
	case PM_SUSPEND_PREPARE:
		disable_fliper();
		do_dvfs_for_low_power_cb(&vcorefs_ctrl);
		pr_err("[DVFS fliper] Suspend and flip to low power mode.\n");
		pp_index = 0;
		break;

	case PM_HIBERNATION_PREPARE:
		break;

	case PM_POST_SUSPEND:
		enable_fliper();
		break;

	case PM_POST_HIBERNATION:
		break;

	default:
		return NOTIFY_DONE;
	}

	return NOTIFY_OK;
}

/* ============ vcoredvfs init =============*/
static int mt_vcoredvfs_pdrv_probe(struct platform_device *pdev)
{
	int ret;
	pr_err("[DVFS fliper] get regulator.\n");
	reg_vcore_dvfs = devm_regulator_get(&pdev->dev, "reg-vcore");
	if (IS_ERR(reg_vcore_dvfs)) {
		ret = PTR_ERR(reg_vcore_dvfs);
		dev_err(&pdev->dev, "[DVFS fliper] Failed to request reg-vcore: %d\n", ret);
		return ret;
	}
	
	pr_err("[DVFS fliper] Enable regulator.\n");
	ret = regulator_enable(reg_vcore_dvfs);
	if (ret != 0)
		pr_err("[DVFS fliper] fail to enable regulator.\n");

	pr_err("[DVFS fliper] Is regulator enabled?\n");
	ret = regulator_is_enabled(reg_vcore_dvfs);
	pr_err("[DVFS fliper] regulator status %d.\n", ret);

	return 0;
}

static const struct of_device_id mtvcoredvfs_of_match[] = {
	{.compatible = "mediatek,mt8173-vcoredvfs",},
	{},
};
MODULE_DEVICE_TABLE(of, mtvcoredvfs_of_match);

static struct platform_driver mt_vcoredvfs_pdrv = {
	.probe = mt_vcoredvfs_pdrv_probe,
	.driver = {
		   .name = "mt-vcoredvfs",
		   .of_match_table = of_match_ptr(mtvcoredvfs_of_match),
		   .owner = THIS_MODULE,
		   },
};

/*** Seq operation of mtprof ****/
static ssize_t mt_fliper_write(struct file *filp, const char *ubuf,
		size_t cnt, loff_t *data)
{
	char buf[64];
	int val;
	int ret;

	if (cnt >= sizeof(buf))
		return -EINVAL;

	if (copy_from_user(&buf, ubuf, cnt))
		return -EFAULT;

	buf[cnt] = 0;

	ret = kstrtouint(buf, 10, (unsigned int *)&val);
	if (ret < 0)
		return ret;

	switch (val) {
	case 0:
		/*fliper will not be enabled by resume.*/
		vcorefs_ctrl.fliper_en = 0; 
		disable_fliper();
		pr_err("[DVFS fliper] dbg: Dissable fliper.\n");
		break;

	case 1:
		vcorefs_ctrl.fliper_en = 1;
		enable_fliper();
		pr_err("[DVFS fliper] dbg: Enable fliper.\n");
		break;

	case 2:
		dvfs_boost(1);
		pr_err("[DVFS fliper] dbg: Enable boost mode.\n");
		break;

	case 3:
		dvfs_boost(0);
		pr_err("[DVFS fliper] dbg: Disable boost mode.\n");
		break;

	case 4:
		do_dvfs_for_performance(&vcorefs_ctrl);
		pr_err("[DVFS fliper] dbg: Fliper to performace.\n");
		break;

	case 5:
		do_dvfs_for_low_power(&vcorefs_ctrl);
		pr_err("[DVFS fliper] dbg: Fliper to low power.\n");
		break;

	case 6:
		ret = get_vcore();
		pr_err("[DVFS fliper] dbg: Current vcore is 0x%x.\n", ret);
		break;

	default:
		pr_err("[DVFS fliper] dbg: Incorrect dbg option %d.\n", val);
		break;
	}

	return cnt;
}

static int mt_fliper_show(struct seq_file *m, void *v)
{
	pr_err("----------dump fliper status------------\n");
	pr_err("[DVFS] Fliper status:%d, bw:%d\n", fliper_enabled, bw_threshold);
	pr_err("[DVFS] Fliper_en: %d, vcore_dvs: %d, ddr_dfs: %d.\n", 
		vcorefs_ctrl.fliper_en, vcorefs_ctrl.vcore_dvs, vcorefs_ctrl.ddr_dfs);
	pr_err("[DVFS] boost status:%d.\n", vcorefs_ctrl.boost);
	pr_err("----------------------------------------\n");
	return 0;
}

static int mt_fliper_open(struct inode *inode, struct file *file)
{
	return single_open(file, mt_fliper_show, inode->i_private);
}

static const struct file_operations mt_fliper_fops = {
	.open = mt_fliper_open,
	.write = mt_fliper_write,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
};

/*** Seq operation of mtprof ****/
static ssize_t mt_dram_dfs_write(struct file *filp, const char *ubuf, size_t cnt, loff_t *data)
{
	char buf[64];
	int val;
	int ret;
	u32 spm_flags;

	if (cnt >= sizeof(buf))
		return -EINVAL;

	if (copy_from_user(&buf, ubuf, cnt))
		return -EFAULT;

	buf[cnt] = 0;
	ret = kstrtouint(buf, 10, (unsigned int *)&val);
	if (ret < 0)
		return ret;

	switch (val) {
	case 0:
		pr_err("%s[%d], ANDREW, HIGH\n", __func__, __LINE__);
		spm_flags = SPM_DDR_HIGH_SPEED;
		writel(readl(TOPCKGEN_BASE_ADDR+0x0090)&(~(0x08000)), (TOPCKGEN_BASE_ADDR+0x0090));
		ret = mtk_sip_simple_call(MTK_SIP_CHANGE_DRAM_SPEED_REG, spm_flags, 0, 0);
		writel(readl(TOPCKGEN_BASE_ADDR+0x0090)|0x08000, (TOPCKGEN_BASE_ADDR+0x0090));
		pr_err("%s[%d], ANDREW, HIGH E\n", __func__, __LINE__);
		break;
	case 1:
		pr_err("%s[%d], ANDREW, LOW\n", __func__, __LINE__);
		spm_flags = SPM_DDR_LOW_SPEED;
		writel(readl(TOPCKGEN_BASE_ADDR+0x0090)&(~(0x08000)), (TOPCKGEN_BASE_ADDR+0x0090));
		ret = mtk_sip_simple_call(MTK_SIP_CHANGE_DRAM_SPEED_REG, spm_flags, 0, 0);
		writel(readl(TOPCKGEN_BASE_ADDR+0x0090)|0x08000, (TOPCKGEN_BASE_ADDR+0x0090));
		pr_err("%s[%d], ANDREW, LOW E\n", __func__, __LINE__);
		break;
	default:
		pr_err("[DVFS dram_dfs] dbg: Incorrect dbg option %d.\n", val);
		break;
	}
	return cnt;
}

static int mt_dram_dfs_show(struct seq_file *m, void *v)
{
	pr_err("----------------------------------------\n");
	pr_err("DramOperateDataRate() = %d\n", DramOperateDataRate());
	pr_err("----------------------------------------\n");
	return 0;
}

static int mt_dram_dfs_open(struct inode *inode, struct file *file)
{
	return single_open(file, mt_dram_dfs_show, inode->i_private);
}

static const struct file_operations mt_dram_dfs_fops = {
	.open = mt_dram_dfs_open,
	.write = mt_dram_dfs_write,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
};


int dvfs_boost(int boost_flag)
{
	switch (boost_flag) {
	case 0:
		boost_counter--;
		if (boost_counter > 0) {
			pr_err("[DVFS] Others still in boost, cannot leave boost mode.\n");
			return 0;
		}
		pp_index = 1 << Y_steps; 
		enable_fliper();
		vcorefs_ctrl.boost = 0;
		pr_err("[DVFS] Disable boost mode, enable fliper.\n");
		break;

	case 1:
		boost_counter++;
		if (boost_counter > 1) {
			pr_err("[DVFS] Already in bootst mode.\n");
			return 0;
		}
		disable_fliper();
		vcorefs_ctrl.boost = 1;
	    do_dvfs_for_performance(&vcorefs_ctrl);
		pr_err("[DVFS] Enable boost mode done.\n");
		break;

	default:
		pr_err("[DVFS fliper] Incorrect boost flag.\n");
		break;
	}
	return 0;
}
EXPORT_SYMBOL(dvfs_boost);

static int __init dram_test_init(void)
{
	struct device_node *node;
	struct proc_dir_entry *pe;
	int ret;

	node = of_find_compatible_node(NULL, NULL, "vcore_dvfs-reserve-memory");
	if (node) {
		VCORE_DVFS_ACCESS_BASE_ADDR = of_iomap(node, 0);
		pr_err("[DRAMC]get vcore_dvfs-reserve-memory @ %p\n", VCORE_DVFS_ACCESS_BASE_ADDR);
	} else {
		pr_err("[DRAMC]can't find VCORE_DVFS_ACCESS_BASE_ADDR compatible node\n");
		/* return -1; */
	}

	node = of_find_compatible_node(NULL, NULL, "mediatek,mt8173-apmixedsys");
	if (node) {
		APMIXEDSYS_BASE_ADDR = of_iomap(node, 0);
		pr_err("[DRAMC]get apmixedsys @ %p\n", APMIXEDSYS_BASE_ADDR);
	} else {
		pr_err("[DRAMC]can't find APMIXEDSYS_BASE_ADDR compatible node\n");
		/* return -1; */
	}

	node = of_find_compatible_node(NULL, NULL, "mediatek,mt8173-ddrphy");
	if (node) {
		DDRPHY_BASE_ADDR = of_iomap(node, 0);
		pr_err("[DRAMC]get DDRPHY_BASE_ADDR @ %p\n", DDRPHY_BASE_ADDR);
	} else {
		pr_err("[DRAMC]can't find DDRPHY compatible node\n");
		/* return -1; */
	}

	node = of_find_compatible_node(NULL, NULL, "mediatek,mt8173-emi");
	if (node) {
		EMI_BASE_ADDR = of_iomap(node, 0);
		pr_err("[EMI]get EMI_BASE_ADDR @ %p\n", EMI_BASE_ADDR);
	} else {
		pr_err("[EMI]can't find EMI compatible node\n");
		/* return -1; */
	}

	node = of_find_compatible_node(NULL, NULL, "mediatek,mt8173-topckgen");
	if (node) {
		TOPCKGEN_BASE_ADDR = of_iomap(node, 0);
		pr_err("[EMI]get topckgen @ %p\n", TOPCKGEN_BASE_ADDR);
	} else {
		pr_err("[EMI]can't find topckgen compatible node\n");
		/* return -1; */
	}

	/*Init regulator*/
	ret = platform_driver_register(&mt_vcoredvfs_pdrv);
	if (ret)
		pr_err("fail to register vcore-dvfs driver @ %s()\n", __func__);

	/*Init fliper*/
	pe = proc_create("fliper", 0644, NULL, &mt_fliper_fops);
	if (!pe)
		return -ENOMEM;

	/*Init dram_dfs */
	pe = proc_create("dram_dfs", 0644, NULL, &mt_dram_dfs_fops);
	if (!pe)
		return -ENOMEM;

	bw_threshold = BW_THRESHOLD;

	mod_timer(&mt_pp_transfer_timer,
		jiffies + msecs_to_jiffies(TIME_5SEC_IN_MS));
	fliper_enabled = 1;
	pm_notifier(fliper_pm_callback, 0);

	/*Init emi bandwidth monitor*/
	BM_Init();

	ws = wakeup_source_register("dvfs_ws");
	if (!ws) {
		pr_err("Failed to allocate wakeup source.\n");
		return -ENOMEM;
	}

	return 0;
}

arch_initcall(dram_test_init);
