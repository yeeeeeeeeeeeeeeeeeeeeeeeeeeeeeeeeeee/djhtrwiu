/*
 * Copyright (c) 2025 Amazon.com,  Inc. or its affiliates.  All rights reserved.
 * PROPRIETARY/CONFIDENTIAL.  USE IS SUBJECT TO LICENSE TERMS.
 */

#ifndef SPI_HID_CORE_H
#define SPI_HID_CORE_H

#include <linux/completion.h>
#include <linux/kernel.h>
#include <linux/spi/spi.h>
#include <linux/spinlock.h>
#include <linux/types.h>

#define RID_PEN		8
#define FINGER_FORMAT       0x09, 0x22,\
                            0xa1, 0x02,\
                            0x05, 0x01,\
                            0x09, 0x30,\
                            0x15, 0x00,\
                            0x26, ( 1608 & 0xFF ), ( ( 1608 >> 8 ) & 0xFF ),\
                            0x35, 0x00,\
                            0x46, ( ( 16347 / 10 ) & 0xFF ), ( ( ( 16347 / 10) >> 8 ) & 0xFF ),\
                            0x65, 0x11,\
                            0x55, 0x0e,\
                            0x75, 0x10,\
                            0x95, 0x01,\
                            0x81, 0x02,\
                            0x09, 0x31,\
                            0x26, ( 2560 & 0xFF ), ( ( 2560 >> 8 ) & 0xFF ),\
                            0x46, ( ( 26026 / 10 ) & 0xFF ), ( ( ( 26026 / 10) >> 8 ) & 0xFF ),\
                            0x81, 0x02,\
                            0x05, 0x0d,\
                            0x09, 0x30,\
                            0x26, 0xFF, 0x00,\
                            0x75, 0x08,\
                            0x81, 0x02,\
                            0x09, 0x42,\
                            0x75, 0x01,\
                            0x15, 0x00,\
                            0x25, 0x01,\
                            0x81, 0x02,\
                            0x09, 0x51,\
                            0x25, 0x0f,\
                            0x75, 0x04,\
                            0x81, 0x02,\
                            0x09, 0x47,\
                            0x25, 0x03,\
                            0x75, 0x02,\
                            0x81, 0x02,\
                            0x75, 0x01,\
                            0x81, 0x03,\
                            0x09, 0x48,\
                            0x26, 0xFF, 0x00,\
                            0x75, 0x08,\
                            0x95, 0x01,\
                            0x81, 0x02,\
                            0x09, 0x49,\
                            0x81, 0x02,\
                            0xc0

/* Protocol constants */
#define SPI_HID_READ_APPROVAL_CONSTANT 0xff
#define SPI_HID_INPUT_HEADER_SYNC_BYTE 0x5a
#define SPI_HID_INPUT_HEADER_VERSION 0x03
#define SPI_HID_SUPPORTED_VERSION 0x0300

/* Protocol message size constants */
#define SPI_HID_READ_APPROVAL_LEN 5
#define SPI_HID_INPUT_HEADER_LEN 4
#define SPI_HID_INPUT_BODY_LEN 4
#define SPI_HID_OUTPUT_HEADER_LEN 8
#define SPI_HID_DEVICE_DESCRIPTOR_LENGTH 24
#define SPI_CONTENT_LENGTH_IDX 3
#define SPI_HID_CONTENT_ID_OFFSET 3
#define SPI_HID_CONTENT_ID_SIZE 1

/* Protocol message type constants */
#define SPI_HID_INPUT_REPORT_TYPE_DATA 0x01
#define SPI_HID_INPUT_REPORT_TYPE_RESET_RESP 0x03
#define SPI_HID_INPUT_REPORT_TYPE_COMMAND_RESP 0x04
#define SPI_HID_INPUT_REPORT_TYPE_GET_FEATURE_RESP 0x05
#define SPI_HID_INPUT_REPORT_TYPE_DEVICE_DESC 0x07
#define SPI_HID_INPUT_REPORT_TYPE_REPORT_DESC 0x08
#define SPI_HID_INPUT_REPORT_TYPE_SET_FEATURE_RESP 0x09
#define SPI_HID_INPUT_REPORT_TYPE_SET_OUTPUT_REPORT_RESP 0x0a
#define SPI_HID_INPUT_REPORT_TYPE_GET_INPUT_REPORT_RESP 0x0b

#define SPI_HID_OUTPUT_REPORT_TYPE_DEVICE_DESC_REQUEST 0x01
#define SPI_HID_OUTPUT_REPORT_TYPE_REPORT_DESC_REQUEST 0x02
#define SPI_HID_OUTPUT_REPORT_TYPE_HID_SET_FEATURE 0x03
#define SPI_HID_OUTPUT_REPORT_TYPE_HID_GET_FEATURE 0x04
#define SPI_HID_OUTPUT_REPORT_TYPE_HID_OUTPUT_REPORT 0x05
#define SPI_HID_OUTPUT_REPORT_TYPE_INPUT_REPORT_REQUEST 0x06
#define SPI_HID_OUTPUT_REPORT_TYPE_COMMAND 0x07
#define SPI_HID_OUTPUT_REPORT_TYPE_RESET 0xff

