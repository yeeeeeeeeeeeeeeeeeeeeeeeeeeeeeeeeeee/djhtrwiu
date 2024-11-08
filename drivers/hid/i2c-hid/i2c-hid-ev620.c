// SPDX-License-Identifier: GPL-2.0
/*
 * Driver for the EV620 HPS device that use the i2c-hid protocol.
 *
 * Copyright 2024 Egis Vision Inc.
 */

#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/hid.h>
#include <linux/i2c.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/version.h>
#include "i2c-hid.h"

/*
 * Commands
 */
#define VCMD_DEV_DATARD             0x00
#define VCMD_DEV_DATAWR             0x01
#define VCMD_DEV_I2CRD              0x04
#define VCMD_DEV_FW_TRANSFER_START  0x19
#define VCMD_DEV_CALL_FW_INIT       0x1A
#define VCMD_DEV_GET_CRC            0x1B
#define VCMD_HID_BRI_RESET          0xFF

enum {
	EV_SENSOR_EV706 = 1,
	EV_SENSOR_GC6133
};

static int ev620_send_command(struct i2c_client *client, u8 vendor_cmd,
			      u32 addr, const u8 *tx_data, u8 tx_len,
			      u8 *rx_data, u8 rx_len)
{
#define EV620_MAX_TX_LEN 255
#define EV620_MAX_RX_LEN 64
#define EV620_TX_HDR_SIZE 16
#define EV620_RX_HDR_SIZE 6
	u8 buffer[EV620_MAX_TX_LEN] = { 0x00, 0x03, 0x3E, 0x03, 0x00, 0x0E, 0x10, 0x00, 0x0E, };
	static u8 packetid;
	struct i2c_msg msg = {};
	int ret;

	if (tx_len > (ARRAY_SIZE(buffer) - EV620_TX_HDR_SIZE))
		return -EINVAL;

	if (rx_len > (EV620_MAX_RX_LEN - EV620_RX_HDR_SIZE))
		return -EINVAL;

	get_random_bytes(&packetid, sizeof(packetid));  // Generate a random byte

	buffer[9] = vendor_cmd;
	buffer[10] = tx_len;
	buffer[11] = packetid;
	buffer[12] = addr;
	buffer[13] = addr >> 8;
	buffer[14] = addr >> 16;
	buffer[15] = addr >> 24;

	msg.buf = buffer;
	msg.addr = client->addr;
	msg.len = EV620_TX_HDR_SIZE;
	if (tx_data) {
		memcpy(buffer + msg.len, tx_data, tx_len);
		msg.len += tx_len;
	}

	ret = i2c_transfer(client->adapter, &msg, 1);
	if (ret < 0)
		return ret;

	usleep_range(2000, 4000);

	switch (vendor_cmd) {
	case VCMD_DEV_FW_TRANSFER_START:
	case VCMD_HID_BRI_RESET:
		return 0;
	}

	msg.flags = I2C_M_RD;
	msg.len = EV620_MAX_RX_LEN;

	ret = i2c_transfer(client->adapter, &msg, 1);
	if (ret < 0)
		return ret;

	if (!tx_data && !rx_data)
		return 0;

	if (((buffer[0] == 0x00) && (buffer[1] == 0x00)) || (buffer[5] != packetid))
		return -EIO;

	if (rx_len && rx_data)
		memcpy(rx_data, buffer + EV620_RX_HDR_SIZE, rx_len);

	return 0;
}

static int ev620_i2c_write(struct i2c_client *client, u32 addr, const u8 *data, u8 len)
{
	return ev620_send_command(client, VCMD_DEV_DATAWR, addr, data, len, NULL, 0);
}

static int ev620_i2c_read(struct i2c_client *client, u32 addr, u8 *data, u8 len)
{
	return ev620_send_command(client, VCMD_DEV_DATARD, addr, NULL, len, data, len);
}

static int ev620_check_clock(struct i2c_client *client, u32 addr, u8 data)
{
	u8 check;
	int ret;

	ret = ev620_i2c_write(client, addr, &data, 1);
	if (ret)
		return ret;

	ret = ev620_i2c_read(client, addr, &check, 1);
	if (ret)
		return ret;

	if (check != data)
		return -EIO;

	return 0;
}

