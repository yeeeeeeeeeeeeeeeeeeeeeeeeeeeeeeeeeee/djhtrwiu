// SPDX-License-Identifier: GPL-2.0
/*
 * wilco_ec_sysfs - Sysfs attributes for Wilco Embedded Controller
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

#include <linux/platform_device.h>
#include <linux/ctype.h>
#include <linux/sysfs.h>
#include "wilco_ec.h"

#define EC_COMMAND_EC_INFO		0x38
#define EC_INFO_SIZE			 9
#define EC_COMMAND_STEALTH_MODE		0xfc

#define PID_GLOBAL_MIC_MUTE_LED			0x0676
#define PID_FN_LOCK				0x067b
#define PID_PEAKSHIFT				0x0412
#define PID_NIC					0x04ea
#define PID_EXT_USB_PORT_EN			0x0612
#define PID_WIRELESS_SW_WLAN			0x0620
#define PID_AUTO_BOOT_ON_TRINITY_DOCK_ATTACH	0x0725
#define PID_ICH_AZALIA_EN			0x0a07
#define PID_SIGN_OF_LIFE_KBBL			0x058f
#define PID_ADV_BATT_CHARGING_MODE		0x04ed

/* Payload length for get/set properties */
#define PROPERTY_DATA_MAX_LENGTH 4
enum get_set_sync_cmd {
	GET = 0,
	SET = 1,
	SYNC = 4
};

#ifdef CONFIG_WILCO_EC_SYSFS_RAW

/* Payload length for raw sends/receives */
#define RAW_DATA_SIZE 32

/* Payload length for extended response */
#define RAW_DATA_SIZE_EXTENDED 256

/* Raw data buffer, large enough to hold extended responses */
static size_t raw_response_size;
static u8 raw_response_data[RAW_DATA_SIZE_EXTENDED];

/*
 * raw: write a raw command and return the result
 *
 * Bytes 0-1 indicate the message type:
 *  00 F0 = Execute Legacy Command
 *  00 F2 = Read/Write NVRAM Property
 * Byte 2 provides the command code
 * Bytes 3+ consist of the data passed in the request
 *
 * example: read the EC info type 1:
 *  # echo 00 f0 38 00 01 00 > raw
 *  # cat raw
 *  00 38 31 34 34 66 00 00 00 00 00 00 00 00 00 00 00...
 */

static ssize_t raw_show(struct device *dev,
			struct device_attribute *attr, char *buf)
{
	ssize_t count = 0;

	if (raw_response_size) {
		int i;

		for (i = 0; i < raw_response_size; ++i)
			count += scnprintf(buf + count, PAGE_SIZE - count,
					   "%02x ", raw_response_data[i]);

		count += scnprintf(buf + count, PAGE_SIZE - count, "\n");

		/* Only return response the first time it is read */
		raw_response_size = 0;
	}

	return count;
}

static ssize_t raw_store(struct device *dev,
			 struct device_attribute *attr,
			 const char *buf, size_t count)
{
	struct wilco_ec_device *ec = dev_get_drvdata(dev);
	struct wilco_ec_message msg;
	u8 raw_request_data[RAW_DATA_SIZE];
	int in_offset = 0;
	int out_offset = 0;
	int ret;

	while (in_offset < count) {
		char word_buf[RAW_DATA_SIZE];
		u8 byte;
		int start_offset = in_offset;
		int end_offset;

		/* Find the start of the byte */
		while (buf[start_offset] && isspace(buf[start_offset]))
			start_offset++;
		if (!buf[start_offset])
			break;

		/* Find the start of the next byte, if any */
		end_offset = start_offset;
		while (buf[end_offset] && !isspace(buf[end_offset]))
			end_offset++;
		if (start_offset > count || end_offset > count)
			break;
		if (start_offset > RAW_DATA_SIZE ||
		    end_offset > RAW_DATA_SIZE)
			break;

		/* Copy to a new NULL terminated string */
		memcpy(word_buf, buf + start_offset, end_offset - start_offset);
		word_buf[end_offset - start_offset] = '\0';

		/* Convert from hex string */
		ret = kstrtou8(word_buf, 16, &byte);
		if (ret)
			break;

		/* Fill this byte into the request buffer */
		raw_request_data[out_offset++] = byte;
		if (out_offset >= RAW_DATA_SIZE)
			break;

		in_offset = end_offset;
	}
	if (out_offset == 0)
		return -EINVAL;

	/* Clear response data buffer */
	memset(raw_response_data, 0, RAW_DATA_SIZE_EXTENDED);

	msg.type = raw_request_data[0] << 8 | raw_request_data[1];
	msg.flags = WILCO_EC_FLAG_RAW;
	msg.command = raw_request_data[2];
	msg.request_data = raw_request_data + 3;
	msg.request_size = out_offset - 3;
	msg.response_data = raw_response_data;
	msg.response_size = RAW_DATA_SIZE;

	/* Telemetry commands use extended response data */
	if (msg.type == WILCO_EC_MSG_TELEMETRY) {
		msg.flags |= WILCO_EC_FLAG_EXTENDED_DATA;
		msg.response_size = RAW_DATA_SIZE_EXTENDED;
	}

	ret = wilco_ec_mailbox(ec, &msg);
	if (ret < 0)
		return ret;
	raw_response_size = ret;
	return count;
}

