/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 */
#ifndef __DVFSRC_COMMON_H
#define __DVFSRC_COMMON_H

/* DEBUG INFO */
enum dvfsrc_req_id {
	DVFSRC_MD_RISING_DDR_REQ = 0,
	DVFSRC_MD_HRT_BW = 1,
	DVFSRC_HIFI_VCORE_REQ = 2,
	DVFSRC_HIFI_DDR_REQ = 3,
	DVFSRC_HIFI_RISING_DDR_REQ = 4,
	DVFSRC_HRT_BW_DDR_REQ = 6,
	DVFSRC_MD_SCEN_DDR_REQ = 7,
	DVFSRC_MD_IMP_DDR_REQ = 8,
};

#define DVFSRC_OPP_COUNT 32
#define DVFSRC_OPP_GEAR_INFO 33

/* SIP COMMON COMMAND*/
enum {
	MTK_SIP_VCOREFS_GET_OPP_TYPE = 2,
	MTK_SIP_VCOREFS_GET_FW_TYPE = 3,
	MTK_SIP_VCOREFS_GET_VCORE_UV = 4,
	MTK_SIP_VCOREFS_GET_DRAM_FREQ = 5,
	MTK_SIP_VCOREFS_FB_ACTION = 8,
	MTK_SIP_VCOREFS_QOS_MODE = 32,
};


#if IS_ENABLED(CONFIG_MTK_DVFSRC)
extern void register_dvfsrc_opp_handler(int (*handler)(u32 id));
extern void register_dvfsrc_debug_handler(int (*handler)(u32 id));
extern int mtk_dvfsrc_query_debug_info(u32 id);
extern int register_dvfsrc_debug_notifier(struct notifier_block *nb);
extern int unregister_dvfsrc_debug_notifier(struct notifier_block *nb);
extern void register_dvfsrc_ceiling_opp_handler(int (*handler)(u8 user, u8 freq_opp));
extern int mtk_dvfsrc_set_ceiling_freq(u8 user, u8 ddr_opp);
#else
static inline void register_dvfsrc_opp_handler(int (*handler)(u32 id))
{ }
static inline void register_dvfsrc_debug_handler(int (*handler)(u32 id))
{ }
static inline int mtk_dvfsrc_query_debug_info(u32 id)
{ return 0; }
static inline int register_dvfsrc_debug_notifier(struct notifier_block *nb)
{ return 0; }
static inline int unregister_dvfsrc_debug_notifier(struct notifier_block *nb)
{ return 0; }
static inline void register_dvfsrc_ceiling_opp_handler(int (*handler)(u32 id))
{ }
static int mtk_dvfsrc_set_ceiling_freq(u8 user, u8 ddr_opp)
{ return 0; }
#endif /* CONFIG_MTK_DVFSRC */
#endif

extern int __init mtk_dvfsrc_met_init(void);
extern void __exit mtk_dvfsrc_met_exit(void);
extern int __init mtk_dvfsrc_mb_init(void);
extern void __exit mtk_dvfsrc_mb_exit(void);
extern int __init mtk_dvfsrc_debugfs_init(void);
extern void __exit mtk_dvfsrc_debugfs_exit(void);
