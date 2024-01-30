// SPDX-License-Identifier: GPL-2.0
/*  Himax hx83102j SPI Driver Code for HID.
 *
 *  Copyright (C) 2023 Himax Corporation.
 */

#include "hid-himax-83102j.h"

static int himax_platform_init(struct himax_ts_data *ts);
static int himax_heatmap_data_init(struct himax_ts_data *ts);
static void himax_ts_work(struct himax_ts_data *ts);
static int himax_chip_init(struct himax_ts_data *ts);
static void himax_cable_detect_func(struct himax_ts_data *ts, bool force_renew);

static const unsigned char g_windows_blob_validation_key[] = {
	0xFC, 0x28, 0xFE, 0x84, 0x40, 0xCB, 0x9A, 0x87, 0x0D, 0xBE, 0x57, 0x3C, 0xB6, 0x70, 0x09, 0x88,
	0x07, 0x97, 0x2D, 0x2B, 0xE3, 0x38, 0x34, 0xB6, 0x6C, 0xED, 0xB0, 0xF7, 0xE5, 0x9C, 0xF6, 0xC2,
	0x2E, 0x84, 0x1B, 0xE8, 0xB4, 0x51, 0x78, 0x43, 0x1F, 0x28, 0x4B, 0x7C, 0x2D, 0x53, 0xAF, 0xFC,
	0x47, 0x70, 0x1B, 0x59, 0x6F, 0x74, 0x43, 0xC4, 0xF3, 0x47, 0x18, 0x53, 0x1A, 0xA2, 0xA1, 0x71,
	0xC7, 0x95, 0x0E, 0x31, 0x55, 0x21, 0xD3, 0xB5, 0x1E, 0xE9, 0x0C, 0xBA, 0xEC, 0xB8, 0x89, 0x19,
	0x3E, 0xB3, 0xAF, 0x75, 0x81, 0x9D, 0x53, 0xB9, 0x41, 0x57, 0xF4, 0x6D, 0x39, 0x25, 0x29, 0x7C,
	0x87, 0xD9, 0xB4, 0x98, 0x45, 0x7D, 0xA7, 0x26, 0x9C, 0x65, 0x3B, 0x85, 0x68, 0x89, 0xD7, 0x3B,
	0xBD, 0xFF, 0x14, 0x67, 0xF2, 0x2B, 0xF0, 0x2A, 0x41, 0x54, 0xF0, 0xFD, 0x2C, 0x66, 0x7C, 0xF8,
	0xC0, 0x8F, 0x33, 0x13, 0x03, 0xF1, 0xD3, 0xC1, 0x0B, 0x89, 0xD9, 0x1B, 0x62, 0xCD, 0x51, 0xB7,
	0x80, 0xB8, 0xAF, 0x3A, 0x10, 0xC1, 0x8A, 0x5B, 0xE8, 0x8A, 0x56, 0xF0, 0x8C, 0xAA, 0xFA, 0x35,
	0xE9, 0x42, 0xC4, 0xD8, 0x55, 0xC3, 0x38, 0xCC, 0x2B, 0x53, 0x5C, 0x69, 0x52, 0xD5, 0xC8, 0x73,
	0x02, 0x38, 0x7C, 0x73, 0xB6, 0x41, 0xE7, 0xFF, 0x05, 0xD8, 0x2B, 0x79, 0x9A, 0xE2, 0x34, 0x60,
	0x8F, 0xA3, 0x32, 0x1F, 0x09, 0x78, 0x62, 0xBC, 0x80, 0xE3, 0x0F, 0xBD, 0x65, 0x20, 0x08, 0x13,
	0xC1, 0xE2, 0xEE, 0x53, 0x2D, 0x86, 0x7E, 0xA7, 0x5A, 0xC5, 0xD3, 0x7D, 0x98, 0xBE, 0x31, 0x48,
	0x1F, 0xFB, 0xDA, 0xAF, 0xA2, 0xA8, 0x6A, 0x89, 0xD6, 0xBF, 0xF2, 0xD3, 0x32, 0x2A, 0x9A, 0xE4,
	0xCF, 0x17, 0xB7, 0xB8, 0xF4, 0xE1, 0x33, 0x08, 0x24, 0x8B, 0xC4, 0x43, 0xA5, 0xE5, 0x24, 0xC2
};

static union host_ext_rd_t g_host_ext_rd = {
	.host_report_descriptor = {
		0x06, 0x00, 0xFF,// Usage Page (Vendor-defined)
		0x09, 0x01,// Usage (0x1)
		0xA1, 0x01,// Collection (Application)
		0x75, 0x08,// Report Size (8)
		0x15, 0x00,// Logical Minimum (0)
		0x26, 0xFF, 0x00,// Logical Maximum (255)
		0x85, ID_CFG,// Report ID (5)
		0x09, 0x02,// Usage (0x2)
		0x96, 0xFF, 0x00,// Report Count (255)
		0xB1, 0x02,// Feature (ID: 5, sz: 2040 bits(255 bytes))
		0x85, ID_REG_RW,// Report ID (6)
		0x09, 0x02,// Usage (0x2)
		0x96, (HIMAX_HID_REG_SZ_MAX & 0xFF), (HIMAX_HID_REG_SZ_MAX >> 8),
		0xB1, 0x02,// Feature (ID: 6, sz: 72 bits(9 bytes))
		0x85, ID_FW_UPDATE,// Report ID (10)
		0x09, 0x02,// Usage (0x2)
		0x96, 0x00, 0x04,// Report Count (1024)
		0x91, 0x02,// Output (ID: 10, sz: 8192 bits(1024 bytes))
		0x85, ID_FW_UPDATE_HANDSHAKING,// Report ID (11)
		0x09, 0x02,// Usage (0x2)
		0x96, 0x01, 0x00,// Report Count (1)
		0xB1, 0x02,// Feature (ID: 11, sz: 8 bits(1 bytes))
		0x85, ID_INPUT_RD_DE,// Report ID (49)
		0x09, 0x02,// Usage (0x2)
		0x96, 0x01, 0x00,// Report Count (1)
		0xB1, 0x02,// Feature (ID: 49, sz: 8 bits(1 bytes))
		0x85, ID_WINDOWS_BLOB_VALID,
		0x09, 0xC5,// Usage (0xC5)
		0x96, sizeof(g_windows_blob_validation_key) & 0xFF, (sizeof(g_windows_blob_validation_key) >> 8) & 0xFF,// Report Count (256)
		0xB1, 0x02,// Feature (ID: 50, sz: 2048 bits(256 bytes))
		0xC0,// End Collection
	},
};

static const unsigned int g_host_ext_report_desc_sz =
	sizeof(g_host_ext_rd.host_report_descriptor);

static const struct himax_hid_fw_unit_t g_default_main_121A[9] = {
	{
		.cmd = 0xA1,
		.bin_start_offset = 0,
		.unit_sz = 127,
	},
	{
		.cmd = 0xA2,
		.bin_start_offset = 129,
		.unit_sz = 111,
	},
};

static union heatmap_rd_t g_heatmap_rd = {
	.host_report_descriptor = {
		0x05, 0x0D,// Usage Page (Digitizers)
		0x09, 0x0F,// Usage (0xF)
		0xA1, 0x01,// Collection (Application)
		0x85, 0x61,// Report ID (97)
		0x05, 0x0D,// Usage Page (Digitizers)
		0x15, 0x00,// Logical Minimum (0)
		0x27, 0xFF, 0xFF, 0x00, 0x00,// Logical Maximum (65535)
		0x75, 0x10,// Report Size (16)
		0x95, 0x01,// Report Count (1)
		0x09, 0x6A,// Usage (0x6A)
		0x81, 0x02,// Input (ID: 97, sz: 16 bits(2 bytes))
		0x09, 0x6B,// Usage (0x6B)
		0x81, 0x02,// Input (ID: 97, sz: 16 bits(2 bytes))
		0x27, 0xFF, 0xFF, 0xFF, 0xFF,// Logical Maximum (-1)
		0x75, 0x20,// Report Size (32)
		0x09, 0x56,// Usage (0x56)
		0x81, 0x02,// Input (ID: 97, sz: 32 bits(4 bytes))
		0x05, 0x01,// Usage Page (Generic Desktop)
		0x09, 0x3B,// Usage (0x3B)
		0x81, 0x02,// Input (ID: 97, sz: 32 bits(4 bytes))
		0x05, 0x0D,// Usage Page (Digitizers)
		0x26, 0xFF, 0x00,// Logical Maximum (255)
		0x09, 0x6C,// Usage (0x6C)
		0x75, 0x08,// Report Size (8)
		0x96, 0x00, 0x0C,// Report Count (3072)
		0x81, 0x02,// Input (ID: 97, sz: 24576 bits(3072 bytes))
		0xC0,// End Collection
	},
};

static const unsigned int g_host_heatmap_report_desc_sz =
	sizeof(g_heatmap_rd.host_report_descriptor);

static int himax_spi_read(struct himax_ts_data *ts, u8 *cmd,
			  u8 cmd_len, u8 *buf, u32 len)
{
	struct spi_message m;
	int retry;
	int ret;
	struct spi_transfer	t = {
		.len = cmd_len + len,
	};

	t.tx_buf = ts->xfer_data;
	t.rx_buf = ts->xfer_data;

	spi_message_init(&m);
	spi_message_add_tail(&t, &m);

	for (retry = 0; retry < HIMAX_BUS_RETRY_TIMES; retry++) {
		ret = spi_sync(ts->spi, &m);
		if (!unlikely(ret))
			break;
	}

	if (retry == HIMAX_BUS_RETRY_TIMES) {
		dev_err(ts->dev, "SPI read error retry over %d", HIMAX_BUS_RETRY_TIMES);
		return -EIO;
	}

	if (!ret)
		memcpy(buf, ts->xfer_data + cmd_len, len);

	return ret;
}

/* Return the written length, if 0 means failed */
static int himax_spi_write(struct himax_ts_data *ts, u8 *buf,
			   u32 length)
{
	int ret;
	struct spi_message	m;
	struct spi_transfer	t = {
			.tx_buf		= buf,
			.len		= length,
	};

	spi_message_init(&m);
	spi_message_add_tail(&t, &m);

	ret = spi_sync(ts->spi, &m);
	if (ret == 0) {
		ret = m.status;
		if (ret == 0)
			return m.actual_length;
		else
			return 0;
	}

	return 0;
}

static int himax_bus_read(struct himax_ts_data *ts, u8 cmd,
		   u8 *buf, u32 len)
{
	int ret;
	u8 hw_addr = 0x00;

	if (len > HIMAX_BUS_R_DLEN) {
		dev_err(ts->dev, "len[%d] is over %d", len, HIMAX_BUS_R_DLEN);
		return -EFAULT;
	}

	mutex_lock(&ts->rw_lock);

	hw_addr = 0xF3;

	memset(ts->xfer_data, 0, HIMAX_BUS_R_HLEN + len);
	ts->xfer_data[0] = hw_addr;
	ts->xfer_data[1] = cmd;
	ts->xfer_data[2] = 0x00;
	ret = himax_spi_read(ts, ts->xfer_data, HIMAX_BUS_R_HLEN, buf, len);

	mutex_unlock(&ts->rw_lock);

	return ret;
}

static int himax_bus_write(struct himax_ts_data *ts, u8 cmd,
		    u8 *addr, u8 *data, u32 len)
{
	int ret;
	u8 offset = 0;
	u32 tmp_len = len;
	u8 hw_addr = 0x00;

	if (len > HIMAX_BUS_W_DLEN) {
		dev_err(ts->dev, "len[%d] is over %d", len, HIMAX_BUS_W_DLEN);
		return -EFAULT;
	}

	mutex_lock(&ts->rw_lock);

	hw_addr = 0xF2;

	ts->xfer_data[0] = hw_addr;
	ts->xfer_data[1] = cmd;
	offset = HIMAX_BUS_W_HLEN;

	if (addr) {
		memcpy(ts->xfer_data + offset, addr, 4);
		offset += 4;
		tmp_len -= 4;
	}

	if (data)
		memcpy(ts->xfer_data + offset, data, tmp_len);

	ret = himax_spi_write(ts, ts->xfer_data, len + HIMAX_BUS_W_HLEN);

	mutex_unlock(&ts->rw_lock);

	return (ret == len + HIMAX_BUS_W_HLEN) ? 0 : -EIO;
}

static void himax_mcu_burst_enable(struct himax_ts_data *ts,
				   u8 auto_add_4_byte)
{
	u8 tmp_data[HIMAX_REG_DATA_LEN];
	int ret;

	tmp_data[0] = HIMAX_IC_CMD_CONTI;

	ret = himax_bus_write(ts, HIMAX_IC_ADR_CONTI, NULL, tmp_data, 1);
	if (ret < 0) {
		dev_err(ts->dev, "bus access fail!");
		return;
	}

	tmp_data[0] = (HIMAX_IC_CMD_INCR4 | auto_add_4_byte);

	ret = himax_bus_write(ts, HIMAX_IC_ADR_INCR4, NULL, tmp_data, 1);
	if (ret < 0) {
		dev_err(ts->dev, "bus access fail!");
		return;
	}
}

