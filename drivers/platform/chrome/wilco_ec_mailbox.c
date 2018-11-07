// SPDX-License-Identifier: GPL-2.0
/*
 * wilco_ec_mailbox - Mailbox interface for Wilco Embedded Controller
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

/*
 * The Wilco EC is similar to a typical Chrome OS embedded controller.
 * It uses the same MEC based low-level communication and a similar
 * protocol, but with some important differences.  The EC firmware does
 * not support the same mailbox commands so it is not registered as a
 * cros_ec device type.
 *
 * Most messages follow a standard format, but there are some exceptions
 * and an interface is provided to do direct/raw transactions that do not
 * make assumptions about byte placement.  This interface is intended for
 * debug and development only and should be disabled by default.
 */

#include <linux/acpi.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/mfd/cros_ec_lpc_mec.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include "wilco_ec.h"

/* Mailbox ID */
#define EC_MAILBOX_ID_LEGACY		0x00f0
#define EC_MAILBOX_ID_PROPERTY		0x00f2

/* Version of mailbox interface */
#define EC_MAILBOX_VERSION		0

/* Command to start mailbox transaction */
#define EC_MAILBOX_START_COMMAND	0xda

/* Version of EC protocol */
#define EC_MAILBOX_PROTO_VERSION	3

/* Max number of bytes in protocol data payload */
#define EC_MAILBOX_DATA_SIZE		32

/* Number of header bytes to be counted as data bytes */
#define EC_MAILBOX_DATA_EXTRA		2

/* Maximum timeout */
#define EC_MAILBOX_TIMEOUT		HZ

/* EC response flags */
#define EC_CMDR_DATA		BIT(0)	/* Data ready for host to read */
#define EC_CMDR_PENDING		BIT(1)	/* Write pending to EC */
#define EC_CMDR_BUSY		BIT(2)	/* EC is busy processing a command */
#define EC_CMDR_CMD		BIT(3)	/* Last host write was a command */

struct wilco_ec_request {
	u8 struct_version;	/* version (=3) */
	u8 checksum;		/* sum of all bytes must be 0 */
	u16 mailbox_id;		/* mailbox identifier */
	u8 mailbox_version;	/* mailbox version (=0) */
	u8 reserved;		/* unused (=0) */
	u16 data_size;		/* length (data + 2 bytes of header) */
	u8 command;		/* mailbox command */
	u8 reserved_raw;	/* unused (=0) except by raw commands */
} __packed;

struct wilco_ec_response {
	u8 struct_version;	/* version (=3) */
	u8 checksum;		/* sum of all bytes must be 0 */
	u16 result;		/* result code */
	u16 data_size;		/* length of data (always 32) */
	u8 reserved[3];		/* unused (=0) */
	u8 data[EC_MAILBOX_DATA_SIZE];
} __packed;

struct wilco_ec_message {
	u8 command;		/* mailbox command code */
	u8 result;		/* request result */
	u8 flags;		/* message flags */
	size_t request_size;	/* number of bytes to send to the EC */
	size_t response_size;	/* number of bytes expected from the EC */
	/*
	 * This data buffer will contain the request data when passed to
	 * wilco_ec_message() and will contain the response data on return.
	 */
	u8 data[EC_MAILBOX_DATA_SIZE];
};

static bool wilco_ec_response_timed_out(struct wilco_ec_device *ec)
{
	unsigned long timeout = jiffies + EC_MAILBOX_TIMEOUT;

	usleep_range(200, 300);
	do {
		if (!(inb(ec->io_command->start) &
		      (EC_CMDR_PENDING | EC_CMDR_BUSY)))
			return false;
		usleep_range(100, 200);
	} while (time_before(jiffies, timeout));

	return true;
}

static u8 wilco_ec_checksum(void *data, size_t size)
{
	u8 *data_bytes = (u8 *)data;
	u8 checksum = 0;
	size_t i;

	for (i = 0; i < size; i++)
		checksum += data_bytes[i];

	return checksum;
}

static void wilco_ec_prepare(struct wilco_ec_message *msg,
			     struct wilco_ec_request *rq)
{
	memset(rq, 0, sizeof(*rq));

	/* Handle RAW messages */
	if (msg->flags & WILCO_EC_FLAG_RAW) {
		rq->reserved_raw = msg->data[0];
		msg->request_size--;
		memmove(msg->data, msg->data + 1, msg->request_size);
	}

	/* Fill in request packet */
	rq->struct_version = EC_MAILBOX_PROTO_VERSION;

	if (msg->flags & WILCO_EC_FLAG_PROPERTY)
		rq->mailbox_id = EC_MAILBOX_ID_PROPERTY;
	else
		rq->mailbox_id = EC_MAILBOX_ID_LEGACY;
	rq->mailbox_version = EC_MAILBOX_VERSION;
	rq->data_size = msg->request_size + EC_MAILBOX_DATA_EXTRA;
	rq->command = msg->command;

