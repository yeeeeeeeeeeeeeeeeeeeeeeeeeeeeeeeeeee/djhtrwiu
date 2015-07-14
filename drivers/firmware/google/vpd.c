/*
 * vpd.c
 *
 * Copyright 2015 Google Inc.
 */

#include <linux/init.h>
#include <linux/sysfs.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/list.h>

#include <linux/kernel.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>

#include "coreboot_table.h"
#include "vpd_decode.h"

#define CB_TAG_VPD_RO	0x2c
#define CB_TAG_VPD_RW	0x2d

static struct kobject *vpd_kobj;

struct vpd_section {
	bool enabled;
	const char *name;
	char *raw_name;                 /* the string name_raw */
	struct kobject *kobj;           /* vpd/name directory */
	char *baseaddr;
	size_t length;
	struct bin_attribute bin_attr;  /* vpd/name_raw bin_attribute */
	struct list_head attribs;  /* a list of key of type vpd_attrib_info */
};

struct vpd_attrib_info {
	struct bin_attribute bin_attr;
	char *key;
	const char *value;
	int32_t length;
	struct list_head list;
};

static struct vpd_section ro_vpd;
static struct vpd_section rw_vpd;

static ssize_t vpd_attrib_read(struct file *filp, struct kobject *kobp,
		struct bin_attribute *bin_attr, char *buf,
		loff_t pos, size_t count)
{
	struct vpd_attrib_info *info = bin_attr->private;

	return memory_read_from_buffer(buf, count, &pos,
			info->value, info->length);
}


int vpd_section_attrib_add(const uint8_t *key, int32_t key_len,
		const uint8_t *value, int32_t value_len,
		void *arg)
{
	int ret;
	struct vpd_section *sec = arg;
	struct vpd_attrib_info *info = kzalloc(sizeof(struct vpd_attrib_info),
			GFP_KERNEL);

	info->key = kzalloc(sizeof(key_len + 1), GFP_KERNEL);
	memcpy(info->key, key, key_len);

	sysfs_bin_attr_init(&info->bin_attr);
	info->bin_attr.attr.name = info->key;
	info->bin_attr.attr.mode = 0444;
	info->bin_attr.size = value_len;
	info->bin_attr.read = vpd_attrib_read;
	info->bin_attr.private = info;

	info->value = value;
	info->length = value_len;

	INIT_LIST_HEAD(&info->list);
	list_add_tail(&info->list, &sec->attribs);

	ret = sysfs_create_bin_file(sec->kobj, &info->bin_attr);
	if (ret)
		return ret;

	return 0;
}

void vpd_section_attrib_destroy(struct vpd_section *sec)
{
	struct vpd_attrib_info *info;
	struct vpd_attrib_info *temp;

	list_for_each_entry_safe(info, temp, &sec->attribs, list) {
		kfree(info->key);
		sysfs_remove_bin_file(sec->kobj, &info->bin_attr);
		kfree(info);
	}
}

static ssize_t vpd_section_read(struct file *filp, struct kobject *kobp,
		struct bin_attribute *bin_attr, char *buf,
		loff_t pos, size_t count)
{
	struct vpd_section *sec = bin_attr->private;

	return memory_read_from_buffer(buf, count, &pos,
			sec->baseaddr, sec->length);
}


int vpd_section_create_attribs(struct vpd_section *sec)
{
	int32_t consumed;
	int ret;

	consumed = 0;
	ret = VPD_OK;
	while (ret == VPD_OK) {
		ret = decodeVpdString(sec->length, sec->baseaddr, &consumed,
				vpd_section_attrib_add, sec);
	}
	return 0;
}

int vpd_section_init(const char *name, struct vpd_section *sec,
		phys_addr_t physaddr)
{
	int ret;
	int raw_len;
	u32 size;
	u32 *temp;

	temp = ioremap_cache(physaddr, sizeof(u32));
	size = *temp;
	iounmap(temp);

	sec->baseaddr = ioremap_cache(physaddr + sizeof(u32), size);
	if (sec->baseaddr == NULL)
		return false;

	sec->name = name;

	/* We want to export the raw partion with name ${name}_raw */
	raw_len = strlen(name) + 5;
	sec->raw_name = kzalloc(raw_len, GFP_KERNEL);
	strncpy(sec->raw_name, name, raw_len);
	strncat(sec->raw_name, "_raw", raw_len);

	sec->enabled = true;
	sec->length = size;

	sysfs_bin_attr_init(&sec->bin_attr);
	sec->bin_attr.attr.name = sec->raw_name;
	sec->bin_attr.attr.mode = 0444;
	sec->bin_attr.size = size;
	sec->bin_attr.read = vpd_section_read;
	sec->bin_attr.private = sec;

	ret = sysfs_create_bin_file(vpd_kobj, &sec->bin_attr);
	if (ret)
		return ret;

	sec->kobj = kobject_create_and_add(name, vpd_kobj);
	if (!sec->kobj)
		return -ENOMEM;

	INIT_LIST_HEAD(&sec->attribs);
	vpd_section_create_attribs(sec);

	return 0;
}

int vpd_section_destroy(struct vpd_section *sec)
{
	if (sec->enabled) {
		vpd_section_attrib_destroy(sec);
		kfree(sec->raw_name);
		iounmap(sec->baseaddr);
		sysfs_remove_bin_file(vpd_kobj, &sec->bin_attr);
		kobject_del(sec->kobj);
	}
	return 0;
}

bool vpd_ro_coreboot_init(phys_addr_t physaddr)
{
	return vpd_section_init("ro", &ro_vpd, physaddr) != 0;
}

bool vpd_rw_coreboot_init(phys_addr_t physaddr)
{
	return vpd_section_init("rw", &rw_vpd, physaddr) != 0;
}

static int vpd_of_probe(struct platform_device *pdev)
{
	bool ret;

	ret = !coreboot_table_find(pdev, CB_TAG_VPD_RO, vpd_ro_coreboot_init);
	ret &= !coreboot_table_find(pdev, CB_TAG_VPD_RW, vpd_rw_coreboot_init);

	/* Can't find either one of the section */
	if (ret)
		return -ENODEV;

	return 0;
}

static struct platform_driver vpd_driver = {
	.probe = vpd_of_probe,
	.driver = {
		.name = "vpd",
	},
};

static int __init platform_vpd_init(void)
{
	struct device_node *fw_dn;
	struct platform_device *pdev;

	fw_dn = of_find_compatible_node(NULL, NULL, "coreboot");
	if (!fw_dn)
		return -ENODEV;

	pdev = platform_device_register_simple("vpd", -1, NULL, 0);
	pdev->dev.of_node = fw_dn;

	vpd_kobj = kobject_create_and_add("vpd", firmware_kobj);
	if (!vpd_kobj)
		return -ENOMEM;

	memset(&ro_vpd, 0, sizeof(struct vpd_section));
	memset(&rw_vpd, 0, sizeof(struct vpd_section));

	platform_driver_register(&vpd_driver);

	return 0;
}

static void __exit platform_vpd_exit(void)
{
	vpd_section_destroy(&ro_vpd);
	vpd_section_destroy(&rw_vpd);
	kobject_del(vpd_kobj);
}

module_init(platform_vpd_init);
module_exit(platform_vpd_exit);

MODULE_AUTHOR("Google, Inc.");
MODULE_LICENSE("GPL");
