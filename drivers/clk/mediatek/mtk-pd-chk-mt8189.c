// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2024 MediaTek Inc.
 * Author: Qiqi Wang <qiqi.wang@mediatek.com>
 */

#include <linux/io.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/spinlock.h>

#include <dt-bindings/power/mt8189-power.h>

#include "mtk-pd-chk.h"
#include "clkchk-mt8189.h"
#include "clk-fmeter.h"
#include "clk-mt8189-fmeter.h"

#define TAG				"[pdchk] "
#define BUG_ON_CHK_ENABLE		0
#define EVT_LEN				40
#define PWR_ID_SHIFT			0
#define PWR_STA_SHIFT			8
#define MAX_CLKS	3
#define MAX_SUBSYS_CLKS 20

struct scp_domain {
	struct generic_pm_domain genpd;
	struct scp *scp;
	struct clk *clk[MAX_CLKS];
	struct clk *subsys_clk[MAX_SUBSYS_CLKS];
	const struct scp_domain_data *data;
	struct regulator *supply;
	struct regmap *hwv_regmap;
	bool rtff_flag;
	bool boot_status;
	bool is_on;
};

static DEFINE_SPINLOCK(pwr_trace_lock);
static unsigned int pwr_event[EVT_LEN];
static unsigned int evt_cnt, suspend_cnt;

static void trace_power_event(unsigned int id, unsigned int pwr_sta)
{
	unsigned long flags = 0;

	if (id >= MT8189_CHK_PD_NUM)
		return;

	spin_lock_irqsave(&pwr_trace_lock, flags);

	pwr_event[evt_cnt] = (id << PWR_ID_SHIFT) | (pwr_sta << PWR_STA_SHIFT);
	evt_cnt++;
	if (evt_cnt >= EVT_LEN)
		evt_cnt = 0;

	spin_unlock_irqrestore(&pwr_trace_lock, flags);
}

static void dump_power_event(void)
{
	unsigned long flags = 0;
	int i;

	spin_lock_irqsave(&pwr_trace_lock, flags);

	pr_notice("first idx: %d\n", evt_cnt);
	for (i = 0; i < EVT_LEN; i += 5)
		pr_notice("pwr_evt[%d] = 0x%x, 0x%x, 0x%x, 0x%x, 0x%x\n",
				i,
				pwr_event[i],
				pwr_event[i + 1],
				pwr_event[i + 2],
				pwr_event[i + 3],
				pwr_event[i + 4]);

	spin_unlock_irqrestore(&pwr_trace_lock, flags);
}

/*
 * The clk names in Mediatek CCF.
 */

