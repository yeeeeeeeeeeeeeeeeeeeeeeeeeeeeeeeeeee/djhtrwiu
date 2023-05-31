/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Landlock LSM - Audit utils
 *
 * Copyright 2023 Google LLC.
 */

extern char *printable_cmdline(struct task_struct *task);

static void audit_hook(struct file *const file)
{
	char *pathname = NULL;
	char *p = NULL;
	char *cmd = printable_cmdline(current);

	pathname = kmalloc(PATH_MAX+11,GFP_KERNEL);
	p = d_path( &file->f_path, pathname, PATH_MAX+11);
	printk("Denied file access based on Landlock policy: %s. Process: " +
		" %s.\n", p, cmd);
}
