// SPDX-License-Identifier: GPL-2.0+
/*
 * Onboard richtek hub control
 *
 * Copyright (C) 2020 Ravi Chandra Sadineni <ravisadineni@chromium.org>
 */

/* Standard include files */
#include <linux/module.h>
#include <linux/power_supply.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>
#include <linux/usb.h>
#include "../core/usb.h"

MODULE_AUTHOR("Ravi Chandra Sadineni <ravisadineni@chromium.org>");
MODULE_DESCRIPTION("Onboard Richtek Hub Control");
MODULE_LICENSE("GPL");

#define RICHTEK_VENDOR_ID			0x0bda	/* Richtek */

#ifdef CONFIG_PM
extern unsigned usb_wakeup_enabled_descendants(struct usb_device *udev);
#endif

static const struct usb_device_id rk_hub_id_table[] = {
	{ .idVendor = RICHTEK_VENDOR_ID,
	  .match_flags = USB_DEVICE_ID_MATCH_VENDOR },
	{},
};

MODULE_DEVICE_TABLE(usb, rk_hub_id_table);

struct hub_data {
	struct regulator *vcc;
	bool is_hub_power_gated;
};

static int hub_probe(struct usb_device *udev)
{
    struct device *dev = &udev->dev;
    struct hub_data *data;
	int err;

	err = usb_generic_driver_probe(udev);
	if (err)
		return err;
    data = devm_kzalloc(dev, sizeof(*data), GFP_KERNEL);
    if (data == NULL)
		return -ENOMEM;

    data->vcc = devm_regulator_get(dev, "vcc");
    if (IS_ERR(data->vcc))
		return PTR_ERR(data->vcc);

	dev_set_drvdata(&udev->dev, data);
    return 0;
}

#ifdef	CONFIG_PM
static int hub_suspend(struct usb_device *udev, pm_message_t msg)
{
    struct device *dev = &udev->dev;
    struct hub_data *data = dev_get_drvdata(dev);
	int err;

	err = usb_generic_driver_suspend(udev, msg);
	if (err)
		return err;
	if (!usb_wakeup_enabled_descendants(udev)) {
		usb_port_disable(udev);
		err = regulator_disable(data->vcc);
		if (!err)
			data->is_hub_power_gated = true;  
	}
    return err;
}

static int hub_resume(struct usb_device *udev, pm_message_t msg)
{
    struct device *dev = &udev->dev;
    struct hub_data *data = dev_get_drvdata(dev);
	int err;

	if (data->is_hub_power_gated) {
		err = regulator_enable(data->vcc);
		if (err)
			return err;
		data->is_hub_power_gated = false;
	}
	return usb_generic_driver_resume(udev, msg);
}
#endif

static struct usb_device_driver rk_hub_driver = {

	.name	= "richtek-hub-controller",
	.probe		= hub_probe,
	.disconnect = usb_generic_driver_disconnect,
#ifdef	CONFIG_PM
	.suspend = hub_suspend,
	.resume = hub_resume,
#endif
	.supports_autosuspend = 1,
    .id_table =	rk_hub_id_table,
    .generic_subclass = 0,
};

static int __init rk_hub_driver_init(void)
{
	return usb_register_device_driver(&rk_hub_driver, THIS_MODULE);
}

static void __exit rk_hub_driver_exit(void)
{
	usb_deregister_device_driver(&rk_hub_driver);
}

module_init(rk_hub_driver_init);
module_exit(rk_hub_driver_exit);