/* ufscfg_pdn_reg */
struct pd_check_swcg ufscfg_pdn_reg_swcgs[] = {
	SWCG("ufscfg_ufshci_ufs"),
	SWCG("ufscfg_ufshci_aes"),
	SWCG("ufscfg_ufshci_u_ahb"),
	SWCG("ufscfg_ufshci_u_axi"),
	SWCG(NULL),
};
/* mfg */
struct pd_check_swcg mfg_swcgs[] = {
	SWCG("mfg_bg3d"),
	SWCG(NULL),
};
/* dispsys_config */
struct pd_check_swcg dispsys_config_swcgs[] = {
	SWCG("mm_disp_ovl0_4l"),
	SWCG("mm_disp_ovl1_4l"),
	SWCG("mm_vpp_rsz0"),
	SWCG("mm_vpp_rsz1"),
	SWCG("mm_disp_rdma0"),
	SWCG("mm_disp_rdma1"),
	SWCG("mm_disp_color0"),
	SWCG("mm_disp_color1"),
	SWCG("mm_disp_ccorr0"),
	SWCG("mm_disp_ccorr1"),
	SWCG("mm_disp_ccorr2"),
	SWCG("mm_disp_ccorr3"),
	SWCG("mm_disp_aal0"),
	SWCG("mm_disp_aal1"),
	SWCG("mm_disp_gamma0"),
	SWCG("mm_disp_gamma1"),
	SWCG("mm_disp_dither0"),
	SWCG("mm_disp_dither1"),
	SWCG("mm_disp_dsc_wrap0"),
	SWCG("mm_vpp_merge0"),
	SWCG("mmsys_0_disp_dvo"),
	SWCG("mmsys_0_CLK0"),
	SWCG("mm_dp_intf0"),
	SWCG("mm_disp_wdma0"),
	SWCG("mm_disp_wdma1"),
	SWCG("mm_disp_fake_eng0"),
	SWCG("mm_disp_fake_eng1"),
	SWCG("mm_smi_larb"),
	SWCG("mm_disp_mutex0"),
	SWCG("mm_dipsys_config"),
	SWCG("mm_dummy"),
	SWCG("mmsys_1_CLK0"),
	SWCG("mmsys_1_lvds_encoder"),
	SWCG("mmsys_1_disp_dvo"),
	SWCG("mm_dp_intf"),
	SWCG("mmsys_1_lvds_encoder_cts"),
	SWCG("mmsys_1_disp_dvo_avt"),
	SWCG(NULL),
};
/* imgsys1 */
struct pd_check_swcg imgsys1_swcgs[] = {
	SWCG("imgsys1_larb9"),
	SWCG("imgsys1_larb11"),
	SWCG("imgsys1_dip"),
	SWCG("imgsys1_gals"),
	SWCG(NULL),
};
/* imgsys2 */
struct pd_check_swcg imgsys2_swcgs[] = {
	SWCG("imgsys2_larb9"),
	SWCG("imgsys2_larb11"),
	SWCG("imgsys2_mfb"),
	SWCG("imgsys2_wpe"),
	SWCG("imgsys2_mss"),
	SWCG("imgsys2_gals"),
	SWCG(NULL),
};
/* vdec_core */
struct pd_check_swcg vdec_core_swcgs[] = {
	SWCG("vdec_core_larb_cken"),
	SWCG("vdec_core_vdec_cken"),
	SWCG("vdec_core_vdec_active"),
	SWCG(NULL),
};
/* venc_gcon */
struct pd_check_swcg venc_gcon_swcgs[] = {
	SWCG("ven1_larb"),
	SWCG("ven1_venc"),
	SWCG("ven1_jpgenc"),
	SWCG("ven1_jpgdec"),
	SWCG("ven1_jpgdec_c1"),
	SWCG("ven1_gals"),
	SWCG("ven1_gals_sram"),
	SWCG(NULL),
};
/* camsys_main */
struct pd_check_swcg camsys_main_swcgs[] = {
	SWCG("cam_m_larb13"),
	SWCG("cam_m_larb14"),
	SWCG("cam_m_camsys_main_cam"),
	SWCG("cam_m_camsys_main_camtg"),
	SWCG("cam_m_seninf"),
	SWCG("cam_m_camsv1"),
	SWCG("cam_m_camsv2"),
	SWCG("cam_m_camsv3"),
	SWCG("cam_m_fake_eng"),
	SWCG("cam_m_cam2mm_gals"),
	SWCG("cam_m_camsv4"),
	SWCG("cam_m_pda"),
	SWCG(NULL),
};
/* camsys_rawa */
struct pd_check_swcg camsys_rawa_swcgs[] = {
	SWCG("cam_ra_camsys_rawa_larbx"),
	SWCG("cam_ra_camsys_rawa_cam"),
	SWCG("cam_ra_camsys_rawa_camtg"),
	SWCG(NULL),
};
/* camsys_rawb */
struct pd_check_swcg camsys_rawb_swcgs[] = {
	SWCG("cam_rb_camsys_rawb_larbx"),
	SWCG("cam_rb_camsys_rawb_cam"),
	SWCG("cam_rb_camsys_rawb_camtg"),
	SWCG(NULL),
};
/* ipesys */
struct pd_check_swcg ipesys_swcgs[] = {
	SWCG("ipe_larb19"),
	SWCG("ipe_larb20"),
	SWCG("ipe_smi_subcom"),
	SWCG("ipe_fd"),
	SWCG("ipe_fe"),
	SWCG("ipe_rsc"),
	SWCG("ipesys_gals"),
	SWCG(NULL),
};
/* mminfra_config */
struct pd_check_swcg mminfra_config_swcgs[] = {
	SWCG("mminfra_gce_d"),
	SWCG("mminfra_gce_m"),
	SWCG("mminfra_smi"),
	SWCG("mminfra_gce_26m"),
	SWCG(NULL),
};

struct subsys_cgs_check {
	unsigned int pd_id;		/* power domain id */
	int pd_parent;			/* power domain parent id */
	struct pd_check_swcg *swcgs;	/* those CGs that would be checked */
	enum chk_sys_id chk_id;		/*
					 * chk_id is used in
					 * print_subsys_reg() and can be NULL
					 * if not porting ready yet.
					 */
};

