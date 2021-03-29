/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Creates and implements the character device and ioctl API for user space to
 * send memory to the host.
 *
 * Copyright (C) 2021 Google, Inc.
 *
 * Author: Abhishek Bhardwaj <abhishekbh@chromium.org>
 */

#ifndef PENSIEVE_CHARDEV_H_
#define PENSIEVE_CHARDEV_H_

#include <linux/fs.h>

/* Character device API. */
int pensieve_open(struct inode *inode, struct file *file);
int pensieve_release(struct inode *inode, struct file *file);
long pensieve_ioctl(struct file *file, unsigned int cmd, unsigned long arg);
ssize_t pensieve_read(struct file *file, char __user *buf, size_t count,
		      loff_t *offset);
ssize_t pensieve_write(struct file *file, const char __user *buf, size_t count,
		       loff_t *offset);
int pensieve_uevent(struct device *dev, struct kobj_uevent_env *env);
char *pensieve_class_devnode(struct device *dev, umode_t *mode);

#endif