static int himax_mcu_register_read(struct himax_ts_data *ts, u32 addr,
				   u8 *buf, u32 len)
{
	int ret;
	union {
		u8 byte[4];
		u32 word;
	} target_addr = { .word = cpu_to_le32(addr) };
	u8 direction_switch = HIMAX_IC_CMD_AHB_ACCESS_DIRECTION_READ;

	mutex_lock(&ts->reg_lock);

	if (addr == HIMAX_FLASH_ADDR_SPI200_DATA)
		himax_mcu_burst_enable(ts, 0);
	else if (len > HIMAX_REG_DATA_LEN)
		himax_mcu_burst_enable(ts, 1);
	else
		himax_mcu_burst_enable(ts, 0);

	ret = himax_bus_write(ts, HIMAX_IC_ADR_AHB_ADDR_BYTE_0, target_addr.byte, NULL, 4);
	if (ret < 0) {
		dev_err(ts->dev, "bus access fail!");
		goto read_end;
	}

	ret = himax_bus_write(ts, HIMAX_IC_ADR_AHB_ACCESS_DIRECTION, NULL,
			      &direction_switch, 1);
	if (ret < 0) {
		dev_err(ts->dev, "bus access fail!");
		goto read_end;
	}

	ret = himax_bus_read(ts, HIMAX_IC_ADR_AHB_RDATA_BYTE_0, buf, len);
	if (ret < 0) {
		dev_err(ts->dev, "bus access fail!");
		goto read_end;
	}

read_end:
	mutex_unlock(&ts->reg_lock);

	return ret;
}

static int himax_mcu_register_write(struct himax_ts_data *ts, u32 addr,
				    u8 *val, u32 len)
{
	int ret;
	const u32 max_trans_sz = 4 * 1024;
	int i = 0;
	union {
		u8 byte[4];
		u16 half[2];
		u32 word;
	} target_addr;
	u32 temp_len = 0;

	mutex_lock(&ts->reg_lock);
	if (addr == HIMAX_FLASH_ADDR_SPI200_DATA)
		himax_mcu_burst_enable(ts, 0);
	else if (len > HIMAX_REG_DATA_LEN)
		himax_mcu_burst_enable(ts, 1);
	else
		himax_mcu_burst_enable(ts, 0);

	if (len > max_trans_sz) {
		for (i = 0; i < len; i += max_trans_sz) {
			if ((len - i) > max_trans_sz)
				temp_len = max_trans_sz;
			else
				temp_len = len % max_trans_sz;

			target_addr.word = cpu_to_le32(addr + i);
			ret = himax_bus_write
				(ts, HIMAX_IC_ADR_AHB_ADDR_BYTE_0,
				 target_addr.byte, val + i, temp_len + HIMAX_REG_ADDR_LEN);
			if (ret < 0) {
				dev_err(ts->dev, "xfer fail!");
				goto write_end;
			}
		}
	} else {
		target_addr.word = cpu_to_le32(addr);
		ret = himax_bus_write(ts, HIMAX_IC_ADR_AHB_ADDR_BYTE_0, target_addr.byte, val,
				      len + HIMAX_REG_ADDR_LEN);
		if (ret < 0) {
			dev_err(ts->dev, "xfer fail!");
			goto write_end;
		}
	}
write_end:
	mutex_unlock(&ts->reg_lock);

	return ret;
}

/* wake up IC bus block and set AHB regs */
static void himax_mcu_interface_on(struct himax_ts_data *ts)
{
	u8 tmp_data[HIMAX_REG_DATA_LEN];
	u8 tmp_data2[HIMAX_REG_DATA_LEN];
	int cnt = 0;
	int ret;

	/* Read a dummy register to wake up BUS.*/
	ret = himax_bus_read(ts, HIMAX_IC_ADR_AHB_RDATA_BYTE_0, tmp_data,
			     HIMAX_REG_DATA_LEN);
	if (ret < 0) {/* to knock BUS*/
		dev_err(ts->dev, "bus access fail!");
		return;
	}

	do {
		/* AHB: read/write to SRAM in sequencial order */
		tmp_data[0] = HIMAX_IC_CMD_CONTI;
		ret = himax_bus_write(ts, HIMAX_IC_ADR_CONTI, NULL, tmp_data, 1);
		if (ret < 0) {
			dev_err(ts->dev, "bus access fail!");
			return;
		}

		/* AHB: Auto increment SRAM addr+4 while each 4 bytes read/write */
		tmp_data[0] = HIMAX_IC_CMD_INCR4;
		ret = himax_bus_write(ts, HIMAX_IC_ADR_INCR4, NULL, tmp_data, 1);
		if (ret < 0) {
			dev_err(ts->dev, "bus access fail!");
			return;
		}

		/*Check cmd*/
		ret = himax_bus_read(ts, HIMAX_IC_ADR_CONTI, tmp_data, 1);
		if (ret < 0) {
			dev_err(ts->dev, "bus access fail!");
			return;
		}

		ret = himax_bus_read(ts, HIMAX_IC_ADR_INCR4, tmp_data2, 1);
		if (ret < 0) {
			dev_err(ts->dev, "bus access fail!");
			return;
		}

		if (tmp_data[0] == HIMAX_IC_CMD_CONTI &&
		    tmp_data2[0] == HIMAX_IC_CMD_INCR4)
			break;

		usleep_range(1000, 1100);
	} while (++cnt < 10);

	if (cnt > 0)
		dev_info(ts->dev, "Polling burst mode: %d times", cnt);
}

static void hx83102j_pin_reset(struct himax_ts_data *ts)
{
	dev_info(ts->dev, "Now reset the Touch chip");
	if (ts->pdata.gpiod_rst) {
		gpiod_set_value(ts->pdata.gpiod_rst, 1);
		usleep_range(100 * 100, 101 * 100);
		gpiod_set_value(ts->pdata.gpiod_rst, 0);
		usleep_range(200 * 100, 201 * 100);
	}
}

static void himax_int_enable(struct himax_ts_data *ts, int enable)
{
	unsigned long irqflags = 0;
	int irqnum = ts->himax_irq;

	spin_lock_irqsave(&ts->irq_lock, irqflags);
	if (enable == 1 && atomic_read(&ts->irq_state) == 0) {
		atomic_set(&ts->irq_state, 1);
		enable_irq(irqnum);
	} else if (enable == 0 && atomic_read(&ts->irq_state) == 1) {
		atomic_set(&ts->irq_state, 0);
		disable_irq_nosync(irqnum);
	}

	dev_info(ts->dev, "Interrupt %s", enable ? "enabled" : "disabled");
	spin_unlock_irqrestore(&ts->irq_lock, irqflags);
}

/*
 * Sense off and enter safe mode
 * check_en: true: check status, false: do not check status
 */
static int hx83102j_sense_off(struct himax_ts_data *ts, bool check_en)
{
	u32 cnt = 0;
	union {
		u8 byte[4];
		u16 half[2];
		u32 word;
	} data;
	int ret = 0;

	dev_info(ts->dev, "%s: check %s", __func__, check_en ? "True" : "False");
	do {
		data.word = cpu_to_le32(HIMAX_FW_DATA_FW_STOP);
		if (cnt == 0 ||
		    (data.byte[0] != 0xA5 &&
		    data.byte[0] != 0x00 &&
		    data.byte[0] != 0x87))
			himax_mcu_register_write(ts, HIMAX_FW_ADDR_CTRL_FW,
				data.byte, 4);
		usleep_range(10000, 10001);

		himax_mcu_register_read(ts, HIMAX_IC_ADR_CS_CENTRAL_STATE,
			data.byte, 4);

		if (data.byte[0] != 0x05) {
			dev_info(ts->dev, "Do not need wait FW, Status = 0x%02X!", data.byte[0]);
			break;
		}

		himax_mcu_register_read(ts, HIMAX_FW_ADDR_CTRL_FW,
			data.byte, 4);
	} while (data.byte[0] != 0x87 && ++cnt < 35 && check_en);
	if (data.byte[0] != 0x87 && check_en)
		dev_warn(ts->dev, "Failed to stop FW!");

	cnt = 0;
	do {
		// set Enter safe mode : 0x31 ==> 0x9527
		data.half[0] = cpu_to_le16(HIMAX_HX83102J_SAFE_MODE_PASSWORD);
		ret = himax_bus_write(ts, 0x31, NULL, data.byte, 2);
		if (ret < 0) {
			dev_err(ts->dev, "bus access fail!");
			return ret;
		}

		// Check enter_save_mode
		himax_mcu_register_read(ts, HIMAX_IC_ADR_CS_CENTRAL_STATE, data.byte, 4);

		if (data.byte[0] == 0x0C) {
			dev_info(ts->dev, "Safe mode entered");
			// Reset TCON
			data.word = 0;
			himax_mcu_register_write(ts, HIMAX_HX83102J_IC_ADR_TCON_RST, data.byte, 4);
			usleep_range(1000, 1001);
			return 0;
		}
		usleep_range(5000, 5001);
		hx83102j_pin_reset(ts);
	} while (cnt++ < 5);

	return -EIO;
}

/* Stop MCU and read REG to confirm IC ID */
static int hx83102j_chip_detect(struct himax_ts_data *ts)
{
	union {
		u8 byte[4];
		u16 half[2];
		u32 word;
	} data;
	int ret = 0;
	int i = 0;

	hx83102j_pin_reset(ts);
	ret = himax_bus_read(ts, 0x13, data.byte, 1);
	if (ret) {
		dev_err(ts->dev, "bus access fail!");
		return ret;
	}

	ret = hx83102j_sense_off(ts, false);
	if (ret) {
		dev_err(ts->dev, "Sense off Fail!");
		return ret;
	}

	for (i = 0; i < 5; i++) {
		ret = himax_mcu_register_read(ts, HIMAX_HX83102J_ICID_ADDR, data.byte, 4);
		if (ret) {
			dev_err(ts->dev, "Read IC ID Fail");
			return ret;
		}

		if ((data.word & 0xFFFFFF00) == HIMAX_HX83102J_ICID_DATA) {
			ts->ic_data.bl_size = HIMAX_HX83102J_FLASH_SIZE;
			ts->ic_data.icid = data.word;
			dev_info(ts->dev, "Detect IC HX83102J successfully");
			break;
		}
		dev_err(ts->dev, "Read driver IC ID = %X,%X,%X",
		  data.byte[3], data.byte[2], data.byte[1]);
		ret = -ENODEV;
		dev_err(ts->dev, "Read driver ID register Fail!");
	}

	return ret;
}

static void himax_mcu_ic_reset(struct himax_ts_data *ts, u8 loadconfig,
			       u8 int_off)
{
	if (ts->pdata.gpiod_rst) {
		if (int_off)
			himax_int_enable(ts, 0);

		hx83102j_pin_reset(ts);

		if (int_off)
			himax_int_enable(ts, 1);
	}
}

/* Wrtie flag to sram to make MCU continue to run */
static void hx83102j_reload_to_active(struct himax_ts_data *ts)
{
	const u32 addr = 0x90000048;
	u8 data[4] = {0};
	u8 retry_cnt = 0;

	do {
		data[0] = 0xEC;
		himax_mcu_register_write(ts, addr, data, 4);
		usleep_range(1000, 1100);
		himax_mcu_register_read(ts, addr, data, 4);
		retry_cnt++;
	} while ((data[1] != 0x01 || data[0] != 0xEC)
		&& retry_cnt < HIMAX_MAX_RETRY_TIMES);
	if (data[1] != 0x01 || data[0] != 0xEC)
		dev_err(ts->dev, "Reload to active failed!");
}

/* Enable/Disable HW CRC */
static void hx83102j_en_hw_crc(struct himax_ts_data *ts, int en)
{
	const u32 addr = HIMAX_HX83102J_IC_ADDR_HW_CRC;
	union {
		u8 byte[4];
		u32 word;
	} data, wrt_data;
	u8 retry_cnt = 0;

	if (en)
		data.word = cpu_to_le32(HIMAX_HX83102J_DATA_HW_CRC);
	else
		data.word = cpu_to_le32(HIMAX_FW_DATA_CLEAR);

	do {
		memcpy(wrt_data.byte, data.byte, 4);
		himax_mcu_register_write(ts, addr, data.byte, 4);
		usleep_range(1000, 1100);
		himax_mcu_register_read(ts, addr, data.byte, 4);
		retry_cnt++;
	} while ((data.byte[1] != wrt_data.byte[1] ||
		data.byte[0] != wrt_data.byte[0]) &&
		retry_cnt < HIMAX_MAX_RETRY_TIMES);

	if (data.byte[1] != wrt_data.byte[1] ||
		data.byte[0] != wrt_data.byte[0])
		dev_err(ts->dev, "ECC fail!");
}

/*
 * Let the MCU start running
 */
static void hx83102j_sense_on(struct himax_ts_data *ts, u8 flash_mode)
{
	int ret = 0;
	u8 data_clear[4] = {0};
	union {
		u8 byte[4];
		u16 half[2];
		u32 word;
	} data;

	dev_info(ts->dev, "%s: mode %d", __func__, flash_mode);
	himax_mcu_interface_on(ts);
	himax_mcu_register_write(ts, HIMAX_FW_ADDR_CTRL_FW,
		data_clear, 4);
	usleep_range(10000, 11000);
	if (!flash_mode) {
		himax_mcu_ic_reset(ts, false, false);
	} else {
		data.half[0] = 0;
		ret = himax_bus_write(ts, HIMAX_IC_ADR_I2C_PSW_LB, NULL,
				      data.byte, 2);
		if (ret < 0) {
			dev_err(ts->dev, "cmd=%x bus access fail!",
			  HIMAX_IC_ADR_I2C_PSW_LB);
		}
	}
	hx83102j_en_hw_crc(ts, 1);
	hx83102j_reload_to_active(ts);
}

static irqreturn_t himax_ts_thread(int irq, void *ptr)
{
	himax_ts_work((struct himax_ts_data *)ptr);

	return IRQ_HANDLED;
}

static int himax_int_register_trigger(struct himax_ts_data *ts)
{
	int ret = 0;

	if (ts->ic_data.HX_INT_IS_EDGE)
		ret = devm_request_threaded_irq(ts->dev, ts->himax_irq, NULL,
					  himax_ts_thread, IRQF_TRIGGER_FALLING | IRQF_ONESHOT,
					  ts->dev->driver->name, ts);
	else
		ret = devm_request_threaded_irq(ts->dev, ts->himax_irq, NULL,
					  himax_ts_thread, IRQF_TRIGGER_LOW | IRQF_ONESHOT,
					  ts->dev->driver->name, ts);

	return ret;
}

