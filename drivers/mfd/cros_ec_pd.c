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
 *
 * This driver uses the Chrome OS EC byte-level message-based protocol for
 * communicating the keyboard state (which keys are pressed) from a keyboard EC
 * to the AP over some bus (such as i2c, lpc, spi).  The EC does debouncing,
 * but everything else (including deghosting) is done here.  The main
 * motivation for this is to keep the EC firmware as simple as possible, since
 * it cannot be easily upgraded and EC flash/IRAM space is relatively
 * expensive.
 */

#include <linux/acpi.h>
#include <linux/firmware.h>
#include <linux/kernel.h>
#include <linux/kobject.h>
#include <linux/mfd/cros_ec.h>
#include <linux/mfd/cros_ec_pd.h>
#include <linux/module.h>

#include "cros_ec_dev.h"

/* Store our EC device pointer so we can send update-related EC commands. */
static struct cros_ec_device *cros_ec;

/**
 * firmware_images - Keep this updated with the latest RW FW + hash for each
 * PD device. Indexed by device ID: ID #0 is "no device".
 */
static struct cros_ec_pd_firmware_image firmware_images[PD_DEVICE_COUNT] = {
	/* PD_DEVICE_NONE */
	{
		.filename = NULL
	},
	/* PD_DEVICE_ZINGER */
	{
		.filename = "cros-pd/zinger_000001.bin",
		.hash = { 0x59, 0xfb, 0x54, 0x31, 0x9b,
			  0xdc, 0x03, 0x8d, 0x38, 0xad,
			  0x50, 0xee, 0x3a, 0xf1, 0xe9,
			  0xba, 0xc5, 0xaa, 0x18, 0xe7 },
	},
};

/**
 * cros_ec_pd_get_status - Get info about a possible PD device attached to a
 * given port. Returns 0 on success, <0 on failure.
 *
 * @dev: PD device
 * @ec_dev: EC device
 * @sub_device: Passthru device #
 * @port: Port # on device
 * @result: Stores received EC command result, on success
 * @hash_entry: Stores received PD device RW FW info, on success
 */
static int cros_ec_pd_get_status(struct device *dev,
				 struct cros_ec_device *ec_dev,
				 int8_t sub_device,
				 int port,
				 uint32_t *result,
				 struct ec_params_usb_pd_rw_hash_entry
					*hash_entry)
{
	int ret;
	struct cros_ec_command msg = { 0 };
	struct ec_params_usb_pd_info_request info_request;

	if (!ec_dev) {
		dev_err(dev, "No ec_dev device\n");
		return -1;
	}

	info_request.port = port;

	msg.command = EC_CMD_USB_PD_DEV_INFO |
		      EC_CMD_PASSTHRU_OFFSET(sub_device);
	msg.indata = (uint8_t *)hash_entry;
	msg.insize = sizeof(*hash_entry);
	msg.outdata = (uint8_t *)&info_request;
	msg.outsize = sizeof(info_request);

	ret = cros_ec_cmd_xfer(ec_dev, &msg);
	if (ret < 0) {
			dev_err(dev, "Unable to get device status (err:%d)\n",
				ret);
			return ret;
	}

	*result = msg.result;
	return 0;
}

/**
 * cros_ec_pd_send_hash_entries - Inform the EC of all PD devices for which we
 * have firmware available. Returns 0 on success, <0 on failure.
 *
 * @dev: device
 * @ec_dev: EC device
 * @sub_device: Passthru device #
 */
static int cros_ec_pd_send_hash_entries(struct device *dev,
					struct cros_ec_device *ec_dev,
					int8_t sub_device)
{
	int i, ret;
	struct cros_ec_command msg = { 0 };
	struct ec_params_usb_pd_rw_hash_entry hash_entry;

	if (!ec_dev) {
		dev_err(dev, "No ec_dev device\n");
		return -1;
	}

	msg.command = EC_CMD_USB_PD_RW_HASH_ENTRY |
		      EC_CMD_PASSTHRU_OFFSET(sub_device);
	msg.indata = NULL;
	msg.insize = 0;
	msg.outdata = (uint8_t *)&hash_entry;
	msg.outsize = sizeof(hash_entry);

	for (i = 0; i < PD_DEVICE_COUNT; ++i) {
		if (firmware_images[i].filename == NULL)
			continue;

		memcpy(hash_entry.dev_rw_hash.b, firmware_images[i].hash,
		       SHA1_DIGEST_SIZE);
		hash_entry.dev_id = i;
		ret = cros_ec_cmd_xfer(ec_dev, &msg);
		if (ret < 0) {
			dev_err(dev, "Unable to send device hash (err:%d)\n",
				ret);
			return ret;
		}
	}

	return 0;
}

