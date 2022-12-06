// SPDX-License-Identifier: GPL-2.0
// RGB keyboard driver for ChromeOS
//
// Copyright (C) 2022 Google, Inc.

#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/slab.h>
#include <linux/module.h>
#include <linux/printk.h>
#include <linux/usb.h>

#define DRV_NAME "cros-rgb-keyboard"

/* vendor ID */
#define ID_GOOGLE 0x18d1
/* product ID */
#define ID_PRISM 0x5022

static const struct usb_device_id cros_rgb_keyboard_table[] = {
	{USB_DEVICE(ID_GOOGLE, ID_PRISM)},
	{} // terminating null entry
};

struct cros_rgb_keyboard {
	struct usb_device *udev;
	struct usb_interface *intf;
};

static struct usb_driver cros_rgb_keyboard_driver;
static struct usb_class_driver cros_rgb_keyboard_class;

static int cros_rgb_keyboard_probe(struct usb_interface *intf, const struct usb_device_id *id)
{
	struct usb_device *udev = interface_to_usbdev(intf);
	struct cros_rgb_keyboard *dev;
	int retval;

	printk("=====CROS_RGB_KEYBOARD PROBE=====");

	dev = kzalloc(sizeof(struct cros_rgb_keyboard), GFP_KERNEL);
	if (!dev) {
		retval = -ENOMEM;
		goto error;
	}

	usb_enable_autosuspend(udev);
	dev->udev = usb_get_dev(udev);
	dev->intf = intf;
	usb_set_intfdata(intf, dev);

	retval = usb_register_dev(intf, &cros_rgb_keyboard_class);
	if (retval)
		goto error;
	return 0;

error:
	kfree(dev);
	return retval;
}

static void cros_rgb_keyboard_disconnect(struct usb_interface *intf)
{
	struct cros_rgb_keyboard *dev;

	printk("=====CROS_RGB_KEYBOARD DISCONNECT=====");

	dev = usb_get_intfdata(intf);
	usb_deregister_dev(intf, &cros_rgb_keyboard_class);
	usb_set_intfdata(intf, NULL);
	usb_put_dev(dev->udev);
	kfree(dev);
}

static int cros_rgb_keyboard_suspend(struct usb_interface *intf, pm_message_t message)
{
	printk("=====CROS_RGB_KEYBOARD SUSPEND=====");
	return 0;
}

static int cros_rgb_keyboard_resume(struct usb_interface *intf)
{
	printk("=====CROS_RGB_KEYBOARD RESUME=====");
	return 0;
}

static int cros_rgb_keyboard_open(struct inode *inode, struct file *file)
{
	struct cros_rgb_keyboard *dev;
	struct usb_interface *intf;
	int subminor, r;

	printk("=====CROS_RGB_KEYBOARD OPEN=====");
	subminor = iminor(inode);

	intf = usb_find_interface(&cros_rgb_keyboard_driver, subminor);
	if (!intf) {
		pr_err("CROS_RGBKB: %s - error, can't find device for minor %d\n",
		       __func__, subminor);
		return -ENODEV;
	}

	dev = usb_get_intfdata(intf);

	r = usb_autopm_get_interface(intf);
	if (r < 0) {
		return r;
	}

	file->private_data = dev;
	return 0;
}

static int cros_rgb_keyboard_release(struct inode *inode, struct file *file)
{
	struct cros_rgb_keyboard *dev;

	printk("=====CROS_RGB_KEYBOARD RELEASE=====");
	dev = file->private_data;
	if (dev == NULL)
		return -ENODEV;

	usb_autopm_put_interface(dev->intf);
	return 0;
}

/* usb specific object needed to register this driver with the usb subsystem */
static struct usb_driver cros_rgb_keyboard_driver = {
	.name = DRV_NAME,
	.id_table = cros_rgb_keyboard_table,
	.probe = cros_rgb_keyboard_probe,
	.disconnect = cros_rgb_keyboard_disconnect,
	.suspend = cros_rgb_keyboard_suspend,
	.resume = cros_rgb_keyboard_resume,
	.reset_resume = cros_rgb_keyboard_resume,
	.supports_autosuspend = 1,
	.disable_hub_initiated_lpm = 0,
};

static const struct file_operations cros_rgb_keyboard_fops = {
	.owner = THIS_MODULE,
	.open = cros_rgb_keyboard_open,
	.release = cros_rgb_keyboard_release,
};

static struct usb_class_driver cros_rgb_keyboard_class = {
	.name = "cros-rgb-keyboard%d",
	.fops = &cros_rgb_keyboard_fops,
	.minor_base = 0,
};

module_usb_driver(cros_rgb_keyboard_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("ChromeOS RGB keyboard driver");
