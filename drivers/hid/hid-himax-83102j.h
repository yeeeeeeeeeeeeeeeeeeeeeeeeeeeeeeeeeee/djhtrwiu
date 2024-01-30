/* SPDX-License-Identifier: GPL-2.0 */

#ifndef __HID_HIMAX_83102J_H__
#define __HID_HIMAX_83102J_H__

#include <linux/slab.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/delay.h>
#include <linux/regulator/consumer.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/acpi.h>
#include <linux/spi/spi.h>
#include <linux/hid.h>
#include <linux/sizes.h>
#include <linux/fs.h>
#include <linux/gpio.h>
#include <linux/types.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/proc_fs.h>
#include <linux/version.h>
#include <linux/firmware.h>
#include <linux/stddef.h>
#include <linux/power_supply.h>
#include <drm/drm_panel.h>

#define HIMAX_BUS_RETRY_TIMES 3
// SPI bus read/write max length
#define HIMAX_BUS_RW_MAX_LEN 0x20006
// SPI bus read header length
#define HIMAX_BUS_R_HLEN 3
// SPI bus read data length, must be multiple of 4 and smaller than BUS_RW_MAX_LEN - BUS_R_HLEN
#define HIMAX_BUS_R_DLEN \
	((HIMAX_BUS_RW_MAX_LEN - HIMAX_BUS_R_HLEN) -\
	((HIMAX_BUS_RW_MAX_LEN - HIMAX_BUS_R_HLEN) % 4))
// SPI bus write header length
#define HIMAX_BUS_W_HLEN 2
// SPI bus write data length, must be multiple of 4 and smaller than BUS_RW_MAX_LEN - BUS_W_HLEN
#define HIMAX_BUS_W_DLEN \
	((HIMAX_BUS_RW_MAX_LEN - HIMAX_BUS_W_HLEN) -\
	((HIMAX_BUS_RW_MAX_LEN - HIMAX_BUS_W_HLEN) % 4))
#define HIMAX_DELAY_BOOT_UPDATE			(2000)
#define HIMAX_HID_REG_SZ_MAX					(1 + 4 + 1 + 4 + 256)

enum HID_ID_FUNCT {
	ID_CONTACT_COUNT = 0x03,
	ID_CFG = 0x05,
	ID_REG_RW = 0x06,
	ID_FW_UPDATE = 0x0A,
	ID_FW_UPDATE_HANDSHAKING = 0x0B,
	ID_INPUT_RD_DE = 0x31,
	ID_WINDOWS_BLOB_VALID = 0x44,
};

enum HID_FW_UPDATE_STATUS_CODE {
	FWUP_ERROR_NO_ERROR = 0x77,
	FWUP_ERROR_NO_MAIN = 0xC2,
	FWUP_ERROR_BL_COMPLETE = 0xB1,
	FWUP_ERROR_BL = 0xB2,
	FWUP_ERROR_FLASH_PROGRAMMING = 0xB5,
};

enum hid_reg_action {
	REG_READ = 0,
	REG_WRITE = 1
};

enum hid_reg_types {
	REG_TYPE_EXT_AHB,
	REG_TYPE_EXT_SRAM,
	REG_TYPE_EXT_TYPE = 0xFFFFFFFF
};

enum hid_load_user_fw_status {
	LOAD_FIRMWARE_ONGOING = 1,
	LOAD_FIRMWARE_DONE,
};

union host_ext_rd_t;
union heatmap_rd_t;

#define HIMAX_HID_FW_UPDATE_BL_CMD    (0x77)
#define HIMAX_HID_FW_UPDATE_MAIN_CMD  (0x55)

#define HIMAX_BOOT_UPGRADE_FWNAME "himax_i2chid"

#define HIMAX_REG_DATA_LEN			4
#define HIMAX_REG_ADDR_LEN			4
#define HIMAX_MAX_TRANS_SZ			128
#define HIMAX_MAX_RETRY_TIMES			5

#define HIMAX_HX83102J_STACK_SIZE			128
#define HIMAX_HX83102J_PAGE_SIZE			128
#define HIMAX_HX83102J_FW_ADDR_RAW_OUT_SEL 0x100072EC
#define HIMAX_HX83102J_IC_ADR_TCON_RST     0x80020004
#define HIMAX_HX83102J_FLASH_SIZE        261120UL
#define HIMAX_HX83102J_IC_ADDR_HW_CRC 0x80010000
#define HIMAX_HX83102J_DATA_HW_CRC 0x0000ECCE
#define HIMAX_HX83102J_SAFE_MODE_PASSWORD			0x9527
#define HIMAX_HX83102J_ICID_ADDR					0x900000D0
#define HIMAX_HX83102J_ICID_DATA					0x83102900
#define HIMAX_HX83102J_MAX_RX_NUM			48
#define HIMAX_HX83102J_MAX_TX_NUM			32