#endif /* CONFIG_WILCO_EC_SYSFS_RAW */

/*
 * version: show EC version information
 */

struct ec_info {
	u8 index;
	const char *label;
};

static ssize_t wilco_ec_show_info(struct wilco_ec_device *ec, char *buf,
				  ssize_t count, struct ec_info *info)
{
	char result[EC_INFO_SIZE];
	struct wilco_ec_message msg = {
		.type = WILCO_EC_MSG_LEGACY,
		.command = EC_COMMAND_EC_INFO,
		.request_data = &info->index,
		.request_size = sizeof(info->index),
		.response_data = result,
		.response_size = EC_INFO_SIZE,
	};
	int ret;

	ret = wilco_ec_mailbox(ec, &msg);
	if (ret != EC_INFO_SIZE)
		return scnprintf(buf + count, PAGE_SIZE - count,
				 "%-12s : ERROR %d\n", info->label, ret);

	return scnprintf(buf + count, PAGE_SIZE - count,
			 "%-12s : %s\n", info->label, result);
}

static ssize_t version_show(struct device *dev,
			    struct device_attribute *attr, char *buf)
{
	struct wilco_ec_device *ec = dev_get_drvdata(dev);
	struct ec_info wilco_ec_info[] = {
		{ 0, "Label" },
		{ 1, "SVN Revision" },
		{ 2, "Model Number" },
		{ 3, "Build Date" },
		{ 0xff, NULL },
	};
	struct ec_info *info = wilco_ec_info;
	ssize_t c = 0;

	for (info = wilco_ec_info; info->label; info++)
		c += wilco_ec_show_info(ec, buf, c, info);

	return c;
}

static ssize_t stealth_mode_store(struct device *dev,
				  struct device_attribute *attr,
				  const char *buf, size_t count)
{
	struct wilco_ec_device *ec = dev_get_drvdata(dev);
	u8 param;
	struct wilco_ec_message msg = {
		.type = WILCO_EC_MSG_LEGACY,
		.command = EC_COMMAND_STEALTH_MODE,
		.request_data = &param,
		.request_size = sizeof(param),
	};
	int ret;
	bool enable;

	ret = kstrtobool(buf, &enable);
	if (ret)
		return ret;

	/* Invert input parameter, EC expects 0=on and 1=off */
	param = enable ? 0 : 1;

	ret = wilco_ec_mailbox(ec, &msg);
	if (ret < 0)
		return ret;

	return count;
}

/* ================ GET/SET properties =============== */

struct ec_property_get_request {
	u32 property_id;
	u8 length;
} __packed;

struct ec_property_set_request {
	u32 property_id;
	u8 length;
	u8 data[PROPERTY_DATA_MAX_LENGTH];
} __packed;

struct ec_property_response {
	u8 status;
	u8 sub_function;
	u32 property_id;
	u8 length;
	u8 data[PROPERTY_DATA_MAX_LENGTH];
} __packed;

