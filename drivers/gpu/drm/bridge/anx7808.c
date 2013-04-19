/*
 * Copyright(c) 2012, Analogix Semiconductor. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 */

struct anx7808_data {
	int pd_gpio;
	int reset_gpio;
	int intp_gpio;
	int cable_det_gpio;
	int cable_det_irq;
	struct regulator *vdd_mydp;
	struct i2c_client *tx_p0;
	struct i2c_client *tx_p1;
	struct i2c_client *tx_p2;
	struct i2c_client *rx_p0;
	struct i2c_client *rx_p1;
};

static struct anx7808_data *anx7808;

#include <linux/i2c.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of_gpio.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>
#include "drmP.h"
#include "anx7808regs.h"

struct i2c_client *get_i2c_client(uint16_t addr)
{
	switch (addr >> 8) {
	case TX_P0:
		return anx7808->tx_p0;
	case TX_P1:
		return anx7808->tx_p1;
	case TX_P2:
		return anx7808->tx_p2;
	case RX_P0:
		return anx7808->rx_p0;
	case RX_P1:
		return anx7808->rx_p1;
	default:
		break;
	}
	return NULL;
}

uint8_t sp_read_reg(uint16_t addr)
{
	int ret = 0;
	struct i2c_client *client = get_i2c_client(addr);

	if (client == NULL) {
		DRM_ERROR("Invalid address: %04x.\n", addr);
		return 0;
	}

	ret = i2c_smbus_read_byte_data(client, addr & 0xff);
	if (ret < 0) {
		DRM_ERROR("Failed to read i2c addr=%04x.\n", addr);
		return 0;
	}

	return (uint8_t)ret;
}

void sp_write_reg(uint16_t addr, uint8_t value)
{
	int ret = 0;
	struct i2c_client *client = get_i2c_client(addr);

	i2c_smbus_write_byte_data(client, addr & 0xff, value);
	if (ret < 0)
		DRM_ERROR("Failed to write i2c addr=%04x.\n", addr);
}

void anx7808_set_bits(uint16_t addr, uint8_t bits)
{
	uint8_t c = sp_read_reg(addr);
	sp_write_reg(addr, c | bits);
}

void anx7808_clear_bits(uint16_t addr, uint8_t bits)
{
	uint8_t c = sp_read_reg(addr);
	sp_write_reg(addr, c & (~bits));
}

void sp_tx_hardware_poweron(void)
{
	DRM_DEBUG("Powering on anx7808.\n");

	gpio_set_value(anx7808->reset_gpio, 0);
	usleep_range(1000, 2000);
	gpio_set_value(anx7808->pd_gpio, 0);
	usleep_range(2000, 4000);
	regulator_enable(anx7808->vdd_mydp);
	msleep(20);
	gpio_set_value(anx7808->reset_gpio, 1);
}

int sp_tx_chip_located(void)
{
	uint16_t id;

	sp_tx_hardware_poweron();

	id = sp_read_reg(SP_TX_DEV_IDL_REG) +
	     (sp_read_reg(SP_TX_DEV_IDH_REG) << 8);
	if (id == 0x7808) {
		DRM_DEBUG("ANX7808 found.\n");
		return 0;
	} else {
		DRM_ERROR("ANX7808 not found.\n");
		return -ENODEV;
	}
}

void sp_tx_hardware_powerdown(void)
{
	DRM_DEBUG("Powering down anx7808.\n");

	gpio_set_value(anx7808->reset_gpio, 0);
	usleep_range(1000, 2000);
	regulator_disable(anx7808->vdd_mydp);
	usleep_range(5000, 10000);
	gpio_set_value(anx7808->pd_gpio, 1);
	usleep_range(1000, 2000);
}

void sp_tx_vbus_powerdown(void)
{
	DRM_DEBUG("Powering down VBUS.\n");

	anx7808_clear_bits(SP_TX_PLL_FILTER_CTRL11, V33_SWITCH_ON);
	anx7808_set_bits(SP_TX_PLL_FILTER_CTRL6,
			 P5V_PROTECT_PD | SHORT_PROTECT_PD);
}

