/*
 * ap3223.c
 *
 * Copyright (C) 2015 Google, Inc.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * Note about the original authors:
 *
 * The driver for AP3223 was originally distributed by dyna image in a
 * different framework. This driver uses code from that driver and converts
 * it to iio framework. The non-iio driver from dyna image is not available
 * online anywhere, so there is no reference for it here. However, that driver
 * is also GPLv2. The following is part of the header found in that file
 * (The GPL notice from the original header is removed)
 *
 * >> This file is part of the AP3223, AP3212C and AP3216C sensor driver.
 * >> AP3426 is combined proximity and ambient light sensor.
 * >> AP3216C is combined proximity, ambient light sensor and IRLED.
 * >>
 * >> Contact: John Huang <john.huang@dyna-image.com>
 * >>	       Templeton Tsai <templeton.tsai@dyna-image.com>
 *
 * Another author initials mentioned in that file was just YC (and no name).
 *
 * Not sure for what kernel version the driver from dyna image was written for.
 * Vic Lee <Vic_Lee@asus.com> made modifications to it to run on 3.14.
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/i2c.h>
#include <linux/iio/iio.h>
#include <linux/iio/sysfs.h>
#include <linux/mutex.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/of_gpio.h>
#include <linux/timer.h>
#include <linux/gpio.h>
#include <linux/device.h>

#include "ap3223.h"

#define AP3223_DRV_NAME "ap3223"

struct ap3223_data {
	struct i2c_client *client;
	u8 reg_cache[AP3223_NUM_CACHABLE_REGS];
	int cali;
};

static u8 ap3223_regs[AP3223_NUM_CACHABLE_REGS] = {
	0x00, 0x01, 0x02, 0x06, 0x0A,
	0x0B, 0x0C, 0x0D, 0x0E, 0x0F,
	0x10, 0x14, 0x1A, 0x1B, 0x1C,
	0x1D, 0x20, 0x21, 0x22, 0x23,
	0x24, 0x25, 0x26, 0x28, 0x29,
	0x2A, 0x2B, 0x2C, 0x2D, 0x30,
	0x32
};

static u8 init_reg_config[] = {
	0x00, 0x03,
	0x10, 0x20,
	0X1A, 0xE8,
	0x1B, 0x03,
	0x1C, 0xD0,
	0x1D, 0x07,
	0x20, 0x04,
	0x21, 0x03,
	0x22, 0x01,
	0x23, 0x03,
	0x25, 0x0B,
	0x2A, 0x64,
	0x2C, 0xF4,
	0x2D, 0x00
};

static int ap3223_range[] = { 65535, 16383, 4095, 1023 };

#define FIND_REG_IDX(addr, regs, idx)	{ \
	int i; \
	for (i = 0; i < sizeof(ap3223_regs); i++) { \
		if (addr == regs[i]) { \
			idx = i; \
			break; \
		} \
	} \
}

#define AP3223_LIGHT_CHANNEL {				\
	.type = IIO_LIGHT,				\
	.info_mask_separate = BIT(IIO_CHAN_INFO_RAW),	\
}

#define AP3223_PROXIMITY_CHANNEL {			\
	.type = IIO_PROXIMITY,				\
	.info_mask_separate = BIT(IIO_CHAN_INFO_RAW),	\
}

static const struct iio_chan_spec ap3223_channels[] = {
	AP3223_LIGHT_CHANNEL,
	AP3223_PROXIMITY_CHANNEL,
};

static int __ap3223_read_reg(struct i2c_client *client,
			     u32 reg, u8 mask, u8 shift)
{
	struct ap3223_data *data = iio_priv(i2c_get_clientdata(client));
	u8 idx = 0xff;

	FIND_REG_IDX(reg, ap3223_regs, idx);

	return (data->reg_cache[idx] & mask) >> shift;
}

static int __ap3223_write_reg(struct i2c_client *client,
			      u32 reg, u8 mask, u8 shift, u8 val)
{
	struct ap3223_data *data = iio_priv(i2c_get_clientdata(client));
	int ret = 0;
	u8 tmp;
	u8 idx = 0xff;

	FIND_REG_IDX(reg, ap3223_regs, idx);

	if (idx >= sizeof(ap3223_regs))
		return -EINVAL;

	tmp = data->reg_cache[idx];
	tmp &= ~mask;
	tmp |= val << shift;

	ret = i2c_smbus_write_byte_data(client, reg, tmp);
	if (!ret)
		data->reg_cache[idx] = tmp;

	return ret;
}

static int ap3223_get_mode(struct i2c_client *client)
{
	return __ap3223_read_reg(client, AP3223_REG_SYS_CONF,
				 AP3223_REG_SYS_CONF_MASK,
				 AP3223_REG_SYS_CONF_SHIFT);
}

static int ap3223_set_mode(struct i2c_client *client, int mode)
{
	return __ap3223_write_reg(client, AP3223_REG_SYS_CONF,
				  AP3223_REG_SYS_CONF_MASK,
				  AP3223_REG_SYS_CONF_SHIFT, mode);
}

static int ap3223_get_range(struct i2c_client *client)
{
	u8 idx = __ap3223_read_reg(client, AP3223_REG_ALS_CONF,
				   AP3223_ALS_RANGE_MASK,
				   AP3223_ALS_RANGE_SHIFT);
	return ap3223_range[idx];
}

static int ap3223_set_range(struct i2c_client *client, int range)
{
	return __ap3223_write_reg(client, AP3223_REG_ALS_CONF,
				  AP3223_ALS_RANGE_MASK,
				  AP3223_ALS_RANGE_SHIFT, range);
}

static int ap3223_get_adc_value(struct i2c_client *client)
{
	unsigned int lsb, msb, val;
	unsigned int tmp, range;
	struct ap3223_data *data = iio_priv(i2c_get_clientdata(client));

	lsb = i2c_smbus_read_byte_data(client, AP3223_REG_ALS_DATA_LOW);

	if (lsb < 0)
		return lsb;

	msb = i2c_smbus_read_byte_data(client, AP3223_REG_ALS_DATA_HIGH);

	if (msb < 0)
		return msb;

	range = ap3223_get_range(client);

	tmp = (((msb << 8) | lsb) * range) >> 16;
	tmp = tmp * data->cali / 100;
	val = tmp;

	return val;
}

static int ap3223_get_object(struct i2c_client *client)
{
	int val;

	val = i2c_smbus_read_byte_data(client, AP3223_OBJ_COMMAND);
	val &= AP3223_OBJ_MASK;

	return val >> AP3223_OBJ_SHIFT;
}

/* Software Reset */
static inline void ap3223_sw_reset(struct i2c_client *client)
{
	i2c_smbus_write_byte_data(client, 0x0, 0x4);
}