static int ev620_overwrite_default_sensor_function(struct i2c_client *client)
{
	u8 write_map[8] = { 0xB4, 0x0e, 0x00, 0x00, 0xB0, 0x0F, 0x00, 0x00 };
	int sts;

	sts = ev620_i2c_write(client, 0x141C0, write_map, sizeof(write_map));
	if (sts < 0)
		return sts;

	return 0;
}

static int ev620_read_sensor_type(struct i2c_client *client)
{
	int ret;
	u8 rx;

	ret = ev620_send_command(client, VCMD_DEV_I2CRD, 0xf0, NULL, 1, &rx, 1);
	if (ret < 0)
		return ret;

	return rx == 0xba ? EV_SENSOR_GC6133 : EV_SENSOR_EV706;
}

static int ev620_ic_version(struct i2c_client *client)
{
	u8 buffer[2];
	int ret;

	ret = ev620_i2c_read(client, 0x2003c, buffer, ARRAY_SIZE(buffer));
	if (ret < 0)
		return ret;

	return (buffer[1] << 8) | (buffer[0]);
}

static int ev620_ram_version(struct i2c_client *client)
{
	u8 buffer[3];
	int ret;

	ret = ev620_i2c_read(client, 0x14003, buffer, ARRAY_SIZE(buffer));
	if (ret < 0)
		return ret;

	return (buffer[2] << 16) | (buffer[1] << 8) | (buffer[0]);
}

static int ev620_sensor_reset(struct i2c_client *client)
{
	int ret;

	ret = ev620_send_command(client, VCMD_HID_BRI_RESET, 0, NULL, 0, NULL, 0);
	if (ret < 0)
		return ret;
	msleep(1100);
	return 0;
}

static int ev620_flashless_start(struct i2c_client *client)
{
	return ev620_send_command(client, VCMD_DEV_FW_TRANSFER_START, 0, NULL, 0, NULL, 0);
}

static int ev620_get_crc(struct i2c_client *client, u16 *crc_code, u16 *crc_weight)
{
	u8 buffer[16];
	int ret;

	ret = ev620_send_command(client, VCMD_DEV_GET_CRC, 0, NULL, 0, buffer,
				 ARRAY_SIZE(buffer));
	if (ret < 0)
		return ret;

	*crc_code = (buffer[1] << 8) | buffer[0];
	*crc_weight = (buffer[3] << 8) | buffer[2];
	return 0;
}

static int ev620_firmware_init(struct i2c_client *client)
{
	return ev620_send_command(client, VCMD_DEV_CALL_FW_INIT, 0, NULL, 0, NULL, 0);
}

static int ev620_burst_write(struct i2c_client *client, const u8 *data, u32 length)
{
#define EV620_PAGE_SIZE (8 * 1024)
	struct i2c_msg msg = {.addr = client->addr };
	int pos = 0;
	int ret;

	while (pos != length) {
		int block = min(length - pos, EV620_PAGE_SIZE);

		// Wait for CRC calculations
		if (pos && !(pos % (EV620_PAGE_SIZE * 6)))
			usleep_range(1000, 2000);

		msg.len = block;
		msg.buf = (u8 *)data + pos;
		ret = i2c_transfer(client->adapter, &msg, 1);
		if (ret < 0)
			return ret;

		pos += block;
	}

	return 0;
}

static u16 custom_crc16(const u8 *data, u32 length)
{
	const u16 polynomial = 0x8005;
	u16 reg = 0;

	for (u32 i = 0; i < length; i++) {
		for (u8 j = 0; j < 8; ++j) {
			u16 topbit = reg & 0x8000;

			if (data[i] & (0x80 >> j))
				topbit ^= 0x8000;
			reg <<= 1;
			if (topbit)
				reg ^= polynomial;
		}
	}
	return reg;
}