/**
 * send_pd_fw_update_cmd - Send EC_CMD_USB_PD_FW_UPDATE command to perform
 * update-related operation.
 *
 * @ec_dev: EC device
 * @msg: EC command message with non-size parameters already set
 * @cmd: fw_update command
 * @size: pd command payload size in bytes
 */
static int send_pd_fw_update_cmd(
	struct cros_ec_device *ec_dev,
	struct cros_ec_command *msg,
	uint8_t cmd,
	uint32_t size)
{
	struct ec_params_usb_pd_fw_update *pd_cmd =
		(struct ec_params_usb_pd_fw_update *)msg->outdata;

	pd_cmd->cmd = cmd;
	pd_cmd->size = size;
	msg->outsize = pd_cmd->size + sizeof(*pd_cmd);

	return cros_ec_cmd_xfer(ec_dev, msg);
}


/**
 * send_pd_fw_update_cmd - Send EC_CMD_USB_PD_FW_UPDATE command to perform
 * update-related operation.
 *
 * @dev: PD device
 * @ec_dev: EC device
 * @fw: RW FW update file
 * @sub_device: Pass-through sub-device to update
 * @port: Port# to which update device is attached
 */
static int cros_ec_pd_fw_update(struct device *dev,
				struct cros_ec_device *ec_dev,
				const struct firmware *fw,
				uint8_t sub_device, uint8_t port)
{
	struct cros_ec_command msg = { 0 };

	int step = 96;
	int i, ret;

	uint8_t cmd_buf[sizeof(struct ec_params_usb_pd_fw_update) + step];
	struct ec_params_usb_pd_fw_update *pd_cmd =
		(struct ec_params_usb_pd_fw_update *)cmd_buf;
	uint8_t *pd_cmd_data = cmd_buf + sizeof(*pd_cmd);

	/* Common host command */
	msg.command = EC_CMD_USB_PD_FW_UPDATE |
		      EC_CMD_PASSTHRU_OFFSET(sub_device);
	msg.indata = NULL;
	msg.insize = 0;
	msg.outdata = (uint8_t *)pd_cmd;

	/* Common dev_id / port */
	pd_cmd->dev_id = sub_device;
	pd_cmd->port = port;

	/* First erase hash */
	for (i = 0; i < SHA1_DIGEST_SIZE; ++i)
		pd_cmd_data[i] = 0;
	ret = send_pd_fw_update_cmd(ec_dev, &msg, USB_PD_FW_FLASH_HASH,
				   SHA1_DIGEST_SIZE);
	if (ret < 0) {
		dev_err(dev, "Unable to clear PD hash (err:%d)\n", ret);
		return ret;
	}

	/* Reboot PD */
	ret = send_pd_fw_update_cmd(ec_dev, &msg, USB_PD_FW_REBOOT, 0);
	if (ret < 0) {
		dev_err(dev, "Unable to reboot PD (err:%d)\n", ret);
		return ret;
	}

	/* Erase RW flash */
	ret = send_pd_fw_update_cmd(ec_dev, &msg, USB_PD_FW_FLASH_ERASE, 0);
	if (ret < 0) {
		dev_err(dev, "Unable to erase PD RW flash (err:%d)\n", ret);
		return ret;
	}

	/* Write RW flash */
	for (i = 0; i < fw->size; i += step) {
		int size = min(fw->size - i, (size_t)step);
		memcpy(pd_cmd_data, fw->data + i, size);
		ret = send_pd_fw_update_cmd(ec_dev, &msg,
					    USB_PD_FW_FLASH_WRITE, size);
		if (ret < 0) {
			dev_err(dev, "Unable to write PD RW flash (err:%d)\n",
				ret);
			return ret;
		}
	}

	/* Write expected flash hash */
	memcpy(pd_cmd_data, fw->data + fw->size - SHA1_DIGEST_SIZE,
		SHA1_DIGEST_SIZE);
	ret = send_pd_fw_update_cmd(ec_dev, &msg, USB_PD_FW_FLASH_HASH,
				    SHA1_DIGEST_SIZE);
	if (ret < 0) {
		dev_err(dev, "Unable to write PD flash (err:%d)\n", ret);
		return ret;
	}

	return 0;
}

/**
 * acpi_cros_ec_pd_notify - Upon receiving a notification host event from the
 * EC, probe the status of attached PD devices and kick off an RW firmware
 * update if needed.
 */