static int ap3223_init_client(struct i2c_client *client)
{
	struct ap3223_data *data = iio_priv(i2c_get_clientdata(client));
	int i;

	dev_dbg(&client->dev, "AP3223 : Initializing Client ..\n");

	/* Read all the registers once to fill the cache.
	 * Even if one of the read fails, we consider the init failed */
	for (i = 0; i < sizeof(ap3223_regs); i++) {
		int v = i2c_smbus_read_byte_data(client, ap3223_regs[i]);

		if (v < 0)
			return -ENODEV;

		data->reg_cache[i] = v;
	}

	/* set defaults */
	ap3223_set_range(client, AP3223_ALS_RANGE_0);
	ap3223_set_mode(data->client, AP3223_SYS_DEV_DOWN);

	return 0;
}

static int ap3223_read_raw(struct iio_dev *indio_dev,
			   struct iio_chan_spec const *chan, int *val,
			   int *val2, long mask)
{
	struct ap3223_data *data = iio_priv(indio_dev);

	switch (chan->type) {
	case IIO_LIGHT:
		switch (mask) {
		case IIO_CHAN_INFO_RAW:
			if (ap3223_get_mode(data->client) ==
			    AP3223_SYS_DEV_DOWN) {
				dev_err(&indio_dev->dev,
					"Please power up first\n");
				return -EINVAL;
			}
			*val = ap3223_get_adc_value(data->client);
			return IIO_VAL_INT;
		}
		break;

	case IIO_PROXIMITY:
		switch (mask) {
		case IIO_CHAN_INFO_RAW:
			*val = ap3223_get_object(data->client);
			dev_info(&data->client->dev,
				 "%s\n", *val ? "Object Near" : "Object Far");
			return IIO_VAL_INT;
		}
		break;

	default:
		break;
	}
	return -EINVAL;
}