	/* Checksum header and data */
	rq->checksum = wilco_ec_checksum(rq, sizeof(*rq));
	rq->checksum += wilco_ec_checksum(msg->data, msg->request_size);
	rq->checksum = -rq->checksum;
}

static int wilco_ec_transfer(struct wilco_ec_device *ec,
			     struct wilco_ec_message *msg)
{
	struct wilco_ec_request rq;
	struct wilco_ec_response rs;
	u8 checksum;
	size_t skip_size;

	dev_dbg(ec->dev, "cmd=0x%02x flags=0x%02x rslen=%d rqlen=%d\n",
		msg->command, msg->flags, msg->response_size,
		msg->request_size);

	/* Prepare request packet */
	wilco_ec_prepare(msg, &rq);

	/* Write request header */
	cros_ec_lpc_io_bytes_mec(MEC_IO_WRITE, 0, sizeof(rq), (u8 *)&rq);

	/* Write request data */
	cros_ec_lpc_io_bytes_mec(MEC_IO_WRITE, sizeof(rq), msg->request_size,
				 msg->data);

	/*
	 * For raw requests fill the remaining input buffer with zeroes
	 * so the return buffer is easier to interpret.
	 */
	if (msg->flags & WILCO_EC_FLAG_RAW &&
	    sizeof(rq) + msg->request_size < EC_MAILBOX_DATA_SIZE) {
		u8 zero_buf[EC_MAILBOX_DATA_SIZE] = {0};
		size_t fill_bytes = sizeof(rq) + msg->request_size;

		cros_ec_lpc_io_bytes_mec(MEC_IO_WRITE, fill_bytes,
					 EC_MAILBOX_DATA_SIZE - fill_bytes,
					 zero_buf);
	}

	/* Start the command */
	outb(EC_MAILBOX_START_COMMAND, ec->io_command->start);

	/* Wait for it to complete */
	if (wilco_ec_response_timed_out(ec)) {
		dev_err(ec->dev, "response timed out\n");
		return -EIO;
	}

	/* Some commands will put the EC into a state where it cannot respond */
	if (msg->flags & WILCO_EC_FLAG_NO_RESPONSE) {
		dev_dbg(ec->dev, "EC does not respond to this command\n");
		return 0;
	}

	/* Check result */
	msg->result = inb(ec->io_data->start);
	if (msg->result != 0) {
		dev_err(ec->dev, "bad response: 0x%02x\n", msg->result);
		return -EIO;
	}

	/* Read back response */
	memset(&rs, 0, sizeof(rs));
	checksum = cros_ec_lpc_io_bytes_mec(MEC_IO_READ, 0, sizeof(rs),
					    (u8 *)&rs);
	if (checksum) {
		dev_err(ec->dev, "bad packet checksum 0x%02x\n", rs.checksum);
		return -EBADMSG;
	}
	msg->result = rs.result;

	/* EC always returns EC_MAILBOX_DATA_SIZE bytes */
	if (rs.data_size > EC_MAILBOX_DATA_SIZE) {
		dev_err(ec->dev, "packet too long (%lu bytes, expected %d)",
			rs.data_size, EC_MAILBOX_DATA_SIZE);
		return -EMSGSIZE;
	}

	/* Skip 1 response data byte if not a raw message */
	skip_size = (msg->flags & WILCO_EC_FLAG_RAW) ? 0 : 1;

	if (msg->response_size > rs.data_size - skip_size) {
		dev_err(ec->dev, "data too short (%lu bytes, expected %zu)",
			rs.data_size - skip_size, msg->response_size);
		return -EMSGSIZE;
	}

	/* Ignore response data bytes as requested */
	memcpy(msg->data, rs.data + skip_size, msg->response_size);

	/* Return actual amount of data received */
	return msg->response_size;
}

int wilco_ec_mailbox(struct wilco_ec_device *ec, u8 flags, u8 command,
		     const void *request_data, size_t request_size,
		     void *response_data, size_t response_size)
{
	struct wilco_ec_message msg = {
		.command = command,
		.flags = flags,
		.request_size = request_size,
		.response_size = response_size,
	};
	int ret;

#ifndef CONFIG_WILCO_EC_SYSFS_RAW
	if (flags & WILCO_EC_FLAG_RAW) {
		dev_err(ec->dev, "raw commands not enabled\n");
		return -EINVAL;
	}
#endif

	if (request_size > EC_MAILBOX_DATA_SIZE) {
		dev_err(ec->dev, "provided request data too large: %zu\n",
			request_size);
		return -EINVAL;
	}
	if (response_size > EC_MAILBOX_DATA_SIZE) {
		dev_err(ec->dev, "expected response data too large: %zu\n",
			response_size);
		return -EINVAL;
	}
	if (request_size && !request_data) {
		dev_err(ec->dev, "request data missing\n");
		return -EINVAL;
	}
	if (response_size && !response_data) {
		dev_err(ec->dev, "response data missing\n");
		return -EINVAL;
	}

	mutex_lock(&ec->lock);

	/* Copy request data if present */
	if (request_size)
		memcpy(msg.data, request_data, request_size);

	/* Do the EC transfer */
	ret = wilco_ec_transfer(ec, &msg);

	/* Copy response data if present */
	if (ret > 0 && response_size)
		memcpy(response_data, msg.data, response_size);

	/* Return error if message result is non-zero */
	if (ret >= 0 && msg.result)
		ret = -EBADMSG;

	mutex_unlock(&ec->lock);

	return ret;
}

