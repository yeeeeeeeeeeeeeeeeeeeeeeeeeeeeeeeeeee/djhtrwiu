/* do_mounts_dm.c
 * Copyright (C) 2010 The Chromium OS Authors <chromium-os-dev@chromium.org>
 *                    All Rights Reserved.
 * Based on do_mounts_md.c
 *
 * This file is released under the GPL.
 */
#if __KERNEL__
#include <linux/async.h>
#include <linux/ctype.h>
#include <linux/device-mapper.h>
#include <linux/fs.h>
#include <linux/string.h>
#include <linux/delay.h>

#include "do_mounts.h"

#else

#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include <debug.h>
#include <mystdlib.h>

#include "fake.h"

#endif

#define DM_MAX_NAME 32
#define DM_MAX_UUID 129
#define DM_NO_UUID "none"

#define DM_MSG_PREFIX "init"

/* Separators used for parsing the dm= argument. */
#define DM_FIELD_SEP " "
#define DM_LINE_SEP ","
#define DM_ANY_SEP DM_FIELD_SEP DM_LINE_SEP

/*
 * When the device-mapper and any targets are compiled into the kernel
 * (not a module), one or more device-mappers may be created and used
 * as the root device at boot time with the parameters given with the
 * boot line dm=...
 * Multiple device-mappers can be stacked using ',,' to start a new
 * device.
 *
 * <args>          ::= [<num>] <device-mapper>+
 * <device-mapper> ::= <head> "," <target>+
 * <head>          ::= <name> <uuid> <mode> [<num>]
 * <target>        ::= <start> <length> <type> <options> ","
 * <mode>          ::= "ro" | "rw"
 * <uuid>          ::= xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx | "none"
 * <type>          ::= "verity" | "bootcache" | ...
 *
 * Notes:
 *  1. uuid is a label for the device and we set it to "none".
 *  2. The <num> field will be optional initially and assumed to be 1.
 *     Once all the scripts that set these fields have been set, it will
 *     made mandatory.
 */

struct dm_setup_target {
	sector_t begin;
	sector_t length;
	char *type;
	char *params;
	/* simple singly linked list */
	struct dm_setup_target *next;
};

struct dm_args {
	int minor;
	int ro;
	char name[DM_MAX_NAME];
	char uuid[DM_MAX_UUID];
	unsigned long num_targets;
	struct dm_setup_target *target;
	int target_count;
	struct dm_args *next;
};

struct dm_option {
	char	*start;
	char	*next;
	size_t	len;
	char	delim;
};

static __initdata char *str_args;
static __initdata int dm_early_setup;

static struct dm_option __init get_dm_option(char *str, const char *accept)
{
	struct dm_option	opt = {0};
	char *endp;

	if (!str)
		return opt;

	str = skip_spaces(str);
	opt.start = str;
	endp = strpbrk(str, accept);
	if (!endp) {  /* act like strchrnul */
		opt.len = strlen(str);
		endp = str + opt.len;
	} else {
		opt.len = endp - str;
	}
	opt.delim = *endp;
	if (*endp == 0) {
		/* Don't advance past the nul. */
		opt.next = endp;
	} else {
		opt.next = endp + 1;
	}
	return opt;
}

static int __init dm_setup_cleanup(struct dm_args *devices)
{
	struct dm_args *args;
	struct dm_args *old;

	for (args = devices; args;) {
		struct dm_setup_target *target = args->target;
		struct dm_setup_target *old_target = NULL;
		while (target) {
			kfree(target->type);
			kfree(target->params);
			old_target = target;
			target = target->next;
			kfree(old_target);
			args->target_count--;
		}
		BUG_ON(args->target_count);
		old = args;
		args = args->next;
		kfree(old);
	}
	return 0;
}