static const struct iio_info ap3223_info = {
	.driver_module  = THIS_MODULE,
	.read_raw       = ap3223_read_raw,
};

static void ap3223_init_reg_config(struct i2c_client *client)
{
	int i;

	for (i = 0; i < sizeof(init_reg_config); i += 2) {
		__ap3223_write_reg(client, init_reg_config[i], 0xff,
					 0, init_reg_config[i + 1]);
	}
}

static int ap3223_init(struct ap3223_data *data)
{
	struct i2c_client *client = data->client;
	struct i2c_adapter *adapter = to_i2c_adapter(client->dev.parent);
	struct iio_dev *indio_dev = i2c_get_clientdata(data->client);
	int err = 0;

	if (!i2c_check_functionality(adapter, I2C_FUNC_SMBUS_BYTE)) {
		err = -EIO;
		goto exit_free_gpio;
	}

	ap3223_sw_reset(client);

	err = ap3223_init_client(client);
	if (err)
		goto exit_free;

	ap3223_init_reg_config(client);

	dev_info(&client->dev, "%s : driver enabled\n", AP3223_DRV_NAME);

	return 0;

exit_free:
	devm_iio_device_free(&client->dev, indio_dev);

exit_free_gpio:
	return err;
}

static int ap3223_probe(struct i2c_client *client,
			const struct i2c_device_id *id)
{
	struct ap3223_data *data;
	struct iio_dev *indio_dev;
	int ret;

	indio_dev = devm_iio_device_alloc(&client->dev, sizeof(*data));
	if (!indio_dev)
		return -ENOMEM;

	data = iio_priv(indio_dev);
	i2c_set_clientdata(client, indio_dev);
	data->client = client;

	data->cali = AP3223_DEFAULT_CAL;

	indio_dev->dev.parent = &client->dev;
	indio_dev->info = &ap3223_info;
	indio_dev->name = AP3223_DRV_NAME;
	indio_dev->channels = ap3223_channels;
	indio_dev->num_channels = ARRAY_SIZE(ap3223_channels);
	indio_dev->modes = INDIO_DIRECT_MODE;

	ret = ap3223_init(data);
	if (ret < 0) {
		dev_err(&client->dev, "ap3223 chip init failed\n");
		return ret;
	}

	return devm_iio_device_register(&client->dev, indio_dev);
}

static int ap3223_remove(struct i2c_client *client)
{
	struct iio_dev *indio_dev = i2c_get_clientdata(client);
	struct ap3223_data *data = iio_priv(indio_dev);

	ap3223_sw_reset(data->client);
	ap3223_set_mode(data->client, 0);

	devm_iio_device_unregister(&client->dev, indio_dev);
	devm_iio_device_free(&client->dev, indio_dev);

	return 0;
}

static const struct i2c_device_id ap3223_id[] = {
	{AP3223_DRV_NAME, 0},
	{}
};
MODULE_DEVICE_TABLE(i2c, ap3223_id);

static struct i2c_driver ap3223_driver = {
	.driver = {
		.name = AP3223_DRV_NAME,
		.owner = THIS_MODULE,
	},
	.probe          = ap3223_probe,
	.remove         = ap3223_remove,
	.id_table       = ap3223_id,
};

module_i2c_driver(ap3223_driver);

MODULE_AUTHOR("Suresh Rajashekara <sureshraj@google.com>");
MODULE_DESCRIPTION("AP3223 Ambient Light and Proximity Sensor Driver");
MODULE_LICENSE("GPL v2");