struct subsys_cgs_check mtk_subsys_check[] = {
	{MT8189_CHK_PD_MFG0, PD_NULL, mfg_swcgs, mfg},
	{MT8189_CHK_PD_DIS0, MT8189_CHK_PD_MM_INFRA, dispsys_config_swcgs, mm},
	{MT8189_CHK_PD_ISP_IMG1, MT8189_CHK_PD_MM_INFRA, imgsys1_swcgs, imgsys1},
	{MT8189_CHK_PD_ISP_IMG2, MT8189_CHK_PD_ISP_IMG1, imgsys2_swcgs, imgsys2},
	{MT8189_CHK_PD_VDE0, MT8189_CHK_PD_MM_INFRA, vdec_core_swcgs, vdec_core},
	{MT8189_CHK_PD_VEN0, MT8189_CHK_PD_MM_INFRA, venc_gcon_swcgs, ven1},
	{MT8189_CHK_PD_CAM_MAIN, MT8189_CHK_PD_MM_INFRA, camsys_main_swcgs, cam_m},
	{MT8189_CHK_PD_CAM_SUBA, MT8189_CHK_PD_CAM_MAIN, camsys_rawa_swcgs, cam_ra},
	{MT8189_CHK_PD_CAM_SUBB, MT8189_CHK_PD_CAM_MAIN, camsys_rawb_swcgs, cam_rb},
	{MT8189_CHK_PD_ISP_IPE, MT8189_CHK_PD_MM_INFRA, ipesys_swcgs, ipe},
	{MT8189_CHK_PD_MM_INFRA, PD_NULL, mminfra_config_swcgs, mminfra_config},
};

static struct pd_check_swcg *get_subsys_cg(unsigned int id)
{
	int i;

	if (id >= MT8189_CHK_PD_NUM)
		return NULL;

	for (i = 0; i < ARRAY_SIZE(mtk_subsys_check); i++) {
		if (mtk_subsys_check[i].pd_id == id)
			return mtk_subsys_check[i].swcgs;
	}

	return NULL;
}

static void dump_subsys_reg(unsigned int id)
{
	int i;

	if (id >= MT8189_CHK_PD_NUM)
		return;

	for (i = 0; i < ARRAY_SIZE(mtk_subsys_check); i++) {
		if (mtk_subsys_check[i].pd_id == id)
			print_subsys_reg_mt8189(mtk_subsys_check[i].chk_id);
	}
}

static bool get_mtcmos_sw_state(struct generic_pm_domain *pd)
{
	struct scp_domain *scpd = container_of(pd, struct scp_domain, genpd);

	if (scpd && scpd->is_on) {
		pr_notice("%s is %s\n", pd->name, scpd->is_on? "on" : "off");
		return scpd->is_on;
	}
	return false;
}

unsigned int pd_list[] = {
	MT8189_CHK_PD_CONN,
	MT8189_CHK_PD_AUDIO,
	MT8189_CHK_PD_ADSP_TOP_DORMANT,
	MT8189_CHK_PD_ADSP_INFRA,
	MT8189_CHK_PD_ADSP_AO,
	MT8189_CHK_PD_ISP_IMG1,
	MT8189_CHK_PD_ISP_IMG2,
	MT8189_CHK_PD_ISP_IPE,
	MT8189_CHK_PD_VDE0,
	MT8189_CHK_PD_VEN0,
	MT8189_CHK_PD_CAM_MAIN,
	MT8189_CHK_PD_CAM_SUBA,
	MT8189_CHK_PD_CAM_SUBB,
	MT8189_CHK_PD_MDP0,
	MT8189_CHK_PD_DIS0,
	MT8189_CHK_PD_MM_INFRA,
	MT8189_CHK_PD_DP_TX,
	MT8189_CHK_PD_CSI_RX,
	MT8189_CHK_PD_SSUSB,
	MT8189_CHK_PD_MFG0,
	MT8189_CHK_PD_MFG1,
	MT8189_CHK_PD_MFG2,
	MT8189_CHK_PD_MFG3,
	MT8189_CHK_PD_EDP_TX_DORMANT,
	MT8189_CHK_PD_PCIE,
	MT8189_CHK_PD_PCIE_PHY,
};

static bool is_in_pd_list(unsigned int id)
{
	int i;

	if (id >= MT8189_CHK_PD_NUM)
		return false;

	for (i = 0; i < ARRAY_SIZE(pd_list); i++) {
		if (id == pd_list[i])
			return true;
	}

	return false;
}

static enum chk_sys_id debug_dump_id[] = {
	spm,
	top,
	apmixed,
	vlp_ck,
	vlpcfg_ao_reg,
	dvfsrc_top,
	dbgao,
	dem,
	chk_sys_num,
};

