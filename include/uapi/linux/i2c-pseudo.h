/* SPDX-License-Identifier: GPL-2.0+ WITH Linux-syscall-note */
/*
 * i2c-pseudo.h - I2C userspace adapter char device interface
 *
 * Copyright 2022 Google LLC
 */

#ifndef _UAPI_LINUX_I2C_PSEUDO_H
#define _UAPI_LINUX_I2C_PSEUDO_H

#include <linux/types.h>
#include <linux/compiler.h>

/*
 * /dev/i2c-pseudo-controller ioctl commands
 */
/* Create the I2C adapter device,
 * arg is NULL or pointer to struct i2cp_ioctl_create_data.
 * May only be used once per fd. */
#define I2CP_IOCTL_CREATE		0x0701
/* Take in the next requested I2C transfer transaction,
 * arg is pointer to struct i2cp_ioctl_xfer_data, which will have its fields
 * overwritten upon successful return of this ioctl, at which point the caller
 * owns all resulting memory allocations and is responsible for freeing them,
 * including nested buffers pointed to from each struct i2c_msg.
 * May only be used between I2CP_IOCTL_CREATE and I2CP_IOCTL_SHUTDOWN.
 * Must be followed by I2CP_IOCTL_XFER_REPLY.
 * If no I2C transfer requests are pending will either block or set errno
 * (to EAGAIN or EWOULDBLOCK) based on O_NONBLOCK flag. */
#define I2CP_IOCTL_XFER_REQ		0x0702
/* Reply to the I2C transfer request from I2CP_IOCTL_XFER_REQ,
 * arg is pointer to struct i2cp_ioctl_xfer_data, which is expected to typically
 * be the same instance at the same address as received by I2CP_IOCTL_XFER_REQ,
 * but does not have to be, though unless an error is indicated the contents
 * must match, with the struct i2c_msg buffers for all reads filled in to their
 * full length.
 * May only be used once after each I2CP_IOCTL_XFER_REQ. */
#define I2CP_IOCTL_XFER_REPLY		0x0703
/* Unblock all pseudo controller I/O and destroy the I2C adapter device,
 * unused arg must be NULL and is reserved for possible future use as a pointer.
 * May only be used after I2CP_IOCTL_CREATE.
 * Use of this is optional for userspace convenience to unblock any threads
 * waiting/polling for I2C transfer requests. */
#define I2CP_IOCTL_SHUTDOWN		0x0704

struct i2cp_ioctl_create_data {
	/* input field: I2C adapter name suffix, NULL for no suffix */
	char __user *suffix;
	/* input field: I2C transaction timeout in milliseconds,
	 * 0 for subsystem default */
	__u32 timeout_ms;
	/* output field: I2C adapter number from I2C subsystem */
	__u64 adapter_num;
	/* output field: I2C pseudo adapter ID,
	 * will never be reused while i2c-pseudo module is loaded unless an
	 * internal counter wraps,
	 * guaranteed unique among active pseudo controllers,
	 * I2C clients can use this to track specific instances of
	 * pseudo adapters in the face of I2C adapter number reuse */
	__u64 pseudo_id;
};

struct i2cp_ioctl_xfer_data {
	/* Successful I2CP_IOCTL_XFER_REQ will always set this non-NULL.
	 * For I2CP_IOCTL_XFER_REPLY must be non-NULL except when num_msgs
	 * indicates failure, in which case this field will be ignored. */
	struct i2c_msg __user *msgs;
	/* Successful I2CP_IOCTL_XFER_REQ will always set this positive.
	 * For I2CP_IOCTL_XFER_REPLY set negative errno to indicate failure,
	 * otherwise set to length of *msgs array. */
	__s32 num_msgs;
};

#endif /* _UAPI_LINUX_I2C_PSEUDO_H */
