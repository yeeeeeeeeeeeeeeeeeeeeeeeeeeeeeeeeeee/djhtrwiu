
/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2024 MediaTek Inc.
 * Author: Qiqi Wang <qiqi.wang@mediatek.com>
 */
#ifndef __DRV_CLKCHK_MT8189_H
#define __DRV_CLKCHK_MT8189_H
enum chk_sys_id {
	top = 0,
	ifrao = 1,
	infra_infracfg_ao_reg_bus = 2,
	apmixed = 3,
	emicfg_ao_mem = 4,
	perao = 5,
	ufscfg_ao_reg = 6,
	ufscfg_pdn_reg = 7,
	impws = 8,
	impe = 9,
	imps = 10,
	impen = 11,
	mfg = 12,
	mm = 13,
	imgsys1 = 14,
	imgsys2 = 15,
	vdec_core = 16,
	ven1 = 17,
	spm = 18,
	vlpcfg_reg_bus = 19,
	vlp_ck = 20,
	scp_iic = 21,
	scp = 22,
	cam_m = 23,
	cam_ra = 24,
	cam_rb = 25,
	ipe = 26,
	vlpcfg_ao_reg = 27,
	dvfsrc_top = 28,
	mminfra_config = 29,
	gce_d = 30,
	gce_m = 31,
	mdp = 32,
	dbgao = 33,
	dem = 34,
	hwv = 35,
	hwv_ext = 36,
	hwv_wrt = 37,
	chk_sys_num = 38,
};
enum chk_pd_id {
	MT8189_CHK_PD_CONN = 0,
	MT8189_CHK_PD_AUDIO = 1,
	MT8189_CHK_PD_ADSP_TOP_DORMANT = 2,
	MT8189_CHK_PD_ADSP_INFRA = 3,
	MT8189_CHK_PD_ADSP_AO = 4,
	MT8189_CHK_PD_MM_INFRA = 5,
	MT8189_CHK_PD_ISP_IMG1 = 6,
	MT8189_CHK_PD_ISP_IMG2 = 7,
	MT8189_CHK_PD_ISP_IPE = 8,
	MT8189_CHK_PD_VDE0 = 9,
	MT8189_CHK_PD_VEN0 = 10,
	MT8189_CHK_PD_CAM_MAIN = 11,
	MT8189_CHK_PD_CAM_SUBA = 12,
	MT8189_CHK_PD_CAM_SUBB = 13,
	MT8189_CHK_PD_MDP0 = 14,
	MT8189_CHK_PD_DIS0 = 15,
	MT8189_CHK_PD_DP_TX = 16,
	MT8189_CHK_PD_CSI_RX = 17,
	MT8189_CHK_PD_SSUSB = 18,
	MT8189_CHK_PD_MFG0 = 19,
	MT8189_CHK_PD_MFG1 = 20,
	MT8189_CHK_PD_MFG2 = 21,
	MT8189_CHK_PD_MFG3 = 22,
	MT8189_CHK_PD_EDP_TX_DORMANT = 23,
	MT8189_CHK_PD_PCIE = 24,
	MT8189_CHK_PD_PCIE_PHY = 25,
	MT8189_CHK_PD_NUM,
};
#ifdef CONFIG_MTK_DVFSRC_HELPER
extern int get_sw_req_vcore_opp(void);
#endif
extern void print_subsys_reg_mt8189(enum chk_sys_id id);
extern void set_subsys_reg_dump_mt8189(enum chk_sys_id id[]);
extern void get_subsys_reg_dump_mt8189(void);
extern u32 get_mt8189_reg_value(u32 id, u32 ofs);
#endif	/* __DRV_CLKCHK_MT8189_H */
