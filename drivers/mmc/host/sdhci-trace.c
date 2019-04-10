// SPDX-License-Identifier: GPL-2.0
// Copyright 2019 Google LLC.

#include <linux/trace_events.h>
#include "sdhci.h"

#define SDHCI_REGS \
	{SDHCI_DMA_ADDRESS, "DMA_ADDRESS"}, \
	{SDHCI_BLOCK_SIZE, "BLOCK_SIZE"}, \
	{SDHCI_ARGUMENT, "ARGUMENT"}, \
	{SDHCI_TRANSFER_MODE, "TRANSFER_MODE"}, \
	{SDHCI_RESPONSE, "RESP10"}, \
	{SDHCI_RESPONSE + 4, "RESP32"}, \
	{SDHCI_RESPONSE + 8, "RESP54"}, \
	{SDHCI_RESPONSE + 12, "RESP76"}, \
	{SDHCI_BUFFER, "BUFFER"}, \
	{SDHCI_PRESENT_STATE, "PRESENT_STATE"}, \
	{SDHCI_HOST_CONTROL, "HOST_CONTROL"}, \
	{SDHCI_CLOCK_CONTROL, "CLOCK_CONTROL"}, \
	{SDHCI_INT_STATUS, "INT_STATUS"}, \
	{SDHCI_INT_ENABLE, "INT_ENABLE"}, \
	{SDHCI_SIGNAL_ENABLE, "SIGNAL_ENABLE"}, \
	{SDHCI_AUTO_CMD_STATUS, "AUTO_CMD12/ERR"}, \
	{SDHCI_CAPABILITIES, "CAPABILITIES"}, \
	{SDHCI_CAPABILITIES_1, "CAPABILITIES_1"}, \
	{SDHCI_MAX_CURRENT, "MAX_CURRENT"}, \
	{SDHCI_SET_ACMD12_ERROR, "SET_ACMD12_ERROR"}, \
	{SDHCI_ADMA_ERROR, "ADMA_ERROR"}, \
	{SDHCI_ADMA_ADDRESS, "ADMA_ADDRESS"}, \
	{SDHCI_ADMA_ADDRESS_HI, "ADMA_ADDRESS_HI"}, \
	{SDHCI_SLOT_INT_STATUS, "SLOT_INT_STATUS"}, \
	{ -1, NULL }

static const struct trace_print_flags int_flags[] = {
	{SDHCI_INT_RESPONSE, "RESPONSE"},
	{SDHCI_INT_DATA_END, "DATA_END"},
	{SDHCI_INT_BLK_GAP, "BLK_GAP"},
	{SDHCI_INT_DMA_END, "DMA_END"},
	{SDHCI_INT_SPACE_AVAIL, "SPACE_AVAIL"},
	{SDHCI_INT_DATA_AVAIL, "DATA_AVAIL"},
	{SDHCI_INT_CARD_INSERT, "CARD_INSERT"},
	{SDHCI_INT_CARD_REMOVE, "CARD_REMOVE"},
	{SDHCI_INT_CARD_INT, "CARD_INT"},
	{SDHCI_INT_RETUNE, "RETUNE"},
	{SDHCI_INT_CQE, "CQE"},
	{SDHCI_INT_ERROR, "ERROR"},
	{SDHCI_INT_TIMEOUT, "TIMEOUT"},
	{SDHCI_INT_CRC, "CRC"},
	{SDHCI_INT_END_BIT, "END_BIT"},
	{SDHCI_INT_INDEX, "INDEX"},
	{SDHCI_INT_DATA_TIMEOUT, "DATA_TIMEOUT"},
	{SDHCI_INT_DATA_CRC, "DATA_CRC"},
	{SDHCI_INT_DATA_END_BIT, "DATA_END_BIT"},
	{SDHCI_INT_BUS_POWER, "BUS_POWER"},
	{SDHCI_INT_AUTO_CMD_ERR, "AUTO_CMD_ERR"},
	{SDHCI_INT_ADMA_ERROR, "ADMA_ERROR"},
	{ -1, NULL }
};