#define HIMAX_IC_ADR_AHB_ADDR_BYTE_0           0x00
#define HIMAX_IC_ADR_AHB_RDATA_BYTE_0          0x08
#define HIMAX_IC_ADR_AHB_ACCESS_DIRECTION      0x0c
#define HIMAX_IC_ADR_CONTI                     0x13
#define HIMAX_IC_ADR_INCR4                     0x0D
#define HIMAX_IC_ADR_I2C_PSW_LB                0x31
#define HIMAX_IC_CMD_AHB_ACCESS_DIRECTION_READ 0x00
#define HIMAX_IC_CMD_CONTI                     0x31
#define HIMAX_IC_CMD_INCR4                     0x10
#define HIMAX_IC_ADR_CS_CENTRAL_STATE          0x900000A8

#define HIMAX_FW_ADDR_CTRL_FW                     0x9000005c
#define HIMAX_FW_ADDR_FLAG_RESET_EVENT            0x900000e4
#define HIMAX_FW_USB_DETECT_ADDR                  0x10007F38
#define HIMAX_FW_DATA_SAFE_MODE_RELEASE_PW_RESET  0x00000000
#define HIMAX_FW_FUNC_HANDSHAKING_PWD             0xA55AA55A
#define HIMAX_FW_ADDR_RAW_OUT_SEL                 0x800204b4
#define HIMAX_FW_ADDR_RELOAD_STATUS               0x80050000
#define HIMAX_FW_ADDR_RELOAD_CRC32_RESULT         0x80050018
#define HIMAX_FW_ADDR_RELOAD_ADDR_FROM            0x80050020
#define HIMAX_FW_ADDR_RELOAD_ADDR_CMD_BEAT        0x80050028
#define HIMAX_FW_DATA_CLEAR                       0x00000000
#define HIMAX_FW_DATA_FW_STOP                     0x000000A5
#define HIMAX_FW_ADDR_SET_FRAME_ADDR              0x10007294
#define HIMAX_FW_ADDR_SORTING_MODE_EN             0x10007f04
#define HIMAX_FW_ADDR_FW_VER_ADDR                 0x10007004
#define HIMAX_FW_ADDR_FW_CFG_ADDR                 0x10007084
#define HIMAX_FW_ADDR_FW_VENDOR_ADDR              0x10007000
#define HIMAX_FW_ADDR_CUS_INFO                    0x10007008
#define HIMAX_FW_ADDR_PROJ_INFO                   0x10007014
#define HIMAX_FW_ADDR_FW_DBG_MSG_ADDR             0x10007f40
#define HIMAX_FW_ADDR_CHK_FW_STATUS               0x900000a8
#define HIMAX_FW_ADDR_CHK_DD_STATUS               0x900000E8
#define HIMAX_FW_ADDR_AP_NOTIFY_FW_SUS            0x10007FD0
#define HIMAX_FW_DATA_AP_NOTIFY_FW_SUS_EN         0xA55AA55A
#define HIMAX_FW_DATA_AP_NOTIFY_FW_SUS_DIS        0x00000000
#define HIMAX_FW_ADDR_EVENT_ADDR                  0x30

#define HIMAX_FLASH_ADDR_CTRL_BASE           0x80000000
#define HIMAX_FLASH_ADDR_SPI200_DATA         (HIMAX_FLASH_ADDR_CTRL_BASE + 0x2c)

#define HIMAX_SRAM_ADR_MKEY         0x100070E8
#define HIMAX_DRIVER_ADDR_FW_DEFINE_FLASH_RELOAD              0x10007f00
#define HIMAX_DRIVER_ADDR_FW_DEFINE_2ND_FLASH_RELOAD          0x100072c0
#define HIMAX_DRIVER_ADDR_FW_DEFINE_INT_IS_EDGE               0x10007088
#define HIMAX_DRIVER_ADDR_FW_DEFINE_RXNUM_TXNUM               0x100070f4
#define HIMAX_DRIVER_ADDR_FW_DEFINE_MAXPT_XYRVS               0x100070f8
#define HIMAX_DRIVER_ADDR_FW_DEFINE_X_Y_RES                   0x100070fc
#define HIMAX_ZF_DATA_DIS_FLASH_RELOAD 0x00009AA9
#define HIMAX_ZF_ADDR_SYSTEM_RESET     0x90000018
#define HIMAX_ZF_DATA_SYSTEM_RESET     0x00000055

