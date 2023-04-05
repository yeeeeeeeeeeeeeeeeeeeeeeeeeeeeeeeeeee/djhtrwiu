// SPDX-License-Identifier: GPL-2.0
/*
 * Driver for debug and analysis purposes
 * necessary for Borealis scheduling optimization task force.
 *
 * Copyright 2018 Google LLC.
 */

#include <linux/fs.h>
#include <linux/init.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/string.h>
#include <linux/sysfs.h>
#include <asm/tsc.h>

static struct kobject *obj;

/**
 * Fixed - 10^6
 */
static u64 fixed = 1000000;

static ssize_t show_fixed(struct kobject *kobj,
			  struct kobj_attribute *attr, char *buf)
{
	return sprintf(buf, "%llu\n", fixed);
}

static struct kobj_attribute fixed_attribute =
	__ATTR(fixed, 0440, show_fixed, NULL);

/**
 * Variable
 */
static u64 variable;

static ssize_t show_variable(struct kobject *kobj,
			     struct kobj_attribute *attr, char *buf)
{
	return sprintf(buf, "%llu\n", variable);
}

static ssize_t store_variable(struct kobject *kobj,
			      struct kobj_attribute *attr, char *buf,
			      size_t count)
{
	// sscanf(buf, "%llu", &variable);
	int ret = kstrtou64(buf, 10, &variable);

	if (ret == 0)
		return count;
	else if (ret == -ERANGE)
		pr_err("[%s] out of range\n", __func__);
	else if (ret == -EINVAL)
		pr_err("[%s] parsing error\n", __func__);
	else
		pr_err("[%s] invalid return value\n", __func__);
	return 0;
}

static struct kobj_attribute variable_attribute =
	__ATTR(variable, 0660, show_variable, (void *)store_variable);

/**
 * Fixed tsc conversion
 */
static u64 fixed_tsc = 1000000;

static ssize_t print_fixed_tsc(struct kobject *kobj,
			       struct kobj_attribute *attr, char *buf)
{
	return sprintf(buf, "%llu\n", native_sched_clock_from_tsc(fixed_tsc));
}

static struct kobj_attribute fixed_tsc_attribute =
	__ATTR(fixed_tsc, 0440, print_fixed_tsc, NULL);

/**
 * Variable tsc conversion
 */
static u64 variable_tsc;

static ssize_t show_variable_tsc(struct kobject *kobj,
				 struct kobj_attribute *attr,
				 char *buf)
{
	u64 sched_clock = native_sched_clock_from_tsc(variable_tsc);

	return sprintf(buf, "%llu\n", sched_clock);
}

static ssize_t store_variable_tsc(struct kobject *kobj,
				  struct kobj_attribute *attr,
				  char *buf, size_t count)
{
	int ret = kstrtou64(buf, 10, &variable_tsc);

	if (ret == 0)
		return count;
	else if (ret == -ERANGE)
		pr_err("[%s] out of range\n", __func__);
	else if (ret == -EINVAL)
		pr_err("[%s] parsing error\n", __func__);
	else
		pr_err("[%s] invalid return value\n", __func__);
	return 0;
}

static struct kobj_attribute variable_tsc_attribute =
	__ATTR(variable_tsc, 0660, show_variable_tsc, (void *)store_variable_tsc);

/**
 * get_cycles
 */
static u64 rdtsc_value;

static ssize_t show_rdtsc(struct kobject *kobj,
			  struct kobj_attribute *attr, char *buf)
{
	rdtsc_value = get_cycles();
	return sprintf(buf, "%llu\n", rdtsc_value);
}

static struct kobj_attribute get_cycles_attribute =
	__ATTR(rdtsc_value, 0440, show_rdtsc, NULL);

/**
 * get_cycles tsc conversion
 */
static u64 rdtsc_tsc;

static ssize_t show_rdtsc_tsc(struct kobject *kobj,
			      struct kobj_attribute *attr, char *buf)
{
	u64 sched_clock = native_sched_clock_from_tsc(rdtsc_tsc);

	return sprintf(buf, "%llu\n", sched_clock);
}

static struct kobj_attribute get_cycles_tsc_attribute =
	__ATTR(rdtsc_tsc, 0440, show_rdtsc_tsc, NULL);

static int __init pazz_init(void)
{
	int error = 0;

	obj = kobject_create_and_add("pazz", kernel_kobj);
	if (!obj)
		return -ENOMEM;

	error = sysfs_create_file(obj, &fixed_attribute.attr);
	if (error)
		pr_info("/sys/kernel/pazz/fixed_offset\n");

	error = sysfs_create_file(obj, &variable_attribute.attr);
	if (error)
		pr_info("/sys/kernel/pazz/fixed_offset\n");

	error = sysfs_create_file(obj, &fixed_tsc_attribute.attr);
	if (error)
		pr_info("/sys/kernel/pazz/fixed_offset\n");

	error = sysfs_create_file(obj, &variable_tsc_attribute.attr);
	if (error)
		pr_info("/sys/kernel/pazz/fixed_offset\n");

	error = sysfs_create_file(obj, &get_cycles_attribute.attr);
	if (error)
		pr_info("/sys/kernel/pazz/fixed_offset\n");

	error = sysfs_create_file(obj, &get_cycles_tsc_attribute.attr);
	if (error)
		pr_info("/sys/kernel/pazz/fixed_offset\n");

	pr_info("pazz: Initialized\n");
	return error;
}


static void __exit pazz_exit(void)
{
	pr_info("pazz: Exit success\n");
	kobject_put(obj);
}


module_init(pazz_init);
module_exit(pazz_exit);

MODULE_LICENSE("GPL");