static const struct trace_print_flags present_state_flags[] = {
	{SDHCI_CMD_INHIBIT, "CMD_INHIBIT"},
	{SDHCI_DATA_INHIBIT, "DATA_INHIBIT"},
	{BIT(2), "DAT_LINE_ACTIVE"},
	{SDHCI_DOING_WRITE, "DOING_WRITE"},
	{SDHCI_DOING_READ, "DOING_READ"},
	{SDHCI_SPACE_AVAILABLE, "SPACE_AVAILABLE"},
	{SDHCI_DATA_AVAILABLE, "DATA_AVAILABLE"},
	{SDHCI_CARD_PRESENT, "CARD_PRESENT"},
	{BIT(17), "CARD_STABLE"},
	{BIT(18), "CD_HIGH"},
	{SDHCI_WRITE_PROTECT, "WRITE_PROTECT"},
	{BIT(20), "DATA0"},
	{BIT(21), "DATA1"},
	{BIT(22), "DATA2"},
	{BIT(23), "DATA3"},
	{SDHCI_CMD_LVL, "CMD_LVL"},
	{ -1, NULL }
};

static const struct trace_print_field block_cnt_reg[] = {
	{
		.mask = 0xFFF,
		.name = "BLOCK_SIZE"
	},
	{
		.mask = 7 << 12,
		.name = "DMA_BUF_BOUNDARY",
		.symbols = (const struct trace_print_flags[]) {
			{0, "4K"},
			{1, "8K"},
			{2, "16K"},
			{3, "32K"},
			{4, "64K"},
			{5, "128K"},
			{6, "256K"},
			{7, "512K"},
			{}
		}
	},
	{
		.mask = 0xFFFF << 16,
		.name = "BLOCK_CNT"
	},
	{}
};

static const struct trace_print_field host_control_reg[] = {
	{
		.mask = SDHCI_CTRL_LED,
		.name = "LED",
		.symbols = (const struct trace_print_flags[]) {
			{0, "OFF"},
			{1, "ON"},
			{}
		}
	}, {
		.mask = SDHCI_CTRL_4BITBUS,
		.name = "TX_WIDTH",
		.symbols = (const struct trace_print_flags[]) {
			{0, "1-BIT"},
			{1, "4-BIT"},
			{}
		}
	}, {
		.mask = SDHCI_CTRL_HISPD,
		.name = "HIGH_SPEED"
	}, {
		.mask = SDHCI_CTRL_DMA_MASK,
		.name = "DMA",
		.symbols = (const struct trace_print_flags[]) {
			{0, "SDMA"},
			{1, "ADMA-32"},
			{2, "ADMA2-32"},
			{3, "ADMA2-64"},
			{}
		}
	}, {
		.mask = SDHCI_CTRL_8BITBUS,
		.name = "MMC_WIDTH",
		.symbols = (const struct trace_print_flags[]) {
			{0, "DAT_WIDTH"},
			{1, "8-BIT"},
			{}
		}
	},
	{SDHCI_CTRL_CDTEST_INS, "CDTEST_INS"},
	{SDHCI_CTRL_CDTEST_EN, "CDTEST_EN"},
	{BIT(8), "BUS_POWER"},
	{
		.mask = 0x7 << 9,
		.name = "BUS_VOLTAGE",
		.symbols = (const struct trace_print_flags[]) {
			{0x00, "0.0V"},
			{0x05, "1.8V"},
			{0x06, "3.0V"},
			{0x07, "3.3V"},
			{}
		}
	},
	{BIT(16), "BLOCK_GAP_STOP"},
	{BIT(17), "CONT_REQ"},
	{BIT(18), "READ_WAIT_EN"},
	{BIT(19), "BLOCK_GAP_INT_EN"},
	{BIT(24), "INT_WAKE_EN"},
	{BIT(25), "INS_WAKE_EN"},
	{BIT(26), "REM_WAKE_EN"},
	{},
};

static const struct trace_print_field transfer_mode_reg[] = {
	{SDHCI_TRNS_DMA, "DMA_EN"},
	{SDHCI_TRNS_BLK_CNT_EN, "BLK_CNT_EN"},
	{
		.mask = 0xC,
		.name = "AUTO_CMD",
		.symbols = (const struct trace_print_flags[]) {
			{0, "DISABLED"},
			{1, "12"},
			{2, "23"},
			{3, "RESERVED"},
			{}
		}
	}, {
		.mask = SDHCI_TRNS_READ,
		.name = "DATA_DIR",
		.symbols = (const struct trace_print_flags[]) {
			{0, "WRITE"},
			{1, "READ"},
			{}
		}
	},
	{SDHCI_TRNS_MULTI, "MULTI_BLK"},
	{
		.mask = 0x3 << 16,
		.name = "RESP_TYPE",
		.symbols = (const struct trace_print_flags[]) {
			{0, "NONE"},
			{1, "136-BITS"},
			{2, "48-BITS"},
			{3, "48-BITS W/ BUSY"},
			{}
		}
	},
	{BIT(19), "CRC_CHECK_EN"},
	{BIT(20), "CMD_IDX_CHECK_EN"},
	{BIT(21), "DATA_PRESENT"},
	{
		.mask = 0x3 << 22,
		.name = "CMD_TYPE",
		.symbols = (const struct trace_print_flags[]) {
			{0, "NORMAL"},
			{1, "SUSPEND CMD52"},
			{2, "RESUME CMD52"},
			{3, "ABORT"},
			{}
		}
	},
	{0x3f << 24, "CMD"},
	{},
};

