/* Copyright (c) 2010 The Chromium OS Authors. All rights reserved.
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#include <linux/module.h>
#include <linux/security.h>

static int fsm_security_sb_mount(char *dev_name, struct path *path,
			 char *type, unsigned long flags, void *data)
{
	int error;

	error = ((current->total_link_count) ? -ELOOP : 0);

	if (error)
		printk(KERN_INFO "FSM: Mount path with symlinks prohibited\n",
			error);

	return error;
}

struct security_operations chrome_fsm_ops = {
	.name	= "chrome_fsm",
	.sb_mount = fsm_security_sb_mount,
};


static int __init fsm_init(void)
{
	int error;

	error = register_security((&chrome_fsm_ops));

	if (error)
		printk(KERN_INFO "Could not register chrome_os_fsm module");

	return error;
}

security_initcall(fsm_init);