static void anx7808_chip_initial(void)
{
	DRM_DEBUG("Initializing ANX7808.\n");

	sp_tx_vbus_powerdown();
	sp_tx_hardware_powerdown();
}

static irqreturn_t anx7808_cable_det_isr(int irq, void *data)
{
	if (gpio_get_value(anx7808->cable_det_gpio))
		DRM_DEBUG("Detected cable insertion.\n");
	else
		DRM_DEBUG("Detected cable removal.\n");

	return IRQ_HANDLED;
}

static void anx7808_free_gpios(void)
{
	if (gpio_is_valid(anx7808->cable_det_gpio))
		gpio_free(anx7808->cable_det_gpio);
	if (gpio_is_valid(anx7808->intp_gpio))
		gpio_free(anx7808->intp_gpio);
	if (gpio_is_valid(anx7808->reset_gpio))
		gpio_free(anx7808->reset_gpio);
	if (gpio_is_valid(anx7808->pd_gpio))
		gpio_free(anx7808->pd_gpio);
}

static void unregister_i2c_clients(void)
{
	if (anx7808->rx_p1)
		i2c_unregister_device(anx7808->rx_p1);
	if (anx7808->rx_p0)
		i2c_unregister_device(anx7808->rx_p0);
	if (anx7808->tx_p2)
		i2c_unregister_device(anx7808->tx_p2);
	if (anx7808->tx_p1)
		i2c_unregister_device(anx7808->tx_p1);
}

static int anx7808_init_gpio(void)
{
	int ret = 0;

	DRM_DEBUG("Initializing gpios in anx7808.\n");

	ret = gpio_request(anx7808->pd_gpio, "anx7808_pd_gpio");
	if (ret) {
		DRM_ERROR("Failed to request pd_gpio.\n");
		goto err;
	}
	gpio_direction_output(anx7808->pd_gpio, 1);

	ret = gpio_request(anx7808->reset_gpio, "anx7808_reset_gpio");
	if (ret) {
		DRM_ERROR("Failed to request reset_gpio.\n");
		goto err;
	}
	gpio_direction_output(anx7808->reset_gpio, 0);

	ret = gpio_request(anx7808->intp_gpio, "anx7808_intp_gpio");
	if (ret) {
		DRM_ERROR("Failed to request intp_gpio.\n");
		goto err;
	}
	gpio_direction_input(anx7808->intp_gpio);

	ret = gpio_request(anx7808->cable_det_gpio, "anx7808_cable_det_gpio");
	if (ret) {
		DRM_ERROR("Failed to request cable_det_gpio.\n");
		goto err;
	}
	gpio_direction_input(anx7808->cable_det_gpio);

	return 0;

err:
	anx7808_free_gpios();
	return ret;
}

