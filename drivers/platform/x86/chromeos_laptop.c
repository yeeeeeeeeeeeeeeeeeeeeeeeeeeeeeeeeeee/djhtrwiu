/*
 *  chromeos_laptop.c - Driver to instantiate Chromebook platform devices.
 *
 *  Copyright (C) 2011 The Chromium OS Authors
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 */
#include <linux/dmi.h>
#include <linux/i2c.h>
#include <linux/i2c/atmel_mxt_ts.h>
#include <linux/i2c/cyapa.h>
#include <linux/interrupt.h>
#include <linux/module.h>

 /* I2C addresses */
#define LUMPY_ALS_I2C_ADDR         0x44
#define LUMPY_ATMEL_TP_I2C_ADDR    0x4b
#define LUMPY_CYAPA_I2C_ADDR       0x67
static struct i2c_client *lumpy_tp;
static struct i2c_client *lumpy_als;

static struct i2c_board_info __initdata cyapa_device = {
	I2C_BOARD_INFO(CYAPA_I2C_NAME, LUMPY_CYAPA_I2C_ADDR),
	.irq		= -1,
	.flags		= I2C_CLIENT_WAKE,
};

static struct i2c_board_info __initdata als_device = {
	I2C_BOARD_INFO("isl29018", LUMPY_ALS_I2C_ADDR),
	.irq		= -1,
};

static const struct dmi_system_id lumpy[] = {
	{
		.matches = {
			DMI_MATCH(DMI_PRODUCT_NAME, "Lumpy"),
		},
	},
	{ }
};

static const u8 lumpy_mxt_config_data[] = {
	/* MXT_GEN_COMMAND(6) */
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	/* MXT_GEN_POWERCONFIG(7) */
	0xff, 0xff, 0x32,
	/* MXT_GEN_ACQUIRE(8) */
	0x06, 0x00, 0x14, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	/* MXT_TOUCH_MULTI(9) */
	0x0F, 0x00, 0x00, 0x12, 0x0C, 0x00, 0x20, 0x19, 0x01, 0x02,
	0x00, 0x02, 0x01, 0x00, 0x0a, 0x03, 0x03, 0x0a, 0x00, 0x03,
	0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x20, 0x00, 55, 55, 0x00,
	/* MXT_TOUCH_KEYARRAY(15) */
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00,
	/* MXT_SPT_COMMSCONFIG(18) */
	0x00, 0x00,
	/* MXT_SPT_GPIOPWM(19) */
	0x03, 0xDF, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	/* MXT_TOUCH_PROXIMITY(23) */
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00,
	/* MXT_SPT_SELFTEST(25)  */
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00,
	/* MXT_PROCI_GRIPSUPPRESSION(40) */
	0x00, 0x00, 0x00, 0x00, 0x00,
	/* MXT_PROCI_TOUCHSUPPRESSION(42)  */
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	/* MXT_SPT_CTECONFIG(46) */
	0x00, 0x02, 0x0a, 0x0a, 0x00, 0x00, 0x00, 0x00, 0x00,
	/* MXT_PROCI_STYLUS(47) */
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	/* MXT_PROCG_NOISESUPPRESSION(48) */
	0x01, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00
};

static struct mxt_platform_data lumpy_mxt_platform_data = {
	.x_line			= 18,
	.y_line			= 12,
	.x_size			= 102*20,
	.y_size			= 68*20,
	.blen			= 0x02,
	.threshold		= 0x14,
	.voltage		= 0,	/* 3.3V */
	.orient			= MXT_HORIZONTAL_FLIP,
	.irqflags		= IRQF_TRIGGER_FALLING,
	.config			= lumpy_mxt_config_data,
	.config_length		= sizeof(lumpy_mxt_config_data),
};

static struct i2c_board_info __initdata lumpy_mxt_device = {
	I2C_BOARD_INFO("atmel_mxt_tp", LUMPY_ATMEL_TP_I2C_ADDR),
	.platform_data = &lumpy_mxt_platform_data,
	.irq = -1,
	.flags		= I2C_CLIENT_WAKE,
};