static int himax_ts_register_interrupt(struct himax_ts_data *ts)
{
	int ret = 0;

	if (ts->himax_irq) {
		ret = himax_int_register_trigger(ts);
		if (!ret) {
			atomic_set(&ts->irq_state, 1);
			dev_info(ts->dev, "irq enabled at number: %d",
			  ts->himax_irq);
		} else {
			dev_err(ts->dev, "request_irq failed");
		}
	}

	return ret;
}


static void himax_check_power_status(struct work_struct *work)
{
	struct himax_ts_data *ts = container_of(work, struct himax_ts_data,
			work_pwr.work);

	ts->latest_power_status = power_supply_is_system_supplied();

	dev_info(ts->dev, "Update ts->latest_power_status = %X", ts->latest_power_status);

	himax_cable_detect_func(ts, true);
}

static int pwr_notifier_callback(struct notifier_block *self,
			  unsigned long event, void *data)
{
	struct himax_ts_data *ts = container_of(self, struct himax_ts_data,
		power_notif);

	cancel_delayed_work_sync(&ts->work_pwr);
	queue_delayed_work(ts->himax_pwr_wq, &ts->work_pwr,
			   msecs_to_jiffies(1100));

	return 0;
}

static void himax_pwr_register(struct work_struct *work)
{
	int ret = 0;
	struct himax_ts_data *ts = container_of(work, struct himax_ts_data,
			work_pwr.work);

	ts->power_notif.notifier_call = pwr_notifier_callback;
	ret = power_supply_reg_notifier(&ts->power_notif);
	if (ret) {
		dev_err(ts->dev, "Unable to register power_notif: %d", ret);
	} else {
		INIT_DELAYED_WORK(&ts->work_pwr, himax_check_power_status);
		queue_delayed_work(ts->himax_pwr_wq, &ts->work_pwr,
				   msecs_to_jiffies(3000));
	}
}

/* Read directly from IC AHB output buffer */
static bool hx83102j_read_event_stack(struct himax_ts_data *ts,
				      u8 *buf, u32 length)
{
	int ret;

	ret = himax_bus_read(ts, HIMAX_FW_ADDR_EVENT_ADDR, buf, length);

	return (ret == 0) ? true : false;
}

static void hx83102j_chip_init(struct himax_ts_data *ts)
{
	ts->chip_max_dsram_size = 73728;
	ts->ic_data.enc16bits = false;
}

static int himax_touch_get(struct himax_ts_data *ts, u8 *buf)
{
	if (!hx83102j_read_event_stack(ts, buf, ts->touch_all_size)) {
		dev_err(ts->dev, "can't read data from chip!");
		return HIMAX_TS_GET_DATA_FAIL;
	}

	return HIMAX_TS_NORMAL_END;
}

static int himax_mcu_assign_sorting_mode(struct himax_ts_data *ts,
					 u8 *tmp_data_in)
{
	u8 retry = 0;
	u8 rdata[4];

	while (retry++ < 3) {
		himax_mcu_register_write(ts, HIMAX_FW_ADDR_SORTING_MODE_EN,
								 tmp_data_in, HIMAX_REG_DATA_LEN);
		usleep_range(1000, 1100);
		himax_mcu_register_read(ts, HIMAX_FW_ADDR_SORTING_MODE_EN,
			rdata, HIMAX_REG_DATA_LEN);

		if (memcmp(tmp_data_in, rdata, HIMAX_REG_DATA_LEN) == 0)
			return 0;
	}
	dev_err(ts->dev, "fail to write sorting mode");

	return -EIO;
}

static void himax_mcu_read_FW_status(struct himax_ts_data *ts)
{
	u8 len = 0;
	u8 i = 0;
	u8 data[4] = {0};
	static const u32 dbg_reg_ary[] = {
		HIMAX_FW_ADDR_FW_DBG_MSG_ADDR, HIMAX_FW_ADDR_CHK_FW_STATUS,
		HIMAX_FW_ADDR_CHK_DD_STATUS, HIMAX_FW_ADDR_FLAG_RESET_EVENT};

	len = (u8)(sizeof(dbg_reg_ary) / sizeof(u32));

	for (i = 0; i < len; i++) {
		himax_mcu_register_read(ts, dbg_reg_ary[i],
			data, HIMAX_REG_DATA_LEN);

		dev_info(ts->dev, "reg[0-3]: 0x%08X = 0x%02X, 0x%02X, 0x%02X, 0x%02X",
		  dbg_reg_ary[i], data[0], data[1], data[2], data[3]);
	}
}

static void himax_mcu_power_on_init(struct himax_ts_data *ts)
{
	union {
		u8 byte[4];
		u16 half[2];
		u32 word;
	} data;
	u8 retry = 0;

	/*RawOut select initial*/
	data.word = cpu_to_le32(HIMAX_FW_DATA_CLEAR);
	himax_mcu_register_write(ts, HIMAX_HX83102J_FW_ADDR_RAW_OUT_SEL,
		data.byte, 4);
	/*DSRAM func initial*/
	himax_mcu_assign_sorting_mode(ts, data.byte);
	/*N frame initial*/
	/* reset N frame back to default value 1 for normal mode */
	data.word = cpu_to_le32(1);
	himax_mcu_register_write(ts, HIMAX_FW_ADDR_SET_FRAME_ADDR,
		data.byte, 4);
	/*FW reload done initial*/
	data.word = cpu_to_le32(HIMAX_FW_DATA_CLEAR);
	himax_mcu_register_write(ts,
		HIMAX_DRIVER_ADDR_FW_DEFINE_2ND_FLASH_RELOAD,
		data.byte, 4);

	hx83102j_sense_on(ts, 0x00);

	dev_info(ts->dev, "waiting for FW reload data");

	while (retry++ < 30) {
		himax_mcu_register_read(ts,
			HIMAX_DRIVER_ADDR_FW_DEFINE_2ND_FLASH_RELOAD, data.byte, 4);

		/* use all 4 bytes to compare */
		if (le32_to_cpu(data.word) == 0x72C0) {
			dev_info(ts->dev, "FW reload done");
			break;
		}
		dev_info(ts->dev, "wait FW reload %d times", retry);
		himax_mcu_read_FW_status(ts);
		usleep_range(10000, 11000);
	}
}

static u32 himax_mcu_calculate_crc_with_ap(const unsigned char *FW_content,
					   int CRC_from_FW, int len)
{
	int i, j, length = 0;
	u32 fw_data;
	u32 fw_data_2;
	u32 CRC = 0xFFFFFFFF;
	u32 polynomial = 0x82F63B78;

	length = len / 4;

	for (i = 0; i < length; i++) {
		fw_data = FW_content[i * 4];

		for (j = 1; j < 4; j++) {
			fw_data_2 = FW_content[i * 4 + j];
			fw_data += (fw_data_2) << (8 * j);
		}
		CRC = fw_data ^ CRC;
		for (j = 0; j < 32; j++) {
			if ((CRC % 2) != 0)
				CRC = ((CRC >> 1) & 0x7FFFFFFF) ^ polynomial;
			else
				CRC = (((CRC >> 1) & 0x7FFFFFFF));
		}
	}

	return CRC;
}

static int himax_mcu_check_crc(struct himax_ts_data *ts,
			       u32 start_addr, int reload_length, u32 *crc_result)
{
	union {
		u8 byte[4];
		u16 half[2];
		u32 word;
	} data = {0}, addr;
	int cnt = 0, ret = 0;
	int length = reload_length / HIMAX_REG_DATA_LEN;

	addr.word = cpu_to_le32(start_addr);
	ret = himax_mcu_register_write(ts, HIMAX_FW_ADDR_RELOAD_ADDR_FROM,
		addr.byte, HIMAX_REG_DATA_LEN);
	if (ret < 0) {
		dev_err(ts->dev, "bus access fail!");
		return ret;
	}

	data.half[1] = cpu_to_le16(0x99);
	data.half[0] = cpu_to_le16(length);
	ret = himax_mcu_register_write(ts,
		HIMAX_FW_ADDR_RELOAD_ADDR_CMD_BEAT, data.byte, HIMAX_REG_DATA_LEN);
	if (ret < 0) {
		dev_err(ts->dev, "bus access fail!");
		return -EIO;
	}

	ret = himax_mcu_register_read(ts,
		HIMAX_FW_ADDR_RELOAD_ADDR_CMD_BEAT, data.byte, HIMAX_REG_DATA_LEN);

	if (le16_to_cpu(data.half[0]) != length) {
		dev_err(ts->dev, "Memory content is Wrong");
		return -EINVAL;
	}

	cnt = 0;
	do {
		ret = himax_mcu_register_read(ts, HIMAX_FW_ADDR_RELOAD_STATUS,
			data.byte, HIMAX_REG_DATA_LEN);
		if (ret < 0) {
			dev_err(ts->dev, "bus access fail!");
			return -EIO;
		}

		if ((data.byte[0] & 0x01) != 0x01) {
			ret = himax_mcu_register_read(ts,
				HIMAX_FW_ADDR_RELOAD_CRC32_RESULT, data.byte,
				HIMAX_REG_DATA_LEN);
			if (ret < 0) {
				dev_err(ts->dev, "bus access fail!");
				return -EIO;
			}
			*crc_result = data.word;
			goto got_crc;
		} else {
			dev_info(ts->dev, "Waiting for HW ready!");
			usleep_range(1000, 1100);
			if (cnt >= 100)
				himax_mcu_read_FW_status(ts);
		}
	} while (cnt++ < 100);
got_crc:
	return ret;
}

static void himax_mcu_usb_detect_set(struct himax_ts_data *ts,
				     const u8 *cable_config)
{
	union {
		u8 byte[4];
		u16 half[2];
		u32 word;
	} tmp_reg, back_reg;
	u8 retry_cnt = 0;

	do {
		if (cable_config[1] == 0x01) {
			tmp_reg.word = cpu_to_le32(HIMAX_FW_FUNC_HANDSHAKING_PWD);
			himax_mcu_register_write(ts, HIMAX_FW_USB_DETECT_ADDR,
				tmp_reg.byte, 4);
			back_reg.word = tmp_reg.word;
			dev_info(ts->dev, "USB detect status IN!");
		} else {
			tmp_reg.word = cpu_to_le32(HIMAX_FW_DATA_SAFE_MODE_RELEASE_PW_RESET);
			himax_mcu_register_write(ts, HIMAX_FW_USB_DETECT_ADDR,
				tmp_reg.byte, 4);
			back_reg.word = tmp_reg.word;
			dev_info(ts->dev, "USB detect status OUT!");
		}

		himax_mcu_register_read(ts, HIMAX_FW_USB_DETECT_ADDR,
			tmp_reg.byte, 4);
		retry_cnt++;
	} while (tmp_reg.word != back_reg.word &&
		retry_cnt < HIMAX_MAX_RETRY_TIMES);
}

static void himax_hid_update_info(struct himax_ts_data *ts)
{
	memcpy(&ts->hid_info.fw_bin_desc, &ts->fw_bin_desc, sizeof(struct himax_bin_desc_t));
	ts->hid_info.vid = cpu_to_be16(ts->hid_desc.vendor_id);
	ts->hid_info.pid = cpu_to_be16(ts->hid_desc.product_id);
	ts->hid_info.cfg_version = ts->ic_data.vendor_touch_cfg_ver;
	ts->hid_info.disp_version = ts->ic_data.vendor_display_cfg_ver;
	ts->hid_info.rx = ts->ic_data.HX_RX_NUM;
	ts->hid_info.tx = ts->ic_data.HX_TX_NUM;
	ts->hid_info.yres = cpu_to_be16(ts->ic_data.HX_Y_RES);
	ts->hid_info.xres = cpu_to_be16(ts->ic_data.HX_X_RES);
	ts->hid_info.pt_num = ts->ic_data.HX_MAX_PT;
	ts->hid_info.mkey_num = ts->ic_data.HX_BT_NUM;
	// firmware table parameters, use only bl part.
	ts->hid_info.bl_mapping.cmd = HIMAX_HID_FW_UPDATE_BL_CMD;
	ts->hid_info.bl_mapping.bin_start_offset = 0;
	ts->hid_info.bl_mapping.unit_sz = ts->ic_data.bl_size / 1024;
}

/* Please call this function after FW finish reload done */
static void himax_mcu_read_FW_ver(struct himax_ts_data *ts)
{
	u8 data[12] = {0};

	himax_mcu_register_read(ts, HIMAX_FW_ADDR_FW_VER_ADDR, data,
		HIMAX_REG_DATA_LEN);
	ts->ic_data.vendor_panel_ver =  data[0];
	ts->ic_data.vendor_fw_ver = data[1] << 8 | data[2];
	dev_info(ts->dev, "PANEL_VER: %X", ts->ic_data.vendor_panel_ver);
	dev_info(ts->dev, "FW_VER: %X", ts->ic_data.vendor_fw_ver);
	himax_mcu_register_read(ts, HIMAX_FW_ADDR_FW_CFG_ADDR, data,
		HIMAX_REG_DATA_LEN);
	ts->ic_data.vendor_config_ver = data[2] << 8 | data[3];
	/*I("CFG_VER: %X",ts->ic_data.vendor_config_ver);*/
	ts->ic_data.vendor_touch_cfg_ver = data[2];
	dev_info(ts->dev, "TOUCH_VER: %X", ts->ic_data.vendor_touch_cfg_ver);
	ts->ic_data.vendor_display_cfg_ver = data[3];
	dev_info(ts->dev, "DISPLAY_VER: %X", ts->ic_data.vendor_display_cfg_ver);
	himax_mcu_register_read(ts, HIMAX_FW_ADDR_FW_VENDOR_ADDR, data,
		HIMAX_REG_DATA_LEN);
	ts->ic_data.vendor_cid_maj_ver = data[2];
	ts->ic_data.vendor_cid_min_ver = data[3];
	dev_info(ts->dev, "CID_VER: %X", (ts->ic_data.vendor_cid_maj_ver << 8
			| ts->ic_data.vendor_cid_min_ver));
	himax_mcu_register_read(ts, HIMAX_FW_ADDR_CUS_INFO, data, 12);
	memcpy(ts->ic_data.vendor_cus_info, data, 12);
	dev_info(ts->dev, "Cusomer ID = %s", ts->ic_data.vendor_cus_info);
	himax_mcu_register_read(ts, HIMAX_FW_ADDR_PROJ_INFO, data, 12);
	memcpy(ts->ic_data.vendor_proj_info, data, 12);
	dev_info(ts->dev, "Project ID = %s", ts->ic_data.vendor_proj_info);
	himax_hid_update_info(ts);
}