#define HIMAX_HID_REPORT_HDR_SZ (2)
#define HIMAX_HEAT_MAP_HEADER_SZ (3)
#define HIMAX_HEAT_MAP_HID_HDR_SZ (12)
#define HIMAX_HEAT_MAP_DATA_HDR_SZ (8)
#define HIMAX_HEAT_MAP_INFO_SZ (HIMAX_HEAT_MAP_HID_HDR_SZ + HIMAX_HEAT_MAP_DATA_HDR_SZ)
#define HIMAX_TIME_VAR timespec64
#define HIMAX_TIME_VAR_FINE tv_nsec
#define HIMAX_TIME_VAR_FINE_UNIT (1000 * 1000)
#define HIMAX_TIME_FUNC ktime_get_ts64
#define HIMAX_HX83102J_ID		"HX83102J"

struct zf_info {
	u8 sram_addr[4];
	int write_size;
	u32 fw_addr;
	u32 cfg_addr;
};

enum bin_desc_map_table {
	TP_CONFIG_TABLE = 0x00000A00,
	FW_CID = 0x10000000,
	FW_VER = 0x10000100,
	CFG_VER = 0x10000600,
	HID_TABLE = 0x30000100,
	FW_BIN_DESC = 0x10000000
};

struct flash_version_info {
	u32 addr_fw_ver_major;
	u32 addr_fw_ver_minor;
	u32 addr_cfg_ver_major;
	u32 addr_cfg_ver_minor;
	u32 addr_cid_ver_major;
	u32 addr_cid_ver_minor;
	u32 addr_cfg_table;
	u32 addr_cfg_table_t;
	u32 addr_hid_table;
	u32 addr_hid_desc;
	u32 addr_hid_rd_desc;
};

struct himax_hid_rd_data_t {
	u8 *rd_data;
	u32 rd_length;
};

union himax_dword_data_t {
	u32 dword;
	u8 byte[4];
};

struct rd_feature_unit_t {
	u8 id_tag;
	u8 id;
	u8 usage_tag;
	u8 usage;
	u8 report_cnt_tag;
	u16 report_cnt;
	u8 feature_tag[2];
} __packed;

struct himax_hid_req_cfg_t {
	u32 processing_id;
	u32 handshake_set;
	u32 handshake_get;
	struct firmware *fw;
	u32 current_size;
	// HID REG READ/WRITE format:
	// STANDARD TYPE
	// [ID:1][READ/WRITE:1][REG_ADDR:4][REG_DATA:4] : 10 bytes
	//  0     1             2~5         6~9
	// EXT TYPE
	// [ID:1][READ/WRITE:1][0xFFFFFFFF][REG_TYPE:1][REG_ADDR:1|4][REG_DATA:1~256]
	//  0	  1             2~5         6           7|7~10        8~263|11~266
	union himax_dword_data_t reg_addr;
	u32 reg_addr_sz;
	u8 reg_data[HIMAX_HID_REG_SZ_MAX - 1 - 4];
	u32 reg_data_sz;
	u32 input_RD_de;
};

#define HIMAX_FULL_STACK_SIZE \
	(HIMAX_HX83102J_STACK_SIZE +\
	(2 + HIMAX_HX83102J_MAX_RX_NUM * HIMAX_HX83102J_MAX_TX_NUM +\
	 HIMAX_HX83102J_MAX_TX_NUM + HIMAX_HX83102J_MAX_RX_NUM)	* 2)

struct himax_ic_data {
	int vendor_fw_ver;
	int vendor_config_ver;
	int vendor_touch_cfg_ver;
	int vendor_display_cfg_ver;
	int vendor_cid_maj_ver;
	int vendor_cid_min_ver;
	int vendor_panel_ver;
	int vendor_sensor_id;
	u8 vendor_cus_info[12];
	u8 vendor_proj_info[12];
	u32 bl_size;
	u32 HX_RX_NUM;
	u32 HX_TX_NUM;
	u32 HX_BT_NUM;
	u32 HX_X_RES;
	u32 HX_Y_RES;
	u32 HX_MAX_PT;
	u8 HX_INT_IS_EDGE;
	u8 HX_STYLUS_FUNC;
	u8 HX_STYLUS_ID_V2;
	u8 HX_STYLUS_RATIO;
	u32 icid;
	bool enc16bits;
};

enum HX_TS_STATUS {
	HIMAX_TS_GET_DATA_FAIL = -4,
	HIMAX_EXCP_EVENT,
	HIMAX_CHKSUM_FAIL,
	HIMAX_PATH_FAIL,
	HIMAX_TS_NORMAL_END = 0,
	HIMAX_EXCP_REC_OK,
	HIMAX_REPORT_DATA,
	HIMAX_IC_RUNNING,
	HIMAX_ZERO_EVENT_COUNT,
};