static int __find_i2c_adap(struct device *dev, void *data)
{
	const char *name = data;
	struct i2c_adapter *adapter;
	if (strncmp(dev_name(dev), "i2c-", 4))
		return 0;
	adapter = to_i2c_adapter(dev);
	return !strncmp(adapter->name, name, strlen(name));
}

static struct i2c_client *add_smbus_device(struct i2c_adapter *adap,
					   const char *name,
					   struct i2c_board_info *info)
{
	const struct dmi_device *dmi_dev;
	const struct dmi_dev_onboard *dev_data;

	dmi_dev = dmi_find_device(DMI_DEV_TYPE_DEV_ONBOARD, name, NULL);
	if (!dmi_dev) {
		pr_err("%s failed to dmi find device %s.\n", __func__, name);
		return NULL;
	}
	dev_data = (struct dmi_dev_onboard *)dmi_dev->device_data;
	if (!dev_data) {
		pr_err("%s failed to get device data from dmi.\n", __func__);
		return NULL;
	}
	info->irq = dev_data->instance;
	pr_info("device irq # = %d\n", info->irq);
	return i2c_new_device(adap, info);
}

static int lumpy_add_devices(void)
{
	struct i2c_adapter *adapter;
	struct device *dev = NULL;
	const char *name;

	if (lumpy_tp && lumpy_als)
		return 0;

	/* First look for atmel_mxt_ts on i915 gmbus vga ddc (i2c) bus */
	name = "i915 gmbus vga";
	dev = bus_find_device(&i2c_bus_type, NULL, (void *)name,
			      __find_i2c_adap);
	if (!dev) {
		pr_err("%s: adapter \"%s\" not found\n", __func__, name);
	} else {
		/* add atmel trackpad */
		adapter = to_i2c_adapter(dev);
		lumpy_tp = add_smbus_device(adapter, "trackpad",
					    &lumpy_mxt_device);
		if (!lumpy_tp)
			pr_err("%s failed to register device %d-%02x\n",
			       __func__, adapter->nr, LUMPY_ATMEL_TP_I2C_ADDR);

		put_device(dev);
	}

	if (lumpy_tp && lumpy_als)
		return 0;

	/* find the SMBus adapter */
	name = "SMBus I801 adapter";
	dev = bus_find_device(&i2c_bus_type, NULL, (void *)name,
			      __find_i2c_adap);
	if (!dev) {
		pr_err("%s: no SMBus adapter found on system.\n", __func__);
		return -ENODEV;
	}
	adapter = to_i2c_adapter(dev);

	if (!lumpy_tp) {
		/* add cyapa trackpad */
		lumpy_tp = add_smbus_device(adapter, "trackpad",
					    &cyapa_device);
		if (!lumpy_tp)
			pr_err("%s failed to register device %d-%02x\n",
			       __func__, adapter->nr, LUMPY_CYAPA_I2C_ADDR);
	}

	if (!lumpy_als) {
		/* add isl light sensor */
		lumpy_als = add_smbus_device(adapter, "lightsensor",
					     &als_device);
		if (!lumpy_als)
			pr_err("%s failed to register device %d-%02x\n",
			       __func__, adapter->nr, LUMPY_ALS_I2C_ADDR);
	}

	put_device(dev);

	return 0;
}


static int __init chromeos_laptop_init(void)
{
	if (!dmi_check_system(lumpy)) {
		pr_debug("%s unsupported system.\n", __func__);
		return -ENODEV;
	}
	return lumpy_add_devices();
}

static void __exit chromeos_laptop_exit(void)
{
	if (lumpy_tp) {
		i2c_unregister_device(lumpy_tp);
		lumpy_tp = NULL;
	}
	if (lumpy_als) {
		i2c_unregister_device(lumpy_als);
		lumpy_als = NULL;
	}
}

module_init(chromeos_laptop_init);
module_exit(chromeos_laptop_exit);

MODULE_DESCRIPTION("Chrome OS Laptop");
MODULE_AUTHOR("bleung@chromium.org");
MODULE_LICENSE("GPL");