/* Store a 32 bit property ID into an array or a field in a struct, LSB first */
static void fill_property_id(u32 property_id, u8 field[])
{
	field[0] =  property_id        & 0xFF;
	field[1] = (property_id >> 8)  & 0xFF;
	field[2] = (property_id >> 16) & 0xFF;
	field[3] = (property_id >> 24) & 0xFF;
}

/* Extract 32 bit property ID from an array or a field in a struct, LSB first */
static void extract_property_id(u32 *property_id, u8 field[])
{
	*property_id = (uint32_t)field[0]	|
		       (uint32_t)field[1] << 8  |
		       (uint32_t)field[2] << 16 |
		       (uint32_t)field[3] << 24;
}

/**
 * check_property_response() - Verify that the response from the EC is valid.
 * @ec: EC device
 * @rs: bytes sent back from the EC, filled into struct
 * @op: Which of [SET, GET, SYNC] we are responding to
 * @expected_property_id: Property ID that we were trying to read
 * @expected_length: Number of bytes of actual payload we expected
 * @expected_data: What we expect the EC to echo back for a SET. For SETting,
 *		   we don't know the response, so use NULL to ignore
 *
 * Return: 0 on success, negative error code on failure.
 */
static int check_property_response(struct wilco_ec_device *ec,
				   struct ec_property_response *rs,
				   enum get_set_sync_cmd cmd,
				   u32 expected_property_id, u8 expected_length,
				   u8 expected_data[])
{
	const char ERR_MSG[] =
		"returned_data[%d]=%02x does not match expected_data[%d]=%02x";
	u32 received_property_id;
	int i;

	/* check for success/failure flag */
	if (rs->status != 0) {
		dev_err(ec->dev, "EC reports failure to get property");
		return -EIO;
	}

	/* Which subcommand is the EC responding to? */
	if (rs->sub_function != cmd) {
		dev_err(ec->dev, "EC responding to the wrong one of SET/GET");
		return -EIO;
	}

	/* Check that returned property_id is what we expect */
	extract_property_id(&received_property_id, (u8 *) &(rs->property_id));
	if (received_property_id != expected_property_id) {
		dev_err(ec->dev,
			"EC responded to property_id 0x%08x, expected 0x%08x",
			received_property_id, expected_property_id);
		return -EBADMSG;
	}

	/* Did we get the correct number of bytes as a payload? */
	if (rs->length != expected_length) {
		dev_err(ec->dev, "EC returned %d bytes when we expected %d",
		rs->length, expected_length);
		return -EBADMSG;
	}

	/* Check that the actual data returned was what we expected */
	if (expected_length > 0 && expected_data != NULL) {
		for (i = 0; i < expected_length; i++) {
			if (rs->data[i] != expected_data[i]) {
				dev_err(ec->dev, ERR_MSG, i, rs->data[i],
					i, expected_data[i]);
				return -EBADMSG;
			}
		}
	}

	return 0;
}

static inline int check_get_property_response(struct wilco_ec_device *ec,
					      enum get_set_sync_cmd cmd,
					      struct ec_property_response *rs,
					      u32 expected_property_id,
					      u8 expected_length)
{
	return check_property_response(ec, rs, cmd, expected_property_id,
				       expected_length, NULL);
}

static inline int check_set_property_response(struct wilco_ec_device *ec,
					      struct ec_property_response *rs,
					      u32 expected_property_id,
					      u8 expected_length,
					      u8 expected_data[])
{
	return check_property_response(ec, rs, SET, expected_property_id, 1,
				       expected_data);
}

/**
 * get_ec_property() - Query a property from the EC
 * @ec: EC device to query
 * @cmd: either GET or SYNC
 * @property_id: Property ID
 * @result_length: Number of bytes expected in result
 * @result: Destination buffer for result
 *
 * Return: Number of bytes received, negative error code on failure.
 */
