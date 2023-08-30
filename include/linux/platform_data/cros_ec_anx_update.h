/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright(c) 2023, Analogix Semiconductor.
 */

#ifndef _CROS_EC_ANX_UPDATE_H_
#define _CROS_EC_ANX_UPDATE_H_

#define RETIMER_IOC		'r'
#define CMD_RETIMER_GET_VER	_IOR(RETIMER_IOC,  100, unsigned char *)
#define CMD_RETIMER_INIT	_IOW(RETIMER_IOC,  101, int)
#define CMD_RETIMER_WRITE	_IOW(RETIMER_IOC,  102, unsigned char *)
#define CMD_RETIMER_WRITE_DONE	_IOW(RETIMER_IOC,  103, int)

#define RETIMER_DATA_LEN	64

struct anx_retimer_firmware_data {
	u32 current_chunks;
	u8 data[RETIMER_DATA_LEN];
} __packed;

#endif /* _CROS_EC_ANX_UPDATE_H_ */