static bool himax_bin_desc_data_get(struct himax_ts_data *ts,
				 u32 addr, u8 *flash_buf,
				 const u8 *fw_all_data)
{
	u8 data_sz = 0x10;
	u32 i = 0, j = 0;
	u16 chk_end = 0;
	u16 chk_sum = 0;
	u32 map_code = 0;
	unsigned long flash_addr = 0;
	u32 hid_table_addr = 0;
	union {
		u8 *buf;
		u32 *word;
	} map_data;

	/* looking for mapping in page, each mapping is 16 bytes */
	for (i = 0; i < HIMAX_HX83102J_PAGE_SIZE; i = i + data_sz) {
		for (j = i; j < (i + data_sz); j++) {
			chk_end |= flash_buf[j];
			chk_sum += flash_buf[j];
		}
		if (!chk_end) { /*1. Check all zero*/
			return false;
		} else if (chk_sum % 0x100) { /*2. Check sum*/
			dev_warn(ts->dev, "chk sum failed in %X", i + addr);
		} else { /*3. get data*/
			map_data.buf = &flash_buf[i];
			map_code = le32_to_cpup(map_data.word);
			map_data.buf = &flash_buf[i + 4];
			flash_addr = le32_to_cpup(map_data.word);
			/* 4. load info from FW image by specified mapping offset */
			switch (map_code) {
			/* Config ID*/
			case FW_CID:
				ts->flash_ver_info.addr_cid_ver_major =	flash_addr;
				ts->flash_ver_info.addr_cid_ver_minor =	flash_addr + 1;
				memcpy(&ts->fw_bin_desc, &fw_all_data
					   [flash_addr - sizeof(ts->hid_info.fw_bin_desc.passwd)],
				       sizeof(struct himax_bin_desc_t));
				break;
			/* FW version */
			case FW_VER:
				ts->flash_ver_info.addr_fw_ver_major = flash_addr;
				ts->flash_ver_info.addr_fw_ver_minor = flash_addr + 1;
				break;
			case CFG_VER:
				ts->flash_ver_info.addr_cfg_ver_major = flash_addr;
				ts->flash_ver_info.addr_cfg_ver_minor = flash_addr + 1;
				break;
			case TP_CONFIG_TABLE:
				ts->flash_ver_info.addr_cfg_table = flash_addr;
				break;
			case HID_TABLE:
				ts->flash_ver_info.addr_hid_table = flash_addr;
				hid_table_addr = flash_addr;
				ts->flash_ver_info.addr_hid_desc = hid_table_addr;
				ts->flash_ver_info.addr_hid_rd_desc = hid_table_addr + 24;
				break;
			}
		}
		chk_end = 0;
		chk_sum = 0;
	}

	return true;
}

static bool himax_mcu_bin_desc_get(unsigned char *fw, struct himax_ts_data *ts,
				u32 max_sz)
{
	u32 addr_t = 0;
	unsigned char *fw_buf = NULL;
	bool keep_on_flag = false;
	bool bin_desc_flag = false;

	do {
		fw_buf = &fw[addr_t];

		/*Check bin is with description table or not*/
		if (!bin_desc_flag) {
			if (fw_buf[0x00] == 0x00 && fw_buf[0x01] == 0x00 &&
			    fw_buf[0x02] == 0x00 && fw_buf[0x03] == 0x00 &&
			    fw_buf[0x04] == 0x00 && fw_buf[0x05] == 0x00 &&
			    fw_buf[0x06] == 0x00 && fw_buf[0x07] == 0x00 &&
			    fw_buf[0x0E] == 0x87)
				bin_desc_flag = true;
		}
		if (!bin_desc_flag) {
			dev_err(ts->dev, "fw_buf[0x00] = %2X, fw_buf[0x0E] = %2X",
			  fw_buf[0x00], fw_buf[0x0E]);
			dev_err(ts->dev, "No description table");
			break;
		}

		/*Get related data*/
		keep_on_flag = himax_bin_desc_data_get(ts, addr_t, fw_buf, fw);
		addr_t = addr_t + HIMAX_HX83102J_PAGE_SIZE;
	} while (max_sz > addr_t && keep_on_flag);

	return bin_desc_flag;
}

static u8 himax_mcu_tp_info_check(struct himax_ts_data *ts)
{
	char data[HIMAX_REG_DATA_LEN] = {0};
	u32 rx_num;
	u32 tx_num;
	u32 bt_num;
	u32 max_pt;
	u32 y_res;
	u32 x_res;
	u8 int_is_edge;
	u8 stylus_func;
	u8 stylus_id_v2;
	u8 stylus_ratio;

	himax_mcu_register_read(ts,
		HIMAX_DRIVER_ADDR_FW_DEFINE_RXNUM_TXNUM, data, HIMAX_REG_DATA_LEN);
	rx_num = data[2];
	tx_num = data[3];

	himax_mcu_register_read(ts,
		HIMAX_DRIVER_ADDR_FW_DEFINE_MAXPT_XYRVS, data, HIMAX_REG_DATA_LEN);
	max_pt = data[0];

	himax_mcu_register_read(ts,
		HIMAX_DRIVER_ADDR_FW_DEFINE_X_Y_RES, data, HIMAX_REG_DATA_LEN);
	y_res = be16_to_cpup((u16 *)&data[0]);
	x_res = be16_to_cpup((u16 *)&data[2]);

	himax_mcu_register_read(ts,
		HIMAX_DRIVER_ADDR_FW_DEFINE_INT_IS_EDGE, data, HIMAX_REG_DATA_LEN);
	if ((data[1] & 0x01) == 1)
		int_is_edge = true;
	else
		int_is_edge = false;

	/*1. Read number of MKey R100070E8H to determin data size*/
	himax_mcu_register_read(ts, HIMAX_SRAM_ADR_MKEY, data,
		HIMAX_REG_DATA_LEN);
	bt_num = data[0] & 0x03;
	ts->ic_data.HX_BT_NUM = bt_num;

	himax_mcu_register_read(ts, 0x1000719C, data, HIMAX_REG_DATA_LEN);
	stylus_func = data[3];
	ts->ic_data.HX_STYLUS_FUNC = stylus_func;

	ts->ic_data.HX_RX_NUM = rx_num;

	ts->ic_data.HX_TX_NUM = tx_num;

	ts->ic_data.HX_X_RES = x_res;
	ts->ic_data.HX_Y_RES = y_res;
	ts->ic_data.HX_MAX_PT = max_pt;
	ts->ic_data.HX_INT_IS_EDGE = int_is_edge;

	if (ts->ic_data.HX_STYLUS_FUNC) {
		himax_mcu_register_read(ts, 0x100071FC, data, HIMAX_REG_DATA_LEN);
		stylus_id_v2 = data[2];/* 0x100071FE 0=off 1=on */
		/* 0x100071FF 0=ratio_1 10=ratio_10 */
		stylus_ratio = data[3];
		ts->ic_data.HX_STYLUS_ID_V2 = stylus_id_v2;
		ts->ic_data.HX_STYLUS_RATIO = stylus_ratio;
	}
	dev_info(ts->dev, "HX_RX_NUM = %d, HX_TX_NUM = %d",
	  ts->ic_data.HX_RX_NUM, ts->ic_data.HX_TX_NUM);
	dev_info(ts->dev, "HX_MAX_PT = %d", ts->ic_data.HX_MAX_PT);
	dev_info(ts->dev, "HX_INT_IS_EDGE = %d, HX_STYLUS_FUNC = %d",
	  ts->ic_data.HX_INT_IS_EDGE, ts->ic_data.HX_STYLUS_FUNC);
	dev_info(ts->dev, "HX_STYLUS_ID_V2 = %d, HX_STYLUS_RATIO = %d",
	  ts->ic_data.HX_STYLUS_ID_V2, ts->ic_data.HX_STYLUS_RATIO);
	dev_info(ts->dev, "TOUCH INFO updated");

	return 0;
}

static int himax_mcu_ic_excp_recovery
		(struct himax_ts_data *ts,
		 u32 himax_excp_event,
		 u32 himax_zero_event,
		 u32 length)
{
	int ret_val = 0;

	if (himax_excp_event == length) {
		ts->excp_zero_event_count = 0;
		ret_val = HIMAX_EXCP_EVENT;
	} else if (himax_zero_event == length) {
		if (ts->excp_zero_event_count > 5) {
			ts->excp_zero_event_count = 0;
			dev_info(ts->dev, "EXCEPTION event checked - ALL Zero");
			ret_val = HIMAX_EXCP_EVENT;
		} else {
			ts->excp_zero_event_count++;
			dev_info(ts->dev, "ALL Zero event is %d times",
			  ts->excp_zero_event_count);
			ret_val = HIMAX_ZERO_EVENT_COUNT;
		}
	}

	return ret_val;
}

static void himax_mcu_resend_cmd_func(struct himax_ts_data *ts)
{
	himax_cable_detect_func(ts, true);
}

static void himax_disable_fw_reload(struct himax_ts_data *ts, int disable)
{
	union {
		u8 byte[4];
		u16 half[2];
		u32 word;
	} data = { .word = cpu_to_le32(HIMAX_ZF_DATA_DIS_FLASH_RELOAD) };
	/*Disable Flash Reload*/
	himax_mcu_register_write(ts,
		HIMAX_DRIVER_ADDR_FW_DEFINE_FLASH_RELOAD,
		data.byte, HIMAX_REG_DATA_LEN);
}

static void himax_mcu_write_sram_0f(struct himax_ts_data *ts,
				    u32 addr, const u8 *data, u32 len)
{
	int max_bus_size = HIMAX_MAX_TRANS_SZ;
	u32 remain_len = 0;
	u32 address = 0;
	u32 i;

	dev_info(ts->dev, "Write FW to SRAM - total write size = %d", len);
#if defined(HIMAX_BUS_W_DLEN)
	max_bus_size = HIMAX_BUS_W_DLEN - HIMAX_REG_ADDR_LEN;
#endif

	remain_len = len;
	address = addr;

	while (remain_len > 0) {
		i = len - remain_len;
		address += i;

		if (remain_len > max_bus_size) {
			himax_mcu_register_write(ts, address,
				(u8 *)data + i, max_bus_size);
			remain_len -= max_bus_size;
		} else {
			himax_mcu_register_write(ts, address,
				(u8 *)data + i, remain_len);
			remain_len = 0;
		}
	}
}

static int himax_sram_write_crc_check(struct himax_ts_data *ts,
				      u32 addr, const u8 *data, u32 len)
{
	int retry = 0;
	int ret;
	u32 crc = -1;

	do {
		himax_mcu_write_sram_0f(ts, addr, data, len);
		ret = himax_mcu_check_crc(ts, addr, len, &crc);
		retry++;
		dev_info(ts->dev, "HW CRC %s in %d time",
		  (crc == 0 && ret == 0) ? "OK" : "Fail", retry);
	} while ((crc != 0 || ret != 0) && retry < 3);

	return crc;
}