static void acpi_cros_ec_pd_notify(struct acpi_device *acpi_device, u32 event)
{
	const struct firmware *fw;
	struct ec_params_usb_pd_rw_hash_entry hash_entry;
	struct device *dev = &acpi_device->dev;
	char *file;
	uint32_t result;
	uint8_t id;
	int ret, i;

	if (!cros_ec) {
		dev_err(dev, "No cros_ec device found\n");
		return;
	}

	/* Received notification, send command to check on PD status. */
	for (i = 0; i < PD_MAX_PORTS; ++i) {
		ret = cros_ec_pd_get_status(dev, cros_ec, SUB_DEVICE_PD_MCU, i,
					    &result, &hash_entry);
		if (ret < 0) {
			dev_err(dev, "Can't get device status (err:%d)\n",
				ret);
			return;
		} else if (result == EC_RES_SUCCESS) {
			id = hash_entry.dev_id;

			/* Device found, should we update firmware? */
			if (id != PD_DEVICE_NONE &&
			    id < PD_DEVICE_COUNT &&
			    memcmp(hash_entry.dev_rw_hash.b,
				   firmware_images[id].hash,
				   SHA1_DIGEST_SIZE) != 0) {
					file = firmware_images[id].filename;
					ret = request_firmware(&fw, file, dev);
					if (ret) {
						dev_err(dev, "Error, can't load file %s\n",
							file);
						continue;
					}

					if (fw->size > PD_RW_IMAGE_SIZE) {
						dev_err(dev, "Firmware file %s is too large\n",
							file);
						goto done;
					}

					/* Update firmware */
					cros_ec_pd_fw_update(dev,
						cros_ec,
						fw,
						SUB_DEVICE_PD_MCU,
						0);

done:
					release_firmware(fw);
			} else {
				/* Don't update firmware. */
			}
		}
		/* Non-success status, we've probed every port that exists. */
		else
			break;
	}

}

static int acpi_cros_ec_pd_add(struct acpi_device *acpi_device)
{
	struct device *dev = &acpi_device->dev;

	cros_ec_pd_send_hash_entries(dev, cros_ec, SUB_DEVICE_PD_MCU);

	return 0;
}

static int acpi_cros_ec_pd_remove(struct acpi_device *acpi_device)
{
	return 0;
}

static umode_t cros_ec_pd_attrs_are_visible(struct kobject *kobj,
					    struct attribute *a, int n)
{
	struct device *dev = container_of(kobj, struct device, kobj);
	struct cros_ec_dev *ec = container_of(dev, struct cros_ec_dev,
					      class_dev);
	uint32_t result;
	struct ec_params_usb_pd_rw_hash_entry hash_entry;

	/* Check if a PD MCU is present */
	if (ec && ec->ec_dev &&
	    cros_ec_pd_get_status(dev, ec->ec_dev, SUB_DEVICE_PD_MCU, 0,
				  &result, &hash_entry) >= 0) {
		/*
		 *  Save our ec pointer so we can conduct transactions.
		 * TODO(shawnn): Find a better way to access the ec pointer.
		 */
		if (!cros_ec)
			cros_ec = ec->ec_dev;
		return a->mode;
	}

	return 0;
}

static ssize_t show_firmware_images(struct device *dev,
				    struct device_attribute *attr, char *buf) {
	int size = 0;
	int i;

	for (i = 0; i < PD_DEVICE_COUNT; ++i) {
		if (firmware_images[i].filename == NULL)
			size += scnprintf(buf + size, PAGE_SIZE, "%d: NONE\n",
					  i);
		else
			size += scnprintf(buf + size, PAGE_SIZE, "%d: %s\n", i,
					  firmware_images[i].filename);
	}

	return size;
}


static DEVICE_ATTR(firmware_images, S_IRUGO, show_firmware_images, NULL);

static struct attribute *__pd_attrs[] = {
	&dev_attr_firmware_images.attr,
	NULL,
};

struct attribute_group cros_ec_pd_attr_group = {
	.name = "pd",
	.attrs = __pd_attrs,
	.is_visible = cros_ec_pd_attrs_are_visible,
};

/**
 * TODO(shawnn): Find an alternative notification method for devices which
 * don't use ACPI.
 */
static const struct acpi_device_id pd_device_ids[] = {
	{ "GOOG0003", 0 },
	{ }
};

MODULE_DEVICE_TABLE(acpi, pd_device_ids);

static struct acpi_driver acpi_cros_ec_pd_driver = {
	.name = "cros_ec_pd",
	.class = "cros_ec_pd",
	.ids = pd_device_ids,
	.ops = {
	  .add = acpi_cros_ec_pd_add,
	  .remove = acpi_cros_ec_pd_remove,
	  .notify = acpi_cros_ec_pd_notify,
	},
};

module_acpi_driver(acpi_cros_ec_pd_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("ChromeOS power device driver");
