/* SPDX-License-Identifier: GPL-2.0 */
/*
 * wilco_ec - Chrome OS Wilco Embedded Controller
 *
 * Copyright 2018 Google LLC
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

#ifndef WILCO_EC_H
#define WILCO_EC_H

#include <linux/device.h>

/* Different supported message types */
#define WILCO_EC_FLAG_RAW		BIT(0) /* Raw message */
#define WILCO_EC_FLAG_LEGACY		BIT(1) /* Skip 1 byte of response */
#define WILCO_EC_FLAG_PROPERTY		BIT(2) /* Modify NVRAM property */
#define WILCO_EC_FLAG_NO_RESPONSE	BIT(3) /* EC does not respond */

struct wilco_ec_device {
	struct device *dev;
	struct mutex lock;
	/* IO ports used for the mailbox protocol, provided by ACPI device */
	struct resource *io_command;
	struct resource *io_data;
	struct resource *io_packet;
};

/**
 * wilco_ec_mailbox
 *
 * Send a command request to the EC mailbox and receive the response.
 *
 * @ec:            Wilco EC device
 * @flags:         Mailbox message flags
 * @command:       Command to execute
 * @request_data:  Request data buffer
 * @request_size:  Number of bytes in request data buffer (max 32)
 * @response_data: Response data buffer
 * @response_size: Number of bytes in response data buffer (max 32)
 *
 * @return number of bytes received, negative error code on failure
 */
int wilco_ec_mailbox(struct wilco_ec_device *ec, u8 flags,
		     u8 command, const void *request_data, size_t request_size,
		     void *response_data, size_t response_size);

/**
 * wilco_ec_send
 *
 * Send a basic EC command with a one byte parameter with no returned data.
 *
 * @ec:      Wilco EC device
 * @flags:   Message flags
 * @command: Command to execute
 * @param:   Command parameter to send
 *
 * @return negative error code on failure
 */
static inline int wilco_ec_send(struct wilco_ec_device *ec, u8 flags,
				u8 command, u8 param)
{
	return wilco_ec_mailbox(ec, flags, command, &param, sizeof(param),
				NULL, 0);
}

/**
 * wilco_ec_send_noargs
 *
 * Send a basic EC command with no parameters and no returned data.
 *
 * @ec:      Wilco EC device
 * @flags:   Message flags
 * @command: Command to execute
 *
 * @return negative error code on failure
 */
static inline int wilco_ec_send_noargs(struct wilco_ec_device *ec,
				       u8 flags, u8 command)
{
	return wilco_ec_mailbox(ec, flags, command, NULL, 0, NULL, 0);
}

/**
 * wilco_ec_sendrecv
 *
 * Send a basic EC command with a one byte parameter.
 *
 * @ec:      Wilco EC device
 * @flags:   Message flags
 * @command: Command to execute
 * @param:   Command parameter to send
 * @data:    Response data buffer
 * @size:    Number of bytes in response data buffer
 *
 * @return number of bytes received, negative error code on failure
 */
static inline int wilco_ec_sendrecv(struct wilco_ec_device *ec,
				    u8 flags, u8 command,
				    u8 param, void *data, size_t size)
{
	return wilco_ec_mailbox(ec, flags, command, &param, sizeof(param),
				data, size);
}

/**
 * wilco_ec_sendrecv_noargs
 *
 * Send a basic EC command with no parameters.
 *
 * @ec:      Wilco EC device
 * @flags:   Message flags
 * @command: Command to execute
 * @data:    Response data buffer
 * @size:    Number of bytes in response data buffer
 *
 * @return number of bytes received, negative error code on failure
 */
static inline int wilco_ec_sendrecv_noargs(struct wilco_ec_device *ec, u8 flags,
					   u8 command, void *data, size_t size)
{
	return wilco_ec_mailbox(ec, flags, command, NULL, 0, data, size);
}

/* Create and destroy sysfs attributes */
int wilco_ec_sysfs_init(struct device *dev);
void wilco_ec_sysfs_destroy(struct device *dev);

#endif /* WILCO_EC_H */