#define SPI_HID_OUTPUT_REPORT_CONTENT_ID_DESC_REQUEST 0x00
#define SPI_HID_OUTPUT_REPORT_CONTENT_ID_RESET 0x00

/* Power mode constants */
#define SPI_HID_POWER_MODE_ON 0x01
#define SPI_HID_POWER_MODE_SLEEP 0x02
#define SPI_HID_POWER_MODE_OFF 0x03
#define SPI_HID_POWER_MODE_WAKING_SLEEP 0x04

#ifndef SPI_HID_OF_H
#define SPI_HID_OF_H

/* panel id */
#define INVALID_PANEL_ID -1

/* Config structure is filled with data from Device Tree */
struct spi_hid_of_config {
	u32 input_report_header_address;
	u32 input_report_body_address;
	u32 output_report_address;
	u8 read_opcode;
	u8 write_opcode;
	u32 post_power_on_delay_ms;
	u32 minimal_reset_delay_ms;
	struct gpio_desc *reset_gpio;
	struct regulator *supply;
};

int spi_hid_of_populate_config(struct spi_hid_of_config *conf,
				struct device *dev);
void spi_hid_of_sleep_minimal_reset_delay(struct spi_hid_of_config *conf);
#endif

/* Raw input buffer with data from the bus */
struct spi_hid_input_buf {
	u8 header[SPI_HID_INPUT_HEADER_LEN];
	u8 body[SPI_HID_INPUT_BODY_LEN];
	u8 content[10 * 1024];
};

/* Processed data from  input report header */
struct spi_hid_input_header {
	u8 version;
	u16 report_length;
	u8 last_fragment_flag;
	u8 sync_const;
};

/* Processed data from input report body, excluding the content */
struct spi_hid_input_body {
	u8 report_type;
	u16 content_length;
	u8 content_id;
};

/* Processed data from an input report */
struct spi_hid_input_report {
	u8 report_type;
	u16 content_length;
	u8 content_id;
	u8 *content;
};

/* Raw output report buffer to be put on the bus */
struct spi_hid_output_buf {
	u8 header[SPI_HID_OUTPUT_HEADER_LEN];
	u8 content[SZ_8K];
};

/* Data necessary to send an output report */
struct spi_hid_output_report {
	u8 report_type;
	u16 content_length;
	u8 content_id;
	u8 *content;
};

/* Raw content in device descriptor */
struct spi_hid_device_desc_raw {
	__le16 wDeviceDescLength;
	__le16 bcdVersion;
	__le16 wReportDescLength;
	__le16 wMaxInputLength;
	__le16 wMaxOutputLength;
	__le16 wMaxFragmentLength;
	__le16 wVendorID;
	__le16 wProductID;
	__le16 wVersionID;
	__le16 wFlags;
	u8 reserved[4];
} __packed;

/* Processed data from a device descriptor */
struct spi_hid_device_descriptor {
	u16 hid_version;
	u16 report_descriptor_length;
	u16 max_input_length;
	u16 max_output_length;
	u16 max_fragment_length;
	u16 vendor_id;
	u16 product_id;
	u16 version_id;
	u8 no_output_report_ack;
};

/* Driver context */
struct spi_hid {
	struct spi_device	*spi;
	struct hid_device	*hid;

	struct spi_transfer	input_transfer[2];
	struct spi_transfer	output_transfer;
	struct spi_message	input_message;
	struct spi_message	output_message;

	struct spi_hid_of_config conf;
	struct spi_hid_device_descriptor desc;
	struct spi_hid_output_buf output;
	struct spi_hid_input_buf input;
	struct spi_hid_input_buf response;

	u32 input_transfer_pending;

	u8 power_state;

	u8 attempts;

	/*
	 * ready flag indicates that the FW is ready to accept commands and
	 * requests. The FW becomes ready after sending the report descriptor.
	 */
	bool ready;
	/*
	 * refresh_in_progress is set to true while the refresh_device worker
	 * thread is destroying and recreating the hidraw device. When this flag
	 * is set to true, the ll_close and ll_open functions will not cause
	 * power state changes.
	 */
	bool refresh_in_progress;

	bool irq_enabled;

	struct work_struct reset_response_work;
	struct work_struct create_device_work;
	struct work_struct refresh_device_work;

	struct mutex output_lock;
	struct mutex power_lock;
	struct completion output_done;
	struct completion ready_done;

	u8 read_approval_header[SPI_HID_READ_APPROVAL_LEN];
	u8 read_approval_body[SPI_HID_READ_APPROVAL_LEN];

	u32 report_descriptor_crc32;

	u32 regulator_error_count;
	int regulator_last_error;
	u32 bus_error_count;
	int bus_last_error;
	u32 dir_count;
};

int spi_hid_device_reset_request(struct spi_hid *shid);
#if IS_ENABLED(CONFIG_DRM_PANEL_AMAZON)
extern unsigned int get_panel_id(void);
#endif
#endif