static int anx7808_probe(struct i2c_client *client,
			const struct i2c_device_id *id)
{
	int ret = 0;
	struct device_node *node = client->dev.of_node;

	anx7808 = kzalloc(sizeof(struct anx7808_data), GFP_KERNEL);
	if (!anx7808) {
		DRM_ERROR("Failed to allocate platform_data.\n");
		return -ENOMEM;
	}

	anx7808->vdd_mydp = regulator_get(&client->dev, "vdd_mydp");
	if (IS_ERR(anx7808->vdd_mydp)) {
		DRM_ERROR("Failed to find regulator vdd_mydp.\n");
		ret = -EINVAL;
		goto err0;
	}

	anx7808->pd_gpio = of_get_named_gpio(node, "pd-gpio", 0);
	if (!gpio_is_valid(anx7808->pd_gpio)) {
		DRM_ERROR("Failed to locate pd-gpio.\n");
		ret = -EINVAL;
		goto err1;
	}

	anx7808->reset_gpio = of_get_named_gpio(node, "reset-gpio", 0);
	if (!gpio_is_valid(anx7808->reset_gpio)) {
		DRM_ERROR("Failed to locate reset-gpio.\n");
		ret = -EINVAL;
		goto err1;
	}

	anx7808->intp_gpio = of_get_named_gpio(node, "intp-gpio", 0);
	if (!gpio_is_valid(anx7808->intp_gpio)) {
		DRM_ERROR("Failed to locate intp-gpio.\n");
		ret = -EINVAL;
		goto err1;
	}

	anx7808->cable_det_gpio = of_get_named_gpio(node, "cable-det-gpio", 0);
	if (!gpio_is_valid(anx7808->cable_det_gpio)) {
		DRM_ERROR("Failed to locate cable-det-gpio.\n");
		ret = -EINVAL;
		goto err1;
	}

	ret = anx7808_init_gpio();
	if (ret)
		return ret;

	anx7808->tx_p0 = client;
	if (!((anx7808->tx_p0->addr) == TX_P0 >> 1)) {
		DRM_ERROR("I2C client address %02x != expected value %02x.\n",
			  anx7808->tx_p0->addr, TX_P0 >> 1);
		goto err2;
	}
	anx7808->tx_p1 = i2c_new_dummy(client->adapter, TX_P1 >> 1);
	if (!anx7808->tx_p1) {
		DRM_ERROR("Failed to reserve i2c bus %02x.\n", TX_P1 >> 1);
		ret = -EINVAL;
		goto err2;
	}
	anx7808->tx_p2 = i2c_new_dummy(client->adapter, TX_P2 >> 1);
	if (!anx7808->tx_p2) {
		DRM_ERROR("Failed to reserve i2c bus %02x.\n", TX_P2 >> 1);
		ret = -EINVAL;
		goto err2;
	}
	anx7808->rx_p0 = i2c_new_dummy(client->adapter, RX_P0 >> 1);
	if (!anx7808->rx_p0) {
		DRM_ERROR("Failed to reserve i2c bus %02x.\n", RX_P0 >> 1);
		ret = -EINVAL;
		goto err2;
	}
	anx7808->rx_p1 = i2c_new_dummy(client->adapter, RX_P1 >> 1);
	if (!anx7808->rx_p1) {
		DRM_ERROR("Failed to reserve i2c bus %02x.\n", RX_P1 >> 1);
		ret = -EINVAL;
		goto err2;
	}

	ret = sp_tx_chip_located();
	if (ret)
		goto err2;

	anx7808_chip_initial();

	anx7808->cable_det_irq = gpio_to_irq(anx7808->cable_det_gpio);
	if (anx7808->cable_det_irq < 0) {
		DRM_ERROR("Failed to get gpio irq.\n");
		goto err2;
	}

	ret = request_threaded_irq(anx7808->cable_det_irq,
				   NULL,
				   anx7808_cable_det_isr,
				   IRQF_TRIGGER_RISING | IRQF_TRIGGER_FALLING,
				   "anx7808_cable_det",
				   anx7808);
	if (ret < 0) {
		DRM_ERROR("Failed to request irq.\n");
		goto err2;
	}

	DRM_INFO("ANX7808 initialization successful.\n");

	return 0;

err2:
	unregister_i2c_clients();
err1:
	regulator_put(anx7808->vdd_mydp);
err0:
	kfree(anx7808);
	return ret;
}

static int anx7808_remove(struct i2c_client *client)
{
	anx7808_free_gpios();
	unregister_i2c_clients();
	regulator_put(anx7808->vdd_mydp);
	kfree(anx7808);
	return 0;
}

static const struct i2c_device_id anx7808_id[] = {
	{ "anx7808", 0 },
	{ }
};

MODULE_DEVICE_TABLE(i2c, anx7808_id);

static struct i2c_driver anx7808_driver = {
	.driver = {
		.name = "anx7808",
		.owner = THIS_MODULE,
	},
	.probe = anx7808_probe,
	.remove = anx7808_remove,
	.id_table = anx7808_id,
};

static int __init anx7808_init(void)
{
	int ret = 0;

	ret = i2c_add_driver(&anx7808_driver);
	if (ret < 0)
		DRM_ERROR("Failed to register anx7808 i2c driver.\n");
	return ret;
}

static void __exit anx7808_exit(void)
{
	i2c_del_driver(&anx7808_driver);
}

module_init(anx7808_init);
module_exit(anx7808_exit);

MODULE_DESCRIPTION("Slimport transmitter ANX7808 driver");
MODULE_AUTHOR("FeiWang <fwang@analogixsemi.com>");
MODULE_LICENSE("GPL");
MODULE_VERSION("V0.1");
