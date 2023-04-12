/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#ifndef APU_PWR_H
#define APU_PWR_H

#include <linux/rpmsg.h>
#include <linux/spinlock.h>

/* mbox offset define (for data exchange with remote) */
#define SPARE_DBG_REG0		0x400	/* mbox4_dummy0 */
#define SPARE_DBG_REG1		0x404	/* mbox4_dummy1 */
#define SPARE_DBG_REG4		0x410	/* mbox4_dummy4 */
#define SPARE_DBG_REG5		0x414	/* mbox4_dummy5 */
#define SPARE_DBG_REG10		0x428	/* mbox4_dummy10 */
#define SPARE_DBG_REG11		0x42C	/* mbox4_dummy11 */
#define SPARE_DBG_REG12		0x430	/* mbox4_dummy12 */
#define SPARE_DBG_REG13		0x434	/* mbox4_dummy13 */
#define SPARE_DBG_REG14		0x438	/* mbox4_dummy14 */
#define SPARE_DBG_REG15		0x43C	/* mbox4_dummy15 */
#define SPARE_DBG_REG16		0x440	/* mbox4_dummy16 */
#define SPARE_DBG_REG17		0x444	/* mbox4_dummy17 */

#define OPP_SYNC_REG0		SPARE_DBG_REG0
#define OPP_SYNC_REG1		SPARE_DBG_REG1
#define OPP_SYNC_REG2		SPARE_DBG_REG4
#define THERMAL_SYNC_REG	SPARE_DBG_REG5
#define ACX0_LIMIT_OPP_REG	SPARE_DBG_REG10
#define ACX1_LIMIT_OPP_REG	SPARE_DBG_REG11
#define DEV_OPP_SYNC_REG	SPARE_DBG_REG12
#define HW_RES_SYNC_REG		SPARE_DBG_REG13
#define PLAT_CFG_SYNC_REG	SPARE_DBG_REG14
#define DRV_CFG_SYNC_REG	SPARE_DBG_REG15
#define PWR_FLOW_SYNC_REG	SPARE_DBG_REG16
#define THERMAL_SYNC_TEMP_REG	SPARE_DBG_REG17

/* RPC offset define */
#define APU_RPC_INTF_PWR_RDY	0x0044

/* vcore offset define */
#define APU_VCORE_CG_CON	0x0000

/* rcx offset define */
#define APU_RCX_CG_CON		0x0000

/* acx 0/1 offset define */
#define APU_ACX_CONN_CG_CON	0x3C000

enum apupw_reg {
	sys_spm,
	apu_rcx,
	apu_vcore,
	apu_md32_mbox,
	apu_rpc,
	apu_pcu,
	apu_ao_ctl,
	apu_pll,
	apu_acc,
	apu_are0,
	apu_are1,
	apu_are2,
	apu_acx0,
	apu_acx0_rpc_lite,
	APUPW_MAX_REGS,
};

enum t_acx_id {
	ACX0 = 0,
	CLUSTER_NUM,
	RCX,
};

enum t_dev_id {
	VPU0 = 0,
	DLA0,
	DLA1,
	DEVICE_NUM,
};

enum dvfs_device_id {
	DVFS_DEV_VPU = 0,
	DVFS_DEV_DLA,
	DVFS_DEV_NUM,
};

enum apu_buck_id {
	BUCK_VAPU = 0,
	BUCK_VSRAM,
	BUCK_VCORE,
	BUCK_NUM,
};

enum apu_clksrc_id {
	PLL_CONN = 0, /* MNOC */
	PLL_UP,
	PLL_VPU,
	PLL_DLA,
	PLL_NUM,
};

/*
 * due to this struct will be used to do data exchange through rpmsg
 * so the struct size can't over than 256 bytes
 * 4 bytes * 14 struct members = 56 bytes
 */
struct apu_power_curr_info {
	int buck_volt[BUCK_NUM];
	int buck_opp[BUCK_NUM];
	int pll_freq[PLL_NUM];
	int pll_opp[PLL_NUM];
};

/*
 * for satisfy size limitation of rpmsg data exchange is 256 bytes
 * we only put necessary information for opp table here
 * opp entries : 4 bytes * 5 struct members * 10 opp entries = 200 bytes
 * tbl_size : 4 bytes
 * total : 200 + 4 = 204 bytes
 */
struct tiny_dvfs_opp_entry {
	int vapu;       /* = volt_bin - volt_age + volt_avs */
	int pll_freq[PLL_NUM];
};

struct tiny_dvfs_opp_tbl {
	int tbl_size;   /* entry number */
	struct tiny_dvfs_opp_entry opp[];   /* entry data */
};

struct device_opp_limit {
	int32_t vpu_max: 6,
		vpu_min: 6,
		dla_max: 6,
		dla_min: 6,
		lmt_type: 8; /* limit reason */
};

