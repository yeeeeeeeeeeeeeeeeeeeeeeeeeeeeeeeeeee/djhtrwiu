/*
 * cros_ec_pd - Chrome OS EC Power Delivery Device Driver
 *
 * Copyright (C) 2014 Google, Inc
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef __LINUX_MFD_CROS_EC_PD_H
#define __LINUX_MFD_CROS_EC_PD_H

#include <linux/mfd/cros_ec_commands.h>

enum cros_ec_sub_device {
	SUB_DEVICE_EC = 0,
	SUB_DEVICE_PD_MCU = 1,
	SUB_DEVICE_COUNT,
};

enum cros_ec_pd_device {
	PD_DEVICE_NONE = 0,
	PD_DEVICE_ZINGER = 1,
	PD_DEVICE_COUNT,
};

/* PD image size is 16k minus 32 bits for the RW hash. */
#define PD_RW_IMAGE_SIZE (16 * 1024 - 32)

/* Maximum number of ports to scan on PD device. */
#define PD_MAX_PORTS 8

struct cros_ec_pd_firmware_image {
	char *filename;
	uint8_t hash[SHA1_DIGEST_SIZE];
};

#endif /* __LINUX_MFD_CROS_EC_H */