struct himax_hid_fw_unit_t {
	u8 cmd;
	u16 bin_start_offset;
	u16 unit_sz;
} __packed;

struct himax_bin_desc_t {
	u16 passwd;
	u16 cid;
	u8 panel_ver;
	u16 fw_ver;
	u8 ic_sign;
	char customer[12];
	char project[12];
	char fw_major[12];
	char fw_minor[12];
	char date[12];
	char ic_sign_2[12];
} __packed;

struct himax_hid_desc_t {
	u16 desc_length;
	u16 bcd_version;
	u16 report_desc_length;
	u16 max_input_length;
	u16 max_output_length;
	u16 max_fragment_length;
	u16 vendor_id;
	u16 product_id;
	u16 version_id;
	u16 flags;
	u32 reserved;
} __packed;

struct himax_hid_info_t {
	struct himax_hid_fw_unit_t main_mapping[9];
	struct himax_hid_fw_unit_t bl_mapping;
	struct himax_bin_desc_t fw_bin_desc;
	u16 vid;
	u16 pid;
	u8 cfg_info[32];
	u8 cfg_version;
	u8 disp_version;
	u8 rx;
	u8 tx;
	u16 yres;
	u16 xres;
	u8 pt_num;
	u8 mkey_num;
	u8 debug_info[78];
} __packed;

struct himax_platform_data {
	u8 cable_config[2];
	u16 pid;
	struct drm_panel_follower panel_follower;
	bool is_panel_follower;
	struct gpio_desc *gpiod_rst;
};

struct himax_ts_data {
	bool initialized;
	bool probe_finish;

	u32 chip_max_dsram_size;
	u32 ic_checksum_type;
	bool ic_boot_done;
	u8 *xfer_data;
	struct himax_ic_data ic_data;

	int touch_all_size;
	char firmware_name[64];
	u8 *heatmap_buf;
	u32 heatmap_data_size;
	const struct firmware *himax_fw;
	bool zf_update_flag;
	u8 *zf_update_cfg_buffer;
	struct HIMAX_TIME_VAR deferred_start;
	unsigned int ic_det_delay;
	struct flash_version_info flash_ver_info;

	struct device *dev;
	struct himax_platform_data pdata;
	/* mutex lock for reg access */
	struct mutex reg_lock;
	/* mutex lock for read/write action */
	struct mutex rw_lock;
	/* mutex lock for hid ioctl action */
	struct mutex hid_ioctl_lock;
	atomic_t irq_state;
	/* spin lock for irq */
	spinlock_t irq_lock;

	struct spi_device	*spi;
	s32 himax_irq;
	u8 *xfer_buff;

	struct hid_device *hid;
	struct himax_hid_desc_t hid_desc;
	struct himax_hid_rd_data_t hid_rd_data;
	struct himax_hid_info_t hid_info;
	struct himax_hid_req_cfg_t hid_req_cfg;
	struct himax_bin_desc_t fw_bin_desc;
	bool hid_probe;
	bool resume_success;
	s32 excp_reset_active;
	s32 excp_eb_event_flag;
	s32 excp_ec_event_flag;
	s32 excp_ed_event_flag;
	s32 excp_zero_event_count;
	struct notifier_block power_notif;
	struct workqueue_struct *himax_pwr_wq;
	struct delayed_work work_pwr;
	struct workqueue_struct *himax_boot_upgrade_wq;
	struct delayed_work work_boot_upgrade;
	struct workqueue_struct *himax_hidraw_wq;
	struct delayed_work work_hid_update;
	u8 usb_connected;
	u8 latest_power_status;
};

union host_ext_rd_t {
	struct __packed rd_struct_t {
		u8 header[14];
		struct rd_feature_unit_t cfg;// ID_CFG
		struct rd_feature_unit_t reg_rw;// ID_REG_RW
		struct rd_feature_unit_t fw_update;// ID_FW_UPDATE
		struct rd_feature_unit_t fw_update_handshaking;// ID_FW_UPDATE_HANDSHAKING
		struct rd_feature_unit_t input_rd_en;// ID_INPUT_RD_DE
		struct rd_feature_unit_t windows_blob;// ID_WINDOWS_BLOB_VALIDATION
		u8 end_collection;
	} rd_struct;
	u8 host_report_descriptor[sizeof(struct rd_struct_t)];
};

union heatmap_rd_t {
	struct __packed heatmap_struct_t {
		u8 header[17];
		u8 heatmap_info_desc[29];
		u8 heatmap_data_hdr[9];
		u8 heatmap_data_cnt_tag;
		u16 heatmap_data_cnt;
		u8 heatmap_input_desc[2];
		u8 end_collection;
	} heatmap_struct;
	u8 host_report_descriptor[sizeof(struct heatmap_struct_t)];
};
#endif