static int himax_zf_part_info(const struct firmware *fw, struct himax_ts_data *ts)
{
	u32 table_addr = ts->flash_ver_info.addr_cfg_table;
	int pnum = 0;
	int ret = 0;
	u8 buf[16];
	struct zf_info *info;
	u32 sram_min;
	int cfg_sz = 0;
	u32 cfg_crc_sw = 0;
	u32 cfg_crc_hw = 0;
	s32 i = 0;
	int i_max = 0;
	int i_min = 0;
	u32 dsram_base = 0xFFFFFFFF;
	u32 dsram_max = 0;
	int retry = 0;

	/* 1. initial check */
	hx83102j_en_hw_crc(ts, 1);
	pnum = fw->data[table_addr + 12];
	if (pnum < 2) {
		dev_err(ts->dev, "partition number is not correct");
		return -EINVAL;
	}

	info = kcalloc(pnum, sizeof(struct zf_info), GFP_KERNEL);
	if (!info)
		return -ENOMEM;

	memset(info, 0, pnum * sizeof(struct zf_info));

	/* 2. record partition information */
	memcpy(buf, &fw->data[table_addr], 16);
	memcpy(info[0].sram_addr, buf, 4);
	info[0].write_size = le32_to_cpup((u32 *)&buf[4]);
	info[0].fw_addr = le32_to_cpup((u32 *)&buf[8]);

	for (i = 1; i < pnum; i++) {
		memcpy(buf, &fw->data[i * 0x10 + table_addr], 16);

		memcpy(info[i].sram_addr, buf, 4);
		info[i].write_size = le32_to_cpup((u32 *)&buf[4]);
		info[i].fw_addr = le32_to_cpup((u32 *)&buf[8]);
		info[i].cfg_addr = le32_to_cpup((u32 *)&info[i].sram_addr[0]);

		if (info[i].cfg_addr % 4 != 0)
			info[i].cfg_addr -= (info[i].cfg_addr % 4);


		if (dsram_base > info[i].cfg_addr) {
			dsram_base = info[i].cfg_addr;
			i_min = i;
		}
		if (dsram_max < info[i].cfg_addr) {
			dsram_max = info[i].cfg_addr;
			i_max = i;
		}
	}

	/* 3. prepare data to update */
	sram_min = info[i_min].cfg_addr;

	cfg_sz = (dsram_max - dsram_base) + info[i_max].write_size;
	if (cfg_sz % 16 != 0)
		cfg_sz = cfg_sz + 16 - (cfg_sz % 16);

	dev_info(ts->dev, "code sz = %d, config sz = %d", info[0].write_size, cfg_sz);
	/* config size should be smaller than DSRAM size */
	if (cfg_sz > ts->chip_max_dsram_size) {
		dev_err(ts->dev, "config size error[%d, %d]!!",
		  cfg_sz, ts->chip_max_dsram_size);
		ret = -EINVAL;
		goto alloc_cfg_buffer_failed;
	}

	memset(ts->zf_update_cfg_buffer, 0x00,
	       ts->chip_max_dsram_size * sizeof(u8));

	for (i = 1; i < pnum; i++) {
		memcpy(&ts->zf_update_cfg_buffer[info[i].cfg_addr - dsram_base],
		       &fw->data[info[i].fw_addr], info[i].write_size);
	}

	/* 4. write to sram */
	/* FW entity */
	if (himax_sram_write_crc_check(ts, le32_to_cpup((u32 *)info[0].sram_addr),
				       &fw->data[info[0].fw_addr], info[0].write_size) != 0) {
		dev_err(ts->dev, "HW CRC FAIL");
		ret = 2;
		goto burn_sram_failed;
	}

	cfg_crc_sw = himax_mcu_calculate_crc_with_ap(ts->zf_update_cfg_buffer,
		0, cfg_sz);
	do {
		himax_mcu_write_sram_0f(ts, sram_min, ts->zf_update_cfg_buffer,
			cfg_sz);
		ret = himax_mcu_check_crc(ts, sram_min, cfg_sz, &cfg_crc_hw);
		if (ret == 0) {
			if (cfg_crc_hw != cfg_crc_sw) {
				dev_err(ts->dev, "Cfg CRC FAIL,HWCRC=%X,SWCRC=%X,retry=%d",
				cfg_crc_hw, cfg_crc_sw, retry);
			}
		}
	} while (cfg_crc_hw != cfg_crc_sw && retry++ < 3);

	if (retry > 3)
		goto burn_sram_failed;

	/*write back system config*/
	himax_mcu_resend_cmd_func(ts);

burn_sram_failed:
alloc_cfg_buffer_failed:
	kfree(info);

/* ret = 1, memory allocation fail
 *     = 2, crc fail
 *     = 3, flow control error
 */
	return ret;
}

static int himax_mcu_firmware_update_0f(const struct firmware *fw,
				 struct himax_ts_data *ts)
{
	int ret = 0;
	union {
		u8 byte[4];
		u16 half[2];
		u32 word;
	} data_system_reset = { .word = cpu_to_le32(HIMAX_ZF_DATA_SYSTEM_RESET) };

	dev_info(ts->dev, "Updating FW - total FW size = %d", (int)fw->size);

	himax_mcu_register_write(ts, HIMAX_ZF_ADDR_SYSTEM_RESET,
		data_system_reset.byte, 4);

	ret = hx83102j_sense_off(ts, false);
	if (ret) {
		dev_err(ts->dev, "sense off fail");
		return -1;
	}

	ret = himax_zf_part_info(fw, ts);

	return ret;
}

static int himax_0f_op_file_dirly(char *file_name, struct himax_ts_data *ts)
{
	const struct firmware *fw = NULL;
	int reqret = -1;
	int ret = -1;

	if (ts->zf_update_flag) {
		dev_warn(ts->dev, "Other thread is updating now!");
		return ret;
	}
	ts->zf_update_flag = true;
	dev_info(ts->dev, "Preparing to update %s!", file_name);

	reqret = request_firmware(&fw, file_name, ts->dev);
	if (reqret < 0) {
		ret = reqret;
		dev_err(ts->dev, "request firmware fail, code[%d]!!", ret);
		goto load_firmware_error;
	}

	ret = himax_mcu_firmware_update_0f(fw, ts);
	release_firmware(fw);
	if (ret < 0)
		goto load_firmware_error;

	himax_disable_fw_reload(ts, 0);
	himax_mcu_power_on_init(ts);

load_firmware_error:
	ts->zf_update_flag = false;

	return ret;
}

/* start error_control*/
static int himax_checksum_cal(struct himax_ts_data *ts, u8 *buf)
{
	s32	i = 0;
	int length = 0;
	int zero_cnt = 0;
	int ret_val = HIMAX_TS_NORMAL_END;

	/* Normal */
	length = ts->touch_all_size;

	for (i = 0; i < length; i++) {
		if (buf[i] == 0x00)
			zero_cnt++;
	}

	if (zero_cnt == length) {
		dev_info(ts->dev, "[HIMAX TP MSG] All Zero event");
		ret_val = HIMAX_CHKSUM_FAIL;
	} else {
		ret_val = HIMAX_REPORT_DATA;
	}

	return ret_val;
}

static int himax_hid_parse(struct hid_device *hid)
{
	struct himax_ts_data *ts = NULL;
	int ret;

	if (!hid) {
		dev_err(ts->dev, "hid is NULL");
		return -EINVAL;
	}

	ts = hid->driver_data;
	if (!ts) {
		dev_err(ts->dev, "hid->driver_data is NULL");
		return -EINVAL;
	}

	ret = hid_parse_report(hid, ts->hid_rd_data.rd_data,
			       ts->hid_rd_data.rd_length);
	if (ret) {
		dev_err(ts->dev, "failed parse report");
		return	ret;
	}

	return 0;
}

static int himax_hid_start(struct hid_device *hid)
{
	return 0;
}

static void himax_hid_stop(struct hid_device *hid)
{
}

static int himax_hid_open(struct hid_device *hid)
{
	return 0;
}

static void himax_hid_close(struct hid_device *hid)
{
}

static void free_firmware(struct firmware *fw)
{
	if (fw) {
		kfree(fw->data);
		kfree(fw->priv);
		kfree(fw);
	}
}

static int himax_hid_load_user_firmware(struct himax_ts_data *ts,
				     u8 *fwdata, size_t sz)
{
	if (ts->hid_req_cfg.fw) {
		if (ts->hid_req_cfg.fw->size == ts->ic_data.bl_size) {
			dev_info(ts->dev, "free old fw");
			free_firmware(ts->hid_req_cfg.fw);
			ts->hid_req_cfg.fw = NULL;
		}
	}

	if (!ts->hid_req_cfg.fw) {
		ts->hid_req_cfg.fw = kzalloc(sizeof(*ts->hid_req_cfg.fw), GFP_KERNEL);
		if (!ts->hid_req_cfg.fw)
			return -ENOMEM;

		ts->hid_req_cfg.fw->data = kzalloc(ts->ic_data.bl_size, GFP_KERNEL);
		if (!ts->hid_req_cfg.fw->data) {
			kfree(ts->hid_req_cfg.fw);
			ts->hid_req_cfg.fw = NULL;
			return -ENOMEM;
		}
	}

	memcpy((u8 *)ts->hid_req_cfg.fw->data + ts->hid_req_cfg.fw->size,
	       (u8 *)fwdata + 1, sz - 1);
	ts->hid_req_cfg.fw->size += sz - 1;
	if (ts->hid_req_cfg.fw->size == ts->ic_data.bl_size) {
		dev_info(ts->dev, "load firmware done");
		return LOAD_FIRMWARE_DONE;
	}

	return LOAD_FIRMWARE_ONGOING;
}

static int himax_hid_get_raw_report(const struct hid_device *hid, unsigned char reportnum,
				 __u8 *buf, size_t len, unsigned char report_type)
{
	struct himax_ts_data *ts = NULL;
	int ret = 0;
	union himax_dword_data_t *tmp = NULL;

	ts = hid->driver_data;
	if (!ts) {
		dev_err(ts->dev, "hid->driver_data is NULL");
		return -EINVAL;
	}

	switch (reportnum) {
	case ID_CONTACT_COUNT:
		buf[1] = ts->ic_data.HX_MAX_PT;
		ret = len;
		break;
	case ID_CFG:
		memcpy(buf + 1, &ts->hid_info, sizeof(struct himax_hid_info_t));
		ret = len;
		break;
	case ID_FW_UPDATE_HANDSHAKING:
		if (ts->hid_req_cfg.processing_id == ID_FW_UPDATE_HANDSHAKING) {
			if (ts->hid_req_cfg.handshake_set == ts->hid_info.bl_mapping.cmd) {
				ts->hid_req_cfg.handshake_get = ts->hid_req_cfg.handshake_set;
			} else if (ts->hid_req_cfg.handshake_set == HIMAX_HID_FW_UPDATE_MAIN_CMD) {
				ts->hid_req_cfg.handshake_get = g_default_main_121A[0].cmd;
				ts->hid_req_cfg.current_size = 0;
			} else if (ts->hid_req_cfg.handshake_set == g_default_main_121A[0].cmd) {
				if (ts->hid_req_cfg.current_size >= g_default_main_121A[0].unit_sz) {
					ts->hid_req_cfg.handshake_get = g_default_main_121A[1].cmd;
					ts->hid_req_cfg.current_size = 0;
				}
			} else if (ts->hid_req_cfg.handshake_set == g_default_main_121A[1].cmd) {
				if (ts->hid_req_cfg.current_size >= g_default_main_121A[1].unit_sz) {
					ts->hid_req_cfg.handshake_get = FWUP_ERROR_BL_COMPLETE;
					ts->hid_req_cfg.current_size = 0;
				}
			} else {
				ts->hid_req_cfg.handshake_get = FWUP_ERROR_NO_ERROR;
			}
			buf[1] = ts->hid_req_cfg.handshake_get;
		} else if (ts->hid_req_cfg.processing_id == ID_FW_UPDATE) {
			mutex_lock(&ts->hid_ioctl_lock);
			buf[1] = ts->hid_req_cfg.handshake_get;
			mutex_unlock(&ts->hid_ioctl_lock);
		} else {
			buf[1] = FWUP_ERROR_NO_ERROR;
		}
		ret = len;
		break;
	case ID_REG_RW:
		if (len == 10 &&
		    le32_to_cpup((u32 *)&buf[2]) != REG_TYPE_EXT_TYPE) {
			// standard REG RW
			ts->hid_req_cfg.reg_addr_sz = 4;
			ts->hid_req_cfg.reg_data_sz = 4;
			ts->hid_req_cfg.reg_addr.dword =
				le32_to_cpup((u32 *)&buf[2]);
			ret = himax_mcu_register_read(ts,
				ts->hid_req_cfg.reg_addr.dword,
				ts->hid_req_cfg.reg_data,
				ts->hid_req_cfg.reg_data_sz);
			if (ret == 0) {
				tmp = (union himax_dword_data_t *)ts->hid_req_cfg.reg_data;
				tmp->dword = le32_to_cpu(tmp->dword);
				memcpy(&buf[6], ts->hid_req_cfg.reg_data,
				       ts->hid_req_cfg.reg_data_sz);
				ret = len;
			} else {
				ret = 0;
			}
		} else if ((len >= 9) && (len <= (1 + HIMAX_HID_REG_SZ_MAX)) &&
			(((union himax_dword_data_t *)&buf[2])->dword == REG_TYPE_EXT_TYPE)) {
			// ext type REG RW
			switch (buf[6]) {
			case REG_TYPE_EXT_AHB:
				ts->hid_req_cfg.reg_addr_sz = 1;
				ts->hid_req_cfg.reg_data_sz = len - 1 - 1 - 4 - 1 - 1;
				ts->hid_req_cfg.reg_addr.dword = buf[7];
				ret = himax_bus_read(ts, ts->hid_req_cfg.reg_addr.dword,
						     ts->hid_req_cfg.reg_data,
						     ts->hid_req_cfg.reg_data_sz);
				if (ret == 0) {
					memcpy(&buf[8], ts->hid_req_cfg.reg_data,
					       ts->hid_req_cfg.reg_data_sz);
					ret = len;
				}
				break;
			case REG_TYPE_EXT_SRAM:
				ts->hid_req_cfg.reg_addr_sz = 4;
				ts->hid_req_cfg.reg_data_sz = len - 1 - 1 - 4 - 1 - 4;
				ts->hid_req_cfg.reg_addr.dword =
					((union himax_dword_data_t *)&buf[7])->dword;
				ret = himax_mcu_register_read(ts,
					ts->hid_req_cfg.reg_addr.dword,
					ts->hid_req_cfg.reg_data,
					ts->hid_req_cfg.reg_data_sz);
				if (ret == 0) {
					memcpy(&buf[11], ts->hid_req_cfg.reg_data,
					       ts->hid_req_cfg.reg_data_sz);
					ret = len;
				} else {
					ret = 0;
				}
				break;
			default:
				dev_err(ts->dev, "Invalid ext type");
				return -EINVAL;
			}
		} else {
			dev_err(ts->dev, "Invalid reg format!");
			return -EINVAL;
		}
		break;
	case ID_INPUT_RD_DE:
		buf[1] = ts->hid_req_cfg.input_RD_de;
	    ret = len;
		break;
	case ID_FW_UPDATE:
	    ret = 0;
		break;
	case ID_WINDOWS_BLOB_VALID:
		memcpy(buf + 1, g_windows_blob_validation_key, sizeof(g_windows_blob_validation_key));
		ret = len;
		break;
	default:
		ret = -EINVAL;
	};

	return ret;
}