static void debug_dump(unsigned int id, unsigned int pwr_sta)
{
	int i, parent_id = PD_NULL;

	if (id >= MT8189_CHK_PD_NUM)
		return;

	set_subsys_reg_dump_mt8189(debug_dump_id);

	get_subsys_reg_dump_mt8189();

	for (i = 0; i < ARRAY_SIZE(mtk_subsys_check); i++) {
		if (mtk_subsys_check[i].pd_id == id) {
			print_subsys_reg_mt8189(mtk_subsys_check[i].chk_id);
			parent_id = mtk_subsys_check[i].pd_parent;
			break;
		}
	}

	for (i = 0; i < ARRAY_SIZE(mtk_subsys_check); i++) {
		if (parent_id == PD_NULL)
			break;

		if (mtk_subsys_check[i].pd_id == parent_id)
			print_subsys_reg_mt8189(mtk_subsys_check[i].chk_id);
	}

	dump_power_event();
}

static enum chk_sys_id log_dump_id[] = {
	spm,
	chk_sys_num,
};

static void log_dump(unsigned int id, unsigned int pwr_sta)
{
	if (id >= MT8189_CHK_PD_NUM)
		return;

	set_subsys_reg_dump_mt8189(log_dump_id);
	get_subsys_reg_dump_mt8189();
}

static struct pd_sta pd_pwr_sta[] = {
	{MT8189_CHK_PD_CONN, spm, 0x0E04, GENMASK(31, 30)},
	{MT8189_CHK_PD_AUDIO, spm, 0x0E18, GENMASK(31, 30)},
	{MT8189_CHK_PD_ADSP_TOP_DORMANT, spm, 0x0E1C, GENMASK(31, 30)},
	{MT8189_CHK_PD_ADSP_INFRA, spm, 0x0E20, GENMASK(31, 30)},
	{MT8189_CHK_PD_ADSP_AO, spm, 0x0E24, GENMASK(31, 30)},
	{MT8189_CHK_PD_ISP_IMG1, spm, 0x0E28, GENMASK(31, 30)},
	{MT8189_CHK_PD_ISP_IMG2, spm, 0x0E2C, GENMASK(31, 30)},
	{MT8189_CHK_PD_ISP_IPE, spm, 0x0E30, GENMASK(31, 30)},
	{MT8189_CHK_PD_VDE0, spm, 0x0E38, GENMASK(31, 30)},
	{MT8189_CHK_PD_VEN0, spm, 0x0E40, GENMASK(31, 30)},
	{MT8189_CHK_PD_CAM_MAIN, spm, 0x0E48, GENMASK(31, 30)},
	{MT8189_CHK_PD_CAM_SUBA, spm, 0x0E50, GENMASK(31, 30)},
	{MT8189_CHK_PD_CAM_SUBB, spm, 0x0E54, GENMASK(31, 30)},
	{MT8189_CHK_PD_MDP0, spm, 0x0E68, GENMASK(31, 30)},
	{MT8189_CHK_PD_DIS0, spm, 0x0E70, GENMASK(31, 30)},
	{MT8189_CHK_PD_MM_INFRA, spm, 0x0E78, GENMASK(31, 30)},
	{MT8189_CHK_PD_DP_TX, spm, 0x0E80, GENMASK(31, 30)},
	{MT8189_CHK_PD_CSI_RX, spm, 0x0E9C, GENMASK(31, 30)},
	{MT8189_CHK_PD_SSUSB, spm, 0x0EA8, GENMASK(31, 30)},
	{MT8189_CHK_PD_MFG0, spm, 0x0EB4, GENMASK(31, 30)},
	{MT8189_CHK_PD_MFG1, spm, 0x0EB8, GENMASK(31, 30)},
	{MT8189_CHK_PD_MFG2, spm, 0x0EBC, GENMASK(31, 30)},
	{MT8189_CHK_PD_MFG3, spm, 0x0EC0, GENMASK(31, 30)},
	{MT8189_CHK_PD_EDP_TX_DORMANT, spm, 0x0F70, GENMASK(31, 30)},
	{MT8189_CHK_PD_PCIE, spm, 0x0F74, GENMASK(31, 30)},
	{MT8189_CHK_PD_PCIE_PHY, spm, 0x0F78, GENMASK(31, 30)},
};

static u32 get_pd_pwr_status(int pd_id)
{
	u32 val;
	int i;

	if (pd_id == PD_NULL || pd_id > ARRAY_SIZE(pd_pwr_sta))
		return 0;

	for (i = 0; i < ARRAY_SIZE(pd_pwr_sta); i++) {
		if (pd_id == pd_pwr_sta[i].pd_id) {
			val = get_mt8189_reg_value(pd_pwr_sta[i].base, pd_pwr_sta[i].ofs);
			if ((val & pd_pwr_sta[i].msk) == pd_pwr_sta[i].msk)
				return 1;
			else
				return 0;
		}
	}

	return 0;
}