struct apu_power_opp_lmt_info {
	uint32_t opp_lmt_reg;
	struct device_opp_limit dev_opp_lmt;
};

enum apu_power_func_id {
	APUPWR_FUNC_PWR_OFF = 0,
	APUPWR_FUNC_PWR_ON,
	APUPWR_FUNC_OPP_LIMIT_HAL,
	APUPWR_FUNC_OPP_LIMIT_DBG,
	APUPWR_FUNC_DUMP_REG,
	APUPWR_FUNC_DRV_CFG,	/* 5 */
	APUPWR_FUNC_IPI_TEST,	/* test for wakeup apu through ipi flow */
	APUPWR_FUNC_ARE_DUMP1,	/* 7 */
	APUPWR_FUNC_ARE_DUMP2,
	APUPWR_FUNC_BOOT_HOST,	/* to support multi-user */
	APUPWR_FUNC_MAX_ID,
};

enum {
	APUPWR_DBG_DEV_CTL = 0,
	APUPWR_DBG_DEV_SET_OPP,
	APUPWR_DBG_DVFS_DEBUG,
	APUPWR_DBG_DUMP_OPP_TBL,
	APUPWR_DBG_CURR_STATUS,
	APUPWR_DBG_PROFILING,
	APUPWR_DBG_DPIDLE_SKIP,
};

enum apu_opp_limit_type {
	OPP_LIMIT_THERMAL = 0,	/* limit by power API */
	OPP_LIMIT_HAL,		/* limit by i/o ctl */
	OPP_LIMIT_DEBUG,	/* limit by i/o ctl */
};

struct aputop_func_param {
	enum apu_power_func_id func_id;
	int param1;
	int param2;
	int param3;
	int param4;
};

struct apupwr_plat_data {
	const char *plat_name;
};

struct rpc_status_dump {
	uint32_t rpc_reg_status;
	uint32_t conn_reg_status;
	uint32_t vcore_reg_status;	/* rpc_lite bypass this */
};

struct apu_power {
	struct device *dev;
	struct tiny_dvfs_opp_tbl *opp_tbl;
	const struct apupwr_plat_data *plat_data;
	struct regulator *vapu_reg_id;
	struct regulator *vsram_reg_id;

	/* reg */
	void __iomem *regs[APUPW_MAX_REGS];
	unsigned int phy_addr[APUPW_MAX_REGS];

	/* ipi */
	struct rpmsg_driver tx_rpmsg_driver;
	struct rpmsg_device *tx_rpmsg_device;

	/* debug */
	struct dentry *dbg_root;
	struct mutex apu_power_cb_mtx;
	struct apu_power_curr_info curr_info;
	struct apu_power_opp_lmt_info opp_lmt_tbl[CLUSTER_NUM];
};

/* request send from AP to uP */
enum apupwr_rpmsg_cmd {
	APUPWR_DEV_CTL,
	APUPWR_DEV_SET_OPP,
	APUPWR_DUMP_OPP_TBL,
	APUPWR_DUMP_OPP_TBL2,
	APUPWR_CURR_STATUS,
	APUPWR_PWR_PROFILING,
	APUPWR_CLK_SET_RATE,
	APUPWR_BUK_SET_VOLT,
	APUPWR_ARE_DBG,
	APUPWR_DPIDLE_SKIP,
	APUPWR_RPMSG_CMD_MAX,
};

/* power cmd format (from AP to uP) */
struct apupwr_rpmsg_data {
	enum apupwr_rpmsg_cmd cmd;
	int data0;
	int data1;
	int data2;
	int data3;
};


void apu_power_dump_rpc_status(struct apu_power *apupwr,
			       enum t_acx_id id, struct rpc_status_dump *dump);
void apu_power_limit_opp(struct apu_power *apupwr,
			 int vpu_max, int vpu_min, int dla_max, int dla_min,
			 enum apu_opp_limit_type type);

/* apu power ipi */
int apu_power_tx_send(struct apu_power *apupwr,
		      struct apupwr_rpmsg_data *rpmsg_data,
		      int timeout);

enum apupwr_rpmsg_cmd get_curr_rpmsg_cmd(struct apu_power *apupwr);
void apu_power_test_ipi_wakeup_apu(struct apu_power *apupwr);
int apu_power_ipi_init(struct device *dev);
void apu_power_ipi_exit(struct device *dev);

/* apu power dbgfs */
#if IS_ENABLED(CONFIG_MTK_APUSYS_DEBUG)
void apu_power_debugfs_init(struct device *dev);
void apu_power_debugfs_exit(void);
#else
static inline void apu_power_debugfs_init(struct device *dev) { }
static inline void apu_power_debugfs_exit(void) { }
#endif
#endif