static const struct trace_print_field clk_control_reg[] = {
	{BIT(0), "SYSCLK_EN"},
	{BIT(1), "SYSCLK_STABLE"},
	{BIT(2), "SDCLK_EN"},
	{BIT(5), "PRG_CLK_MODE"},
	{0xc0, "SD_CLK_DIV[9:8]"},
	{0xFF00, "SD_CLK_DIV"},
	{0xF0000, "DATA_TIMEOUT_CNT"},
	{BIT(24), "SOFT_RESET_ALL"},
	{BIT(25), "SOFT_RESET_CMD"},
	{BIT(26), "SOFT_RESET_DAT"},
	{}
};

static const struct trace_print_field acmd_err_flags[] = {
	{BIT(0), "EXEC_ERROR"},
	{BIT(1), "TIMEOUT_ERROR"},
	{BIT(2), "CRC_ERROR"},
	{BIT(3), "END_BIT_ERROR"},
	{BIT(4), "INDEX_ERROR"},
	{BIT(7), "CMD_ERROR"},
	{
		.mask = 7 << 16,
		.name = "UHS_MODE",
		.symbols = (const struct trace_print_flags[]) {
			{0, "SDR12"},
			{1, "SDR25"},
			{2, "SDR50"},
			{3, "SDR104"},
			{4, "DDR50"},
			{5, "HS400"}, /* Non-Standard */
			{}
		}
	},
	{
		.mask = 1 << 19,
		.name = "SIGNAL_VOLATAGE",
		.symbols = (const struct trace_print_flags[]) {
			{0, "3.3V"},
			{1, "1.8V"},
			{}
		}
	},
	{
		.mask = 3 << 20,
		.name = "DRIVE_STRENGTH",
		.symbols = (const struct trace_print_flags[]) {
			{0, "B"},
			{1, "A"},
			{2, "C"},
			{3, "D"},
			{}
		}
	},
	{BIT(22), "TUNING"},
	{BIT(23), "SAMPLE_CLK"},
	{BIT(30), "ASYNC_INT_EN"},
	{BIT(31), "AUTO_PRESENT_VAL"},
	{}
};

/**
 * sdhci_decode_register() - Decodes a SDHCI register
 *
 * @reg: Register offset that was accessed
 * @val: Value written to the register
 * @mask: Mask containing the number of bits written to the register. e.g.,
 *        byte = 0xFF, word = 0xFFFF, long = 0xFFFFFFFF.
 */
static const char *sdhci_decode_register(struct trace_seq *p, u32 reg, u32 val,
					 u32 mask)
{
	u32 aligned = reg & ~3UL;
	int shift = (reg - aligned) * 8;

	val <<= shift;
	mask <<= shift;

	switch (aligned) {
	case SDHCI_BLOCK_SIZE:
		return trace_print_register(p, block_cnt_reg, val, mask);
	case SDHCI_INT_STATUS:
	case SDHCI_INT_ENABLE:
	case SDHCI_SIGNAL_ENABLE:
		return trace_print_flags_seq(p, " | ", val, int_flags);
	case SDHCI_PRESENT_STATE:
		return trace_print_flags_seq(p, " | ", val,
					     present_state_flags);
	case SDHCI_HOST_CONTROL:
		return trace_print_register(p, host_control_reg, val, mask);
	case SDHCI_TRANSFER_MODE:
		return trace_print_register(p, transfer_mode_reg, val, mask);
	case SDHCI_CLOCK_CONTROL:
		return trace_print_register(p, clk_control_reg, val, mask);
	case SDHCI_AUTO_CMD_STATUS:
		return trace_print_register(p, acmd_err_flags, val, mask);
	default:
		return "";
	}
}

#define CREATE_TRACE_POINTS
#include "sdhci-trace.h"