static char * __init dm_parse_device(
	struct dm_args *args,
	char *str)
{
	struct dm_option	opt;
	size_t	len;

	/* Grab the logical name of the device to be exported to udev */
	opt = get_dm_option(str, DM_FIELD_SEP);
	if (!opt.len) {
		DMERR("failed to parse device name");
		goto parse_fail;
	}
	len = min(opt.len + 1, sizeof(args->name));
	strlcpy(args->name, opt.start, len);  /* includes nul */

	/* Grab the UUID value or "none" */
	opt = get_dm_option(opt.next, DM_FIELD_SEP);
	if (!opt.len) {
		DMERR("failed to parse device uuid");
		goto parse_fail;
	}
	len = min(opt.len + 1, sizeof(args->uuid));
	strlcpy(args->uuid, opt.start, len);

	/* Determine if the table/device will be read only or read-write */
	opt = get_dm_option(opt.next, DM_ANY_SEP);
	if (!strncmp("ro", opt.start, opt.len)) {
		args->ro = 1;
	} else if (!strncmp("rw", opt.start, opt.len)) {
		args->ro = 0;
	} else {
		DMERR("failed to parse table mode");
		goto parse_fail;
	}

	/* Optional number field */
	/* The <num> field will be mandatory in the next round */
	if (opt.delim == DM_FIELD_SEP[0]) {
		opt = get_dm_option(str, DM_LINE_SEP);
		if (opt.len == 0)
			return NULL;
		args->num_targets = simple_strtoul(opt.start, NULL, 10);
	} else {
		args->num_targets = 1;
	}
	return opt.next;

parse_fail:
	return NULL;
}

static char * __init dm_parse_targets(struct dm_args *args, char *str)
{
	struct dm_option	opt = {0};
	struct dm_setup_target	**target = &args->target;
	unsigned long		num_targets = args->num_targets;
	unsigned long		i;

	/* Targets are defined as per the table format but with a
	 * comma as a newline separator. */
	for (i = 0; i < num_targets; i++) {
		*target = kzalloc(sizeof(struct dm_setup_target), GFP_KERNEL);
		if (!*target) {
			DMERR("failed to allocate memory for target %d",
			      args->target_count);
			goto parse_fail;
		}
		args->target_count++;

		opt = get_dm_option(str, DM_FIELD_SEP);
		if (!opt.len) {
			DMERR("failed to parse starting sector for target 0");
			goto parse_fail;
		}
		(*target)->begin = simple_strtoull(opt.start, NULL, 10);

		opt = get_dm_option(opt.next, DM_FIELD_SEP);
		if (!opt.len) {
			DMERR("failed to parse length for target %ld", i);
			goto parse_fail;
		}
		(*target)->length = simple_strtoull(opt.start, NULL, 10);

		opt = get_dm_option(opt.next, DM_FIELD_SEP);
		if (opt.len)
			(*target)->type = kstrndup(opt.start, opt.len,
							GFP_KERNEL);
		if (!opt.len || !((*target)->type)) {
			DMERR("failed to parse type for target %ld", i);
			goto parse_fail;
		}

		opt = get_dm_option(opt.next, DM_LINE_SEP);
		if (opt.len)
			(*target)->params = kstrndup(opt.start, opt.len,
							GFP_KERNEL);
		if (!opt.len || !((*target)->params)) {
			DMERR("failed to parse params for target %ld", i);
			goto parse_fail;
		}
		target = &((*target)->next);
	}
	DMDEBUG("parsed %d targets", args->target_count);

	return opt.next;

parse_fail:
	return NULL;
}

static struct dm_args *dm_parse_args(void)
{
	struct dm_args		*devices = NULL;
	struct dm_args		**tail = &devices;
	struct dm_args		*args;
	char			*str = str_args;
	struct dm_option	opt;
	unsigned long		num_devices;
	unsigned long		i;

	if (!str)
		return NULL;
	opt = get_dm_option(str, DM_FIELD_SEP);
	if (opt.len == 0)
		return NULL;
	if (isdigit(opt.start[0])) {	/* Optional number field */
		num_devices = simple_strtoul(opt.start, NULL, 10);
		str = opt.next;
	} else {
		num_devices = 1;
		/* Don't advance str */
	}
	for (i = 0; i < num_devices; i++) {
		args = kzalloc(sizeof(*args), GFP_KERNEL);
		if (!args) {
			DMERR("failed to allocated memory for args");
			goto error;
		}
		*tail = args;
		tail = &args->next;
		str = dm_parse_device(args, str);
		if (!str)	/* NULL indicates error in parsing, bail */
			goto error;

		str = dm_parse_targets(args, str);
		if (!str)
			goto error;
	}
	return devices;
error:
	dm_setup_cleanup(devices);
	return NULL;
}

