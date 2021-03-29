/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Common state for the PCI device.
 *
 * Copyright (C) 2021 Google, Inc.
 *
 * Author: Abhishek Bhardwaj <abhishekbh@chromium.org>
 */

#ifndef PENSIEVE_COMMON_H_
#define PENSIEVE_COMMON_H_

#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/mutex.h>
#include <linux/types.h>

#define DRIVER_NAME "pensieve"

#define PENSIEVE_VENDOR_ID 0x1AE0
#define PENSIEVE_DEVICE_ID 0x1234

/* Private data of the character device exposed by this driver. */
struct pensieve_driver_priv {
	/* BARs for the PCI device. */
	u8 __iomem *hwmem;

	struct cdev cdev;
	struct device *pensieve_device;
	struct class *pensieve_class;

	/* Major number for the device. */
	int dev_major;

	/*
	 * The "id" associated with a memory region sent to the host. This will
	 * be sent to user space and eventually used in the host to retrieve the
	 * contents of this memory region.
	 */
	u64 next_mem_id;

	/* Lock for accessing any member in this struct. */
	struct mutex lock;
};

struct pensieve_driver_priv *get_driver_data(void);

#endif
