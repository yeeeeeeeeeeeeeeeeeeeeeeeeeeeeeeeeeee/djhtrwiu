// SPDX-License-Identifier: GPL-2.0
/*  Himax hx83102j SPI Driver Code for HID.
 *
 *  Copyright (C) 2023 Himax Corporation.
 */

#include "hid-himax-83102j.h"

static int himax_platform_init(struct himax_ts_data *ts);
static void himax_ts_work(struct himax_ts_data *ts);
static int himax_chip_init(struct himax_ts_data *ts);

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


/* Read directly from IC AHB output buffer */
static bool hx83102j_read_event_stack(struct himax_ts_data *ts,
				      u8 *buf, u32 length)
{
	int ret;

	ret = himax_bus_read(ts, HIMAX_FW_ADDR_EVENT_ADDR, buf, length);

	return (ret == 0) ? true : false;
}

static int himax_touch_get(struct himax_ts_data *ts, u8 *buf)
{
	if (!hx83102j_read_event_stack(ts, buf, ts->touch_all_size)) {
		dev_err(ts->dev, "can't read data from chip!");
		return HIMAX_TS_GET_DATA_FAIL;
	}

	return HIMAX_TS_NORMAL_END;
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

static int himax_hid_get_raw_report(const struct hid_device *hid, unsigned char reportnum,
				 __u8 *buf, size_t len, unsigned char report_type)
{
	struct himax_ts_data *ts = NULL;
	int ret = 0;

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
	default:
		ret = -EINVAL;
	};

	return ret;
}

static int himax_raw_request(struct hid_device *hid, unsigned char reportnum,
			  __u8 *buf, size_t len, unsigned char rtype, int reqtype)
{
	switch (reqtype) {
	case HID_REQ_GET_REPORT:
		return himax_hid_get_raw_report(hid, reportnum, buf, len, rtype);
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
out:
	mutex_unlock(&ts->hid_ioctl_lock);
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
	if (ts->hid_probe) {
		offset += ts->hid_desc.max_input_length;
		if (ts->ic_data.HX_STYLUS_FUNC) {
			ret += himax_hid_report(ts,
				ts->xfer_buff + offset + HIMAX_HID_REPORT_HDR_SZ,
				ts->hid_desc.max_input_length - HIMAX_HID_REPORT_HDR_SZ);
			offset += ts->hid_desc.max_input_length;
		}
	}

	if (ret != 0)
		return HIMAX_TS_GET_DATA_FAIL;

	return HIMAX_TS_NORMAL_END;
}

static void himax_ts_work(struct himax_ts_data *ts)
{
	if (himax_ts_operation(ts) == HIMAX_TS_GET_DATA_FAIL) {
		dev_info(ts->dev, "Now reset the Touch chip");
		himax_mcu_ic_reset(ts, false, true);
	}
}

static int himax_hid_rd_init(struct himax_ts_data *ts)
{
	u32 rd_sz = 0;

	rd_sz = ts->hid_desc.report_desc_length;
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
		memcpy((void *)ts->hid_rd_data.rd_data,
		       &ts->himax_fw_data[ts->flash_ver_info.addr_hid_rd_desc],
		       ts->hid_desc.report_desc_length);
		ts->hid_rd_data.rd_length = ts->hid_desc.report_desc_length;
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

	return 0;
}

/* load firmware data from flash, parse HID info and register HID */
static int himax_load_config(struct himax_ts_data *ts)
{
	int ret;
	s32 i;
	s32 page_sz = (s32)HIMAX_HX83102J_PAGE_SIZE;
	s32 flash_sz = (s32)HIMAX_HX83102J_FLASH_SIZE;
	bool fw_load_status = false;

	ts->ic_boot_done = false;

	ts->himax_fw_data = devm_kzalloc
		(ts->dev, HIMAX_HX83102J_FLASH_SIZE, GFP_KERNEL);
	if (!ts->himax_fw_data)
		return -ENOMEM;

	for (i = 0; i < flash_sz; i += page_sz) {
		ret = himax_mcu_register_read
			(ts, i, ts->himax_fw_data + i,
			 (flash_sz - i) > page_sz ? page_sz : (flash_sz - i));
		if (ret < 0) {
			dev_err(ts->dev, "read FW from flash fail!");
			return ret;
		}
	}
	/* Search mapping table in 1k header */
	fw_load_status = himax_mcu_bin_desc_get
		((unsigned char *)ts->himax_fw_data, ts, 1024);

	if (ts->flash_ver_info.addr_hid_desc != 0) {
		memcpy(&ts->hid_desc,
		       &ts->himax_fw_data[ts->flash_ver_info.addr_hid_desc],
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

	if (himax_hid_rd_init(ts) != 0) {
		dev_err(ts->dev, "hid rd init fail");
		goto err_hid_rd_init_failed;
	} else {
	}

	himax_hid_register(ts);
	if (!ts->hid_probe) {
		goto err_hid_probe_failed;
	} else {
		if (himax_hid_report_data_init(ts) != 0) {
			dev_err(ts->dev, "report data init fail");
			goto err_report_data_init_failed;
		}
	}

	devm_kfree(ts->dev, ts->himax_fw_data);
	ts->himax_fw_data = NULL;
	ts->ic_boot_done = true;
	himax_int_enable(ts, true);

	return 0;

err_report_data_init_failed:
	himax_hid_remove(ts);
	ts->hid_probe = false;
err_hid_probe_failed:
err_hid_rd_init_failed:
	devm_kfree(ts->dev, ts->himax_fw_data);
	ts->himax_fw_data = NULL;

	return -EINVAL;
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

	if (ts->pdata.gpiod_rst)
		gpiod_set_value(ts->pdata.gpiod_rst, 0);
	himax_resume_proc(ts);
	himax_hid_probe(ts);
	himax_int_enable(ts, true);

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

	spin_lock_init(&ts->irq_lock);
	if (himax_ts_register_interrupt(ts)) {
		dev_err(ts->dev, "register interrupt failed");
		return -EIO;
	}
	himax_int_enable(ts, false);
	err = himax_load_config(ts);
	if (err < 0)
		return err;
	ts->initialized = true;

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
	ts->probe_finish = true;

	return 0;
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
