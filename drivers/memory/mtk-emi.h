#ifndef __MT_EMI_BM_H__
#define __MT_EMI_BW_H__

#define EMI_CONM    (EMI_BASE_ADDR + 0x060)
#define EMI_ARBA    (EMI_BASE_ADDR + 0x100)
#define EMI_ARBB    (EMI_BASE_ADDR + 0x108)
#define EMI_ARBC    (EMI_BASE_ADDR + 0x110)
#define EMI_ARBD    (EMI_BASE_ADDR + 0x118)
#define EMI_ARBE    (EMI_BASE_ADDR + 0x120)
#define EMI_ARBF    (EMI_BASE_ADDR + 0x128)
#define EMI_ARBG    (EMI_BASE_ADDR + 0x130)
#define EMI_ARBH    (EMI_BASE_ADDR + 0x138)
#define EMI_BMEN    (EMI_BASE_ADDR + 0x400)
#define EMI_BCNT    (EMI_BASE_ADDR + 0x408)
#define EMI_TACT    (EMI_BASE_ADDR + 0x410)
#define EMI_TSCT    (EMI_BASE_ADDR + 0x418)
#define EMI_WACT    (EMI_BASE_ADDR + 0x420)

#define BUS_MON_EN      (0x00000001)
#define BUS_MON_PAUSE   (0x00000002)
#define BC_OVERRUN      (0x00000100)

#define BM_REQ_OK           (0)
#define BM_ERR_WRONG_REQ    (-1)
#define BM_ERR_OVERRUN      (-2)

void BM_Init(void);
void BM_Enable(const unsigned int enable);
void BM_Pause(void);
unsigned int BM_IsOverrun(void);
extern long long BM_GetWordAllCount(void);
extern int BM_GetEmiDcm(void);
extern int BM_SetEmiDcm(const unsigned int setting);
unsigned long long get_mem_bw(void);

/**************************************
 * Config and Parameter
 **************************************/
#define PMIC_VCORE_AO_VOSEL_ON		0x36c	/* VCORE2 */
#define PMIC_VCORE_PDN_VOSEL_ON		0x24e	/* VDVFS11 */

#define VCORE_BASE_UV		700000
#define VCORE_STEP_UV		6250

#define VCORE_INVALID		0x80
#define FREQ_INVALID		0

enum mode {
	pf_mode,			/* 0: Vcore 1.125, DDR 1866 */
	lp_mode,			/* 1: Vcore 1.0, DDR 1600 */
	NUM_mode
};

/**************************************
 * Define and Declare
 **************************************/
#define ERR_VCORE_DVS	1
#define ERR_DDR_DFS		2
#define ERR_AXI_DFS		3
#define ERR_MM_DFS		4

extern int dvfs_boost(int boost_flag);
extern void sdio_prepare_for_vcore_change(void);
extern void sdio_notified_for_vcore_changed(int voltage);

/**************************************
 * Macro and Inline
 **************************************/
#define vcore_uv_to_pmic(uv)	/* pmic >= uv */	\
	((((uv) - VCORE_BASE_UV) + (VCORE_STEP_UV - 1)) / VCORE_STEP_UV)

#define vcore_pmic_to_uv(pmic)	\
	((pmic) * VCORE_STEP_UV + VCORE_BASE_UV)

#define VCORE_1_P_125_UV	1125000
#define VCORE_1_P_0_UV		1000000

#define VCORE_1_P_125  vcore_uv_to_pmic(VCORE_1_P_125_UV)/* 0x44 */
#define VCORE_1_P_0  vcore_uv_to_pmic(VCORE_1_P_0_UV)/* 0x30 */

#endif				/* !__MT_EMI_BW_H__ */
