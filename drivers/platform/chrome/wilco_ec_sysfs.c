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

/* Global mic mute LED enable (GPIO nF4_LED) */
#define PID_GLOBAL_MIC_MUTE_LED 0x0676

#ifdef CONFIG_WILCO_EC_SYSFS_RAW

#define RAW_DATA_SIZE 32

/* Raw data buffer */
static u8 raw_response_data[RAW_DATA_SIZE];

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
	int i;

	for (i = 0; i < RAW_DATA_SIZE; ++i)
		count += scnprintf(buf + count, PAGE_SIZE - count,
				   "%02x ", raw_response_data[i]);

	count += scnprintf(buf + count, PAGE_SIZE - count, "\n");
	return count;
}

static ssize_t raw_store(struct device *dev,
			 struct device_attribute *attr,
			 const char *buf, size_t count)
{
	struct wilco_ec_device *ec = dev_get_drvdata(dev);
	u8 flags = WILCO_EC_FLAG_RAW;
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
	memset(raw_response_data, 0, RAW_DATA_SIZE);

	/* Determine the request type */
	if (raw_request_data[0] == 0x00 && raw_request_data[1] == 0xF0) {
		flags |= WILCO_EC_FLAG_LEGACY;
	} else if (raw_request_data[0] == 0x00 && raw_request_data[1] == 0xF2) {
		flags |= WILCO_EC_FLAG_PROPERTY;
	} else {
		dev_err(ec->dev, "Invalid request type: %02x %02x\n",
			raw_request_data[0], raw_request_data[1]);
		return -EINVAL;
	}

	/* Send the requested command + data as raw transaction */
	ret = wilco_ec_mailbox(ec, flags, raw_request_data[2],
			       raw_request_data + 3, out_offset - 3,
			       raw_response_data, RAW_DATA_SIZE);
	if (ret < 0)
		return ret;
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
	int ret;

	ret = wilco_ec_sendrecv(ec, WILCO_EC_FLAG_LEGACY, EC_COMMAND_EC_INFO,
				info->index, result, EC_INFO_SIZE);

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

/*
 * stealth: Enable/disable stealth mode
 *  0: Enable
 *  1: Disable
 */

static ssize_t stealth_mode_store(struct device *dev,
				  struct device_attribute *attr,
				  const char *buf, size_t count)
{
	struct wilco_ec_device *ec = dev_get_drvdata(dev);
	u8 param;
	int ret;

	ret = kstrtou8(buf, 0, &param);
	if (ret)
		return ret;

	ret = wilco_ec_send(ec, WILCO_EC_FLAG_LEGACY,
			    EC_COMMAND_STEALTH_MODE, param);
	if (ret < 0)
		return ret;

	return count;
}



/* ================ GET/SET properties =============== */

/* store a 32 bit property ID into an array of bytes, LSB first */
static void propID_to_byte_array(u32 prop_id, u8 result[])
{
	result[0] =  prop_id        & 0xFF;
	result[1] = (prop_id >> 8)  & 0xFF;
	result[2] = (prop_id >> 16) & 0xFF;
	result[3] = (prop_id >> 24) & 0xFF;
}

/* Verify that the response from the EC is valid
 *
 * response[0] is set by EC to 0 on success, 1 on failure. response[1] is an
 * echo of the command sent, in this case is should be 0 for GET (as opposed to
 * 1 for SET). response[2-5] are the propID that the EC is responding about,
 * and response[6] is the number of bytes in the actual payload of response.
 *
 * @ec:				EC device
 * @response:			Raw array of bytes sent back from the EC
 * @prop_id:			Property ID that we were trying to read
 * @expected_length:		Number of bytes of actual payload we expected
 *
 * @return			0 on success, negative error code on failure
 */
static int check_get_property_response(struct wilco_ec_device *ec, u8 *response,
				       u32 prop_id, int expected_length)
{
	int i;
	u8 expected_propID[4];


	/* check for success/failure flag */
	if ((u8) response[0] != 0) {
		dev_err(ec->dev, "EC reports failure to get property");
		return -EIO;
	}

	/* 0 means EC responding to GET cmd, 1 means SET cmd */
	if ((u8) response[1] != 0) {
		dev_err(ec->dev, "EC responding to SET command, not GET");
		return -EIO;
	}

	/* Check that returned propID is what we expect */
	propID_to_byte_array(prop_id, expected_propID);
	for (i = 0; i < 4; i++) {
		if ((u8) response[2+i] != expected_propID[i]) {
			dev_err(ec->dev, "EC returned result for wrong propID");
			return -EIO;
		}
	}

	/* Did we get the correct number of bytes as a payload? */
	if ((u8)response[6] != expected_length) {
		dev_err(ec->dev, "EC returned result with wrong length");
		return -EIO;
	}
	return 0;
}

/* Query a property from the EC
 *
 * This formats the request:
 * byte 0: propID bits 0:7
 * byte 1: propID bits 8:15
 * byte 2: propID bits 16:23
 * byte 3: propID bits 24:31
 * byte 4: length of additional args, in this case 0
 * This request is sent using wilco_ec_mailbox() with command 0, which means GET
 * The response that is returned has 7 bytes of header, followed by the payload.
 *
 * @ec:					EC device to query
 * @prop_id:			Property ID
 * @result_length:		Number of bytes expected in result
 * @result:				Destination buffer for result
 *
 * @return number of bytes received, negative error code on failure
 */
static int get_ec_property(struct wilco_ec_device *ec, u32 prop_id,
			   u8 result_length, u8 *result)
{
	u8 flags;
	int ret;
	int response_valid_flag;
	u8 total_response_length = 7+result_length;
	u8 request_payload_length = 5;
	u8 request_payload[request_payload_length];

	// TODO error check on data length
	/* create the request */
	propID_to_byte_array(prop_id, request_payload);
	request_payload[4] = 0;

	/* send and receive */
	flags = WILCO_EC_FLAG_RAW | WILCO_EC_FLAG_PROPERTY;
	ret = wilco_ec_mailbox(ec, flags, 0, request_payload,
			       request_payload_length,
			       result, total_response_length);

	/* verify that the response was valid */
	response_valid_flag = check_get_property_response(
					ec, result,
					PID_GLOBAL_MIC_MUTE_LED,
					result_length);
	if (response_valid_flag < 0)
		return response_valid_flag;
	return ret;
}

/* Set a property on EC
 *
 * This formats the request:
 * byte 0: propID bits 0:7
 * byte 1: propID bits 8:15
 * byte 2: propID bits 16:23
 * byte 3: propID bits 24:31
 * byte 4: length of additional args
 * byte 5-n: additional args
 * This request is sent using wilco_ec_mailbox() with command 1, which means SET
 * The response that is returned has 7 bytes of header, followed by the payload,
 * but we ignore the response TODO
 *
 * @ec:			EC device to use
 * @prop_id:	Property ID
 * @length:		Number of bytes of args
 * @data:		Buffer of args
 *
 * @return number of bytes received, negative error code on failure
 */
static int set_ec_property(struct wilco_ec_device *ec, u32 prop_id,
						   u8 length, u8 *data)
{
	u8 flags;
	const u8 payload_length = 5+length;
	u8 payload[payload_length];

	// TODO error check on data length
	/* 4 byte PropID + 1 byte length + variable payload length */
	propID_to_byte_array(prop_id, payload);
	payload[4] = length;
	memcpy(payload+5, data, length);

	dev_dbg(ec->dev, payload);

	flags = WILCO_EC_FLAG_RAW | WILCO_EC_FLAG_PROPERTY;
	return wilco_ec_mailbox(ec, flags, 1, payload, payload_length, NULL, 0);
	// TODO check mailbox response of EC to verify success
}


/* Get a boolean property from EC
 *
 * @dev:		EC device to use
 * @prop_id:	Property ID
 * @result:		Destination buffer to be filled
 *
 * @return negative error code on failure
 */
static int get_boolean_ec_property(struct device *dev, u32 prop_id, u8 *result)
{
	struct wilco_ec_device *ec = dev_get_drvdata(dev);
	int ret = get_ec_property(ec, prop_id, 1, result);

	if (ret < 0)
		return ret;

	/* convert the raw byte response into ascii */
	switch (result[7]) {
	case 0:
		result[0] = '0';
		break;
	case 1:
		result[0] = '1';
		break;
	default:
		dev_err(ec->dev, "Expected 0 or 1 as response.");
		return -EBADMSG;
	}
	/* number of bytes copied into result */
	return 1;
}

/* Set a boolean property on EC
 *
 * @dev:	EC device to use
 * @prop_id:	Property ID
 * @buf:	Source buffer of ASCII string, parseable to int by kstrtou8()
 * @count:	Number of bytes in input buffer
 *
 * @return number of bytes consumed from input buffer (all of them),
 * negative error code on failure
 */
static int set_boolean_ec_property(struct device *dev, u32 prop_id,
				   const char *buf, size_t count)
{
	u8 param;
	int ret;
	struct wilco_ec_device *ec = dev_get_drvdata(dev);

	/* convert string to u8 */
	ret = kstrtou8(buf, 0, &param);
	if (ret)
		return ret;

	ret = set_ec_property(ec, prop_id, 1, &param);
	if (ret < 0)
		return ret;

	return count;
}


static ssize_t global_mic_mute_led_show(struct device *dev,
					struct device_attribute *attr,
					char *buf)
{
	return get_boolean_ec_property(dev, PID_GLOBAL_MIC_MUTE_LED, buf);
}

static ssize_t global_mic_mute_led_store(struct device *dev,
					 struct device_attribute *attr,
					 const char *buf, size_t count)
{
	return set_boolean_ec_property(dev, PID_GLOBAL_MIC_MUTE_LED,
				       buf, count);
}


static DEVICE_ATTR_RO(version);
static DEVICE_ATTR_WO(stealth_mode);
static DEVICE_ATTR_RW(global_mic_mute_led);
#ifdef CONFIG_WILCO_EC_SYSFS_RAW
static DEVICE_ATTR_RW(raw);
#endif

static struct attribute *wilco_ec_attrs[] = {
	&dev_attr_version.attr,
	&dev_attr_stealth_mode.attr,
	&dev_attr_global_mic_mute_led.attr,
#ifdef CONFIG_WILCO_EC_SYSFS_RAW
	&dev_attr_raw.attr,
#endif
	NULL
};
ATTRIBUTE_GROUPS(wilco_ec);

int wilco_ec_sysfs_init(struct device *dev)
{
	return sysfs_create_groups(&dev->kobj, wilco_ec_groups);
}

void wilco_ec_sysfs_destroy(struct device *dev)
{
	sysfs_remove_groups(&dev->kobj, wilco_ec_groups);
}