static void wilco_ec_acpi_notify(acpi_handle device, u32 value, void *data)
{
	struct wilco_ec_device *ec = data;

	dev_info(ec->dev, "event: 0x%08x\n", value);
}

static struct resource *wilco_get_resource(struct platform_device *pdev,
					   int index)
{
	struct device *dev = &pdev->dev;
	struct resource *res;

	res = platform_get_resource(pdev, IORESOURCE_IO, index);
	if (!res) {
		dev_err(dev, "couldn't find IO resource %d\n", index);
		return NULL;
	}

	if (!devm_request_region(dev, res->start, resource_size(res),
				 dev_name(dev))) {
		dev_err(dev, "couldn't reserve IO region %d\n", index);
		return NULL;
	}

	return res;
}

static int wilco_ec_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct acpi_device *adev = ACPI_COMPANION(dev);
	struct wilco_ec_device *ec;
	acpi_status status;

	if (!adev)
		return -ENODEV;

	ec = devm_kzalloc(dev, sizeof(*ec), GFP_KERNEL);
	if (!ec)
		return -ENOMEM;
	platform_set_drvdata(pdev, ec);
	ec->dev = dev;
	mutex_init(&ec->lock);

	/* Prepare access to IO regions provided by ACPI */
	ec->io_data = wilco_get_resource(pdev, 0);	/* Host Data */
	ec->io_command = wilco_get_resource(pdev, 1);	/* Host Command */
	ec->io_packet = wilco_get_resource(pdev, 2);	/* MEC EMI */
	if (!ec->io_data || !ec->io_command || !ec->io_packet) {
		kfree(ec);
		return -ENODEV;
	}

	/* Create sysfs attributes for userspace interaction */
	if (wilco_ec_sysfs_init(dev) < 0) {
		dev_err(dev, "Failed to create sysfs attributes\n");
		kfree(ec);
		return -ENODEV;
	}

	/* Install ACPI handler for Notify events */
	status = acpi_install_notify_handler(adev->handle, ACPI_ALL_NOTIFY,
					     wilco_ec_acpi_notify, ec);
	if (ACPI_FAILURE(status)) {
		dev_err(dev, "Failed to register notifier %08x\n", status);
		wilco_ec_sysfs_destroy(dev);
		kfree(ec);
		return -ENODEV;
	}

	/* Initialize cros_ec register interface for communication */
	cros_ec_lpc_mec_init(ec->io_packet->start,
			     ec->io_packet->start + EC_MAILBOX_DATA_SIZE);

	return 0;
}

static int wilco_ec_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct acpi_device *adev = ACPI_COMPANION(dev);

	/* Remove sysfs attributes */
	wilco_ec_sysfs_destroy(dev);

	if (adev)
		acpi_remove_notify_handler(adev->handle, ACPI_ALL_NOTIFY,
					   wilco_ec_acpi_notify);

	/* Teardown cros_ec interface */
	cros_ec_lpc_mec_destroy();

	return 0;
}

static const struct acpi_device_id wilco_ec_acpi_device_ids[] = {
	{ "GOOG000C", 0 },
	{ }
};
MODULE_DEVICE_TABLE(acpi, wilco_ec_acpi_device_ids);

#ifdef CONFIG_PM_SLEEP
static int __maybe_unused wilco_ec_suspend(struct device *dev)
{
	return 0;
}

static int __maybe_unused wilco_ec_resume(struct device *dev)
{
	return 0;
}
#endif

const struct dev_pm_ops wilco_ec_pm_ops = {
	SET_LATE_SYSTEM_SLEEP_PM_OPS(wilco_ec_suspend, wilco_ec_resume)
};

static struct platform_driver wilco_ec_driver = {
	.driver = {
		.name = "wilco_ec",
		.acpi_match_table = wilco_ec_acpi_device_ids,
		.pm = &wilco_ec_pm_ops,
	},
	.probe = wilco_ec_probe,
	.remove = wilco_ec_remove,
};

module_platform_driver(wilco_ec_driver);

MODULE_AUTHOR("Duncan Laurie <dlaurie@google.com>");
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Chrome OS Wilco Embedded Controller driver");
MODULE_ALIAS("platform:wilco-ec");
