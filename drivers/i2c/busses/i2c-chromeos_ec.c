/*
 *  Copyright (C) 2012 Google, Inc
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
 *
 * Expose an I2C passthrough to the ChromeOS EC.
 */

#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/mfd/chromeos_ec.h>
#include <linux/mfd/chromeos_ec_commands.h>
#include <linux/of_i2c.h>
#include <linux/platform_device.h>
#include <linux/slab.h>

struct ec_i2c_device {
	struct device *dev;
	struct i2c_adapter adap;
	struct chromeos_ec_device *ec;
};

static int ec_i2c_xfer(struct i2c_adapter *adap, struct i2c_msg i2c_msgs[],
		       int num)
{
	struct ec_i2c_device *bus = adap->algo_data;

	if (num && (i2c_msgs[0].addr == 0xb)) {
#if 0
		int i;
		dev_warn(bus->dev, "BATT PASSTHROUGH %d\n", num);
		for (i = 0; i < num; i++)
			dev_warn(bus->dev, "BATT %d/%02x len %d flags %04x : %02x ...\n",
				i, i2c_msgs[i].addr,
				i2c_msgs[i].len, i2c_msgs[i].flags,
				i2c_msgs[i].len ? i2c_msgs[i].buf[0] : 0xee);
#endif

		if ((num == 1) && (i2c_msgs[0].len == 0))
			return 0;

		if ((num == 1) && ((i2c_msgs[0].flags & I2C_M_RD) == 0) &&
			(i2c_msgs[0].len == 3)) {
			dev_warn(bus->dev,"SBS WR @%02x : %02x %02x\n", i2c_msgs[0].buf[0], i2c_msgs[0].buf[1], i2c_msgs[0].buf[2]);
			return bus->ec->command_send(bus->ec,
				EC_CMD_SB_WRITE_WORD, i2c_msgs[0].buf,
				i2c_msgs[0].len);
		}

		if ((num == 2) && ((i2c_msgs[0].flags & I2C_M_RD) == 0) &&
			(i2c_msgs[0].len == 1) && (i2c_msgs[1].flags & I2C_M_RD)
			&& (i2c_msgs[1].len == 2)) {
			int ret = bus->ec->command_sendrecv(bus->ec,
				EC_CMD_SB_READ_WORD,
				i2c_msgs[0].buf, i2c_msgs[0].len,
				i2c_msgs[1].buf, i2c_msgs[1].len);
			dev_warn(bus->dev,"SBS RD @%02x : %02x %02x\n", i2c_msgs[0].buf[0], i2c_msgs[1].buf[0], i2c_msgs[1].buf[1]);
			return ret;
#if 0
			return bus->ec->command_sendrecv(bus->ec,
				EC_CMD_SB_READ_WORD,
				i2c_msgs[0].buf, i2c_msgs[0].len,
				i2c_msgs[1].buf, i2c_msgs[1].len);
#endif
		}

		if ((num == 2) && ((i2c_msgs[0].flags & I2C_M_RD) == 0) &&
			(i2c_msgs[0].len == 1) && (i2c_msgs[1].flags & I2C_M_RD)) {
			int ret = bus->ec->command_sendrecv(bus->ec,
				EC_CMD_SB_READ_BLOCK,
				i2c_msgs[0].buf, i2c_msgs[0].len,
				i2c_msgs[1].buf+1, i2c_msgs[1].len);
			i2c_msgs[1].buf[i2c_msgs[1].len - 1] = 0;
			i2c_msgs[1].buf[0] = strlen(i2c_msgs[1].buf+1);
			dev_warn(bus->dev,"SBS STR @%02x : %s\n", i2c_msgs[0].buf[0], &i2c_msgs[1].buf[1]);
			return ret;
#if 0
			dev_warn(bus->dev,"SBS STR @%02x : DUMMY\n", i2c_msgs[0].buf[0]);
			i2c_msgs[1].buf[0] = sizeof("DUMMY");
			strcpy(&i2c_msgs[1].buf[1],"DUMMY");
			return 0;
#endif
		}
	}

	return bus->ec->command_i2c(bus->ec, i2c_msgs, num);
}

static u32 ec_i2c_functionality(struct i2c_adapter *adap)
{
	return I2C_FUNC_I2C | I2C_FUNC_SMBUS_EMUL;
}

static const struct i2c_algorithm ec_i2c_algorithm = {
	.master_xfer	= ec_i2c_xfer,
	.functionality	= ec_i2c_functionality,
};

static int __devinit ec_i2c_probe(struct platform_device *pdev)
{
	struct chromeos_ec_device *ec = dev_get_drvdata(pdev->dev.parent);
	struct device *dev = ec->dev;
	struct ec_i2c_device *bus = NULL;
	int err;

	dev_dbg(dev, "EC I2C pass-through probing\n");

	bus = kzalloc(sizeof(*bus), GFP_KERNEL);
	if (bus == NULL) {
		err = -ENOMEM;
		dev_err(dev, "cannot allocate bus device\n");
		goto fail;
	}

	bus->ec = ec;
	bus->dev = dev;

	bus->adap.owner   = THIS_MODULE;
	bus->adap.retries = 3;
	bus->adap.nr = 0;
	strlcpy(bus->adap.name, "cros_ec_i2c", sizeof(bus->adap.name));
	bus->adap.algo = &ec_i2c_algorithm;
	bus->adap.algo_data = bus;
	bus->adap.dev.parent = &pdev->dev;
	bus->adap.dev.of_node = dev->of_node;
	err = i2c_add_adapter(&bus->adap);
	if (err) {
		dev_err(dev, "cannot register i2c adapter\n");
		goto fail_reg;
	}
	platform_set_drvdata(pdev, bus);

	dev_info(&pdev->dev, "%s: Chrome EC I2C pass-through adapter\n",
		 dev_name(bus->dev));

	of_i2c_register_devices(&bus->adap);

	return 0;
fail_reg:
	kfree(bus);
fail:
	return err;
}

static int __exit ec_i2c_remove(struct platform_device *dev)
{
	struct ec_i2c_device *bus = platform_get_drvdata(dev);

	platform_set_drvdata(dev, NULL);

	i2c_del_adapter(&bus->adap);
	kfree(bus);

	return 0;
}

static struct platform_driver ec_i2c_driver = {
	.probe = ec_i2c_probe,
	.remove = __exit_p(ec_i2c_remove),
	.driver = {
		.name = "cros_ec-i2c",
	},
};


module_platform_driver(ec_i2c_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("EC I2C pass-through driver");
MODULE_ALIAS("platform:cros_ec-i2c");
