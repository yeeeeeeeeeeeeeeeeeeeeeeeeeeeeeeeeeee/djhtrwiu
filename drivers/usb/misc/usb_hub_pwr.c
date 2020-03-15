// SPDX-License-Identifier: GPL-2.0+
/*
 * USB hub power control
 *
 * Copyright (C) 2020 Ravi Chandra Sadineni <ravisadineni@chromium.org>
 *                    Matthias Kaehlcke <mka@chromium.org>
 */

#include <linux/module.h>
#include <linux/power_supply.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>
#include <linux/usb.h>
#include <linux/usb/hcd.h>
#include "../core/usb.h"

#define VENDOR_ID_REALTEK	0x0bda

struct usb_hub_pwr_dev {
	struct regulator *vdd;
	bool powered_off;
};

static int usb_hub_pwr_probe(struct usb_device *udev)
{
	struct device *dev = &udev->dev;
	struct usb_hub_pwr_dev *uhpw;
	int err;

	/* ignore supported hubs without device tree node */
	if (!dev->of_node)
		return -ENODEV;

	err = usb_generic_driver_probe(udev);
	if (err)
		return err;

	uhpw = devm_kzalloc(dev, sizeof(*uhpw), GFP_KERNEL);
	if (!uhpw)
		return -ENOMEM;

	dev_set_drvdata(&udev->dev, uhpw);

	uhpw->vdd = devm_regulator_get(dev, "vdd");
	if (IS_ERR(uhpw->vdd))
		return PTR_ERR(uhpw->vdd);

	// TODO: The regulator needs to be enabled for the hub to be probed
	// in the first place, however we still need to call regulator_enable()
	// before a later _disable() call to keep the regulator subsystem happy.
	//
	// This chicken-egg scenario stands in the way of making the driver
	// neatly unloadable, i.e. we can't disable the regulator,
	// otherwise the hub will never be probed again.
	err = regulator_enable(uhpw->vdd);
	if (err) {
		dev_err(dev, "failed to enable regulator: %d\n", err);
		return err;
	}

	return 0;
}

static int usb_hub_pwr_suspend(struct usb_device *udev, pm_message_t msg)
{
	struct usb_hub_pwr_dev *uhpw = dev_get_drvdata(&udev->dev);
	int err;

	dev_err(&udev->dev, "DBG: %s\n", __func__);
	dump_stack();

	err = usb_generic_driver_suspend(udev, msg);
	if (err)
		return err;

	// DBG: avoid plug/unplug during development
	// if (!usb_wakeup_enabled_descendants(udev)) {
	if (true) {
		usb_port_disable(udev);

		err = regulator_disable(uhpw->vdd);
		if (err) {
			dev_err(&udev->dev, "failed to disable regulator: %d\n", err);
			return err;
		}

		uhpw->powered_off = true;
	}

	return 0;
}

static int usb_hub_pwr_resume(struct usb_device *udev, pm_message_t msg)
{
	struct usb_hub_pwr_dev *uhpw = dev_get_drvdata(&udev->dev);
	int err;

	dev_err(&udev->dev, "DBG: %s\n", __func__);

	if (uhpw->powered_off) {
		err = regulator_enable(uhpw->vdd);
		if (err) {
			dev_err(&udev->dev, "failed to enable regulator: %d\n", err);
			return err;
		}

		uhpw->powered_off = false;
	}

	return usb_generic_driver_resume(udev, msg);
}

static const struct usb_device_id hub_id_table[] = {
	{ .idVendor = VENDOR_ID_REALTEK,
	  .idProduct = 0x0411, /* RTS5411 USB 3.0 */
	  .match_flags = USB_DEVICE_ID_MATCH_DEVICE },
	{ .idVendor = VENDOR_ID_REALTEK,
	  .idProduct = 0x5411, /* RTS5411 USB 2.0 */
	  .match_flags = USB_DEVICE_ID_MATCH_DEVICE },
	{},
};

MODULE_DEVICE_TABLE(usb, hub_id_table);

static struct usb_device_driver usb_hub_pwr_driver = {

	.name = "usb-hub-pwr",
	.probe = usb_hub_pwr_probe,
	.disconnect = usb_generic_driver_disconnect,
	.suspend = usb_hub_pwr_suspend,
	.resume = usb_hub_pwr_resume,
	.id_table = hub_id_table,
};

static int __init usb_hub_pwr_driver_init(void)
{
	return usb_register_device_driver(&usb_hub_pwr_driver, THIS_MODULE);
}

static void __exit usb_hub_pwr_driver_exit(void)
{
	usb_deregister_device_driver(&usb_hub_pwr_driver);
}

module_init(usb_hub_pwr_driver_init);
module_exit(usb_hub_pwr_driver_exit);

MODULE_AUTHOR("Ravi Chandra Sadineni <ravisadineni@chromium.org>, Matthias Kaehlcke <mka@chromium.org>");
MODULE_DESCRIPTION("USB Hub Power Control");
MODULE_LICENSE("GPL v2");