static int ev620_program_firmware(struct i2c_client *client, int sensor_type)
{
	const struct firmware *fw;
	const char *filename;
	u16 crc, crc_code, crc_weight;
	int ret;

	switch (sensor_type) {
	case EV_SENSOR_GC6133:
		filename = "flashless_128k_GC6133_v1.5.1.0503_MPS1.9.bin";
		break;
	case EV_SENSOR_EV706:
		filename = "flashless_128k_EV706_v1.5.1.0503_MPS1.9.bin";
		break;
	default:
		return -EINVAL;
	}

	ret = request_firmware(&fw, filename, &client->dev);
	if (ret < 0)
		return ret;

	ret = ev620_flashless_start(client);
	if (ret < 0)
		return ret;
	ret = ev620_burst_write(client, fw->data + 0x1000, 0x3800);
	if (ret < 0)
		goto clean_up;
	ret = ev620_burst_write(client, fw->data + 0xA000, 0x15ff4);
	if (ret < 0)
		goto clean_up;

	ret = ev620_get_crc(client, &crc_code, &crc_weight);
	if (ret < 0)
		goto clean_up;

	crc = custom_crc16(fw->data + 0x1000, 0x3800);
	if (crc_code != crc) {
		ret = -EIO;
		goto clean_up;
	}

	crc = custom_crc16(fw->data + 0xA000, 0x15ff4);
	if (crc_weight != crc)
		ret = -EIO;

clean_up:
	release_firmware(fw);
	return ret;
}

static int ev620_flashless(struct i2c_client *client)
{
	int sensor_type;
	int ret;

	ret = ev620_ic_version(client);
	if (ret < 0)
		return ret;
	if (ret != 0x620)
		return -ENODEV;

	ret = ev620_ram_version(client);
	if (ret < 0)
		return ret;

	ret = ev620_check_clock(client, 0x20000, 0x09);
	if (ret < 0)
		return ret;

	ret = ev620_check_clock(client, 0x20002, 0x80);
	if (ret < 0)
		return ret;

	ret = ev620_check_clock(client, 0x20200, 0x31);
	if (ret < 0)
		return ret;

	ret = ev620_check_clock(client, 0x20204, 0x80);
	if (ret < 0)
		return ret;

	ret = ev620_overwrite_default_sensor_function(client);
	if (ret < 0)
		return ret;

	sensor_type = ev620_read_sensor_type(client);

	if (sensor_type < 0)
		return ret;

	ret = ev620_sensor_reset(client);
	if (ret < 0)
		return ret;

	ret = ev620_program_firmware(client, sensor_type);
	if (ret < 0)
		return ret;

	ret = ev620_firmware_init(client);
	if (ret < 0)
		return ret;

	msleep(200);

	return ret;
}

static const struct acpi_device_id ev620_acpi_match[] = {
	{ "EGIS0620", 0 },
	{ }
};

MODULE_DEVICE_TABLE(acpi, ev620_acpi_match);

static int ev620_i2c_hid_power_up(struct i2chid_ops *ops)
{
	return 0;
}

static void ev620_i2c_hid_power_down(struct i2chid_ops *ops)
{
}

static struct i2chid_ops ev620_i2c_ops = {
	.power_up = ev620_i2c_hid_power_up,
	.power_down = ev620_i2c_hid_power_down,
};

static int ev620_probe(struct i2c_client *client)
{
	int retry;
	int ret;

	for (retry = 0; retry < 3; retry++) {
		ret = ev620_flashless(client);
		if (ret < 0) {
			ev620_sensor_reset(client);
			continue;
		}
		usleep_range(10000, 20000);
		ret = i2c_hid_core_probe(client, &ev620_i2c_ops, 0x0001, 0);
		if (!ret || ret == -EPROBE_DEFER)
			return ret;
		usleep_range(10000, 20000);
	}

	return ret;
}

static struct i2c_driver ev620_driver = {
	.driver = {
		   .name = "ev620",
		   .pm = &i2c_hid_core_pm,
		   .owner = THIS_MODULE,
		   .acpi_match_table = ACPI_PTR(ev620_acpi_match),
		    },
	.probe = ev620_probe,
	.remove = i2c_hid_core_remove,
	.shutdown = i2c_hid_core_shutdown,
};

module_i2c_driver(ev620_driver);

MODULE_AUTHOR("Eddie.lee <eddie.lee@egisvision.com>");
MODULE_DESCRIPTION("EV620 I2C firmware loader");
MODULE_LICENSE("GPL");