/*
 * Parse the command-line parameters given our kernel, but do not
 * actually try to invoke the DM device now; that is handled by
 * dm_setup_drive after the low-level disk drivers have initialised.
 * dm format is as follows:
 *  dm="name uuid fmode,[table line 1],[table line 2],..."
 * May be used with root=/dev/dm-0 as it always uses the first dm minor.
 */

#if __KERNEL__
static
#endif
int __init dm_setup(char *str)
{
	str_args = str;

	dm_early_setup = 1;
	return 1;
}

static void __init dm_setup_drive(void)
{
	struct mapped_device *md = NULL;
	struct dm_table *table = NULL;
	struct dm_setup_target *target;
	struct dm_args *args;
	char *uuid;
	fmode_t fmode = FMODE_READ;
	struct dm_args	*devices;

	devices = dm_parse_args();

	for (args = devices; args; args = args->next) {
		if (dm_create(args->minor, &md)) {
			DMDEBUG("failed to create the device");
			goto dm_create_fail;
		}
		DMDEBUG("created device '%s'", dm_device_name(md));

		/* In addition to flagging the table below, the disk must be
		 * set explicitly ro/rw. */
		set_disk_ro(dm_disk(md), args->ro);

		if (!args->ro)
			fmode |= FMODE_WRITE;
		if (dm_table_create(&table, fmode, args->target_count, md)) {
			DMDEBUG("failed to create the table");
			goto dm_table_create_fail;
		}

		target = args->target;
		while (target) {
			DMINFO("adding target '%llu %llu %s %s'",
			       (unsigned long long) target->begin,
			       (unsigned long long) target->length,
			       target->type, target->params);
			if (dm_table_add_target(table, target->type,
						target->begin,
						target->length,
						target->params)) {
				DMDEBUG("failed to add the target"
					" to the table");
				goto add_target_fail;
			}
			target = target->next;
		}

		if (dm_table_complete(table)) {
			DMDEBUG("failed to complete the table");
			goto table_complete_fail;
		}

		/* Suspend the device so that we can bind it to the table. */
		if (dm_suspend(md, 0)) {
			DMDEBUG("failed to suspend the device pre-bind");
			goto suspend_fail;
		}

		/* Bind the table to the device. This is the only way
		 * to associate md->map with the table and set the disk
		 * capacity directly. */
		if (dm_swap_table(md, table)) {  /* should return NULL. */
			DMDEBUG("failed to bind the device to the table");
			goto table_bind_fail;
		}

		/* Finally, resume and the device should be ready. */
		if (dm_resume(md)) {
			DMDEBUG("failed to resume the device");
			goto resume_fail;
		}

		/* Export the dm device via the ioctl interface */
		if (!strcmp(DM_NO_UUID, args->uuid))
			uuid = NULL;
		if (dm_ioctl_export(md, args->name, uuid)) {
			DMDEBUG("failed to export device with given"
				" name and uuid");
			goto export_fail;
		}
		printk(KERN_INFO "dm: dm-%d is ready\n", args->minor);
	}
	dm_setup_cleanup(devices);
	return;

export_fail:
resume_fail:
table_bind_fail:
suspend_fail:
table_complete_fail:
add_target_fail:
	dm_table_put(table);
dm_table_create_fail:
	dm_put(md);
dm_create_fail:
	printk(KERN_WARNING "dm: starting dm-%d (%s) failed\n",
	       args->minor, args->name);
	dm_setup_cleanup(devices);
}

#if __KERNEL__
__setup("dm=", dm_setup);
#endif

void __init dm_run_setup(void)
{
	if (!dm_early_setup)
		return;
	printk(KERN_INFO "dm: attempting early device configuration.\n");
	dm_setup_drive();
}