static int off_mtcmos_id[] = {
	MT8189_CHK_PD_AUDIO,
	MT8189_CHK_PD_ISP_IMG1,
	MT8189_CHK_PD_ISP_IMG2,
	MT8189_CHK_PD_ISP_IPE,
	MT8189_CHK_PD_VDE0,
	MT8189_CHK_PD_VEN0,
	MT8189_CHK_PD_CAM_MAIN,
	MT8189_CHK_PD_CAM_SUBA,
	MT8189_CHK_PD_CAM_SUBB,
	MT8189_CHK_PD_MDP0,
	MT8189_CHK_PD_DIS0,
	MT8189_CHK_PD_MM_INFRA,
	MT8189_CHK_PD_DP_TX,
	MT8189_CHK_PD_CSI_RX,
	MT8189_CHK_PD_SSUSB,
	MT8189_CHK_PD_MFG0,
	MT8189_CHK_PD_MFG1,
	MT8189_CHK_PD_MFG2,
	MT8189_CHK_PD_MFG3,
	MT8189_CHK_PD_EDP_TX_DORMANT,
	MT8189_CHK_PD_PCIE,
	MT8189_CHK_PD_PCIE_PHY,
	PD_NULL,
};

static int notice_mtcmos_id[] = {
	MT8189_CHK_PD_CONN,
	MT8189_CHK_PD_ADSP_TOP_DORMANT,
	MT8189_CHK_PD_ADSP_INFRA,
	MT8189_CHK_PD_ADSP_AO,
	PD_NULL,
};

static int *get_off_mtcmos_id(void)
{
	return off_mtcmos_id;
}

static int *get_notice_mtcmos_id(void)
{
	return notice_mtcmos_id;
}

static bool is_mtcmos_chk_bug_on(void)
{
#if (BUG_ON_CHK_ENABLE) || (IS_ENABLED(CONFIG_MTK_CLKMGR_DEBUG))
	return true;
#endif
	return false;
}

static int suspend_allow_id[] = {
	PD_NULL,
};

static int *get_suspend_allow_id(void)
{
	return suspend_allow_id;
}

static bool pdchk_is_suspend_retry_stop(bool reset_cnt)
{
	// pd-chk won't cause suspend failed
	return true;
}

/*
 * init functions
 */

static struct pdchk_ops pdchk_mt8189_ops = {
	.get_subsys_cg = get_subsys_cg,
	.dump_subsys_reg = dump_subsys_reg,
	.is_in_pd_list = is_in_pd_list,
	.debug_dump = debug_dump,
	.log_dump = log_dump,
	.get_pd_pwr_status = get_pd_pwr_status,
	.get_off_mtcmos_id = get_off_mtcmos_id,
	.get_notice_mtcmos_id = get_notice_mtcmos_id,
	.is_mtcmos_chk_bug_on = is_mtcmos_chk_bug_on,
	.get_suspend_allow_id = get_suspend_allow_id,
	.trace_power_event = trace_power_event,
	.dump_power_event = dump_power_event,
	.is_suspend_retry_stop = pdchk_is_suspend_retry_stop,
	.get_mtcmos_sw_state = get_mtcmos_sw_state,
};

static int pd_chk_mt8189_probe(struct platform_device *pdev)
{
	int ret = 0;

	suspend_cnt = 0;

	ret = pdchk_common_init(&pdchk_mt8189_ops);

	return ret;
}

static const struct of_device_id of_match_pdchk_mt8189[] = {
	{
		.compatible = "mediatek,mt8189-pdchk",
	}, {
		/* sentinel */
	}
};

static struct platform_driver pd_chk_mt8189_drv = {
	.probe = pd_chk_mt8189_probe,
	.driver = {
		.name = "pd-chk-mt8189",
		.owner = THIS_MODULE,
		.pm = &pdchk_dev_pm_ops,
		.of_match_table = of_match_pdchk_mt8189,
	},
};

/*
 * init functions
 */

static int __init pd_chk_init(void)
{
	return platform_driver_register(&pd_chk_mt8189_drv);
}

static void __exit pd_chk_exit(void)
{
	platform_driver_unregister(&pd_chk_mt8189_drv);
}

subsys_initcall(pd_chk_init);
module_exit(pd_chk_exit);
MODULE_LICENSE("GPL");
