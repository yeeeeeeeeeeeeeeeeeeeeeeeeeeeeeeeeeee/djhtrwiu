/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Landlock LSM - Audit utils
 *
 * Copyright 2023 Google LLC.
 */

#include "audit_util.h"

void audit_hook(char *op)
{
	char *cmd = printable_cmdline(current);

	printk("landlock: Denied %s operation. Process: %s.\n",
		op, cmd);
}

void audit_hook_file(struct file *const file, char *op)
{
	char *pathname = NULL;
	char *p = NULL;
	char *cmd = printable_cmdline(current);

	pathname = kmalloc(PATH_MAX+11,GFP_KERNEL);
	p = d_path(&file->f_path, pathname, PATH_MAX+11);
	printk("landlock: Denied %s operation. Path: %s. Process: %s.\n",
		op, p, cmd);
}
