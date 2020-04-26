/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
/*
 * User level driver support for virtio subsystem
 *
 * Check samples/uvirtio for examples.
 *
 * Based on uinput.c by Aristeu Sergio Rozanski Filho
 */
#ifndef _UAPI_UVIRTIO_H_
#define _UAPI_UVIRTIO_H_

#include <linux/types.h>

/* ioctl */

#define UVIRTIO_MAX_CONFIG_LEN 1024
#define UVIRTIO_MAX_RULES 8
#define UVIRTIO_MAX_BLOCKS 8
#define UVIRTIO_MAX_EXPECTS 8
#define UVIRTIO_MAX_VQ_NAME 64

enum {
	UVIRTIO_DEV_FLAG_STICK = 0,
	UVIRTIO_DEV_FLAG_MAX
};

struct uvirtio_setup {
	__u64 features;
	__u64 config_addr;
	__u16 config_len;
	__u16 flags;
	__u32 id;
};

struct uvirtio_block {
	__u32 len;
	__u16 flags;
	__u16 unused;
	__u64 data;
	struct {
		__u16 off;
		__u16 len;
	} rules[UVIRTIO_MAX_RULES];
};

struct uvirtio_expect {
	struct {
		char vq_name[UVIRTIO_MAX_VQ_NAME];
		struct uvirtio_block blocks[UVIRTIO_MAX_BLOCKS];
	} expects[UVIRTIO_MAX_EXPECTS];
};

#define UVIRTIO_IOCTL_BASE	'V'
#define UV_DEV_CREATE	_IOW(UVIRTIO_IOCTL_BASE, 1, struct uvirtio_setup)
#define UV_DEV_EXPECT	_IOW(UVIRTIO_IOCTL_BASE, 2, struct uvirtio_expect)

#endif /* _UAPI_UVIRTIO_H_ */