static int himax_hid_set_raw_report(const struct hid_device *hid, unsigned char reportnum,
				 __u8 *buf, size_t len,	unsigned char report_type)
{
	int ret = 0;
	struct himax_ts_data *ts = NULL;
	union himax_dword_data_t *tmp_data = NULL;

	ts = hid->driver_data;
	if (!ts) {
		dev_err(ts->dev, "hid->driver_data is NULL");
		return -EINVAL;
	}

	switch (reportnum) {
	case ID_FW_UPDATE:
		if (ts->hid_req_cfg.processing_id == ID_FW_UPDATE_HANDSHAKING) {
			if (ts->hid_req_cfg.handshake_get == g_default_main_121A[0].cmd) {
				ts->hid_req_cfg.handshake_set = g_default_main_121A[0].cmd;
				ts->hid_req_cfg.current_size += len - 1;
				return 0;
			} else if (ts->hid_req_cfg.handshake_get == g_default_main_121A[1].cmd) {
				ts->hid_req_cfg.handshake_set = g_default_main_121A[1].cmd;
				ts->hid_req_cfg.current_size += len - 1;
				return 0;
			}
		}
		ret = himax_hid_load_user_firmware(ts, buf, len);
		if (ret < 0) {
			dev_err(ts->dev, "load user firmware failed");
			goto end_report;
		} else if (ret == LOAD_FIRMWARE_ONGOING) {
			ret = 0;
			goto end_report;
		} else {
			dev_info(ts->dev, "load user firmware succeeded");
		}

		ts->hid_req_cfg.processing_id = ID_FW_UPDATE;
		ts->hid_req_cfg.handshake_get = FWUP_ERROR_FLASH_PROGRAMMING;
		himax_int_enable(ts, 0);
		hx83102j_sense_off(ts, false);
		mutex_lock(&ts->hid_ioctl_lock);
		queue_delayed_work(ts->himax_boot_upgrade_wq, &ts->work_boot_upgrade,
				   msecs_to_jiffies(0));
		break;
	case ID_FW_UPDATE_HANDSHAKING:
		ts->hid_req_cfg.processing_id = ID_FW_UPDATE_HANDSHAKING;
		ts->hid_req_cfg.handshake_set = buf[1];
		break;
	case ID_REG_RW:
		if (len == 10 &&
		    ((union himax_dword_data_t *)&buf[2])->dword != REG_TYPE_EXT_TYPE) {
			// standard REG RW
			if (buf[1] == REG_READ)
				return 0;
			ts->hid_req_cfg.reg_addr_sz = 4;
			ts->hid_req_cfg.reg_data_sz = 4;
			ts->hid_req_cfg.reg_addr.dword =
				((union himax_dword_data_t *)&buf[2])->dword;
			memcpy(ts->hid_req_cfg.reg_data, &buf[6], 4);
			tmp_data = (union himax_dword_data_t *)(ts->hid_req_cfg.reg_data);
			tmp_data->dword = cpu_to_le32(tmp_data->dword);
			ret = himax_mcu_register_write(ts,
				ts->hid_req_cfg.reg_addr.dword,
				ts->hid_req_cfg.reg_data, 4);
		} else if ((len >= 9) && (len <= (1 + HIMAX_HID_REG_SZ_MAX)) &&
			(((union himax_dword_data_t *)&buf[2])->dword == REG_TYPE_EXT_TYPE)) {
			// ext type REG RW
			if (buf[1] == REG_READ)
				return 0;
			switch (buf[6]) {
			case REG_TYPE_EXT_AHB:
				ts->hid_req_cfg.reg_addr_sz = 1;
				ts->hid_req_cfg.reg_data_sz = len - 1 - 1 - 4 - 1 - 1;
				ts->hid_req_cfg.reg_addr.dword = buf[7];
				memcpy(ts->hid_req_cfg.reg_data, &buf[8],
				       ts->hid_req_cfg.reg_data_sz);
				ret = himax_bus_write(ts, ts->hid_req_cfg.reg_addr.dword, NULL,
						      ts->hid_req_cfg.reg_data,
						      ts->hid_req_cfg.reg_data_sz);
				break;
			case REG_TYPE_EXT_SRAM:
				ts->hid_req_cfg.reg_addr_sz = 4;
				ts->hid_req_cfg.reg_data_sz = len - 1 - 1 - 4 - 1 - 4;
				ts->hid_req_cfg.reg_addr.dword =
					((union himax_dword_data_t *)&buf[7])->dword;
				memcpy(ts->hid_req_cfg.reg_data, &buf[11],
				       ts->hid_req_cfg.reg_data_sz);
				ret = himax_mcu_register_write(ts,
					ts->hid_req_cfg.reg_addr.dword,
					ts->hid_req_cfg.reg_data,
					ts->hid_req_cfg.reg_data_sz);
				break;
			default:
				dev_err(ts->dev, "Invalid ext type");
				return -EINVAL;
			}
		} else {
			dev_err(ts->dev, "Invalid reg format!");
			return -EINVAL;
		}
		ts->hid_req_cfg.processing_id = ID_REG_RW;
		ts->hid_req_cfg.handshake_set = ts->hid_req_cfg.reg_addr.dword;
		break;
	case ID_INPUT_RD_DE:
		ts->hid_req_cfg.processing_id = ID_INPUT_RD_DE;
		ts->hid_req_cfg.handshake_set = !!buf[1];
		if (ts->hid_req_cfg.input_RD_de != (!!buf[1])) {
			ts->hid_req_cfg.input_RD_de = !!buf[1];
			queue_delayed_work(ts->himax_hidraw_wq, &ts->work_hid_update,
					   msecs_to_jiffies(0));
		}
		break;
	case ID_CONTACT_COUNT:
	case ID_CFG:
	case ID_WINDOWS_BLOB_VALID:
		ret = 0;
		break;
	default:
		ret = -EINVAL;
	};

end_report:
	return ret;
}

static int himax_raw_request(struct hid_device *hid, unsigned char reportnum,
			  __u8 *buf, size_t len, unsigned char rtype, int reqtype)
{
	switch (reqtype) {
	case HID_REQ_GET_REPORT:
		return himax_hid_get_raw_report(hid, reportnum, buf, len, rtype);
	case HID_REQ_SET_REPORT:
		if (buf[0] != reportnum)
			return -EINVAL;
		return himax_hid_set_raw_report(hid, reportnum, buf, len, rtype);
	default:
		return -EIO;
	}

	return -EINVAL;
}

static struct hid_ll_driver himax_hid_ll_driver = {
	.parse = himax_hid_parse,
	.start = himax_hid_start,
	.stop = himax_hid_stop,
	.open = himax_hid_open,
	.close = himax_hid_close,
	.raw_request = himax_raw_request
};

static int himax_hid_report(const struct himax_ts_data *ts, u8 *data, s32 len)
{
	return hid_input_report(ts->hid, HID_INPUT_REPORT, data, len, 1);
}

static int himax_hid_probe(struct himax_ts_data *ts)
{
	int ret;
	struct hid_device *hid = NULL;

	if (!ts) {
		dev_err(ts->dev, "ts is NULL");
		return -EINVAL;
	}
	hid = ts->hid;
	if (hid) {
		hid_destroy_device(hid);
		hid = NULL;
	}

	hid = hid_allocate_device();
	if (IS_ERR(hid)) {
		ret = PTR_ERR(hid);
		return ret;
	}

	hid->driver_data = ts;
	hid->ll_driver = &himax_hid_ll_driver;
	hid->bus = BUS_SPI;
	hid->dev.parent = &ts->spi->dev;

	hid->version = ts->hid_desc.bcd_version;
	hid->vendor = ts->hid_desc.vendor_id;
	hid->product = ts->hid_desc.product_id;
	snprintf(hid->name, sizeof(hid->name), "%s %04X:%04X", "hid-hxtp",
		 hid->vendor, hid->product);

	ret = hid_add_device(hid);
	if (ret) {
		dev_err(ts->dev, "failed add hid device");
		goto err_hid_data;
	}
	ts->hid = hid;
	mutex_unlock(&ts->hid_ioctl_lock);

	return 0;

err_hid_data:
	hid_destroy_device(hid);

	return ret;
}

static void himax_hid_remove(struct himax_ts_data *ts)
{
	mutex_lock(&ts->hid_ioctl_lock);
	if (ts && ts->hid)
		hid_destroy_device(ts->hid);
	else
		goto out;

	ts->hid = NULL;
	if (ts->hid_req_cfg.fw) {
		dev_info(ts->dev, "free fw");
		kfree(ts->hid_req_cfg.fw->data);
		kfree(ts->hid_req_cfg.fw->priv);
		kfree(ts->hid_req_cfg.fw);
		ts->hid_req_cfg.fw = NULL;
	}
out:
	mutex_unlock(&ts->hid_ioctl_lock);
}

static void himax_excp_hw_reset(struct himax_ts_data *ts)
{
	int result = 0;

	dev_info(ts->dev, "START EXCEPTION Reset");

	himax_hid_remove(ts);
	result = himax_0f_op_file_dirly(ts->firmware_name, ts);
	if (result) {
		dev_err(ts->dev, "update FW fail, error: %d", result);
	} else {
		dev_info(ts->dev, "update FW success");
		himax_hid_probe(ts);
	}
	dev_info(ts->dev, "END EXCEPTION Reset");
}

static int himax_ts_event_check(struct himax_ts_data *ts,
				const u8 *buf)
{
	u32 himax_EB_event = 0;
	u32 himax_EC_event = 0;
	u32 himax_ED_event = 0;
	u32 himax_excp_event = 0;
	u32 himax_zero_event = 0;
	int shaking_ret = 0;
	u32 i = 0;
	u32 length = 0;
	int ret_val = 0;

	/* Normal */
	length = ts->touch_all_size;

	for (i = 0; i < length; i++) {
		/* case 1 EXCEEPTION recovery flow */
		if (buf[i] == 0xEB) {
			himax_EB_event++;
		} else if (buf[i] == 0xEC) {
			himax_EC_event++;
		} else if (buf[i] == 0xED) {
			himax_ED_event++;
		/* case 2 EXCEPTION recovery flow-Disable */
		} else if (buf[i] == 0x00) {
			himax_zero_event++;
		} else {
			ts->excp_zero_event_count = 0;
			break;
		}
	}

	if (himax_EB_event == length) {
		himax_excp_event = length;
		ts->excp_eb_event_flag++;
		dev_info(ts->dev, "[HIMAX TP MSG]: EXCEPTION event checked - ALL 0xEB");
	} else if (himax_EC_event == length) {
		himax_excp_event = length;
		ts->excp_ec_event_flag++;
		dev_info(ts->dev, "[HIMAX TP MSG]: EXCEPTION event checked - ALL 0xEC");
	} else if (himax_ED_event == length) {
		himax_excp_event = length;
		ts->excp_ed_event_flag++;
		dev_info(ts->dev, "[HIMAX TP MSG]: EXCEPTION event checked - ALL 0xED");
	}

	if ((himax_excp_event == length || himax_zero_event == length) &&
	    ts->excp_reset_active == 0) {
		shaking_ret = himax_mcu_ic_excp_recovery(ts,
			himax_excp_event, himax_zero_event, length);

		if (shaking_ret == HIMAX_EXCP_EVENT) {
			himax_mcu_read_FW_status(ts);
			himax_excp_hw_reset(ts);
			ret_val = HIMAX_EXCP_EVENT;
		} else if (shaking_ret == HIMAX_ZERO_EVENT_COUNT) {
			himax_mcu_read_FW_status(ts);
			ret_val = HIMAX_ZERO_EVENT_COUNT;
		} else {
			dev_info(ts->dev, "IC is running. Nothing to be done!");
			ret_val = HIMAX_IC_RUNNING;
		}

	/* drop 1st interrupts after chip reset */
	} else if (ts->excp_reset_active) {
		ts->excp_reset_active = 0;
		dev_info(ts->dev, "Skip 1st interrupt after reset");
		ret_val = HIMAX_EXCP_REC_OK;
	}

	return ret_val;
}

static int himax_err_ctrl(struct himax_ts_data *ts, u8 *buf)
{
	int ts_status = HIMAX_CHKSUM_FAIL;

	ts_status = himax_checksum_cal(ts, buf);
	if (ts_status == HIMAX_CHKSUM_FAIL) {
		goto check_failed;
	} else {
		/* continuous N times record, not total N times. */
		ts->excp_zero_event_count = 0;
		goto end_function;
	}

check_failed:
	ts_status = himax_ts_event_check(ts, buf);
end_function:
	return ts_status;
}

static void heatmap_decompress_12BITS(struct himax_ts_data *ts,
				      u8 *in_buf, u8 *target)
{
	int i = 0, in_offset = 0;
	u8 *in_ptr = NULL;
	u16 *target_ptr = NULL;

	target[0] = in_buf[0];
	memcpy(&target[1], &in_buf[1], HIMAX_HEAT_MAP_INFO_SZ);
	for (i = 0, in_offset = HIMAX_HEAT_MAP_INFO_SZ + 1;
		i < ts->ic_data.HX_RX_NUM * ts->ic_data.HX_TX_NUM; i += 2) {
		in_ptr = &in_buf[in_offset + i * 3 / 2];
		target_ptr = (u16 *)&target[HIMAX_HEAT_MAP_INFO_SZ + 1 + i * 2];
		*target_ptr = (u16)in_ptr[0] | ((u16)(in_ptr[2] & 0xF0) << 4);
		*(target_ptr + 1) = (u16)(in_ptr[2] & 0x0F) << 8 | (u16)in_ptr[1];
	}
}