static int get_ec_property(struct wilco_ec_device *ec,
			   enum get_set_sync_cmd cmd, u32 property_id,
			   u8 result_length, u8 *result)
{
	int ret;
	int response_valid_flag;
	struct ec_property_get_request rq;
	struct ec_property_response rs;
	struct wilco_ec_message msg = {
		.type = WILCO_EC_MSG_PROPERTY,
		.flags = WILCO_EC_FLAG_RAW,
		.command = cmd,
		.request_data = &rq,
		.request_size = sizeof(rq),
		.response_data = &rs,
		.response_size = sizeof(rs),
	};

	/* Create the request struct */
	if (result_length < 1) {
		dev_err(ec->dev,
			"Requested %d bytes when getting property, min is 0\n",
			result_length);
		return -EINVAL;
	}
	if (result_length > PROPERTY_DATA_MAX_LENGTH) {
		dev_err(ec->dev,
			"Requested %d bytes when getting property, max is %d\n",
			result_length, PROPERTY_DATA_MAX_LENGTH);
		return -EINVAL;
	}
	fill_property_id(property_id, (u8 *) &(rq.property_id));
	rq.length = 0;

	/* send and receive */
	ret = wilco_ec_mailbox(ec, &msg);
	if (ret < 0) {
		dev_err(ec->dev, "Get Property 0x%08x command failed\n",
			property_id);
		return ret;
	}

	/* verify that the response was valid */
	response_valid_flag = check_get_property_response(ec, cmd, &rs,
							  property_id,
							  result_length);
	if (response_valid_flag < 0)
		return response_valid_flag;

	memcpy(result, &rs.data, result_length);
	return ret;
}

/**
 * set_ec_property() - Set a property on EC
 * @ec: EC device to use
 * @property_id: Property ID
 * @length: Number of bytes of args
 * @data: Buffer of args
 *
 * Return: Number of bytes received, negative error code on failure
 */
static int set_ec_property(struct wilco_ec_device *ec,
			   u32 property_id, u8 length, u8 *data)
{
	int ret, response_valid_flag;
	struct ec_property_set_request rq;
	struct ec_property_response rs;
	u8 request_length = sizeof(rq) - PROPERTY_DATA_MAX_LENGTH + length;
	struct wilco_ec_message msg = {
		.type = WILCO_EC_MSG_PROPERTY,
		.flags = WILCO_EC_FLAG_RAW,
		.command = SET,
		.request_data = &rq,
		.request_size = request_length,
		.response_data = &rs,
		.response_size = sizeof(rs),
	};

	/* make request */
	if (length < 1) {
		dev_err(ec->dev,
			"Sending %d bytes when setting property, min is 0",
			length);
		return -EINVAL;
	}
	if (length > PROPERTY_DATA_MAX_LENGTH) {
		dev_err(ec->dev,
			"Sending %d bytes when setting property, max is %d",
			length, PROPERTY_DATA_MAX_LENGTH);
		return -EINVAL;
	}
	fill_property_id(property_id, (u8 *) &(rq.property_id));
	rq.length = length;
	memcpy(rq.data, data, length);

	/* send and receive */
	ret = wilco_ec_mailbox(ec, &msg);
	if (ret < 0) {
		dev_err(ec->dev, "Set Property 0x%08x command failed\n",
			property_id);
		return ret;
	}

	/* verify that the response was valid, EC echoing back stored value */
	response_valid_flag = check_set_property_response(ec, &rs, property_id,
							  length, data);
	if (response_valid_flag < 0)
		return response_valid_flag;

	return ret;
}

/**
 * get_boolean_ec_property() - Get a boolean property from EC.
 * @dev: EC device to use
 * @cmd: Either GET or SYNC
 * @property_id: Property ID
 * @result: Destination buffer to be filled
 *
 * Return: Number or bytes copied into result, negative error code on failure.
 */
static int get_boolean_ec_property(struct device *dev,
				   enum get_set_sync_cmd cmd, u32 property_id,
				   u8 *result)
{
	struct wilco_ec_device *ec = dev_get_drvdata(dev);
	int ret;

	ret = get_ec_property(ec, cmd, property_id, 1, result);
	if (ret < 0)
		return ret;

	/* convert the raw byte response into ascii */
	switch (result[0]) {
	case 0:
		result[0] = '0';
		break;
	case 1:
		result[0] = '1';
		break;
	default:
		dev_err(ec->dev, "Expected 0 or 1 as response, got %02x",
			result[0]);
		return -EBADMSG;
	}

	scnprintf(result+1, 2, "\n"); //tack on a newline
	return 2; //number of bytes copied into result
}

