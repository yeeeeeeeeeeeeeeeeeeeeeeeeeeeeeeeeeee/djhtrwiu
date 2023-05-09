/* SPDX-License-Identifier: GPL-2.0-only
 *
 * Copyright (c) 2022, Intel Corporation.
 */

#ifndef __T7XX_PORT_BROM_H__
#define __T7XX_PORT_BROM_H__

#include <linux/cdev.h>

#include "t7xx_pci.h"

struct t7xx_brom {
	struct t7xx_pci_dev	*t7xx_dev;
	struct t7xx_port	*port;
	struct cdev		cdev;
	dev_t			dev_brom;
	struct class		*brom_class;
};

int t7xx_brom_init(struct t7xx_pci_dev *t7xx_dev);
void t7xx_brom_uninit(struct t7xx_pci_dev *t7xx_dev);

#endif /*__T7XX_PORT_BROM_H__*/
