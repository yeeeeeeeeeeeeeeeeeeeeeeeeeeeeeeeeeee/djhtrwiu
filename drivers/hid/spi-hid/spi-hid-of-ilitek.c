// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * ILITEK Touch IC driver
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */
#include <asm/unaligned.h>
#include <linux/crc32.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/firmware.h>
#include <linux/gpio.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>
#include <linux/regulator/consumer.h>

#include "spi-hid.h"

/* --------------------------------------------------------------------------
 * Generic states / switches
 * --------------------------------------------------------------------------
 */
#define DISABLE				0
#define ENABLE				1

#define DRIVER_VERSION			"3.0.11.0.260317"

/* --------------------------------------------------------------------------
 * Firmware
 * --------------------------------------------------------------------------
 */
#define DEF_FW_REQUEST_PATH		"ilitek_fff1.bin"
#define FW_BLOCK_INFO_NUM		17
#define DEFINED_MODE_NUM		3
#define UPDATE_FAIL						-1
#define UPDATE_PASS						0

#define INFO_CASCADE_ST_ADDR			0x6B
#define INFO_HEX_ST_ADDR				0x4F
#define INFO_MP_HEX_ADDR				0x1F
#define INFO_PEN_ST_ADDR				0x67

#define CORE_VER_1430				0x01040300
#define CORE_VER_1470				0x01040700
#define CORE_VER_1700				0x01070000

#define POSITION_CUSTOMER_TYPE_OFF			0x1F
#define POSITION_CUSTOMER_TYPE_OFF_3BITS	0x07
#define POSITION_LOW_RESOLUTION				0x00

#define P5_X_FW_AP_MODE				0x00
#define P5_X_FW_GESTURE_MODE		0x0F
#define P5_X_FW_TEST_MODE			0x01

/* --------------------------------------------------------------------------
 * Buffer / size / timeout
 * --------------------------------------------------------------------------
 */
#define SPI_RX_BUF_SIZE			(10 * SZ_1K)
#define SPI_TX_BUF_SIZE			(6 * SZ_1K)
#define MAX_HEX_FILE_SIZE		(1024 * SZ_1K)
#define SPI_UPGRADE_LEN			(2 * SZ_1K)
#define UPDATE_BUF_SIZE			(4 * SZ_1K)

/* --------------------------------------------------------------------------
 * SPI
 * --------------------------------------------------------------------------
 */
#define DMA_TRANSFER_MAX_CHUNK	4			/* number of chunks */
#define DMA_TRANSFER_MAX_LEN	(4 * SZ_1K)	/* length of a chunk */

#define SPI_ACK					0xA3
#define SPI_CLK					4			/* follow by clk list */
#define SPI_READ				0x83
#define SPI_WRITE				0x82
#define SPI_WRITE_SLAVE0		0x87

/* --------------------------------------------------------------------------
 * ICE mode headers
 * --------------------------------------------------------------------------
 */
#define ICE_FAK_HEADER			0x66
#define ICE_HEADER				0x25
#define ICE_MCU_ON_HEADER		0x1F

/* --------------------------------------------------------------------------
 * register
 * --------------------------------------------------------------------------
 */
#define CMD_MODE_EN_REG        0x6202C
#define DLM_START_ADDRESS      0x20610
#define DMA_CRC_ADDR           0x4101C
#define ICE_HEADER_REG         0x44000
#define MSPI_REG               0x62084
#define MS_MISO_SEL_REG        0x62021
#define SINGLE_TO_QUAL_REG     0x6202C
#define TDDI_ANA_ID_ADDR       0x400A4
#define TDDI_CHIP_RESET_ADDR   0x40050
#define TDDI_OTP_ID_ADDR       0x400A0
#define TDDI_PC_COUNTER_ADDR   0x44008
#define TDDI_PC_LATCH_ADDR     0x51010
#define TDDI_PID_ADDR          0x4009C
#define TDDI_SECOND_PID_ADDR   0x40098
#define WDT9_DUMMY2            0x51024

#define MSPI_REG_BYPASS_OFF		BIT(0)

#define TDDI_WHOLE_CHIP_RST_WITH_FLASH_KEY			0x00019878
#define TDDI_WHOLE_CHIP_RST_WITHOUT_FLASH_KEY		0xA0019878
#define TDDI_WHOLE_CHIP_RST_WITHOUT_FLASH_PRE_KEY	0xA0009878

/* --------------------------------------------------------------------------
 * runtime
 * --------------------------------------------------------------------------
 */
#define DATA_FORMAT_DEMO							0
#define EDGE_DELAY_FOR_FAST_ENTER_ICE				10
#define ENTER_ICE_MODE_RETRY_COUNT					5
#define POSITION_PEN_TYPE_OFF						0x03
#define POSITION_PEN_TYPE_ON						0x00

/* --------------------------------------------------------------------------
 * Logging
 * --------------------------------------------------------------------------
 */
