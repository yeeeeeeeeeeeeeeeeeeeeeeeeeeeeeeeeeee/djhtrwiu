// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * CLOCK_BOOTTIME Adjustment Interface Driver
 */

#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/timekeeping.h>

static struct kobject *kobj_boottime_adj;

/*
 * Write to /sys/kernel/boottime_adj advances CLOCK_BOOTTIME by given delta.
 */
static ssize_t boottime_adj_write(struct kobject *kobj,
		struct kobj_attribute *attr, const char *buf,
		size_t count)
{
	int error;
	struct timespec64 delta;

	if (sscanf(buf, "%lld %ld", &delta.tv_sec, &delta.tv_nsec) != 2)
		return -EINVAL;

	error = timekeeping_adjust_boottime(&delta);
	if (error)
		return error;

	pr_info("%s: CLOCK_BOOTTIME has been advanced by %+lld seconds and %+ld nanoseconds\n",
			__func__, delta.tv_sec, delta.tv_nsec);
	return count;
}

static struct kobj_attribute boottime_adj_attr =
__ATTR(boottime_adj, 0200, NULL, boottime_adj_write);

static int __init boottime_adj_init(void)
{
	int error;

	error = sysfs_create_file(kernel_kobj, &boottime_adj_attr.attr);
	if (error) {
		pr_warn("%s: failed to init\n", __func__);
		return error;
	}
	return 0;
}

static void __exit boottime_adj_cleanup(void)
{
	kobject_put(kobj_boottime_adj);
}

module_init(boottime_adj_init);
module_exit(boottime_adj_cleanup);
MODULE_DESCRIPTION("CLOCK_BOOTTIME adjustment interface driver");
MODULE_LICENSE("GPL");
