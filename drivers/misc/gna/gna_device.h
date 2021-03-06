/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright(c) 2017-2021 Intel Corporation */

#ifndef __GNA_DEVICE_H__
#define __GNA_DEVICE_H__

#include <linux/cdev.h>
#include <linux/pci.h>
#include <linux/types.h>

#include <uapi/misc/gna.h>

#include "gna_mem.h"

struct gna_drv_info {
	u32 hwid;
	u32 num_pagetables;
	u32 num_page_entries;
	u32 max_layer_count;
	u64 max_hw_mem;

	struct gna_desc_info desc_info;
};

struct gna_pci_bar {
	resource_size_t iostart;
	resource_size_t iosize;
	void __iomem *mem_addr;
};

struct gna_hw_info {
	u8 in_buf_s;
};

struct gna_private {
	struct gna_driver_private *drv_priv;

	/* device objects */
	struct pci_dev *pdev;
	struct device *parent; /* pdev->dev */
	struct device dev;
	struct cdev cdev;

	/* device related resources */
	struct gna_pci_bar bar0;
	struct gna_drv_info info;
	struct gna_hw_info hw_info;

	struct gna_mmu_object mmu;
	/* lock protecting mmu structure */
	struct mutex mmu_lock;

	/* memory objects */
	struct idr memory_idr;
	/* lock protecting memory_idr */
	struct mutex memidr_lock;
};

int gna_probe(struct pci_dev *dev, const struct pci_device_id *id);

void gna_remove(struct pci_dev *dev);

#endif /* __GNA_DEVICE_H__ */