#define ILI_INFO(fmt, arg...)                                                  \
	({ pr_info("ILITEK[INFO]: (%s, %d): " fmt, __func__, __LINE__, ##arg); })

#define ILI_ERR(fmt, arg...)                                                   \
	({ pr_err("ILITEK[ERR]: (%s, %d): " fmt, __func__, __LINE__, ##arg); })

#define ILI_DBG(fmt, arg...)                                                   \
	do {                                                                   \
		if (debug_en)                                                  \
			pr_info("ILITEK: (%s, %d): " fmt, __func__, __LINE__,  \
				##arg);                                        \
	} while (0)

enum CASCADE_MODE {
	MASTER = 0,
	SLAVE,
	BOTH,
};

enum TP_RST_METHOD {
	TP_IC_WHOLE_RST_WITH_FLASH = 0,
	TP_IC_WHOLE_RST_WITHOUT_FLASH,
	TP_HW_RST_ONLY,
};

enum TP_FW_OPEN_METHOD {
	REQUEST_FIRMWARE = 0,
};

enum TP_FW_BLOCK_NUM {
	AP = 1,
	DATA_BLOCK = 2,
	TUNING = 3,
	GESTURE = 4,
	MP = 5,
	DDI = 6,
	TAG = 7,
	PARA_BACKUP = 8,
	RESERVE_BLOCK3 = 9,
	PEN = 10,
	RESERVE_BLOCK5 = 11,
	RESERVE_BLOCK6 = 12,
	RESERVE_BLOCK7 = 13,
	RESERVE_BLOCK8 = 14,
	RESERVE_BLOCK9 = 15,
	RESERVE_BLOCK10 = 16,
};

enum TP_FW_BLOCK_MODES_NEED_UPGRADE {
	NEED_UPGRADE_AP = 0,
	NEED_UPGRADE_MP = 1,
	NEED_UPGRADE_GESTURE = 2,
};

enum TP_FW_BLOCK_TAG {
	BLOCK_TAG_AF = 0xAF,
	BLOCK_TAG_B0 = 0xB0,
	BLOCK_TAG_B2 = 0xB2,
	BLOCK_TAG_SIGN = 0xEE,
};

enum TP_FW_UPGRADE_STATUS {
	FW_STAT_INIT = 0,
	FW_UPDATING = 90,
	FW_UPDATE_PASS = 100,
	FW_UPDATE_FAIL = -1
};

struct ilitek_dma_config {
	u32 src_addr;
	u32 src_fmt;
	u32 dest_addr;
	u32 dest_fmt;
	u32 block_size;
};

struct flash_block_info {
	char *name;
	u32 start;
	u32 end;
	u32 len;
	u32 mem_start;
	u32 fix_mem_start;
	u32 fix_mem_start_multi_buf[DEFINED_MODE_NUM];
	u8 mode;
};

struct touch_fw_data {
	u8 block_number;
	u32 start_addr;
	u32 end_addr;
	u32 new_fw_cb;
	int hex_tag;
	int mapping_tag;
};

struct ilitek_ic_info {
	u8 type;
	u8 ver;
	u32 id;
	u8 slave_ver;
	u16 slave_id;
	u32 slave_pid;
	u32 slave_second_pid;
	u32 pid;
	u32 second_pid;
	u32 otp_id;
	u32 ana_id;
	u32 fw_ver;
	u32 core_ver;
	u32 fw_mp_ver;
	u32 reset_key;
	u8 product_id[8];
};

struct report_info_block {
	u8 report_by_pixel	:1;
	u8 is_host_download	:1;
	u8 is_spi_ice		:1;
	u8 is_spi_slave	:1;
	u8 is_i2c		:1;
	u8 reserved0		:3;
	u8 report_resolution_mode :3;
	u8 customer_type	:5;
	u8 demo_packet_id	:8;
	u8 demo_finger_type	:3;
	u8 demo_customer_type	:3;
	u8 demo_pen_type	:2;
};

struct ilitek_ts_data {
	struct spi_device *spi;
	struct device *dev;
	struct ilitek_ic_info chip;
	struct firmware tp_fw;
	struct flash_block_info fbi[FW_BLOCK_INFO_NUM];
	struct touch_fw_data tfd;
	struct report_info_block rib;
	struct wakeup_source *ili_upg_wakelock;

	/* transfer buffer */
	u8 *spi_tx;
	u8 *spi_rx;
	u8 *ilitek_pfw;
	u8 *update_buf;

	u8 spi_ms_mode;
	/* pen / report */
	u8 PenType;
	u8 report_type;
	u8 pen_data_mode;
	u8 touch_num;
	/* geometry */
	u16 max_x;
	u16 max_y;
	u16 min_x;
	u16 min_y;
	u16 panel_wid;
	u16 panel_hei;
	u8 xch_num;
	u8 ych_num;
	u8 stx;
	u8 srx;
	u8 customertype_off;
	u8 fw_info[75];
	u8 fw_mp_ver[4];

	/* mode */
	int actual_tp_mode;
	int tp_data_mode;
	int tp_data_format;
	/* runtime */
	int reset;
	int rst_edge_delay;
	int fw_open;
	int fw_update_stat;

	bool skip_sync_cmd;
	bool change_ice_key;
	bool eng_flow;
	bool fast_enter_ice_mode;
	bool boot;
	bool gesture_load_code;
	bool trans_xy;

	char *md_fw_rq_path;

	/* sync */
	atomic_t ice_stat;
	atomic_t stop_sync_stat;
	atomic_t spi_slave_write_mcu_on;
	atomic_t tp_reset;

	/* ops */
	int (*spi_write_then_read)(struct ilitek_ts_data *ilits,
		struct spi_device *spi, const void *txbuf, unsigned int n_tx,
		void *rxbuf, unsigned int n_rx);
	int (*wrapper)(struct ilitek_ts_data *ilits, u8 *wdata, u32 wlen,
		u8 *rdata, u32 rlen, bool spi_irq, bool i2c_irq);
	int (*ice_mode_ctrl)(struct ilitek_ts_data *ilits, bool enable,
		bool mcu, int mode);
	int (*ili_fw_upgrade_handler)(struct ilitek_ts_data *ilits, void *data);
};

struct spi_hid_of_ilitek_config {
	struct spihid_ops ops;

	struct spi_hid_conf property_conf;
	u32 post_power_on_delay_ms;
	u32 minimal_reset_delay_ms;
	struct gpio_desc *reset_gpio;
	struct regulator *supply;
	bool supply_enabled;

	struct ilitek_ts_data ilits;
};

bool debug_en = DISABLE;

static int ili_spi_write_then_read_split(struct ilitek_ts_data *ilits, struct spi_device *spi,
		const void *txbuf, unsigned int n_tx,
		void *rxbuf, unsigned int n_rx)
{
	int status = -1, duplex_len = 0;
	int xfercnt = 0, xferlen = 0, xferloop = 0;
	int offset = 0;
	u8 cmd = 0;
	struct spi_message message;
	struct spi_transfer xfer[DMA_TRANSFER_MAX_CHUNK];

	if (n_rx > SPI_RX_BUF_SIZE) {
		ILI_ERR("Rx length is greater than spi local buf, abort\n");
		status = -ENOMEM;
		goto out;
	}

	spi_message_init(&message);
	memset(xfer, 0, sizeof(xfer));
	memset(ilits->spi_tx, 0x0, SPI_TX_BUF_SIZE);
	memset(ilits->spi_rx, 0x0, SPI_RX_BUF_SIZE);

	if ((n_tx > 0) && (n_rx > 0))
		cmd = SPI_READ;
	else
		cmd = SPI_WRITE;

	switch (cmd) {
	case SPI_WRITE:
		if (n_tx % DMA_TRANSFER_MAX_LEN)
			xferloop = (n_tx / DMA_TRANSFER_MAX_LEN) + 1;
		else
			xferloop = n_tx / DMA_TRANSFER_MAX_LEN;

		if (xferloop > DMA_TRANSFER_MAX_CHUNK) {
			ILI_ERR("xferloop = %d > %d\n", xferloop, DMA_TRANSFER_MAX_CHUNK);
			status = -EINVAL;
			break;
		}

		xferlen = n_tx;
		memcpy(ilits->spi_tx, (u8 *)txbuf, xferlen);

		for (xfercnt = 0; xfercnt < xferloop; xfercnt++) {
			if (xferlen > DMA_TRANSFER_MAX_LEN)
				xferlen = DMA_TRANSFER_MAX_LEN;

			xfer[xfercnt].len = xferlen;
			xfer[xfercnt].tx_buf = ilits->spi_tx + xfercnt * DMA_TRANSFER_MAX_LEN;
			spi_message_add_tail(&xfer[xfercnt], &message);
			xferlen = n_tx - (xfercnt+1) * DMA_TRANSFER_MAX_LEN;
		}
		status = spi_sync(spi, &message);
		break;
	case SPI_READ:
		if (n_tx > DMA_TRANSFER_MAX_LEN) {
			ILI_ERR("Tx length must be lower than dma length (%d).\n",
				DMA_TRANSFER_MAX_LEN);
			status = -EINVAL;
			break;
		}

		if (!atomic_read(&ilits->ice_stat))
			offset = 2;

		memcpy(ilits->spi_tx, txbuf, n_tx);
		duplex_len = n_tx + n_rx + offset;

		if (duplex_len % DMA_TRANSFER_MAX_LEN)
			xferloop = (duplex_len / DMA_TRANSFER_MAX_LEN) + 1;
		else
			xferloop = duplex_len / DMA_TRANSFER_MAX_LEN;

		if (xferloop > DMA_TRANSFER_MAX_CHUNK) {
			ILI_ERR("xferloop = %d > %d\n", xferloop, DMA_TRANSFER_MAX_CHUNK);
			status = -EINVAL;
			break;
		}

		xferlen = duplex_len;
		for (xfercnt = 0; xfercnt < xferloop; xfercnt++) {
			if (xferlen > DMA_TRANSFER_MAX_LEN)
				xferlen = DMA_TRANSFER_MAX_LEN;

			xfer[xfercnt].len = xferlen;
			xfer[xfercnt].tx_buf = ilits->spi_tx;
			xfer[xfercnt].rx_buf = ilits->spi_rx + xfercnt * DMA_TRANSFER_MAX_LEN;
			spi_message_add_tail(&xfer[xfercnt], &message);
			xferlen = duplex_len - (xfercnt + 1) * DMA_TRANSFER_MAX_LEN;
		}

		status = spi_sync(spi, &message);
		if (status == 0) {
			if (ilits->spi_rx[1] != SPI_ACK && !atomic_read(&ilits->ice_stat)) {
				ILI_ERR("Do spi recovery: rxbuf[1] = 0x%x, ice = %d\n",
					ilits->spi_rx[1],
					atomic_read(&ilits->ice_stat));
				break;
			}

			memcpy((u8 *)rxbuf, ilits->spi_rx + offset + 1, n_rx);
		} else {
			ILI_ERR("spi read fail, status = %d\n", status);
		}
		break;
	default:
		ILI_INFO("Unknown command 0x%x\n", cmd);
		break;
	}

out:
	return status;
}

static int ili_spi_wrapper(struct ilitek_ts_data *ilits,
		u8 *txbuf, u32 wlen, u8 *rxbuf, u32 rlen, bool spi_irq, bool i2c_irq)
{
	int ret = 0;
	int mode = 0, index = 0;
	u8 wdata[128] = { 0 };
	bool ice = atomic_read(&ilits->ice_stat);

	if (wlen > 0) {
		if (!txbuf) {
			ILI_ERR("txbuf is null\n");
			return -ENOMEM;
		}

		/* 3 bytes data consist of length and header */
		if (((wlen + 4) > sizeof(wdata)) || (wlen > (UINT_MAX - 4))) {
			ILI_ERR("WARNING! wlen(%d) > wdata(%d), using wdata length to transfer\n",
				wlen,
				(int)sizeof(wdata));
			wlen = sizeof(wdata) - 4;
		}
	}

	if (rlen > 0) {
		if (!rxbuf) {
			ILI_ERR("rxbuf is null\n");
			return -ENOMEM;
		}
	}

	if (rlen > 0 && !wlen)
		mode = SPI_READ;
	else
		mode = SPI_WRITE;

	if (spi_irq) {
		ILI_ERR("no support spi irq\n");
		return -EINVAL;
	}

	switch (mode) {
	case SPI_WRITE:

		if (ice) {
			if (ilits->spi_ms_mode == SLAVE)
				wdata[0] = SPI_WRITE_SLAVE0;
			else
				wdata[0] = SPI_WRITE;
			index = 1;
		} else {
			wdata[0] = SPI_WRITE;
			put_unaligned_be16(wlen, &wdata[1]);
			index = 3;
		}

		memcpy(&wdata[index], txbuf, wlen);

		wlen += index;

		if (!ice) {
			ILI_DBG("send cmd delay 2ms\n");
			mdelay(2);
		}

		ret = ilits->spi_write_then_read(ilits, ilits->spi, wdata, wlen, txbuf, 0);

		if (ret < 0) {
			ILI_INFO("spi-wrapper write error\n");
			break;
		}

		/* Won't break if it needs to read data following with writing. */
		if (!rlen)
			break;

		if (!ice && spi_irq) {
			ILI_ERR("no support spi irq\n");
			return -EINVAL;
		}

		mdelay(2);
		wdata[0] = SPI_READ;
		ret = ilits->spi_write_then_read(ilits, ilits->spi, wdata, 1, rxbuf, rlen);
		if (ret < 0)
			ILI_ERR("spi-wrapper read error\n");

		break;
	case SPI_READ:
		if (!ice && spi_irq) {
			ILI_ERR("no support spi irq\n");
			return -EINVAL;
		}

		wdata[0] = SPI_READ;

		ret = ilits->spi_write_then_read(ilits, ilits->spi, wdata, 1, rxbuf, rlen);
		if (ret < 0)
			ILI_ERR("spi-wrapper read error\n");

		break;
	default:
		ILI_ERR("Unknown spi mode (%d)\n", mode);
		ret = -EINVAL;
		break;
	}

	if (spi_irq) {
		ILI_ERR("no support spi irq\n");
		return -EINVAL;
	}

	return ret;
}

static void ili_cascade_sync_ctrl(struct ilitek_ts_data *ilits, bool mode)
{
	bool stop = false;
	u8 cmd[2] = { 0 };

	if (ilits->skip_sync_cmd) {
		ILI_INFO("skip cascade sync, sync_mode = %d\n", mode);
		return;
	}

	if (mode == stop) {
		cmd[0] = 0x10;
		cmd[1] = 0x10;
		if (ilits->wrapper(ilits, cmd, sizeof(cmd), NULL, 0, DISABLE, DISABLE) < 0) {
			ILI_ERR("Failed to stop Sync Cascade\n");
		} else {
			atomic_set(&ilits->stop_sync_stat, ENABLE);
			ILI_DBG("Stop Sync Cascade, Set atomic sync stat = %d\n",
				atomic_read(&ilits->stop_sync_stat));
		}

		mdelay(2);
	} else {
		cmd[0] = 0x10;
		cmd[1] = 0x11;
		if (ilits->wrapper(ilits, cmd, sizeof(cmd), NULL, 0, DISABLE, DISABLE) < 0) {
			ILI_ERR("Failed to start Sync Cascade\n");
		} else {
			atomic_set(&ilits->stop_sync_stat, DISABLE);
			ILI_DBG("Start Sync Cascade, Set atomic sync stat = %d\n",
				atomic_read(&ilits->stop_sync_stat));
		}
	}
}

static int ili_ice_mode_ctrl(struct ilitek_ts_data *ilits, bool enable, bool mcu)
{
	int ret = 0;
	u8 cmd_open[4] = {0x25, 0x62, 0x10, 0x18};
	u8 cmd_close[4] = {0x1B, 0x62, 0x10, 0x18};

	if (enable) {
		if (atomic_read(&ilits->ice_stat)) {
			ILI_INFO("ice mode already enabled\n");
			return 0;
		}

		/* Cascade Stop Sync */

		if (atomic_read(&ilits->stop_sync_stat) == DISABLE)
			ili_cascade_sync_ctrl(ilits, false);

		if (mcu)
			cmd_open[0] = ICE_MCU_ON_HEADER;
		if (ilits->change_ice_key)
			cmd_open[0] = ICE_FAK_HEADER;
		atomic_set(&ilits->ice_stat, ENABLE);

		if (ilits->wrapper(ilits, cmd_open,
				sizeof(cmd_open), NULL, 0, DISABLE, DISABLE) < 0) {
			ILI_ERR("write ice mode cmd error\n");
			atomic_set(&ilits->ice_stat, DISABLE);
		}
	} else {
		if (!atomic_read(&ilits->ice_stat)) {
			ILI_INFO("ice mode already disabled\n");
			return 0;
		}
		ret = ilits->wrapper(ilits, cmd_close,
				sizeof(cmd_close), NULL, 0, DISABLE, DISABLE);
		if (ret < 0) {
			ILI_ERR("Exit to ICE Mode failed !!\n");
			atomic_set(&ilits->ice_stat, ENABLE);
		} else {
			atomic_set(&ilits->ice_stat, DISABLE);
		}

		/* Cascade Start Sync */
		if (atomic_read(&ilits->stop_sync_stat) == ENABLE)
			ili_cascade_sync_ctrl(ilits, true);
	}
	ILI_INFO("%s ICE mode, mcu on = %d\n", (enable ? "Enable" : "Disable"), mcu);

	return ret;
}

static int ili_ice_mode_write(struct ilitek_ts_data *ilits, u32 addr, u32 data, int len)
{
	int ret = 0, i = 0;
	u8 txbuf[64] = { 0 };

	if (!atomic_read(&ilits->ice_stat)) {
		ILI_ERR("ice mode not enabled\n");
		return -EINVAL;
	}

	txbuf[0] = 0x25;
	put_unaligned_le24(addr, &txbuf[1]);

	for (i = 0; i < len; i++)
		txbuf[i + 4] = (char)(data >> (8 * i));

	ret = ilits->wrapper(ilits, txbuf, len + 4, NULL, 0, DISABLE, DISABLE);
	if (ret < 0)
		ILI_ERR("Failed to write data in ice mode, ret = %d\n", ret);

	return ret;
}

static int ili_ice_mode_read(struct ilitek_ts_data *ilits,
	u32 addr, u32 *data, int len)
{
	int ret = 0;
	u8 rxbuf[4] = { 0 };
	u8 txbuf[4] = { 0 };

	if (len > sizeof(u32)) {
		ILI_ERR("ice mode read length = %d, must less than or equal to 4 bytes\n",
			len);
		len = 4;
	}

	if (!atomic_read(&ilits->ice_stat)) {
		ILI_ERR("ice mode not enabled\n");
		return -EINVAL;
	}

	txbuf[0] = 0x25;
	put_unaligned_le24(addr, &txbuf[1]);

	ret = ilits->wrapper(ilits, txbuf, sizeof(txbuf), NULL, 0, DISABLE, DISABLE);
	if (ret < 0)
		goto err;

	ret = ilits->wrapper(ilits, NULL, 0, rxbuf, len, DISABLE, DISABLE);
	if (ret < 0)
		goto err;

	*data = 0;
	if (len == 1)
		*data = rxbuf[0];
	else if (len == 2)
		*data = get_unaligned_le16(rxbuf);
	else if (len == 3)
		*data = get_unaligned_le24(rxbuf);
	else
		*data = get_unaligned_le32(rxbuf);

	return 0;
err:
	ILI_ERR("Failed to read data in ice mode, ret = %d\n", ret);
	return ret;
}

static int ili_spi_ice_mode_read(struct ilitek_ts_data *ilits,
	u32 addr, u32 *data, int len, u8 msmode)
{
	int ret = 0;

	if (msmode == SLAVE) {
		if (ili_ice_mode_write(ilits, MS_MISO_SEL_REG, 0x0, 1) < 0) {
			ILI_ERR("Write miso sel to slave failed\n");
			return -EIO;
		}
		ilits->spi_ms_mode = SLAVE;
	} else {
		if (ili_ice_mode_write(ilits, MS_MISO_SEL_REG, 0x1, 1) < 0) {
			ILI_ERR("Write miso sel to master failed\n");
			return -EIO;
		}
		ilits->spi_ms_mode = MASTER;
	}

	if (ili_ice_mode_read(ilits, addr, data, len) < 0)
		return -EIO;

	if (ilits->spi_ms_mode == SLAVE) {
		ilits->spi_ms_mode = MASTER;
		if (ili_ice_mode_write(ilits, MS_MISO_SEL_REG, 0x1, 1) < 0) {
			ILI_ERR("Write miso sel to master failed\n");
			return -EIO;
		}
	}

	ILI_DBG("read %s addr = 0x%08x, read = 0x%08x\n",
		(msmode == MASTER) ? "MASTER" : "SLAVE", (u32)addr, (u32) *data);

	return ret;
}

static int ili_ice_mode_read_by_mode(struct ilitek_ts_data *ilits, u32 addr, u32 *data, int len, int mode)
{
	int ret;

	if (mode == SLAVE || mode == BOTH) {
		ret = ili_spi_ice_mode_read(ilits, addr, data, len, SLAVE);
		if (ret < 0) {
			ILI_ERR("Failed to read SLAVE, addr: 0x%x\n", addr);
			return -EIO;
		}
		ILI_DBG("SLAVE [READ]:addr = 0x%06x, read = 0x%08x\n", addr, *data);
	}

	if (mode == MASTER || mode == BOTH) {
		ret = ili_spi_ice_mode_read(ilits, addr, data, len, MASTER);
		if (ret < 0) {
			ILI_ERR("Failed to read Master, addr: 0x%x\n", addr);
			return -EIO;
		}
		ILI_DBG("Master [READ]:addr = 0x%06x, read = 0x%08x\n", addr, *data);
	}

	if (mode != SLAVE && mode != MASTER && mode != BOTH)
		return -EINVAL;

	return 0;
}

static int ili_ice_slave_write_register(struct ilitek_ts_data *ilits, u32 addr, u32 data, int len)
{
	int ret = 0;
	bool ice = atomic_read(&ilits->ice_stat);
	bool mcu = atomic_read(&ilits->spi_slave_write_mcu_on);
	int ice_header_addr = 0, ice_head = 0;

	if (mcu) {
		/* (ICE_HEADER_REG + 0x03) is nonstop enter ice mode setting*/
		ice_header_addr = ICE_HEADER_REG + 0x03;
		ice_head = ICE_MCU_ON_HEADER;
	} else {
		/* (ICE_HEADER_REG) is stop enter ice mode setting*/
		ice_header_addr = ICE_HEADER_REG;
		ice_head = ICE_HEADER;
	}

	ILI_DBG("[SLAVE write]:addr = 0x%06x, write = 0x%08x, len = %d byte\n", addr, data, len);

	if (!ice)
		ilits->ice_mode_ctrl(ilits, ENABLE, mcu, BOTH);

	if (ili_ice_mode_write(ilits, MSPI_REG, 0x1, 1) < 0)
		ILI_ERR("Write MSPI_REG failed\n");

	if (ili_ice_mode_write(ilits, ice_header_addr, ICE_FAK_HEADER, 1) < 0)
		ILI_ERR("Write ICE_HEADER_REG failed\n");

	if (ili_ice_mode_write(ilits, MSPI_REG, 0x0, 1) < 0)
		ILI_ERR("Write MSPI_REG failed\n");

	ilits->skip_sync_cmd = ENABLE;
	ilits->ice_mode_ctrl(ilits, DISABLE, mcu, BOTH);

	ilits->ice_mode_ctrl(ilits, ENABLE, mcu, BOTH);
	ilits->skip_sync_cmd = DISABLE;

	ret = ili_ice_mode_write(ilits, addr, data, len);

	ilits->ice_mode_ctrl(ilits, DISABLE, mcu, BOTH);

	if (mcu)
		ilits->change_ice_key = true;

	ilits->ice_mode_ctrl(ilits, ENABLE, ENABLE, BOTH);

	if (mcu)
		ilits->change_ice_key = false;

	if (ili_ice_mode_write(ilits, MSPI_REG, 0x1, 1) < 0)
		ILI_ERR("Write MSPI_REG failed\n");

	if (ili_ice_mode_write(ilits, ice_header_addr, ice_head, 1) < 0)
		ILI_ERR("Write ICE_HEADER_REG failed\n");

	if (ili_ice_mode_write(ilits, MSPI_REG, 0x0, 1) < 0)
		ILI_ERR("Write MSPI_REG failed\n");

	ilits->ice_mode_ctrl(ilits, DISABLE, mcu, BOTH);

	if (ice)
		ilits->ice_mode_ctrl(ilits, ENABLE, mcu, BOTH);

	return ret;
}

static int ili_ice_both_write_register(struct ilitek_ts_data *ilits, u32 addr, u32 data, int len)
{
	int ret = 0;
	u32 mspi_val = 0;

	ILI_DBG("[BOTH write]:addr = 0x%06x, write = 0x%08x, len = %d byte\n", addr, data, len);

	/* reserve origin mspi reg */
	ili_ice_mode_read_by_mode(ilits, MSPI_REG, &mspi_val, sizeof(u8), MASTER);

	if ((mspi_val & MSPI_REG_BYPASS_OFF) == MSPI_REG_BYPASS_OFF) {
		/* set mspi 0 : bypass */
		if (ili_ice_mode_write(ilits, MSPI_REG, mspi_val & (~MSPI_REG_BYPASS_OFF), 1) < 0)
			ILI_ERR("Disable MSPI_REG failed\n");
	}

	/* write data */
	if (ili_ice_mode_write(ilits, addr, data, len) < 0) {
		ILI_ERR("Failed to write addr: 0x%X\n", addr);
		return -EIO;
	}

	if ((mspi_val & MSPI_REG_BYPASS_OFF) == MSPI_REG_BYPASS_OFF) {
		/* recover origin mspi reg */
		if (ili_ice_mode_write(ilits, MSPI_REG, mspi_val, 1) < 0)
			ILI_ERR("Recover MSPI_REG : %u, failed\n", mspi_val);
	}

	return ret;
}

static int ili_ice_master_write_register(struct ilitek_ts_data *ilits, u32 addr, u32 data, int len)
{
	int ret = 0;
	u32 mspi_val = 0;

	ILI_DBG("[MASTER write]:addr = 0x%06x, write = 0x%08x, len = %d byte\n", addr, data, len);

	/* reserve origin mspi reg */
	ili_ice_mode_read_by_mode(ilits, MSPI_REG, &mspi_val, sizeof(u8), MASTER);

	if ((mspi_val & MSPI_REG_BYPASS_OFF) != MSPI_REG_BYPASS_OFF) {
		/* set mspi 1 : don't bypass */
		if (ili_ice_mode_write(ilits, MSPI_REG, mspi_val | MSPI_REG_BYPASS_OFF, 1) < 0)
			ILI_ERR("Enable MSPI_REG failed\n");
	}

	/* write data */
	if (ili_ice_mode_write(ilits, addr, data, len) < 0) {
		ILI_ERR("Failed to write addr: 0x%X\n", addr);
		return -EIO;
	}

	if ((mspi_val & MSPI_REG_BYPASS_OFF) != MSPI_REG_BYPASS_OFF) {
		/* recover origin mspi reg */
		if (ili_ice_mode_write(ilits, MSPI_REG, mspi_val, 1) < 0)
			ILI_ERR("Recover MSPI_REG : %u, failed\n", mspi_val);
	}

	return ret;
}

/*
 * Cascade IC may contain a master and a slave chip.
 * Register writes may target the master, the slave,
 * or both depending on the cascade mode.
 */
static int ili_ice_mode_write_by_mode(struct ilitek_ts_data *ilits,
	u32 addr, u32 data, int len, int mode)
{
	int ret = 0;

	switch (mode) {
	case SLAVE:
		ret = ili_ice_slave_write_register(ilits, addr, data, len);
		break;
	case BOTH:
		ret = ili_ice_both_write_register(ilits, addr, data, len);
		break;
	case MASTER:
		ret = ili_ice_master_write_register(ilits, addr, data, len);
		break;
	default:
		ret = -EINVAL;
		break;
	}
	return ret;
}

static int ili_ice_mode_bit_mask_write(struct ilitek_ts_data *ilits, u32 addr, u32 mask, u32 value)
{
	int ret = 0;
	u32 data = 0;

	if (ili_ice_mode_read(ilits, addr, &data, sizeof(u32)) < 0) {
		ILI_ERR("Read data error\n");
		return -EINVAL;
	}

	data &= (~mask);
	data |= (value & mask);

	ILI_DBG("mask value data = %x\n", data);

	ret = ili_ice_mode_write(ilits, addr, data, sizeof(u32));
	if (ret < 0)
		ILI_ERR("Failed to re-write data in ICE mode, ret = %d\n", ret);

	return ret;
}

static int ili_set_bypass_mode(struct ilitek_ts_data *ilits, bool mcu)
{
	if (atomic_read(&ilits->ice_stat)) {
		ILI_INFO("ice mode already enabled\n");
		return 0;
	}

	if (ili_ice_mode_ctrl(ilits, ENABLE, mcu) < 0)
		ILI_ERR("Failed to write ice mode\n");

	/* set mspi 0 */
	if (ili_ice_mode_write_by_mode(ilits, MSPI_REG, 0x00, 1, MASTER) < 0)
		ILI_ERR("Failed to write MSPI_REG in ice mode\n");

	/* set s_to_q bit[1] = 1 */
	if (ili_ice_mode_bit_mask_write(ilits, SINGLE_TO_QUAL_REG, BIT(1), BIT(1)))
		ILI_ERR("Failed to set s_to_q bit\n");

	/* set slave ic to ice mode */
	atomic_set(&ilits->ice_stat, DISABLE);

	if (ili_ice_mode_ctrl(ilits, ENABLE, mcu) < 0)
		ILI_ERR("Failed to write ice mode\n");

	ILI_INFO("Set ByPass Mode\n");

	if (ili_ice_mode_bit_mask_write(ilits,
			CMD_MODE_EN_REG, BIT(1) | BIT(5), BIT(1) | BIT(5)) < 0)
		ILI_ERR("Failed to enable cmd mode\n");

	return 0;
}

static int ili_ice_mode_ctrl_by_mode_spi(struct ilitek_ts_data *ilits,
	bool enable, bool mcu, int mode)
{
	int ret = 0;

	if (mode == BOTH && enable == ENABLE) {
		ret = ili_set_bypass_mode(ilits, mcu);
	} else {
		ret = ili_ice_mode_ctrl(ilits, enable, mcu);
		if (ret < 0)
			ILI_ERR("Failed to write ice mode\n");
	}

	return ret;
}

static int ilitek_tddi_fw_iram_program(struct ilitek_ts_data *ilits,
	u32 start, u8 *w_buf, u32 w_len, u32 split_len)
{
	int i = 0, j = 0, addr = 0;
	u32 end = start + w_len;
	bool fix_4_alignment = false;

	if (split_len % 4 > 0)
		ILI_ERR("Since split_len must be four-aligned, it must be a multiple of four");

	if (split_len != 0) {
		for (addr = start, i = 0; addr < end; addr += split_len, i += split_len) {
			if ((addr + split_len) > end) {
				split_len = end - addr;
				if (split_len % 4 != 0)
					fix_4_alignment = true;
			}

			ilits->update_buf[0] = SPI_WRITE;
			ilits->update_buf[1] = 0x25;
			put_unaligned_le24(addr, &ilits->update_buf[2]);

			for (j = 0; j < split_len; j++)
				ilits->update_buf[5 + j] = w_buf[i + j];

			if (fix_4_alignment) {
				ILI_INFO("org split_len = 0x%X\n", split_len);
				ILI_INFO("idev->update_buf[5 + 0x%X] = 0x%X\n",
					split_len - 4, ilits->update_buf[5 + split_len - 4]);
				ILI_INFO("idev->update_buf[5 + 0x%X] = 0x%X\n",
					split_len - 3, ilits->update_buf[5 + split_len - 3]);
				ILI_INFO("idev->update_buf[5 + 0x%X] = 0x%X\n",
					split_len - 2, ilits->update_buf[5 + split_len - 2]);
				ILI_INFO("idev->update_buf[5 + 0x%X] = 0x%X\n",
					split_len - 1, ilits->update_buf[5 + split_len - 1]);
				for (j = 0; j < (4 - (split_len % 4)); j++) {
					ilits->update_buf[5 + j + split_len] = 0xFF;
					ILI_INFO("idev->update_buf[5 + 0x%X] = 0x%X\n",
						j + split_len,
						ilits->update_buf[5 + j + split_len]);
				}

				ILI_INFO("split_len %% 4 = %d\n", split_len % 4);
				split_len = split_len + (4 - (split_len % 4));
				ILI_INFO("fix split_len = 0x%X\n", split_len);
			}
			if (ilits->spi_write_then_read(ilits, ilits->spi,
										ilits->update_buf,
										split_len + 5,
										NULL,
										0)) {
				ILI_ERR("Failed to write data via SPI in host download (%x)\n",
					split_len + 5);
				return -EIO;
			}
			ilits->fw_update_stat = (i * 100) / w_len;
		}
	} else {
		for (i = 0; i < UPDATE_BUF_SIZE; i++)
			ilits->update_buf[i] = 0xFF;

		ilits->update_buf[0] = SPI_WRITE;
		ilits->update_buf[1] = 0x25;
		put_unaligned_le24(start, &ilits->update_buf[2]);

		memcpy(&ilits->update_buf[5], w_buf, w_len);
		if (w_len % 4 != 0) {
			ILI_INFO("org w_len = %d\n", w_len);
			w_len = w_len + (4 - (w_len % 4));
			ILI_INFO("w_len = %d w_len %% 4 = %d\n", w_len, w_len % 4);
		}
		/*
		 * It must be supported by platforms that have the ability
		 * to transfer all data at once.
		 */
		if (ilits->spi_write_then_read(ilits, ilits->spi,
									ilits->update_buf,
									w_len + 5,
									NULL,
									0) < 0) {
			ILI_ERR("Failed to write data via SPI in host download (%x)\n",
				w_len + 5);
			return -EIO;
		}
	}
	return 0;
}

static int ilitek_tddi_fw_iram_read(struct ilitek_ts_data *ilits, u8 *buf, u32 start, int len)
{
	int limit = 3 * SZ_1K;	/* SPI transfer data length must less than 4K */
	int addr = 0, loop = 0, tmp_len = len, cnt = 0;
	u8 cmd[4] = { 0 };

	if (!buf) {
		ILI_ERR("buf is null\n");
		return -ENOMEM;
	}

	if (len % limit)
		loop = (len / limit) + 1;
	else
		loop = len / limit;

	for (cnt = 0, addr = start; cnt < loop; cnt++, addr += limit) {
		tmp_len = len - cnt * limit;
		ilits->fw_update_stat = ((len - tmp_len) * 100) / len;
		ILI_DBG("Reading iram data .... %d%c", ilits->fw_update_stat, '%');

		if (tmp_len > limit)
			tmp_len = limit;

		cmd[0] = 0x25;
		put_unaligned_le24(addr, &cmd[1]);

		if (ilits->wrapper(ilits, cmd, 4, NULL, 0, DISABLE, DISABLE) < 0) {
			ILI_ERR("Failed to write iram data\n");
			return -ENODEV;
		}

		if (ilits->wrapper(ilits,
				NULL, 0, buf + cnt * limit, tmp_len, DISABLE, DISABLE) < 0) {
			ILI_ERR("Failed to Read iram data\n");
			return -ENODEV;
		}

	}
	return 0;
}

static int ili_fw_dump_iram_data(struct ilitek_ts_data *ilits, u32 start, u32 end, bool mcu)
{
	int i, ret = 0;
	int len;
	bool ice = atomic_read(&ilits->ice_stat);

	if (!ice) {
		ret = ili_ice_mode_ctrl(ilits, ENABLE, mcu);
		if (ret < 0) {
			ILI_ERR("Enable ice mode failed\n");
			return ret;
		}
	}

	len = end - start + 1;

	if (len > UPDATE_BUF_SIZE) {
		ILI_ERR("len is larger than buffer, abort\n");
		ret = -EINVAL;
		goto out;
	}

	for (i = 0; i < UPDATE_BUF_SIZE; i++)
		ilits->update_buf[i] = 0xFF;

	ret = ilitek_tddi_fw_iram_read(ilits, ilits->update_buf, start, len);
	if (ret < 0) {
		ILI_ERR("Read IRAM data failed\n");
		goto out;
	}

	print_hex_dump(KERN_INFO,
				"IRAM: ",
				DUMP_PREFIX_OFFSET,
				16,
				1,
				ilits->update_buf,
				len,
				false);
out:
	if (!ice) {
		if (ili_ice_mode_ctrl(ilits, DISABLE, mcu) < 0)
			ILI_ERR("Disable ice mode failed after code reset\n");
	}

	ILI_INFO("Dump IRAM %s\n", (ret < 0) ? "FAIL" : "SUCCESS");
	return ret;
}

static int ili_ic_whole_reset(struct ilitek_ts_data *ilits, bool mcu, bool withflash)
{
	int ret = 0, rst_edge_delay = 0;
	bool ice = atomic_read(&ilits->ice_stat);

	if (withflash)
		ilits->chip.reset_key = TDDI_WHOLE_CHIP_RST_WITH_FLASH_KEY;
	else
		ilits->chip.reset_key = TDDI_WHOLE_CHIP_RST_WITHOUT_FLASH_KEY;

	if (!ice)
		ilits->ice_mode_ctrl(ilits, ENABLE, mcu, BOTH);

	if (!withflash)
		ili_ice_mode_write_by_mode(ilits,
			TDDI_CHIP_RESET_ADDR,
			TDDI_WHOLE_CHIP_RST_WITHOUT_FLASH_PRE_KEY,
			sizeof(u32),
			BOTH);

	ILI_INFO("ic whole reset key = 0x%x, edge_delay = %d, withflash = %d\n",
		ilits->chip.reset_key, ilits->rst_edge_delay, withflash);

	ret = ili_ice_mode_write_by_mode(ilits,
			TDDI_CHIP_RESET_ADDR,
			ilits->chip.reset_key,
			sizeof(u32),
			BOTH);
	if (ret < 0) {
		ILI_ERR("ic whole reset failed\n");
		/*only fail need disable ice*/
		if (!ice)
			ilits->ice_mode_ctrl(ilits, DISABLE, mcu, BOTH);
	} else {
		/* Need accurate power sequence, do not change it to msleep */
		if (ilits->fast_enter_ice_mode) {
			rst_edge_delay = ilits->rst_edge_delay;
			ilits->rst_edge_delay = EDGE_DELAY_FOR_FAST_ENTER_ICE;
			ILI_INFO("fast_enter_ice_mode = %d, modified edge_delay = %d\n",
				ilits->fast_enter_ice_mode,
				ilits->rst_edge_delay);
		}
		mdelay(ilits->rst_edge_delay);
		if (ilits->fast_enter_ice_mode)
			ilits->rst_edge_delay = rst_edge_delay;
	}

	return ret;
}

static void ili_tp_reset(struct ilitek_ts_data *ilits)
{
	struct spi_hid_of_ilitek_config *conf =
				container_of(ilits, struct spi_hid_of_ilitek_config, ilits);
	int rst_edge_delay = 0;

	if (ilits->fast_enter_ice_mode) {
		rst_edge_delay = ilits->rst_edge_delay;
		ilits->rst_edge_delay = EDGE_DELAY_FOR_FAST_ENTER_ICE;
	}

	ILI_INFO("reset edge delay = %d ms\n", ilits->rst_edge_delay);

	/* Reset sequence: HIGH LOW HIGH */
	gpiod_direction_output(conf->reset_gpio, 1);
	mdelay(1);
	gpiod_set_value(conf->reset_gpio, 0);
	mdelay(5);
	gpiod_set_value(conf->reset_gpio, 1);
	mdelay(ilits->rst_edge_delay);
	if (ilits->fast_enter_ice_mode)
		ilits->rst_edge_delay = rst_edge_delay;
}

static int ili_reset_ctrl(struct ilitek_ts_data *ilits, int mode)
{
	int ret = 0;

	atomic_set(&ilits->tp_reset, ENABLE);

	switch (mode) {
	case TP_IC_WHOLE_RST_WITH_FLASH:
		ILI_INFO("TP IC whole RST\n");
		ret = ili_ic_whole_reset(ilits, DISABLE, ENABLE);
		if (ret < 0)
			ILI_ERR("IC whole reset failed\n");
		break;
	case TP_IC_WHOLE_RST_WITHOUT_FLASH:
		ILI_INFO("TP IC whole RST without flash\n");
		ret = ili_ic_whole_reset(ilits, DISABLE, DISABLE);
		if (ret < 0)
			ILI_ERR("IC whole reset without flash failed\n");
		break;
	case TP_HW_RST_ONLY:
		ILI_INFO("TP HW RST\n");
		ili_tp_reset(ilits);
		break;
	default:
		ILI_ERR("Unknown reset mode, %d\n", mode);
		ret = -EINVAL;
		break;
	}

	atomic_set(&ilits->ice_stat, DISABLE);

	if (ilits->fast_enter_ice_mode)
		ilits->fast_enter_ice_mode = false;

	ilits->tp_data_format = DATA_FORMAT_DEMO;
	ILI_INFO("TP mode = %d, format = %d\n", ilits->actual_tp_mode, ilits->tp_data_format);

	if (ilits->PenType == POSITION_PEN_TYPE_ON) {
		ILI_INFO("Pen Type = 0x%X, Max Touch Num = %d, Pen Data Mode = %d\n",
			ilits->report_type,
			ilits->touch_num,
			ilits->pen_data_mode);
	}

	atomic_set(&ilits->tp_reset, DISABLE);
	return ret;
}

static int ili_cascade_reset_ctrl(struct ilitek_ts_data *ilits, int reset_mode, bool enter_ice)
{
	int ret = 0;

	if (ili_reset_ctrl(ilits, reset_mode) < 0) {
		ILI_ERR("TP Reset failed during init\n");
		ret = -EIO;
	}

	/* No need start sync cmd after reset. */
	atomic_set(&ilits->stop_sync_stat, DISABLE);
	ILI_DBG("Set atomic sync stat = %d\n", atomic_read(&ilits->stop_sync_stat));

	return ret;
}

static u32 HexToDec(char *phex, s32 len)
{
	u32 ret = 0, temp = 0, i;
	s32 shift = (len - 1) * 4;

	for (i = 0; i < len; shift -= 4, i++) {
		if ((phex[i] >= '0') && (phex[i] <= '9'))
			temp = phex[i] - '0';
		else if ((phex[i] >= 'a') && (phex[i] <= 'f'))
			temp = (phex[i] - 'a') + 10;
		else if ((phex[i] >= 'A') && (phex[i] <= 'F'))
			temp = (phex[i] - 'A') + 10;

		ret |= (temp << shift);
	}
	return ret;
}

static int ilitek_fw_calc_file_crc(struct ilitek_ts_data *ilits, u8 *pfw)
{
	int i, block_num = 0;
	u32 ex_addr, data_crc, file_crc;

	for (i = 0; i < ARRAY_SIZE(ilits->fbi); i++) {
		if (ilits->fbi[i].len >= MAX_HEX_FILE_SIZE) {
			ILI_ERR("Content of fw file is invalid. (ilits->fbi[%d].len=0x%x)\n",
				i, ilits->fbi[i].len);
			return -EINVAL;
		}

		if (ilits->fbi[i].end <= 4)
			continue;
		block_num++;
		ex_addr = ilits->fbi[i].end;
		data_crc = crc32_be(0xFFFFFFFF, pfw + ilits->fbi[i].start, ilits->fbi[i].len - 4);
		file_crc = get_unaligned_be32(&pfw[ex_addr - 3]);
		ILI_DBG("data crc = %x, file crc = %x\n", data_crc, file_crc);
		if (data_crc != file_crc) {
			ILI_ERR("Content of fw file is broken. (%d, %x, %x)\n",
				i, data_crc, file_crc);
			return -EINVAL;
		}
	}

	if (ilits->fbi[MP].end <= 1 * SZ_1K || ilits->fbi[AP].end <= 1 * SZ_1K ||
			(block_num == 0)) {
		ILI_ERR("fw broken. fbi[AP].end = 0x%x, fbi[MP].end = 0x%x, blk_num = %d\n",
			ilits->fbi[AP].end, ilits->fbi[MP].end, block_num);
		return -EINVAL;
	}

	ILI_INFO("Content of fw file is correct\n");
	return 0;
}

static int ilitek_tddi_upgrade_mode_return(int hex_mode)
{
	int mode_need_upgrade = 0;

	if (hex_mode != 0 && hex_mode <= DEFINED_MODE_NUM) {
		mode_need_upgrade = hex_mode - 1;
	} else {
		if (hex_mode == 0) {
			mode_need_upgrade = -2;
			ILI_DBG("Number of B2 tag hex_mode is equal to 0!\n");
		} else {
			mode_need_upgrade = -1;
			ILI_DBG("Number of B2 tag hex_mode is equal to %x!\n",
				hex_mode);
		}
	}
	return mode_need_upgrade;
}

static int ilitek_tddi_fw_hex_convert(struct ilitek_ts_data *ilits, u8 *phex, int size, u8 *pfw)
{
	/*
	 * Variables:
	 * block - parsed firmware block count
	 * i/j/k - HEX parsing and data copy indices
	 * m/n   - block info initialization indices
	 * num   - block index from HEX tag
	 * len   - HEX record data length
	 * addr  - record address
	 * type  - HEX record type
	 * ex_addr - extended address
	 * start_addr/end_addr - firmware address range
	 * offset - line ending offset
	 * b2_hex_mode - mode from B2 tag
	 * mode_need_upgrade - upgrade mode index
	 */
	int block = 0;
	u32 i = 0, j = 0, k = 0, m = 0, n = 0, num = 0;
	u32 len = 0, addr = 0, type = 0;
	u32 start_addr = 0x0, end_addr = 0x0, ex_addr = 0;
	u32 offset;
	int b2_hex_mode = 0;
	int mode_need_upgrade = 0;

	ilits->tfd.mapping_tag = -1;

	memset(ilits->fbi, 0x0, sizeof(ilits->fbi));

	for (m = 0; m < FW_BLOCK_INFO_NUM; m++) {
		for (n = 0; n < DEFINED_MODE_NUM; n++)
			ilits->fbi[m].fix_mem_start_multi_buf[n] = INT_MAX;
	}

	/* Parsing HEX file */
	for (i = 0; i < size;) {
		len = HexToDec(&phex[i + 1], 2);
		addr = HexToDec(&phex[i + 3], 4);
		type = HexToDec(&phex[i + 7], 2);

		if (type == 0x04) {
			ex_addr = HexToDec(&phex[i + 9], 4);
		} else if (type == 0x02) {
			ex_addr = HexToDec(&phex[i + 9], 4);
			ex_addr = ex_addr >> 12;
		} else if (type == BLOCK_TAG_AF) {
			/* insert block info extracted from hex */
			ilits->tfd.hex_tag = type;
			if (ilits->tfd.hex_tag == BLOCK_TAG_AF)
				num = HexToDec(&phex[i + 9 + 6 + 6], 2);
			else
				num = 0xFF;

			if (num > (FW_BLOCK_INFO_NUM - 1)) {
				ILI_ERR("ERROR! block num is larger than its define (%d, %d)\n",
						num, FW_BLOCK_INFO_NUM - 1);
				return -EINVAL;
			}

			ilits->fbi[num].start = HexToDec(&phex[i + 9], 6);
			ilits->fbi[num].end = HexToDec(&phex[i + 9 + 6], 6);
			ilits->fbi[num].fix_mem_start = INT_MAX;
			ilits->fbi[num].len = ilits->fbi[num].end - ilits->fbi[num].start + 1;
			ILI_DBG("Block[%d]: start_addr = %x, end = %x",
				num, ilits->fbi[num].start, ilits->fbi[num].end);

			if (num == GESTURE)
				ilits->gesture_load_code = true;

			block++;
		} else if (type == BLOCK_TAG_B0 && ilits->tfd.hex_tag == BLOCK_TAG_AF) {
			if (ilits->tfd.mapping_tag != type)
				ilits->tfd.mapping_tag = type;

			num = HexToDec(&phex[i + 9 + 6], 2);

			if (num > (FW_BLOCK_INFO_NUM - 1)) {
				ILI_ERR("ERROR! block num is larger than its define (%d, %d)\n",
						num, FW_BLOCK_INFO_NUM - 1);
				return -EINVAL;
			}

			ilits->fbi[num].fix_mem_start = HexToDec(&phex[i + 9], 6);
			ILI_DBG("Tag 0xB0: change Block[%d] to addr = 0x%x\n",
				num,
				ilits->fbi[num].fix_mem_start);
		} else if (type == BLOCK_TAG_B2 && ilits->tfd.hex_tag == BLOCK_TAG_AF) {
			if (ilits->tfd.mapping_tag != type)
				ilits->tfd.mapping_tag = type;

			b2_hex_mode = HexToDec(&phex[i + 9 + 6], 2);
			num = HexToDec(&phex[i + 9 + 6 + 2], 2);
			if (num > (FW_BLOCK_INFO_NUM - 1)) {
				ILI_ERR("[b2] block num is larger than its define (%d, %d)\n",
						num, FW_BLOCK_INFO_NUM - 1);
				return -EINVAL;
			}
			mode_need_upgrade = ilitek_tddi_upgrade_mode_return(b2_hex_mode);
			if (mode_need_upgrade == -2) {
				ILI_DBG("mode_need_upgrade is equal to -2, end!\n");
				break;
			} else if (mode_need_upgrade == -1) {
				ILI_ERR("Number of B2 Tag block is invalid, abort!\n");
				return -EINVAL;
			}
			ilits->fbi[num].mode |= 0x01 << mode_need_upgrade;
			ilits->fbi[num].fix_mem_start_multi_buf[mode_need_upgrade] =
				HexToDec(&phex[i + 9], 6);
			ILI_DBG("Tag 0xB2: change Block[%d] to addr = 0x%x , mode = %d\n",
				num,
				ilits->fbi[num].fix_mem_start_multi_buf[mode_need_upgrade],
				b2_hex_mode);
		}

		addr = addr + (ex_addr << 16);

		if (phex[i + 1 + 2 + 4 + 2 + (len * 2) + 2] == 0x0D)
			offset = 2;
		else
			offset = 1;

		if (addr >= MAX_HEX_FILE_SIZE) {
			ILI_ERR("Invalid hex format %d\n", addr);
			return -EINVAL;
		}

		if (type == 0x00) {
			end_addr = addr + len;
			if (addr < start_addr)
				start_addr = addr;
			/* fill data */
			for (j = 0, k = 0; j < (len * 2); j += 2, k++)
				pfw[addr + k] = HexToDec(&phex[i + 9 + j], 2);
		}
		i += 1 + 2 + 4 + 2 + (len * 2) + 2 + offset;
	}

	if (ilitek_fw_calc_file_crc(ilits, pfw) < 0)
		return -EINVAL;

	ilits->tfd.start_addr = start_addr;
	ilits->tfd.end_addr = end_addr;
	ilits->tfd.block_number = block;
	return 0;
}

static int ilitek_tdd_fw_hex_open(struct ilitek_ts_data *ilits, u8 op, u8 *pfw)
{
	int ret = 0, fsize = 0;
	const struct firmware *fw = NULL;

	ILI_INFO("request firmware name : %s\n", ilits->md_fw_rq_path);

	switch (op) {
	case REQUEST_FIRMWARE:
		if (request_firmware(&fw, ilits->md_fw_rq_path, ilits->dev) < 0) {
			ILI_ERR("Request firmware %s failed, try again\n", ilits->md_fw_rq_path);
			if (request_firmware(&fw, ilits->md_fw_rq_path, ilits->dev) < 0) {
				ILI_ERR("Request firmware %s failed, after retryn\n",
					ilits->md_fw_rq_path);
				return -EINVAL;
			}
		}

		fsize = fw->size;
		ILI_INFO("fsize = %d\n", fsize);
		if (fsize <= 0) {
			ILI_ERR("The size of file is invalid\n");
			release_firmware(fw);
			ret = -EINVAL;
			goto out;
		}

		ilits->tp_fw.size = 0;
		ilits->tp_fw.data = vmalloc(fsize);
		if (!ilits->tp_fw.data) {
			ILI_ERR("Failed to allocate tp_fw by vmalloc, try again\n");
			ilits->tp_fw.data = vmalloc(fsize);
			if (!ilits->tp_fw.data) {
				ILI_ERR("Failed to allocate tp_fw after retry\n");
				release_firmware(fw);
				ret = -ENOMEM;
				goto out;
			}
		}

		/* Copy fw data got from request_firmware to global */
		memcpy((u8 *)ilits->tp_fw.data, fw->data, fsize);
		ilits->tp_fw.size = fsize;
		release_firmware(fw);
		break;
	default:
		ILI_ERR("Unknown open file method, %d\n", op);
		break;
	}

	if (!ilits->tp_fw.data || ilits->tp_fw.size <= 0) {
		ILI_ERR("fw data/size is invalid\n");
		ret = -EINVAL;
		goto out;
	}

	/* Convert hex and copy data from tp_fw.data to pfw */
	if (ilitek_tddi_fw_hex_convert(ilits,
			(u8 *)ilits->tp_fw.data, ilits->tp_fw.size, pfw) < 0) {
		ILI_ERR("Convert hex file failed\n");
		ret = -EINVAL;
	}

out:
	vfree(ilits->tp_fw.data);
	ilits->tp_fw.data = NULL;
	return ret;
}

static int ilitek_tddi_fw_update_block_info(struct ilitek_ts_data *ilits, u8 *pfw)
{
	u32 ges_area_section = 0, ges_info_addr = 0;
	u32 ges_fw_start = 0, ges_fw_end = 0, ges_mem_start_recalculate = 0;
	u32 ap_end = 0, ap_len = 0;
	u32 fw_info_addr = 0, fw_mp_ver_addr = 0, blk_iram_addr_default = 0;
	int i = 0, j = 0;

	if (ilits->tfd.hex_tag != BLOCK_TAG_AF) {
		ILI_ERR("HEX TAG is invalid (0x%X)\n", ilits->tfd.hex_tag);
		return -EINVAL;
	}

	/* Parsing gesture info form AP code */
	ges_info_addr = (ilits->fbi[AP].end + 1 - 60);
	ges_area_section = get_unaligned_le32(&pfw[ges_info_addr]);
	ges_mem_start_recalculate = get_unaligned_le32(&pfw[ges_info_addr + 4]);
	ap_end = get_unaligned_le32(&pfw[ges_info_addr + 8]);

	if (ap_end != ges_mem_start_recalculate)
		ap_len = ap_end - ges_mem_start_recalculate + 1;

	ges_fw_start = get_unaligned_le32(&pfw[ges_info_addr + 12]);
	ges_fw_end   = get_unaligned_le32(&pfw[ges_info_addr + 16]);

	if (ges_fw_end != ges_fw_start)
		ilits->fbi[GESTURE].len = ges_fw_end - ges_fw_start;

	/* update gesture address */
	ilits->fbi[GESTURE].start = ges_fw_start;

	ILI_INFO("==== gesture loader info ====\n");
	ILI_INFO("to ap_addr, start = 0x%x, ap_end = 0x%x, ap_len = 0x%x\n",
		ges_mem_start_recalculate,
		ap_end, ap_len);
	ILI_INFO("hex_addr, start = 0x%x, ges_end = 0x%x, ges_len = 0x%x, ges_area = 0x%x\n",
		ges_fw_start,
		ges_fw_end,
		ilits->fbi[GESTURE].len, ges_area_section);
	ILI_INFO("=============================\n");

	if (ilits->tfd.mapping_tag == BLOCK_TAG_B0) {

		ilits->fbi[AP].mem_start =
				(ilits->fbi[AP].fix_mem_start != INT_MAX) ?
				ilits->fbi[AP].fix_mem_start : 0;
		ilits->fbi[DATA_BLOCK].mem_start =
			(ilits->fbi[DATA_BLOCK].fix_mem_start != INT_MAX) ?
			ilits->fbi[DATA_BLOCK].fix_mem_start :
			DLM_START_ADDRESS;
		ilits->fbi[TUNING].mem_start =
			(ilits->fbi[TUNING].fix_mem_start != INT_MAX) ?
			ilits->fbi[TUNING].fix_mem_start :
			ilits->fbi[DATA_BLOCK].mem_start + ilits->fbi[DATA_BLOCK].len;
		ilits->fbi[MP].mem_start =
			(ilits->fbi[MP].fix_mem_start != INT_MAX) ?
			ilits->fbi[MP].fix_mem_start :
			0;
		ilits->fbi[GESTURE].mem_start = ges_mem_start_recalculate;
		ilits->fbi[TAG].mem_start =
			(ilits->fbi[TAG].fix_mem_start != INT_MAX) ?
			ilits->fbi[TAG].fix_mem_start :
			0;
		ilits->fbi[PARA_BACKUP].mem_start =
			(ilits->fbi[PARA_BACKUP].fix_mem_start != INT_MAX) ?
			ilits->fbi[PARA_BACKUP].fix_mem_start :
			0;
		ilits->fbi[DDI].mem_start =
			(ilits->fbi[DDI].fix_mem_start != INT_MAX) ?
			ilits->fbi[DDI].fix_mem_start :
			0;
		ilits->fbi[PEN].mem_start =
			(ilits->fbi[PEN].fix_mem_start != INT_MAX) ?
			ilits->fbi[PEN].fix_mem_start :
			0;

		/* upgrade mode define */
		ilits->fbi[DATA_BLOCK].mode =
			ilits->fbi[AP].mode =
			ilits->fbi[TUNING].mode =
			ilits->fbi[PEN].mode =
			0x01 << NEED_UPGRADE_AP;
		ilits->fbi[MP].mode = 0x01 << NEED_UPGRADE_MP;
		ilits->fbi[GESTURE].mode = 0x01 << NEED_UPGRADE_GESTURE;

		for (i = 0; i < FW_BLOCK_INFO_NUM; i++) {
			ilits->fbi[i].name = "UNDEFINED";
			for (j = 0; j < DEFINED_MODE_NUM; j++) {
				if (ilits->fbi[i].mode & (0x01 << j) && (ilits->fbi[i].len != 0))
					ilits->fbi[i].fix_mem_start_multi_buf[j] =
						ilits->fbi[i].mem_start;
			}
		}
	} else if (ilits->tfd.mapping_tag == BLOCK_TAG_B2) {
		for (i = 0; i < FW_BLOCK_INFO_NUM; i++) {
			ilits->fbi[i].name = "UNDEFINED";
			for (j = 0; j < DEFINED_MODE_NUM; j++) {
				if (ilits->fbi[i].mode & (0x01 << j)) {
					switch (i) {
					case DATA_BLOCK:
						blk_iram_addr_default = DLM_START_ADDRESS;
						break;
					case TUNING:
						blk_iram_addr_default =
							ilits->fbi[DATA_BLOCK].fix_mem_start_multi_buf[j] +
							ilits->fbi[DATA_BLOCK].len;
						break;
					case GESTURE:
						blk_iram_addr_default = 0;
						ilits->fbi[i].fix_mem_start_multi_buf[j] =
							ges_mem_start_recalculate;
						break;
					default:
						blk_iram_addr_default = 0;
						break;
					}
					ilits->fbi[i].fix_mem_start_multi_buf[j] =
						(ilits->fbi[i].fix_mem_start_multi_buf[j] !=
						INT_MAX) ?
						ilits->fbi[i].fix_mem_start_multi_buf[j] :
						blk_iram_addr_default;
				}
			}
		}
	}

	ILI_INFO("=======================update block mem_start over=======================");
	for (i = 0; i < FW_BLOCK_INFO_NUM; i++) {
		ILI_INFO("block[%d]: ap=0x%x, mp=0x%x, gest=0x%x\n",
			i,
			ilits->fbi[i].fix_mem_start_multi_buf[NEED_UPGRADE_AP],
			ilits->fbi[i].fix_mem_start_multi_buf[NEED_UPGRADE_MP],
			ilits->fbi[i].fix_mem_start_multi_buf[NEED_UPGRADE_GESTURE]);
	}
	ILI_INFO("===========================================================");

	ilits->fbi[AP].name = "AP";
	ilits->fbi[DATA_BLOCK].name = "DATA_BLOCK";
	ilits->fbi[TUNING].name = "TUNING";
	ilits->fbi[MP].name = "MP";
	ilits->fbi[GESTURE].name = "GESTURE";
	ilits->fbi[TAG].name = "TAG";
	ilits->fbi[PARA_BACKUP].name = "PARA_BACKUP";
	ilits->fbi[DDI].name = "DDI";
	ilits->fbi[PEN].name = "PEN";

	/* copy fw info */
	fw_info_addr = ilits->fbi[AP].end - INFO_HEX_ST_ADDR;
	ILI_INFO("parsing hex info start addr = 0x%x\n", fw_info_addr);
	memcpy(ilits->fw_info, pfw + fw_info_addr, sizeof(ilits->fw_info));

	/* copy fw mp ver */
	fw_mp_ver_addr = ilits->fbi[MP].end - INFO_MP_HEX_ADDR;
	ILI_INFO("parsing hex mp ver addr = 0x%x\n", fw_mp_ver_addr);
	memcpy(ilits->fw_mp_ver, pfw + fw_mp_ver_addr, sizeof(ilits->fw_mp_ver));

	/* copy fw core ver */
	ilits->chip.core_ver = get_unaligned_be32(&ilits->fw_info[68]);
	ILI_INFO("new fw core version = %x\n", ilits->chip.core_ver);

	/* get hex fw version */
	ilits->tfd.new_fw_cb = get_unaligned_be32(&ilits->fw_info[48]);

	/* get hex report info block */
	memcpy(&ilits->rib, ilits->fw_info, sizeof(ilits->rib));

	/*
	 * 1 byte:
	 * bits[2:0] report resolution mode
	 * bits[5:3] customer type
	 * bits[7:6] pen type
	 */
	ilits->rib.report_resolution_mode =
		(ilits->chip.core_ver >= CORE_VER_1470) ?
		(ilits->rib.report_resolution_mode & 0x07) :
		POSITION_LOW_RESOLUTION;

	ilits->PenType =
		(ilits->chip.core_ver >= CORE_VER_1700) ?
		(ilits->rib.customer_type >> 3) :
		POSITION_PEN_TYPE_OFF;

	if (ilits->chip.core_ver >= CORE_VER_1700) {
		/* customer type: 3 bits */
		ilits->rib.customer_type &= 0x07;
		ilits->customertype_off = POSITION_CUSTOMER_TYPE_OFF_3BITS;
	} else {
		/* customer type: 5 bits */
		ilits->rib.customer_type =
			(ilits->chip.core_ver >= CORE_VER_1470) ?
			ilits->rib.customer_type :
			POSITION_CUSTOMER_TYPE_OFF;
		ilits->customertype_off = POSITION_CUSTOMER_TYPE_OFF;
	}

	ILI_INFO("report info block: report_by_pixel=%d host_dl=%d ice=%d slave=%d i2c=%d\n",
		ilits->rib.report_by_pixel,
		ilits->rib.is_host_download,
		ilits->rib.is_spi_ice,
		ilits->rib.is_spi_slave,
		ilits->rib.is_i2c);

	ILI_INFO("report info block: reserved00=%d report_resolution_mode=%d customer_type=%d\n",
		ilits->rib.reserved0,
		ilits->rib.report_resolution_mode,
		ilits->rib.customer_type);

	ILI_INFO("pen type = 0x%x, customer type disable = 0x%x\n",
		ilits->PenType, ilits->customertype_off);

	/* get hex pen info block */
	fw_info_addr = ilits->fbi[AP].end - INFO_PEN_ST_ADDR;
	ILI_INFO("parsing pen info block start addr = 0x%x\n", fw_info_addr);

	ILI_INFO("penblk:px_raw=%d py_raw=%d px_va=%d py_va=%d x_mp=%d chip=%d samp=%d rsv=%d\n",
		pfw[fw_info_addr + 0],
		pfw[fw_info_addr + 1],
		pfw[fw_info_addr + 2],
		pfw[fw_info_addr + 3],
		pfw[fw_info_addr + 4],
		pfw[fw_info_addr + 5],
		pfw[fw_info_addr + 6],
		pfw[fw_info_addr + 7]);

	/* get hex cascade info block */
	fw_info_addr = ilits->fbi[AP].end - INFO_CASCADE_ST_ADDR;
	ILI_INFO("parsing cascade info block start addr = 0x%x\n", fw_info_addr);

	ILI_INFO("cascade info block: disable=%u num=%u rsv0=%u rsv1=%u rsv2=%u rsv3=%u\n",
		pfw[fw_info_addr] & 0x1,
		(pfw[fw_info_addr] >> 1) & 0x7,
		(pfw[fw_info_addr] >> 4) & 0xF,
		pfw[fw_info_addr + 1],
		pfw[fw_info_addr + 2],
		pfw[fw_info_addr + 3]);

	/* calculate update address */
	ILI_INFO("new firmware ap version = 0x%x\n", ilits->tfd.new_fw_cb);
	ILI_INFO("start_addr = 0x%06x, end_addr = 0x%06x, block num = %d\n",
		ilits->tfd.start_addr, ilits->tfd.end_addr, ilits->tfd.block_number);

	return 0;
}

static int calc_hw_dma_crc(struct ilitek_ts_data *ilits, u32 start_addr, u32 block_size)
{
	int count = 50;
	u32 busy = 0;

	/* dma1 src1 address */
	if (ili_ice_mode_write(ilits, 0x072104, start_addr, 4) < 0)
		ILI_ERR("Write dma1 src1 address failed\n");
	/* dma1 src1 format */
	if (ili_ice_mode_write(ilits, 0x072108, 0x80000001, 4) < 0)
		ILI_ERR("Write dma1 src1 format failed\n");
	/* dma1 dest address */
	if (ili_ice_mode_write(ilits, 0x072114, 0x0004101C, 4) < 0)
		ILI_ERR("Write dma1 src1 format failed\n");
	/* dma1 dest format */
	if (ili_ice_mode_write(ilits, 0x072118, 0x80000000, 4) < 0)
		ILI_ERR("Write dma1 dest format failed\n");
	/* Block size*/
	if (ili_ice_mode_write(ilits, 0x07211C, block_size, 4) < 0)
		ILI_ERR("Write block size (%d) failed\n", block_size);
	/* crc off */
	if (ili_ice_mode_write(ilits, 0x041016, 0x00, 1) < 0)
		ILI_INFO("Write crc of failed\n");
	/* dma crc */
	if (ili_ice_mode_write(ilits, 0x041017, 0x03, 1) < 0)
		ILI_ERR("Write dma 1 crc failed\n");
	/* crc on */
	if (ili_ice_mode_write(ilits, 0x041016, 0x01, 1) < 0)
		ILI_ERR("Write crc on failed\n");
	/* Dma1 stop */
	if (ili_ice_mode_write(ilits, 0x072100, 0x02000000, 4) < 0)
		ILI_ERR("Write dma1 stop failed\n");
	/* clr int */
	if (ili_ice_mode_write(ilits, 0x048006, 0x2, 1) < 0)
		ILI_ERR("Write clr int failed\n");
	/* Dma1 start */
	if (ili_ice_mode_write(ilits, 0x072100, 0x01000000, 4) < 0)
		ILI_ERR("Write dma1 start failed\n");

	/* Polling BIT0 */
	while (count > 0) {
		mdelay(1);
		ili_spi_ice_mode_read(ilits, 0x048006, &busy, sizeof(u8), MASTER);
		ILI_DBG("busy = %x\n", busy);
		if ((busy & 0x02) == 2)
			break;
		count--;
	}

	if (count <= 0) {
		ILI_ERR("BIT0 is busy\n");
		return -ETIMEDOUT;
	}

	ili_spi_ice_mode_read(ilits, 0x04101C, &busy, sizeof(u32), MASTER);

	return busy;
}

static void ili_get_dma1_config(struct ilitek_ts_data *ilits, struct ilitek_dma_config *dma)
{
	/* dma1 src1 address */
	if (ili_ice_mode_read(ilits, 0x072104, &dma->src_addr, 4) < 0)
		ILI_ERR("read dma1 src1 address failed\n");
	/* dma1 src1 format */
	if (ili_ice_mode_read(ilits, 0x072108, &dma->src_fmt, 4) < 0)
		ILI_ERR("read dma1 src1 format failed\n");
	/* dma1 dest address */
	if (ili_ice_mode_read(ilits, 0x072114, &dma->dest_addr, 4) < 0)
		ILI_ERR("read dma1 src1 format failed\n");
	/* dma1 dest format */
	if (ili_ice_mode_read(ilits, 0x072118, &dma->dest_fmt, 4) < 0)
		ILI_ERR("read dma1 dest format failed\n");
	/* Block size */
	if (ili_ice_mode_read(ilits, 0x07211C, &dma->block_size, 4) < 0)
		ILI_ERR("read block size (%d) failed\n", dma->block_size);
	ILI_DBG("src_addr=0x%x, src_fmt=0x%x, dest_addr=0x%x,dest_fmt=0x%x, block_size=0x%x\n",
		dma->src_addr, dma->src_fmt, dma->dest_addr, dma->dest_fmt, dma->block_size);
}

static void ili_set_dma1_config(struct ilitek_ts_data *ilits, struct ilitek_dma_config *dma)
{
	ILI_DBG("src_addr=0x%x, src_fmt=0x%x, dest_addr=0x%x,dest_fmt=0x%x, block_size=0x%x\n",
		dma->src_addr, dma->src_fmt, dma->dest_addr, dma->dest_fmt, dma->block_size);
	/* dma1 src1 address */
	if (ili_ice_mode_write(ilits, 0x072104, dma->src_addr, 4) < 0)
		ILI_ERR("Write dma1 src1 address failed\n");
	/* dma1 src1 format */
	if (ili_ice_mode_write(ilits, 0x072108, dma->src_fmt, 4) < 0)
		ILI_ERR("Write dma1 src1 format failed\n");
	/* dma1 dest address */
	if (ili_ice_mode_write(ilits, 0x072114, dma->dest_addr, 4) < 0)
		ILI_ERR("Write dma1 src1 format failed\n");
	/* dma1 dest format */
	if (ili_ice_mode_write(ilits, 0x072118, dma->dest_fmt, 4) < 0)
		ILI_ERR("Write dma1 dest format failed\n");
	/* Block size*/
	if (ili_ice_mode_write(ilits, 0x07211C, dma->block_size, 4) < 0)
		ILI_ERR("Write block size (%d) failed\n", dma->block_size);
	/* Disable CRC calc settings */
	if (ili_ice_mode_write(ilits, 0x041014, 0x0, 4) < 0)
		ILI_ERR("Write dma CRC calc settings failed\n");
	/* Dma1 stop */
	if (ili_ice_mode_write(ilits, 0x072100, 0x02040000, 4) < 0)
		ILI_ERR("Write dma1 stop failed\n");
	/* clr int */
	if (ili_ice_mode_write(ilits, 0x048006, 0x2, 1) < 0)
		ILI_ERR("Write clr int failed\n");
	/* Dma1 start */
	if (ili_ice_mode_write(ilits, 0x072100, 0x01040000, 4) < 0)
		ILI_ERR("Write dma1 start failed\n");
}

static int ilitek_tddi_fw_iram_upgrade(struct ilitek_ts_data *ilits, u8 *pfw, bool mcu)
{
	int i, ret = UPDATE_PASS;
	u32 mode, hex_crc, dma, iram_crc = 0;
	u8 *fw_ptr = NULL, crc_temp[4], crc_len = 4;
	bool iram_crc_err = false;
	bool dma_crc_err = false;
	bool dma_crc_err_slave = false;
	struct ilitek_dma_config dma1;
	int slave_polling_cnt = 50;

	if (ilits->actual_tp_mode != P5_X_FW_GESTURE_MODE)
		ili_cascade_reset_ctrl(ilits, ilits->reset, true);

	ilits->ice_mode_ctrl(ilits, ENABLE, mcu, BOTH);

	if (ret < 0)
		return -EIO;

	/*
	 * Point to pfw with different addresses
	 * for getting its block data.
	 */
	fw_ptr = pfw;
	if (ilits->actual_tp_mode == P5_X_FW_TEST_MODE) {
		mode = NEED_UPGRADE_MP;
	} else if (ilits->actual_tp_mode == P5_X_FW_GESTURE_MODE) {
		mode = NEED_UPGRADE_GESTURE;
		crc_len = 0;
	} else {
		mode = NEED_UPGRADE_AP;
	}

	/* backup dma1 parameter */
	ili_get_dma1_config(ilits, &dma1);

	/* Program data to iram acorrding to each block */
	for (i = 0; i < FW_BLOCK_INFO_NUM; i++) {
		if ((ilits->fbi[i].mode & (0x01 << mode)) && ilits->fbi[i].len != 0) {
			ILI_DBG("download %s code from hex 0x%x to iram 0x%x, len = 0x%x\n",
					ilits->fbi[i].name,
					ilits->fbi[i].start,
					ilits->fbi[i].fix_mem_start_multi_buf[mode],
					ilits->fbi[i].len);

			if (ilitek_tddi_fw_iram_program(ilits,
					ilits->fbi[i].fix_mem_start_multi_buf[mode],
					(fw_ptr + ilits->fbi[i].start),
					ilits->fbi[i].len,
					SPI_UPGRADE_LEN) < 0)
				ILI_ERR("iram program failed\n");

			hex_crc = crc32_be(0xFFFFFFFF, fw_ptr + ilits->fbi[i].start,
					ilits->fbi[i].len - crc_len);
			dma = calc_hw_dma_crc(ilits,
					ilits->fbi[i].fix_mem_start_multi_buf[mode],
					ilits->fbi[i].len - crc_len);

			if (hex_crc != dma)
				dma_crc_err = true;

			if (mode != NEED_UPGRADE_GESTURE) {
				ilitek_tddi_fw_iram_read(ilits,
					crc_temp,
					(ilits->fbi[i].fix_mem_start_multi_buf[mode] +
						ilits->fbi[i].len - crc_len),
					sizeof(crc_temp));
				iram_crc = get_unaligned_be32(crc_temp);
				if (iram_crc != dma)
					iram_crc_err = true;
			}

			ILI_INFO("%s crc is %s hex(%x):dma(%x):iram(%x), calculation len is 0x%x\n",
				ilits->fbi[i].name,
				(dma_crc_err || iram_crc_err) ? "invalid !" : "correct !",
				hex_crc,
				dma,
				iram_crc,
				ilits->fbi[i].len - crc_len);

			/* Slave crc polling done */
			while (slave_polling_cnt > 0) {
				ili_spi_ice_mode_read(ilits, 0x048006, &dma, sizeof(u8), SLAVE);
				ILI_DBG("busy = %x\n", dma);
				if ((dma & 0x02) == 2)
					break;
				slave_polling_cnt--;
				mdelay(1);
			}

			if (slave_polling_cnt <= 0) {
				ILI_ERR("slave BIT0 is busy\n");
				dma_crc_err_slave = true;
				goto out;
			}
			/* read slave dma crc */
			ili_spi_ice_mode_read(ilits, DMA_CRC_ADDR, &dma, sizeof(u32), SLAVE);

			if (hex_crc != dma)
				dma_crc_err_slave = true;

			if (ili_ice_mode_write_by_mode(ilits, MSPI_REG, 0x00, 1, MASTER) < 0)
				ILI_ERR("failed to write MSPI_REG in ice mode\n");

			ILI_INFO("slave %s crc is %s hex(%x) : dma(%x) : iram(%x)\n",
				ilits->fbi[i].name,
				(dma_crc_err_slave) ? "invalid !" : "correct !",
				hex_crc,
				dma,
				iram_crc);
out:
			if (dma_crc_err || dma_crc_err_slave || iram_crc_err) {
				ILI_ERR("crc error! print iram data with first 16 bytes\n");
				ili_fw_dump_iram_data(ilits, 0x0, 0xF, DISABLE);
				return -EBADMSG;
			}
		}
	}

	/* recovery dma1 parameter */
	ILI_INFO("recovery DMA 1 parameters\n");
	ili_set_dma1_config(ilits, &dma1);

	if (ilits->actual_tp_mode != P5_X_FW_GESTURE_MODE) {
		if (ili_cascade_reset_ctrl(ilits, TP_IC_WHOLE_RST_WITHOUT_FLASH,
									false) < 0) {
			ILI_ERR("tp whole reset without flash failed(iram programming)\n");
			ret = -EIO;
			return ret;
		}
	}

	mdelay(65);/* for fw ready */

	return ret;
}

static u8 ili_chip_id_translate_to_ascii(u8 data)
{
	u8 ret = 0;

	if (data >= 0 && data <= 9)
		ret = data + 48;
	else if (data >= 0x0A && data <= 0x23)
		ret = data - 0x0A + 65;

	return ret;
}

static void ili_ic_get_all_info(struct ilitek_ts_data *ilits)
{
	u8 *fw = ilits->fw_info;

	/* protocol version */
	ILI_INFO("protocol ver: %u.%u.%u\n",
	 fw[72], fw[73], fw[74]);

	/* core version */
	ilits->chip.core_ver = get_unaligned_be32(&fw[68]);

	ILI_INFO("core ver: %d.%d.%d.%d\n",
		 fw[68], fw[69], fw[70], fw[71]);

	/* firmware version */
	ilits->chip.fw_ver = get_unaligned_be32(&fw[48]);
	ilits->chip.fw_mp_ver = get_unaligned_be32(ilits->fw_mp_ver);

	ILI_INFO("fw ver: %u.%u.%u.%u\n",
		 fw[48], fw[49], fw[50], fw[51]);

	ILI_INFO("fw mp ver: %u.%u.%u.%u\n",
		 ilits->fw_mp_ver[0], ilits->fw_mp_ver[1],
		 ilits->fw_mp_ver[2], ilits->fw_mp_ver[3]);

	/* tp info */
	ilits->min_x = fw[5];
	ilits->min_y = fw[7];
	ilits->max_x = get_unaligned_le16(&fw[8]);
	ilits->max_y = get_unaligned_le16(&fw[10]);
	ilits->xch_num = fw[12];
	ilits->ych_num = fw[14];

	if (ilits->chip.core_ver >= CORE_VER_1700) {
		ilits->stx = fw[13];
		ilits->srx = fw[15];
	} else {
		ilits->stx = ilits->xch_num;
		ilits->srx = ilits->ych_num;
	}

	ILI_DBG("tp: min_x=%d min_y=%d max_x=%d max_y=%d\n",
		ilits->min_x, ilits->min_y,
		ilits->max_x, ilits->max_y);

	ILI_INFO("tp: xch=%d ych=%d stx=%d srx=%d\n",
		 ilits->xch_num, ilits->ych_num,
		 ilits->stx, ilits->srx);

	/* panel info */
	ilits->panel_wid = get_unaligned_le16(&fw[16]);
	ilits->panel_hei = get_unaligned_le16(&fw[18]);

	ilits->trans_xy =
		(ilits->chip.core_ver >= CORE_VER_1430 &&
		 ilits->rib.report_by_pixel > 0) ? ENABLE : DISABLE;

	ILI_INFO("panel: w=%d h=%d\n",
		 ilits->panel_wid, ilits->panel_hei);

	ILI_INFO("transfer xy: %s\n",
		 ilits->trans_xy ? "on" : "off");

	ILI_INFO("customer type=%x\n", ilits->rib.customer_type);
	ILI_INFO("report res mode=%x\n",
		 ilits->rib.report_resolution_mode);

	if (ilits->chip.core_ver >= CORE_VER_1700)
		ILI_INFO("pen type=%x\n", ilits->PenType);

	/* report info */
	ilits->rib.demo_packet_id = fw[2];
	ilits->rib.demo_finger_type = fw[3] & 0x07;
	ilits->rib.demo_customer_type = (fw[3] >> 3) & 0x07;
	ilits->rib.demo_pen_type = (fw[3] >> 6) & 0x03;

	ILI_INFO("report: id=%x finger=%x cust=%x pen=%x\n",
		 ilits->rib.demo_packet_id,
		 ilits->rib.demo_finger_type,
		 ilits->rib.demo_customer_type,
		 ilits->rib.demo_pen_type);
}

static int ili_fw_upgrade(struct ilitek_ts_data *ilits, int op)
{
	int ret = 0, retry = 3;

	if (!ilits->boot || !ilits->ilitek_pfw) {
		ilits->gesture_load_code = false;

		if (!ilits->ilitek_pfw) {
			ilits->ilitek_pfw = vmalloc(MAX_HEX_FILE_SIZE);
			if (!ilits->ilitek_pfw) {
				ILI_ERR("Failed to allocate pfw memory\n");
				ret = -ENOMEM;
				goto out;
			}
		}

		memset(ilits->ilitek_pfw, 0xFF, MAX_HEX_FILE_SIZE);

		if (ilitek_tdd_fw_hex_open(ilits, op, ilits->ilitek_pfw) < 0) {
			ILI_ERR("Open hex file fail\n");
			ret = -ENOENT;
			goto out;
		}

		if (ilitek_tddi_fw_update_block_info(ilits, ilits->ilitek_pfw) < 0) {
			ret = -EINVAL;
			goto out;
		}

		if (ilits->chip.core_ver >= CORE_VER_1470 && ilits->rib.is_host_download == 0) {
			ILI_ERR("hex file interface no match error\n");
			return -EINVAL;
		}
	}

	if (!ilits->eng_flow) {
		do {
			ret = ilitek_tddi_fw_iram_upgrade(ilits, ilits->ilitek_pfw, DISABLE);
			if (ret == UPDATE_PASS)
				break;

			ILI_ERR("Upgrade failed, do retry!\n");
		} while (--retry > 0);

		if (ret != UPDATE_PASS) {
			ILI_ERR("Failed to upgrade fw %d times, erasing iram\n", retry);
			if (ili_cascade_reset_ctrl(ilits, ilits->reset, false) < 0)
				ILI_ERR("TP cascade reset failed while erasing data\n");
			ilits->xch_num = 0;
			ilits->ych_num = 0;
			return ret;
		}
	} else {
		ILI_ERR("eng_flow do reset!\n");
		if (ili_cascade_reset_ctrl(ilits, ilits->reset, true) < 0)
			ILI_ERR("TP cascade reset failed while erasing data\n");
		mdelay(50);
	}
out:
	ili_ic_get_all_info(ilits);
	return ret;
}

static int ili_fw_upgrade_handler_iram(struct ilitek_ts_data *ilits, void *data)
{
	int ret = 0;

	ilits->fw_update_stat = FW_STAT_INIT;
	__pm_stay_awake(ilits->ili_upg_wakelock);
	ret = ili_fw_upgrade(ilits, ilits->fw_open);
	if (ret != 0) {
		ILI_ERR("FW upgrade fail\n");
		ilits->fw_update_stat = FW_UPDATE_FAIL;
	} else {
		ILI_INFO("FW upgrade pass\n");
		ilits->fw_update_stat = FW_UPDATE_PASS;
	}

	__pm_relax(ilits->ili_upg_wakelock);
	if (!ilits->boot)
		ilits->boot = true;
	return ret;
}

static int ili_core_spi_setup(struct ilitek_ts_data *ilits, int num)
{
	u32 freq[] = {
		1000000, 2000000, 3000000, 4000000, 5000000,
		6000000, 7000000, 8000000, 9000000, 10000000,
		11000000, 12000000, 13000000, 14000000, 15000000,
	};

	if (num >= ARRAY_SIZE(freq)) {
		ILI_ERR("Invalid clk freq, set default clk freq\n");
		num = 7;
	}

	ILI_INFO("spi clock = %d\n", freq[num]);

	ilits->spi->mode = SPI_MODE_0;
	ilits->spi->bits_per_word = 8;
	ilits->spi->max_speed_hz = freq[num];

	if (spi_setup(ilits->spi) < 0) {
		ILI_ERR("Failed to setup spi device\n");
		return -ENODEV;
	}

	ILI_INFO("name = %s, bus_num = %d,cs = %d, mode = %d, speed = %d\n",
			ilits->spi->modalias,
			ilits->spi->master->bus_num,
			ilits->spi->chip_select,
			ilits->spi->mode,
			ilits->spi->max_speed_hz);

	return 0;
}

static int ili_ic_dummy_check(struct ilitek_ts_data *ilits)
{
	int ret = 0;
	u32 wdata = 0xA55A5AA5;
	u32 rdata = 0;
	int i = 0;

	if (!atomic_read(&ilits->ice_stat)) {
		ILI_ERR("ice mode doesn't enable\n");
		return -EINVAL;
	}

	for (i = 0; i < 3; i++) {
		if (ili_ice_mode_write(ilits, WDT9_DUMMY2, wdata, sizeof(u32)) < 0)
			ILI_ERR("Write dummy error\n");

		if (ili_ice_mode_read(ilits, WDT9_DUMMY2, &rdata, sizeof(u32)) < 0)
			ILI_ERR("Read dummy error\n");

		if (rdata == wdata || rdata == (u32)-wdata) {
			if (rdata == -wdata)
				ilits->eng_flow = true;
			else
				ilits->eng_flow = false;

			break;
		}
		mdelay(30);
	}
	if (i >= 3) {
		ILI_ERR("Dummy check incorrect, rdata = %x wdata = %x\n",
			rdata, wdata);
		return -EIO;
	}
	ILI_INFO("Ilitek IC check successe ilits->eng_flow = %d\n",
		 ilits->eng_flow);

	return ret;
}

static int ili_ic_get_info(struct ilitek_ts_data *ilits)
{
	int ret = 0;
	u8 tmp1 = 0, tmp2 = 0;

	if (!atomic_read(&ilits->ice_stat)) {
		ILI_ERR("ice mode doesn't enable\n");
		return -EINVAL;
	}

	if (ili_ice_mode_read(ilits, TDDI_PID_ADDR, &ilits->chip.pid,
				  sizeof(u32)) < 0)
		ILI_ERR("Read chip pid error\n");

	if (((ilits->chip.pid >> 28) & 0xF) == 0xF) {
		/* Need to Read Second Chip ID */
		if (ili_ice_mode_read(ilits,
				TDDI_SECOND_PID_ADDR,
				&ilits->chip.second_pid,
				sizeof(u32)) < 0)
			ILI_ERR("Read second chip pid error\n");

		ilits->chip.id =
			((ilits->chip.second_pid & 0x0000FFFF) << 12) +
			((ilits->chip.pid & 0x0FFF0000) >> 16);

		tmp1 = (ilits->chip.second_pid & 0xFF00) >> 8;
		tmp2 = (ilits->chip.pid & 0x00FF0000) >> 16;
		tmp1 = ili_chip_id_translate_to_ascii(tmp1);
		tmp2 = ili_chip_id_translate_to_ascii(tmp2);
		if (tmp1 == 0 || tmp2 == 0)
			ILI_ERR("Chip id translate error\n");
		snprintf(ilits->chip.product_id,
				sizeof(ilits->chip.product_id),
				"%c%02X%X%c",
				tmp1,
				ilits->chip.second_pid & 0xFF,
				(ilits->chip.pid & 0x0F000000) >> 24,
				tmp2);
	} else {
		ilits->chip.id = ilits->chip.pid >> 16;
		snprintf(ilits->chip.product_id,
				sizeof(ilits->chip.product_id),
				"%04X",
				ilits->chip.id);
	}

	if (ili_ice_mode_read(ilits, TDDI_OTP_ID_ADDR, &ilits->chip.otp_id,
				  sizeof(u32)) < 0)
		ILI_ERR("Read otp id error\n");
	if (ili_ice_mode_read(ilits, TDDI_ANA_ID_ADDR, &ilits->chip.ana_id,
				  sizeof(u32)) < 0)
		ILI_ERR("Read ana id error\n");

	ilits->chip.type = (ilits->chip.pid & 0x0000FF00) >> 8;
	ilits->chip.ver = ilits->chip.pid & 0xFF;
	ilits->chip.otp_id &= 0xFF;
	ilits->chip.ana_id &= 0xFF;

	ILI_INFO("CHIP ID = %s\n", ilits->chip.product_id);

	ILI_INFO("ILITEK CHIP found.\n");

	return ret;
}

static int ili_cascade_ic_get_info(struct ilitek_ts_data *ilits,
	bool enter_ice, bool exit_ice, bool mcu, bool reset)
{
	int ret = 0;
	bool needSecondSlaveChipID = false;

	if (enter_ice)
		ilits->ice_mode_ctrl(ilits, ENABLE, mcu, BOTH);

	ili_ic_get_info(ilits);

	ili_spi_ice_mode_read(ilits, TDDI_PID_ADDR, &ilits->chip.slave_pid, sizeof(u32), SLAVE);

	if (((ilits->chip.slave_pid >> 28) & 0xF) == 0xF) {
		needSecondSlaveChipID = true;
		ili_spi_ice_mode_read(ilits,
				TDDI_SECOND_PID_ADDR,
				&ilits->chip.slave_second_pid,
				sizeof(u32),
				SLAVE);
	}

	/* set mspi 0 */
	if (ili_ice_mode_write_by_mode(ilits, MSPI_REG, 0x00, 1, MASTER) < 0)
		ILI_ERR("Failed to write MSPI_REG in ice mode\n");

	if (exit_ice) {
		if (reset)
			ili_cascade_reset_ctrl(ilits, TP_IC_WHOLE_RST_WITHOUT_FLASH, false);
		else
			ilits->ice_mode_ctrl(ilits, DISABLE, mcu, BOTH);
	}

	ilits->chip.slave_id = ilits->chip.slave_pid >> 16;

	/* Compare chip id and chip type.*/
	if (((ilits->chip.pid & 0xFFFFFF00) !=
			(ilits->chip.slave_pid & 0xFFFFFF00)) ||
		(needSecondSlaveChipID &&
			((ilits->chip.second_pid & 0xFFFF) !=
				(ilits->chip.slave_second_pid & 0xFFFF)))) {
		ILI_ERR("slave chip pid different from master\n");
		ret = -EINVAL;
	}

	ILI_INFO("read slave chip pid = 0x%X, chip id = 0x%X\n",
		ilits->chip.slave_pid, ilits->chip.slave_id);
	if (needSecondSlaveChipID)
		ILI_INFO("read slave second chip pid = 0x%X\n",
			ilits->chip.second_pid);

	return ret;
}

static void ili_dev_remove(void *data)
{
	struct ilitek_ts_data *ilits = data;

	if (!ilits)
		return;

	if (ilits->ilitek_pfw) {
		vfree(ilits->ilitek_pfw);
		ilits->ilitek_pfw = NULL;
	}

	if (ilits->ili_upg_wakelock) {
		wakeup_source_unregister(ilits->ili_upg_wakelock);
		ilits->ili_upg_wakelock = NULL;
	}

	ILI_INFO("Remove TP device\n");
}

static int ili_tddi_init(struct ilitek_ts_data *ilits)
{
	int ret = 0, retry = ENTER_ICE_MODE_RETRY_COUNT;

	ILI_INFO("driver version = %s\n", DRIVER_VERSION);

	atomic_set(&ilits->ice_stat, DISABLE);
	atomic_set(&ilits->tp_reset, DISABLE);
	atomic_set(&ilits->spi_slave_write_mcu_on, ENABLE);

	ilits->boot = false;
	ilits->tp_data_format = DATA_FORMAT_DEMO;
	ilits->PenType = POSITION_PEN_TYPE_OFF;
	ilits->md_fw_rq_path = DEF_FW_REQUEST_PATH;

	/* Must do hw reset once in first time for work normally if tp reset is available */
	/* Ensure to fw not running */
	ilits->fast_enter_ice_mode = true;

	if (ili_cascade_reset_ctrl(ilits, ilits->reset, true) < 0)
		ILI_ERR("TP Reset failed during init\n");
	/*
	 * This status of ice enable will be reset until process of fw upgrade runs.
	 * it might cause unknown problems if we disable ice mode without any
	 * codes inside touch ic.
	 */
	do {
		if (ilits->ice_mode_ctrl(ilits, ENABLE, DISABLE, BOTH) < 0)
			ILI_ERR("Failed to enable ice mode during %s\n", __func__);

		ret = ili_ic_dummy_check(ilits);
		if (ret == 0)
			break;

		if (ilits->ice_mode_ctrl(ilits, DISABLE, DISABLE, BOTH) < 0)
			ILI_ERR("Failed to disable ice mode during %s\n", __func__);

		msleep(1000); //Add 1-second retry delay to avoid 4-second WDT conflict

		retry--;
		ILI_INFO("IC dummy check retry = %d\n", retry);
	} while (retry > 0);

	if (retry <= 0) {
		ILI_ERR("Not found ilitek chip\n");
		return -ENODEV;
	}

	if (ili_cascade_ic_get_info(ilits, false, false, false, false) < 0)
		ILI_ERR("SLAVE Chip info is incorrect\n");

	ilits->ili_upg_wakelock = wakeup_source_register(ilits->dev, "ili_upg_wakelock");
	if (!ilits->ili_upg_wakelock)
		ILI_ERR("wakeup source request failed\n");

	ILI_INFO("fw path = %s\n", ilits->md_fw_rq_path);

	return 0;
}

static int ilitek_plat_dev_init(struct ilitek_ts_data *ilits, struct spi_device *spi)
{
	int ret;

	if (!spi)
		return -ENODEV;

	ilits->spi = spi;
	ilits->dev = &spi->dev;

	ilits->spi_tx = devm_kzalloc(ilits->dev, SPI_TX_BUF_SIZE, GFP_KERNEL);
	if (!ilits->spi_tx)
		return -ENOMEM;

	ilits->spi_rx = devm_kzalloc(ilits->dev, SPI_RX_BUF_SIZE, GFP_KERNEL);
	if (!ilits->spi_rx)
		return -ENOMEM;

	ilits->update_buf = devm_kzalloc(ilits->dev, UPDATE_BUF_SIZE, GFP_KERNEL);
	if (!ilits->update_buf)
		return -ENOMEM;

	ilits->wrapper = ili_spi_wrapper;
	ilits->spi_write_then_read = ili_spi_write_then_read_split;
	ilits->ice_mode_ctrl = ili_ice_mode_ctrl_by_mode_spi;
	ilits->ili_fw_upgrade_handler = ili_fw_upgrade_handler_iram;
	ilits->spi_ms_mode = MASTER;
	ilits->skip_sync_cmd = DISABLE;
	ilits->tp_data_format = DATA_FORMAT_DEMO;
	ilits->reset = TP_HW_RST_ONLY;
	ilits->rst_edge_delay = 10;
	ilits->fw_open = REQUEST_FIRMWARE;
	ilits->actual_tp_mode = P5_X_FW_AP_MODE;

	ret = ili_core_spi_setup(ilits, SPI_CLK);
	if (ret < 0)
		return ret;

	ILI_INFO("platform probe\n");

	ret = ili_tddi_init(ilits);
	if (ret < 0) {
		ILI_ERR("ILITEK Driver probe failed\n");
		return -ENODEV;
	}

	ILI_INFO("ILITEK Driver loaded successfully!\n");

	ret = devm_add_action_or_reset(ilits->dev,
			ili_dev_remove,
			ilits);
	if (ret)
		ILI_ERR("Failed to add action for releasing device resources\n");

	return 0;
}

static int spi_hid_of_ilitek_populate_config(struct spi_hid_of_ilitek_config *conf,
				      struct device *dev)
{
	int ret;
	u32 val;

	ret = device_property_read_u32(dev, "input-report-header-address",
									&val);
	if (ret) {
		dev_err(dev, "Input report header address not provided.");
		return -ENODEV;
	}
	conf->property_conf.input_report_header_address = val;

	ret = device_property_read_u32(dev, "input-report-body-address", &val);
	if (ret) {
		dev_err(dev, "Input report body address not provided.");
		return -ENODEV;
	}
	conf->property_conf.input_report_body_address = val;

	ret = device_property_read_u32(dev, "output-report-address", &val);
	if (ret) {
		dev_err(dev, "Output report address not provided.");
		return -ENODEV;
	}
	conf->property_conf.output_report_address = val;

	ret = device_property_read_u32(dev, "read-opcode", &val);
	if (ret) {
		dev_err(dev, "Read opcode not provided.");
		return -ENODEV;
	}
	conf->property_conf.read_opcode = val;

	ret = device_property_read_u32(dev, "write-opcode", &val);
	if (ret) {
		dev_err(dev, "Write opcode not provided.");
		return -ENODEV;
	}
	conf->property_conf.write_opcode = val;

	ret = device_property_read_u32(dev, "post-power-on-delay-ms", &val);
	if (ret) {
		dev_err(dev, "post-power-on-delay-ms not provided, using 10.");
		val = 10;
	}
	conf->post_power_on_delay_ms = val;

	ret = device_property_read_u32(dev, "minimal-reset-delay-ms", &val);
	if (ret) {
		dev_err(dev, "minimal-reset-delay-ms not provided, using 100.");
		val = 100;
	}
	conf->minimal_reset_delay_ms = val;

	/* FIXME: not reading hid-over-spi-flags, multi-SPI not supported */

	conf->supply = devm_regulator_get_optional(dev, "vdd");
	if (IS_ERR(conf->supply)) {
		if (PTR_ERR(conf->supply) == -ENODEV) {
			/* No regulator found; assume the power supply is always on. */
			conf->supply = NULL;
			conf->supply_enabled = true;
			dev_info(dev, "No vdd regulator, assume always powered.\n");
		} else {
			dev_err(dev, "Failed to get regulator: %ld\n",
					PTR_ERR(conf->supply));
			return PTR_ERR(conf->supply);
		}
	} else {
		conf->supply_enabled = false;
	}

	conf->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(conf->reset_gpio)) {
		dev_err(dev, "%s: error getting reset GPIO.", __func__);
		return PTR_ERR(conf->reset_gpio);
	}

	return 0;
}

static int spi_hid_of_ilitek_power_down(struct spihid_ops *ops)
{
	struct spi_hid_of_ilitek_config *conf = container_of(ops,
						      struct spi_hid_of_ilitek_config,
						      ops);
	int ret;

	if (!conf->supply_enabled)
		return 0;

	if (conf->supply) {
		ret = regulator_disable(conf->supply);
		if (ret == 0)
			conf->supply_enabled = false;
		return ret;
	}
	return 0;
}

static int spi_hid_of_ilitek_power_up(struct spihid_ops *ops)
{
	struct spi_hid_of_ilitek_config *conf = container_of(ops,
						      struct spi_hid_of_ilitek_config,
						      ops);
	int ret;

	if (conf->supply_enabled)
		return 0;

	ret = regulator_enable(conf->supply);

	if (ret == 0)
		conf->supply_enabled = true;

	usleep_range(1000 * conf->post_power_on_delay_ms,
			1000 * (conf->post_power_on_delay_ms + 1));

	return ret;
}

static int ilitek_device_reset_request(struct spihid_ops *ops)
{
	struct spi_hid_of_ilitek_config *conf =
					container_of(ops, struct spi_hid_of_ilitek_config, ops);
	struct ilitek_ts_data *ilits = &conf->ilits;
	struct device *dev = &ilits->spi->dev;
	struct spi_transfer transfer;
	struct spi_message message;
	u8 buf[8] = { 0 };
	int ret = 0;

	buf[0] = (conf->property_conf.write_opcode);
	put_unaligned_be24(conf->property_conf.output_report_address, &buf[1]);
	buf[4] = 0xFF;

	memset(&transfer, 0, sizeof(transfer));
	transfer.tx_buf = buf;
	transfer.len = sizeof(buf);

	spi_message_init_with_transfers(&message, &transfer, 1);

	ret = spi_sync(ilits->spi, &message);
	if (ret)
		dev_err(dev, "%s: failed to transfer\n", __func__);

	return ret;
}

static int spi_hid_of_ilitek_assert_reset(struct spihid_ops *ops)
{
	struct spi_hid_of_ilitek_config *conf =
			container_of(ops, struct spi_hid_of_ilitek_config, ops);

	gpiod_set_value(conf->reset_gpio, 0);
	return 0;
}

static int spi_hid_of_ilitek_deassert_reset(struct spihid_ops *ops)
{
	struct spi_hid_of_ilitek_config *conf =
			container_of(ops, struct spi_hid_of_ilitek_config, ops);
	struct ilitek_ts_data *ilits = &conf->ilits;
	int ret = 0;

	ilits->actual_tp_mode = P5_X_FW_AP_MODE;

	if (ilits->ili_fw_upgrade_handler(ilits, NULL) < 0)
		ILI_ERR("Upgrade firmware fail");

	ret = ilitek_device_reset_request(ops);
	if (ret) {
		ILI_ERR("Call ilitek_device_reset_request fail\n");
		return ret;
	}

	return 0;
}

static int spi_hid_of_ilitek_custom_init(struct spihid_ops *ops)
{
	int ret;
	struct spi_hid_of_ilitek_config *conf = container_of(ops,
							struct spi_hid_of_ilitek_config,
							ops);
	struct ilitek_ts_data *ilits = &conf->ilits;

	ret = ilitek_plat_dev_init(ilits, ilits->spi);
	if (ret < 0) {
		ILI_ERR("Ilitek spi plat probe error, remove registered resources\n");
		return ret;
	}

	return 0;
}

static void spi_hid_of_ilitek_sleep_minimal_reset_delay(struct spihid_ops *ops)
{
	struct spi_hid_of_ilitek_config *conf = container_of(ops,
						      struct spi_hid_of_ilitek_config,
						      ops);

	usleep_range(1000 * conf->minimal_reset_delay_ms,
			1000 * (conf->minimal_reset_delay_ms + 1));
}

static int spi_hid_of_ilitek_probe(struct spi_device *spi)
{
	struct spi_hid_of_ilitek_config *conf;
	struct device *dev = &spi->dev;
	u32 quirks = 0;
	int ret;

	conf = devm_kzalloc(dev, sizeof(*conf), GFP_KERNEL);
	if (!conf)
		return -ENOMEM;

	conf->ilits.spi = spi;

	conf->ops.power_up = spi_hid_of_ilitek_power_up;
	conf->ops.power_down = spi_hid_of_ilitek_power_down;
	conf->ops.assert_reset = spi_hid_of_ilitek_assert_reset;
	conf->ops.deassert_reset = spi_hid_of_ilitek_deassert_reset;
	conf->ops.sleep_minimal_reset_delay =
		spi_hid_of_ilitek_sleep_minimal_reset_delay;
	conf->ops.custom_init = spi_hid_of_ilitek_custom_init;

	ret = spi_hid_of_ilitek_populate_config(conf, dev);
	if (ret) {
		dev_err(dev, "%s: unable to populate config data.\n", __func__);
		return ret;
	}

	quirks |= SPI_HID_QUIRK_TRANSFER_DELAY;

	ret = spi_hid_core_probe(spi, &conf->ops, &conf->property_conf, quirks);
	if (ret < 0) {
		ILI_ERR("HID SPI platform probe failed\n");
		return ret;
	}

	return 0;
}

static const struct of_device_id ilitek_spi_hid_of_match[] = {
	{ .compatible = "ilitek,ili79900a" },
	{ },
};
MODULE_DEVICE_TABLE(of, ilitek_spi_hid_of_match);

static struct spi_driver ilitek_spi_hid_ts_driver = {
	.driver = {
		.name	= "spi_hid_of_ilitek",
		.owner	= THIS_MODULE,
		.pm	= &spi_hid_core_pm,
		.of_match_table = of_match_ptr(ilitek_spi_hid_of_match),
		.probe_type = PROBE_PREFER_ASYNCHRONOUS,
	},
	.probe		= spi_hid_of_ilitek_probe,
	.remove		= spi_hid_core_remove,
};

module_spi_driver(ilitek_spi_hid_ts_driver);

MODULE_AUTHOR("Ilitek Inc.");
MODULE_DESCRIPTION("Ilitek spi-hid touchscreen driver");
MODULE_LICENSE("GPL");
