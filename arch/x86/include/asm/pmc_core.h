/*
 * Intel Core SOC Power Management Controller Header File
 *
 * Copyright (c) 2016, Intel Corporation.
 * Author: Rajneesh Bhardwaj (rajneesh.bhardwaj@intel.com)
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 */

#ifndef PMC_CORE_H
#define PMC_CORE_H

/* Skylake Power Management Controller PCI Device ID */
#define PCI_DEVICE_ID_SKL_PMC			0x9d21
#define PMC_BASE_ADDR_OFFSET			0x48
#define PMC_SLP_S0_RESIDENCY_COUNTER		0x13c
#define PMC_MMIO_REG_LEN			0x100
#define PMC_REG_BIT_WIDTH			0x20
#define SLP_S0_RESIDENCY_COUNTER_GRANULARITY	0x64

/**
 * struct pmc_dev - pmc device structure
 * @base_addr:		comtains pmc base address
 * @regmap: pointer to io-remapped memory location
 * @dbgfs_dir:		path to debug fs interface
 * @feature_available:	flag to indicate whether,
 *			the feature is available,
 *			on a particular platform or not.
 *
 * pmc_dev contains info about power management controller device.
 */
struct pmc_dev {
	u32 base_addr;
	void __iomem *regmap;
#if IS_ENABLED(CONFIG_DEBUG_FS)
	struct dentry *dbgfs_dir;
#endif /* CONFIG_DEBUG_FS */
	int feature_available;
};

int intel_pmc_slp_s0_counter_read(u64 *data);

#endif

/* PMC_CORE_H */