/**
 * set_boolean_ec_property() - Set a boolean property on EC
 * @dev: EC device to use
 * @property_id: Property ID
 * @buf: Source buffer of ASCII string, parseable by kstrtou8().
 *       0 means disable, anything else means enable
 * @count: Number of bytes in input buffer
 *

 * Return: Number of bytes consumed from input buffer (all of them),
 *         negative error code on failure.
 */
static int set_boolean_ec_property(struct device *dev,
				   u32 property_id, const char *buf,
				   size_t count)
{
	u8 param;
	int ret;
	struct wilco_ec_device *ec = dev_get_drvdata(dev);

	/* Convert string to u8, then convert any non-zero u8 to 1.
	 * this is important because the EC only looks at the LSB of the arg
	 */
	ret = kstrtou8(buf, 0, &param);
	if (ret) {
		dev_err(dev, "unable to parse input into a u8");
		return ret;
	}
	param = param ? 1 : 0;

	ret = set_ec_property(ec, property_id, 1, &param);
	if (ret < 0)
		return ret;

	return count;
}

/* macro to make it easy to define RW boolean attributes */
#define make_boolean_RW_attribute(_name, property_id, set_sync_command) \
	static ssize_t _name##_show(struct device *dev,\
				   struct device_attribute *attr,\
				   char *buf)\
	{\
		return get_boolean_ec_property(dev, property_id, buf);\
	} \
\
	static ssize_t _name##_store(struct device *dev,\
				    struct device_attribute *attr,\
				    const char *buf, size_t count)\
	{\
		return set_boolean_ec_property(dev, set_sync_command,\
					      property_id, buf, count);\
	} \
	static DEVICE_ATTR_RW(_name)

/* All of these use SET, except for wireless_sw_wlan, which uses SYNC */
make_boolean_RW_attribute(global_mic_mute_led, PID_GLOBAL_MIC_MUTE_LED, SET);
make_boolean_RW_attribute(fn_lock, PID_FN_LOCK, SET);
make_boolean_RW_attribute(nic, PID_NIC, SET);
make_boolean_RW_attribute(peakshift, PID_PEAKSHIFT, SET);
make_boolean_RW_attribute(ext_usb_port_en, PID_EXT_USB_PORT_EN, SET);
make_boolean_RW_attribute(wireless_sw_wlan, PID_WIRELESS_SW_WLAN, SYNC);
make_boolean_RW_attribute(auto_boot_on_trinity_dock_attach,
			  PID_AUTO_BOOT_ON_TRINITY_DOCK_ATTACH, SET);
make_boolean_RW_attribute(ich_azalia_en, PID_ICH_AZALIA_EN, SET);
make_boolean_RW_attribute(sign_of_life_kbbl, PID_SIGN_OF_LIFE_KBBL, SET);
make_boolean_RW_attribute(mode, PID_ADV_BATT_CHARGING_MODE, SET);

static DEVICE_ATTR_RO(version);
static DEVICE_ATTR_WO(stealth_mode);
#ifdef CONFIG_WILCO_EC_SYSFS_RAW
static DEVICE_ATTR_RW(raw);
#endif

static struct attribute *wilco_ec_attrs[] = {
	&dev_attr_version.attr,
	&dev_attr_stealth_mode.attr,
	&dev_attr_global_mic_mute_led.attr,
	&dev_attr_fn_lock.attr,
	&dev_attr_nic.attr,
	&dev_attr_peakshift.attr,
	&dev_attr_ext_usb_port_en.attr,
	&dev_attr_wireless_sw_wlan.attr,
	&dev_attr_auto_boot_on_trinity_dock_attach.attr,
	&dev_attr_ich_azalia_en.attr,
	&dev_attr_sign_of_life_kbbl.attr,
	&dev_attr_mode.attr,
#ifdef CONFIG_WILCO_EC_SYSFS_RAW
	&dev_attr_raw.attr,
#endif
	NULL
};
ATTRIBUTE_GROUPS(wilco_ec);

int wilco_ec_sysfs_init(struct wilco_ec_device *ec)
{
	return sysfs_create_groups(&ec->dev->kobj, wilco_ec_groups);
}

void wilco_ec_sysfs_remove(struct wilco_ec_device *ec)
{
	sysfs_remove_groups(&ec->dev->kobj, wilco_ec_groups);
}