static int himax_ts_operation(struct himax_ts_data *ts)
{
	int ret = 0;
	u32 offset = 0;

	memset(ts->xfer_buff,
	       0x00, ts->touch_all_size * sizeof(u8));
	ret = himax_touch_get(ts, ts->xfer_buff);
	if (ret == HIMAX_TS_GET_DATA_FAIL)
		return ret;
	ret = himax_err_ctrl(ts, ts->xfer_buff);
	if (!(ret == HIMAX_REPORT_DATA || ret == HIMAX_TS_NORMAL_END))
		return ret;
	if (ts->hid_probe) {
		offset = 0;
		if (!ts->hid_req_cfg.input_RD_de) {
			ret = himax_hid_report(ts, ts->xfer_buff + offset + HIMAX_HID_REPORT_HDR_SZ,
					    ts->hid_desc.max_input_length - HIMAX_HID_REPORT_HDR_SZ);
		}
		offset += ts->hid_desc.max_input_length;
		if (ts->ic_data.HX_STYLUS_FUNC) {
			if (!ts->hid_req_cfg.input_RD_de) {
				ret += himax_hid_report(ts,
					ts->xfer_buff + offset + HIMAX_HID_REPORT_HDR_SZ,
					ts->hid_desc.max_input_length - HIMAX_HID_REPORT_HDR_SZ);

			}
			offset += ts->hid_desc.max_input_length;
		}
		if (!ts->ic_data.enc16bits)
			heatmap_decompress_12BITS(ts,
						  ts->xfer_buff + offset + HIMAX_HID_REPORT_HDR_SZ,
						  ts->heatmap_buf);
		else
			memcpy(ts->heatmap_buf,
			       ts->xfer_buff + offset + HIMAX_HID_REPORT_HDR_SZ,
			       ts->heatmap_data_size + HIMAX_HEAT_MAP_INFO_SZ + 1);

		ret += himax_hid_report(ts, ts->heatmap_buf,
			(ts->ic_data.HX_RX_NUM * ts->ic_data.HX_TX_NUM * 2) +
			HIMAX_HEAT_MAP_INFO_SZ + 1);
	}

	if (ret != 0)
		return HIMAX_TS_GET_DATA_FAIL;

	return HIMAX_TS_NORMAL_END;
}

static void himax_cable_detect_func(struct himax_ts_data *ts, bool force_renew)
{
	/*u32 connect_status = 0;*/
	u8 connect_status = 0;

	connect_status = ts->latest_power_status;

	/* I("Touch: cable status=%d, cable_config=%p, usb_connected=%d\n",*/
	/*		connect_status, ts->pdata.cable_config, ts->usb_connected); */
	if (connect_status != ts->usb_connected || force_renew) {
		if (connect_status) {
			ts->pdata.cable_config[1] = 0x01;
			ts->usb_connected = 0x01;
		} else {
			ts->pdata.cable_config[1] = 0x00;
			ts->usb_connected = 0x00;
		}

		himax_mcu_usb_detect_set(ts, ts->pdata.cable_config);
		dev_info(ts->dev, "Cable status change: 0x%2.2X",
		  ts->usb_connected);
	}
}

static void himax_ts_work(struct himax_ts_data *ts)
{
	himax_cable_detect_func(ts, false);
	if (himax_ts_operation(ts) == HIMAX_TS_GET_DATA_FAIL) {
		dev_info(ts->dev, "Now reset the Touch chip");
		himax_mcu_ic_reset(ts, false, true);
		hx83102j_reload_to_active(ts);
	}
}

static int i_get_FW(struct himax_ts_data *ts)
{
	int ret = -1;
	int result = 0;

	if (ts->hid_req_cfg.fw) {
		ts->himax_fw = ts->hid_req_cfg.fw;
		dev_info(ts->dev, "get fw from hid_req_cfg");
		goto end_function;
	}

	dev_info(ts->dev, "request file %s", ts->firmware_name);
	ret = request_firmware(&ts->himax_fw, ts->firmware_name, ts->dev);
	if (ret < 0) {
		dev_err(ts->dev, "%d: error code = %d", __LINE__, ret);
		result = -ENOENT;
	}

end_function:
	return result;
}

static int i_update_FW(struct himax_ts_data *ts)
{
	int upgrade_times = 0;
	int ret = 0;

update_retry:
	ret = himax_mcu_firmware_update_0f(ts->himax_fw, ts);
	if (ret != 0) {
		upgrade_times++;
		dev_err(ts->dev, "TP upgrade error, upgrade_times = %d",
		  upgrade_times);

		if (upgrade_times < 3)
			goto update_retry;
		else
			ret = -EIO;

	} else {
		dev_info(ts->dev, "TP FW upgrade OK");
	}

	return ret;
}

static int himax_hid_rd_init(struct himax_ts_data *ts)
{
	u32 rd_sz = 0;

	if (ts->hid_req_cfg.input_RD_de == 0)
		rd_sz = ts->hid_desc.report_desc_length + g_host_ext_report_desc_sz;
	else
		rd_sz = g_host_heatmap_report_desc_sz + g_host_ext_report_desc_sz;
	if (ts->flash_ver_info.addr_hid_rd_desc != 0) {
		if (ts->hid_rd_data.rd_data &&
		    rd_sz != ts->hid_rd_data.rd_length) {
			devm_kfree(ts->dev, ts->hid_rd_data.rd_data);
			ts->hid_rd_data.rd_data = NULL;
		}

		if (!ts->hid_rd_data.rd_data) {
			ts->hid_rd_data.rd_data = devm_kzalloc(ts->dev, rd_sz, GFP_KERNEL);
			if (!ts->hid_rd_data.rd_data)
				return -ENOMEM;
		}

		if (ts->hid_req_cfg.input_RD_de == 0) {
			memcpy((void *)ts->hid_rd_data.rd_data,
			       &ts->himax_fw->data[ts->flash_ver_info.addr_hid_rd_desc],
			       ts->hid_desc.report_desc_length);
			ts->hid_rd_data.rd_length = ts->hid_desc.report_desc_length;
		} else {
			memcpy((void *)ts->hid_rd_data.rd_data,
			       g_heatmap_rd.host_report_descriptor,
			       g_host_heatmap_report_desc_sz);
			ts->hid_rd_data.rd_length = g_host_heatmap_report_desc_sz;
		}
		memcpy((void *)(ts->hid_rd_data.rd_data + ts->hid_rd_data.rd_length),
		       &g_host_ext_rd.host_report_descriptor, g_host_ext_report_desc_sz);
		ts->hid_rd_data.rd_length += g_host_ext_report_desc_sz;
	}

	return 0;
}

static void himax_hid_register(struct himax_ts_data *ts)
{
	if (ts->hid_probe) {
		hid_destroy_device(ts->hid);
		ts->hid = NULL;
		ts->hid_probe = false;
	}

	if (himax_hid_probe(ts) != 0) {
		dev_err(ts->dev, "hid probe fail");
		ts->hid_probe = false;
	} else {
		ts->hid_probe = true;
	}
}

static int himax_hid_report_data_init(struct himax_ts_data *ts)
{
	ts->touch_all_size = ts->hid_desc.max_input_length;
	if (ts->ic_data.HX_STYLUS_FUNC)
		ts->touch_all_size += ts->hid_desc.max_input_length;
	ts->touch_all_size += HIMAX_HEAT_MAP_HEADER_SZ;
	ts->touch_all_size += HIMAX_HEAT_MAP_INFO_SZ;
	if (!ts->ic_data.enc16bits)
		ts->heatmap_data_size =
			(ts->ic_data.HX_RX_NUM * ts->ic_data.HX_TX_NUM * 3) / 2;
	else
		ts->heatmap_data_size =
			(ts->ic_data.HX_RX_NUM * ts->ic_data.HX_TX_NUM * 2);
	ts->touch_all_size += ts->heatmap_data_size;
	if (himax_heatmap_data_init(ts) != 0) {
		dev_err(ts->dev, "report data init fail");
		return -ENOMEM;
	}

	return 0;
}

static void himax_boot_upgrade(struct work_struct *work)
{
	struct himax_ts_data *ts = container_of(work, struct himax_ts_data,
			work_boot_upgrade.work);
	int fw_sts = -1;
	bool upgrade_result = false;
	bool fw_load_status = false;

	ts->ic_boot_done = false;

	fw_sts = i_get_FW(ts);
	if (fw_sts < 0)
		return;
	/* Search mapping table in 1k header */
	fw_load_status = himax_mcu_bin_desc_get
		((unsigned char *)ts->himax_fw->data, ts, 1024);

	if (i_update_FW(ts) < 0) {
		dev_err(ts->dev, "Update FW fail");
		goto err_update_fw_failed;
	} else {
		dev_info(ts->dev, "Update FW success");
		/* write flag to sram to stop fw reload again. */
		himax_disable_fw_reload(ts, 0);
		himax_mcu_power_on_init(ts);
		// preload hid descriptors
		if (ts->flash_ver_info.addr_hid_desc != 0) {
			memcpy(&ts->hid_desc,
			       &ts->himax_fw->data[ts->flash_ver_info.addr_hid_desc],
			       sizeof(struct himax_hid_desc_t));
			ts->hid_desc.desc_length =
				le16_to_cpu(ts->hid_desc.desc_length);
			ts->hid_desc.bcd_version =
				le16_to_cpu(ts->hid_desc.bcd_version);
			ts->hid_desc.report_desc_length =
				le16_to_cpu(ts->hid_desc.report_desc_length);
			ts->hid_desc.max_input_length =
				le16_to_cpu(ts->hid_desc.max_input_length);
			ts->hid_desc.max_output_length =
				le16_to_cpu(ts->hid_desc.max_output_length);
			ts->hid_desc.max_fragment_length =
				le16_to_cpu(ts->hid_desc.max_fragment_length);
			ts->hid_desc.vendor_id =
				le16_to_cpu(ts->hid_desc.vendor_id);
			ts->hid_desc.product_id =
				le16_to_cpu(ts->hid_desc.product_id);
			ts->hid_desc.version_id =
				le16_to_cpu(ts->hid_desc.version_id);
			ts->hid_desc.flags =
				le16_to_cpu(ts->hid_desc.flags);
		}
		himax_mcu_tp_info_check(ts);
		himax_mcu_read_FW_ver(ts);
		if (ts->pdata.pid != 0) {
			if (ts->pdata.pid != ts->hid_desc.product_id) {
				dev_err(ts->dev, "PID mismatch, dtsi PID = 0x%x, fw PID = 0x%x",
				  ts->pdata.pid, ts->hid_desc.product_id);
				goto err_pid_match_failed;
			} else {
				dev_info(ts->dev, "PID match, dtsi PID = 0x%x, fw PID = 0x%x",
				  ts->pdata.pid, ts->hid_desc.product_id);
			}
		}
		if (himax_hid_rd_init(ts) != 0) {
			dev_err(ts->dev, "hid rd init fail");
			goto err_hid_rd_init_failed;
		} else {
			upgrade_result = true;
		}
	}

	if (upgrade_result) {
		ts->hid_req_cfg.handshake_get = FWUP_ERROR_BL_COMPLETE;
		mutex_unlock(&ts->hid_ioctl_lock);
		usleep_range(1000 * 1000, 1000 * 1000);
		himax_hid_register(ts);
		if (!ts->hid_probe) {
			goto err_hid_probe_failed;
		} else {
			if (himax_hid_report_data_init(ts) != 0) {
				dev_err(ts->dev, "report data init fail");
				goto err_report_data_init_failed;
			}
		}
	} else {
		ts->hid_req_cfg.handshake_get = FWUP_ERROR_FLASH_PROGRAMMING;
		mutex_unlock(&ts->hid_ioctl_lock);
	}


	if (fw_sts == 0 && !ts->hid_req_cfg.fw)
		release_firmware(ts->himax_fw);
	ts->himax_fw = NULL;

	ts->ic_boot_done = true;
	himax_int_enable(ts, true);

	return;

err_report_data_init_failed:
	himax_hid_remove(ts);
	ts->hid_probe = false;
err_hid_probe_failed:
err_hid_rd_init_failed:
err_pid_match_failed:
err_update_fw_failed:
	if (fw_sts == 0 && !ts->hid_req_cfg.fw)
		release_firmware(ts->himax_fw);
	ts->himax_fw = NULL;
	mutex_unlock(&ts->hid_ioctl_lock);
}

static void himax_hid_update(struct work_struct *work)
{
	struct himax_ts_data *ts = container_of(work, struct himax_ts_data,
			work_hid_update.work);

	himax_int_enable(ts, false);
	if (ts->hid_req_cfg.input_RD_de == 0) {
		himax_boot_upgrade(&ts->work_boot_upgrade.work);
	} else {
		if (himax_hid_rd_init(ts) == 0) {
			dev_info(ts->dev, "hid rd init success");
			himax_hid_register(ts);
			if (ts->hid_probe)
				himax_hid_report_data_init(ts);
		}
		himax_int_enable(ts, true);
	}
}

static int himax_heatmap_data_init(struct himax_ts_data *ts)
{
	kfree(ts->heatmap_buf);
	ts->heatmap_buf = NULL;

	ts->heatmap_buf = kzalloc
		((ts->ic_data.HX_RX_NUM * ts->ic_data.HX_TX_NUM) * 2 +
		HIMAX_HEAT_MAP_INFO_SZ + 1, GFP_KERNEL);
	if (!ts->heatmap_buf) {
		dev_err(ts->dev, "ts->heatmap_buf kzalloc failed!");
		return -ENOMEM;
	}

	return 0;
}

void himax_heatmap_data_deinit(struct himax_ts_data *ts)
{
	kfree(ts->heatmap_buf);
	ts->heatmap_buf = NULL;
}

/* Notify FW that AP suspend status */
static void himax_ap_notify_fw_suspend(struct himax_ts_data *ts, bool suspend)
{
	int retry = 0;
	int read_sts = 0;
	union {
		u8 byte[4];
		u16 half[2];
		u32 word;
	} rdata, data;

	if (suspend)
		data.word = HIMAX_FW_DATA_AP_NOTIFY_FW_SUS_EN;
	else
		data.word = HIMAX_FW_DATA_AP_NOTIFY_FW_SUS_DIS;

	data.word = cpu_to_le32(data.word);
	do {
		himax_mcu_register_write(ts, HIMAX_FW_ADDR_AP_NOTIFY_FW_SUS, data.byte,
			4);
		usleep_range(1000, 1001);
		read_sts = himax_mcu_register_read(ts, HIMAX_FW_ADDR_AP_NOTIFY_FW_SUS, rdata.byte,
			4);
	} while ((retry++ < 10) && (read_sts != 0) &&
		(rdata.word != data.word));
}

