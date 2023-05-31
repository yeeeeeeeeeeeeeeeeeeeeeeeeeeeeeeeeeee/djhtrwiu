/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Landlock LSM - Audit utils
 *
 * Copyright 2023 Google LLC.
 */

#ifndef _SECURITY_LANDLOCK_AUDIT_UTIL_H
#define _SECURITY_LANDLOCK_AUDIT_UTIL_H

#include <linux/fs.h>

extern char *printable_cmdline(struct task_struct *task);

void audit_hook(char *op);

void audit_hook_file(struct file *const file, char *op);

#endif /* _SECURITY_LANDLOCK_AUDIT_UTIL_H */