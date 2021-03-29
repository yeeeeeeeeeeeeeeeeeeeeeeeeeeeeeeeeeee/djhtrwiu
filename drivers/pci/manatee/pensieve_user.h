/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Contains the user facing API to interact with the character device
 * that talks to the emulated PCI device.
 *
 * Copyright (C) 2021 Google, Inc.
 *
 * Author: Abhishek Bhardwaj <abhishekbh@chromium.org>
 */

#ifndef PENSIEVE_USER_H_
#define PENSIEVE_USER_H_

/* IOCTL for sending guest memory to the host. */
#define PENSIEVE_IOCTL_SEND_MEMORY 0x42

/* Used by userspace along with |PENSIEVE_IOCTL_SEND_MEMORY|. */
struct pensieve_ioctl_send_memory {
	uint64_t guest_addr;
	uint64_t size;
};


#endif