static void himax_resume_proc(struct himax_ts_data *ts)
{
	int result = 0;

	result = himax_0f_op_file_dirly(ts->firmware_name, ts);
	if (result)
		dev_err(ts->dev, "update FW fail, code[%d]!!", result);
	else
		ts->resume_success = true;

	if (result == 0)
		himax_ap_notify_fw_suspend(ts, false);
}

static int himax_chip_suspend(struct himax_ts_data *ts)
{
	int ret = 0;

	himax_int_enable(ts, false);

	if (ts->pdata.gpiod_rst)
		gpiod_set_value(ts->pdata.gpiod_rst, 1);
	himax_hid_remove(ts);

	return ret;
}

static int himax_chip_resume(struct himax_ts_data *ts)
{
	int ret = 0;

	ts->resume_success = false;
	ts->excp_zero_event_count = 0;
	if (ts->pdata.gpiod_rst)
		gpiod_set_value(ts->pdata.gpiod_rst, 0);
	himax_resume_proc(ts);
	if (ts->resume_success) {
		himax_hid_probe(ts);
		himax_int_enable(ts, true);
	} else {
		dev_err(ts->dev, "resume failed!");
		ret = -ECANCELED;
	}

	return ret;
}

static int himax_suspend(struct device *dev)
{
	struct himax_ts_data *ts = dev_get_drvdata(dev);

	if (!ts->initialized) {
		dev_err(ts->dev, "init not ready, skip!");
		return -ECANCELED;
	}
	himax_chip_suspend(ts);

	return 0;
}

static void himax_shutdown(struct spi_device *spi)
{
	struct himax_ts_data *ts = spi_get_drvdata(spi);

	if (!ts->initialized) {
		dev_err(ts->dev, "init not ready, skip!");
		return;
	}

	himax_int_enable(ts, false);
	if (ts->pdata.gpiod_rst)
		gpiod_set_value(ts->pdata.gpiod_rst, 1);
	himax_hid_remove(ts);
}

static int himax_resume(struct device *dev)
{
	int ret = 0;
	struct himax_ts_data *ts = dev_get_drvdata(dev);

	if (!ts->initialized) {
		if (himax_chip_init(ts))
			return -ECANCELED;
	}

	ret = himax_chip_resume(ts);
	if (ret < 0)
		dev_err(ts->dev, "resume failed!");

	return ret;
}

#if defined(CONFIG_OF)
static const struct of_device_id himax_table[] = {
	{ .compatible = "himax,hx83102j" },
	{},
};
MODULE_DEVICE_TABLE(of, himax_table);
#endif

static int himax_chip_init(struct himax_ts_data *ts)
{
	int err;

	hx83102j_chip_init(ts);
	spin_lock_init(&ts->irq_lock);
	if (himax_ts_register_interrupt(ts)) {
		dev_err(ts->dev, "register interrupt failed");
		return -EIO;
	}
	himax_int_enable(ts, false);
	ts->zf_update_cfg_buffer = devm_kzalloc(ts->dev, ts->chip_max_dsram_size, GFP_KERNEL);
	if (!ts->zf_update_cfg_buffer) {
		err = -ENOMEM;
		goto err_update_cfg_buf_adlled;
	}
	ts->himax_boot_upgrade_wq =
		create_singlethread_workqueue("HX_boot_upgrade");
	if (!ts->himax_boot_upgrade_wq) {
		dev_err(ts->dev, "allocate himax_boot_upgrade_wq failed");
		err = -ENOMEM;
		goto err_boot_upgrade_wq_failed;
	}
	INIT_DELAYED_WORK(&ts->work_boot_upgrade, himax_boot_upgrade);
	queue_delayed_work(ts->himax_boot_upgrade_wq, &ts->work_boot_upgrade,
					   msecs_to_jiffies(HIMAX_DELAY_BOOT_UPDATE));
	ts->himax_hidraw_wq =
		create_singlethread_workqueue("himax_hidraw_wq");
	if (!ts->himax_hidraw_wq) {
		dev_err(ts->dev, "allocate himax_hidraw_wq failed");
		err = -ENOMEM;
		goto err_hidraw_wq_failed;
	}
	INIT_DELAYED_WORK(&ts->work_hid_update, himax_hid_update);
	#if defined(CONFIG_OF)
	ts->pdata.cable_config[0]             = 0xF0;
	ts->pdata.cable_config[1]             = 0x00;
	#endif
	ts->usb_connected = 0x00;
	ts->initialized = true;

	return 0;
err_hidraw_wq_failed:

	cancel_delayed_work_sync(&ts->work_boot_upgrade);
	destroy_workqueue(ts->himax_boot_upgrade_wq);
err_boot_upgrade_wq_failed:
err_update_cfg_buf_adlled:

	return err;
}

void himax_chip_deinit(struct himax_ts_data *ts)
{
	himax_heatmap_data_deinit(ts);
	destroy_workqueue(ts->himax_hidraw_wq);
	cancel_delayed_work_sync(&ts->work_boot_upgrade);
	destroy_workqueue(ts->himax_boot_upgrade_wq);
}

#define HIMAX_FW_EXT_NAME(FWNAME)	FWNAME ".bin"
int himax_parse_dt(struct device_node *dt, struct himax_platform_data *pdata)
{
	struct himax_ts_data *ts;
	struct device *dev;
	const char default_fw_name[] = HIMAX_BOOT_UPGRADE_FWNAME;
	// Maximum length of a firmware name size(default_name) + _XXXX(PID) + .bin + null terminator
	static char pid_fw_name[ARRAY_SIZE(default_fw_name) + 5 + 4 + 1] = {0};
	u32 data = 0;

	if (!dt || !pdata)
		return -EINVAL;

	ts = container_of(pdata, struct himax_ts_data, pdata);
	dev = ts->dev;
	// Set default firmware name, without PID
	strscpy(ts->firmware_name,
			HIMAX_FW_EXT_NAME(HIMAX_BOOT_UPGRADE_FWNAME), sizeof(HIMAX_FW_EXT_NAME(HIMAX_BOOT_UPGRADE_FWNAME)));

	/*
	 * check himax,pid first, if exist then get the value.
	 * himax,pid = <0x1002>; // 0x1002 is PID value
	 */
	if (of_get_property(dt, "himax,pid", &data)) {
		if (of_property_read_u32(dt, "himax,pid", &data)) {
			pdata->pid = 0;
			goto get_pid_end;
		}

		pdata->pid = data;
		snprintf(pid_fw_name, sizeof(pid_fw_name), "%s_%04X%s",
			 HIMAX_BOOT_UPGRADE_FWNAME, pdata->pid, ".bin");
		dev_info(ts->dev, "DT:himax,pid = %04X, fw_name = %s",
		  pdata->pid, pid_fw_name);
		strscpy(ts->firmware_name,
				pid_fw_name, sizeof(pid_fw_name));
	} else {
		pdata->pid = 0;
	}
get_pid_end:
	return 0;
}

static int __himax_initial_power_up(struct himax_ts_data *ts)
{
	int ret;

	ret = himax_platform_init(ts);
	if (ret) {
		dev_err(ts->dev, "platform init failed");
		return -ENODEV;
	}

	ret = hx83102j_chip_detect(ts);
	if (ret) {
		dev_err(ts->dev, "IC detect failed");
		return ret;
	}

	ret = himax_chip_init(ts);
	if (ret) {
		dev_err(ts->dev, "chip init failed");
		return ret;
	}

	ts->himax_pwr_wq = create_singlethread_workqueue("HMX_PWR_request");
	if (!ts->himax_pwr_wq) {
		dev_err(ts->dev, " allocate himax_pwr_wq failed");
		ret = -ENOMEM;
		goto err_create_pwr_wq_failed;
	}

	INIT_DELAYED_WORK(&ts->work_pwr, himax_pwr_register);
	queue_delayed_work(ts->himax_pwr_wq, &ts->work_pwr,
			   msecs_to_jiffies(0));
	ts->probe_finish = true;

	return 0;

err_create_pwr_wq_failed:
	himax_chip_deinit(ts);
	return ret;
}

static int himax_panel_prepared(struct drm_panel_follower *follower)
{
	struct himax_platform_data *pdata =
		container_of(follower, struct himax_platform_data, panel_follower);
	struct himax_ts_data *ts = container_of(pdata, struct himax_ts_data, pdata);

	if (!ts->probe_finish)
		return __himax_initial_power_up(ts);
	else
		return himax_resume(ts->dev);
}

static int himax_panel_unpreparing(struct drm_panel_follower *follower)
{
	struct himax_platform_data *pdata =
		container_of(follower, struct himax_platform_data, panel_follower);
	struct himax_ts_data *ts = container_of(pdata, struct himax_ts_data, pdata);

	return himax_suspend(ts->dev);
}

static const struct drm_panel_follower_funcs himax_panel_follower_funcs = {
	.panel_prepared = himax_panel_prepared,
	.panel_unpreparing = himax_panel_unpreparing,
};

static int himax_register_panel_follower(struct himax_ts_data *ts)
{
	struct device *dev = ts->dev;

	ts->pdata.is_panel_follower = true;
	ts->pdata.panel_follower.funcs = &himax_panel_follower_funcs;

	if (device_can_wakeup(dev)) {
		dev_warn(ts->dev, "Can't waitup if following panel");
		device_set_wakeup_capable(dev, false);
	}

	return drm_panel_add_follower(dev, &ts->pdata.panel_follower);
}

static int himax_initial_power_up(struct himax_ts_data *ts)
{
	if (drm_is_panel_follower(ts->dev))
		return himax_register_panel_follower(ts);
	else
		return __himax_initial_power_up(ts);
}

static int himax_platform_init(struct himax_ts_data *ts)
{
	struct himax_platform_data *pdata = &ts->pdata;

	ts->xfer_buff = devm_kzalloc(ts->dev, HIMAX_FULL_STACK_SIZE, GFP_KERNEL);
	if (!ts->xfer_buff)
		return -ENOMEM;

	if (pdata->gpiod_rst)
		gpiod_set_value(pdata->gpiod_rst, 1);
	if (pdata->gpiod_rst)
		gpiod_set_value(pdata->gpiod_rst, 0);

	return 0;
}

static int himax_spi_drv_probe(struct spi_device *spi)
{
	struct himax_ts_data *ts = NULL;
	int ret = 0;
	static struct himax_platform_data *pdata;

	dev_info(&spi->dev, "Himax SPI driver probe");
	ts = devm_kzalloc(&spi->dev, sizeof(struct himax_ts_data), GFP_KERNEL);
	if (!ts)
		return -ENOMEM;
	ts->dev = &spi->dev;
	if (spi->master->flags & SPI_MASTER_HALF_DUPLEX) {
		dev_err(ts->dev, "Full duplex not supported by host");
		return -EIO;
	}
	pdata = &ts->pdata;
	ts->dev = &spi->dev;
	if (!spi->irq) {
		dev_err(ts->dev, "no IRQ?");
		return -EINVAL;
	}
	ts->himax_irq = spi->irq;
	pdata->gpiod_rst = devm_gpiod_get(ts->dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(pdata->gpiod_rst)) {
		dev_err(ts->dev, "gpio-rst value is not valid");
		return -EIO;
	}
	#if defined(CONFIG_OF)
	if (himax_parse_dt(spi->dev.of_node, pdata) < 0) {
		dev_err(ts->dev, " parse OF data failed!");
		ts->dev = NULL;
		return -ENODEV;
	}
	#endif

	ts->xfer_data = devm_kzalloc(ts->dev, HIMAX_BUS_RW_MAX_LEN, GFP_KERNEL);
	if (!ts->xfer_data)
		return -ENOMEM;

	spi->bits_per_word = 8;
	spi->mode = SPI_MODE_3;
	spi->chip_select = 0;

	ts->spi = spi;
	mutex_init(&ts->rw_lock);
	mutex_init(&ts->reg_lock);
	mutex_init(&ts->hid_ioctl_lock);
	dev_set_drvdata(&spi->dev, ts);
	spi_set_drvdata(spi, ts);

	ts->probe_finish = false;
	ts->initialized = false;
	ts->ic_boot_done = false;

	ret = himax_initial_power_up(ts);
	if (ret) {
		dev_err(ts->dev, "initial power up failed");
		return -ENODEV;
	}

	return ret;
}

static void himax_spi_drv_remove(struct spi_device *spi)
{
	struct himax_ts_data *ts = spi_get_drvdata(spi);

	if (ts->probe_finish) {
		if (ts->ic_boot_done) {
			himax_int_enable(ts, false);

			if (ts->hid_probe)
				himax_hid_remove(ts);
		}
		power_supply_unreg_notifier(&ts->power_notif);
		cancel_delayed_work_sync(&ts->work_pwr);
		destroy_workqueue(ts->himax_pwr_wq);

		himax_chip_deinit(ts);
	}
}

static struct spi_driver himax_hid_over_spi_driver = {
	.driver = {
		.name =		"hx83102j",
		.owner =	THIS_MODULE,
#if defined(CONFIG_OF)
		.of_match_table = of_match_ptr(himax_table),
#endif
	},
	.probe =	himax_spi_drv_probe,
	.remove =	himax_spi_drv_remove,
	.shutdown =	himax_shutdown,
};

static void himax_spi_drv_exit(void)
{
	spi_unregister_driver(&himax_hid_over_spi_driver);
}

static int himax_spi_drv_init(void)
{
	int ret;

	ret = spi_register_driver(&himax_hid_over_spi_driver);

	return ret;
}

static int __init himax_ic_init(void)
{
	return himax_spi_drv_init();
}

static void __exit himax_ic_exit(void)
{
	himax_spi_drv_exit();
}

module_init(himax_ic_init);
module_exit(himax_ic_exit);

MODULE_VERSION("1.3.3");
MODULE_DESCRIPTION("Himax HX83102J SPI driver for HID");
MODULE_AUTHOR("Himax, Inc.");
MODULE_LICENSE("GPL");
