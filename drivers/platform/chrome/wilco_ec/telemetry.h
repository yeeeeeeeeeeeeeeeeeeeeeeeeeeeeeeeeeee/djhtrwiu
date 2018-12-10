/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Telemetry sysfs attributes for Wilco EC
 *
 * Copyright 2018 Google LLC
 *
 * The Wilco Embedded Controller is able to send telemetry data
 * which is useful for enterprise applications. A daemon running on
 * the OS sends a command (possibly with args) to the EC via
 * this sysfs interface, and the EC responds over the sysfs interface
 * with the response. Both the request and the response are in an opaque
 * binary format so that information which is proprietary to the
 * enterprise service provider is secure.
 */

#ifndef WILCO_EC_TELEMETRY_H
#define WILCO_EC_TELEMETRY_H

#include <linux/fs.h>
#include <linux/kobject.h>
#include <linux/platform_data/wilco-ec.h>
#include <linux/sysfs.h>
#include <linux/types.h>

ssize_t wilco_ec_telem_write(struct file *filp, struct kobject *kobj,
			     struct bin_attribute *attr, char *buf, loff_t loff,
			     size_t count);

ssize_t wilco_ec_telem_read(struct file *filp, struct kobject *kobj,
			    struct bin_attribute *attr, char *buf, loff_t off,
			    size_t count);

#define TELEMETRY_BIN_ATTR(_name) {					\
	.attr = {.name = __stringify(_name),				\
		 .mode = VERIFY_OCTAL_PERMISSIONS(0644) },		\
	.size = EC_MAILBOX_DATA_SIZE_EXTENDED,				\
	.read = wilco_ec_telem_read,					\
	.write = wilco_ec_telem_write,					\
}

#endif /* WILCO_EC_TELEMETRY_H */
