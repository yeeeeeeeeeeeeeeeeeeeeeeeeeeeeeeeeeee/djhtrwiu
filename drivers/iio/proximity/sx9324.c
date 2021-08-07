// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright 2021 Google LLC.
 *
 * Driver for Semtech's SX9324 capacitive proximity/button solution.
 * Based on SX9310 driver and copy of datasheet at:
 * https://edit.wpgdadawant.com/uploads/news_file/program/2019/30184/tech_files/program_30184_suggest_other_file.pdf
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 as published by
 * the Free Software Foundation.
 */

#include <linux/acpi.h>
#include <linux/bitfield.h>
#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/irq.h>
#include <linux/gpio/consumer.h>
#include <linux/kernel.h>
#include <linux/log2.h>
#include <linux/module.h>
#include <linux/pm.h>
#include <linux/regmap.h>
#include <linux/slab.h>

#include <linux/iio/buffer.h>
#include <linux/iio/events.h>
#include <linux/iio/iio.h>
#include <linux/iio/sysfs.h>
#include <linux/iio/trigger.h>
#include <linux/iio/triggered_buffer.h>
#include <linux/iio/trigger_consumer.h>

#define SX9324_DRIVER_NAME		"sx9324"

#define SX9324_IRQ_NAME			"sx9324_event"

/* Register definitions. */
#define SX9324_REG_IRQ_SRC		0x00
#define SX9324_REG_STAT0		0x01
#define SX9324_REG_STAT1		0x02
#define SX9324_REG_STAT2		0x03
#define SX9324_REG_STAT2_COMPSTAT_MASK	GENMASK(3, 0)
#define SX9324_REG_STAT3		0x04
#define SX9324_CONVDONE_IRQ		BIT(3)
#define SX9324_FAR_IRQ			BIT(5)
#define SX9324_CLOSE_IRQ		BIT(6)
#define SX9324_REG_IRQ_MSK		0x05
#define SX9324_REG_IRQ_CFG0		0x06
#define SX9324_REG_IRQ_CFG1		0x07
#define SX9324_REG_IRQ_CFG2		0x08

#define SX9324_REG_GNRL_CTRL0		0x10
#define SX9324_REG_GNRL_CTRL0_SCANPERIOD_MASK GENMASK(4, 0)
#define SX9324_REG_GNRL_CTRL1		0x11
#define SX9324_REG_GNRL_CTRL1_PHEN_MASK GENMASK(3, 0)

#define SX9324_REG_I2C_ADDR		0x14
#define SX9324_REG_CLK_SPRD		0x15

#define SX9324_REG_AFE_CTRL0		0x20
#define SX9324_REG_AFE_CTRL1		0x21
#define SX9324_REG_AFE_CTRL2		0x22
#define SX9324_REG_AFE_CTRL3		0x23
#define SX9324_REG_AFE_CTRL4		0x24
#define SX9324_REG_AFE_CTRL5		0x25
#define SX9324_REG_AFE_CTRL6		0x26
#define SX9324_REG_AFE_CTRL7		0x27
#define SX9324_REG_AFE_PH0		0x28
#define SX9324_REG_AFE_PH1		0x29
#define SX9324_REG_AFE_PH2		0x2a
#define SX9324_REG_AFE_PH3		0x2b
#define SX9324_REG_AFE_CTRL8		0x2c
#define SX9324_REG_AFE_CTRL9		0x2d

#define SX9324_REG_PROX_CTRL0		0x30
#define SX9324_REG_PROX_CTRL0_GAIN_MASK  GENMASK(5, 3)
#define SX9324_REG_PROX_CTRL1		0x31
#define SX9324_REG_PROX_CTRL2		0x32
#define SX9324_REG_PROX_CTRL3		0x33
#define SX9324_REG_PROX_CTRL4		0x34
#define SX9324_REG_PROX_CTRL5		0x35
#define SX9324_REG_PROX_CTRL5_HYST_MASK  GENMASK(5, 4)
#define SX9324_REG_PROX_CTRL5_CLOSE_DEBOUNCE_MASK  GENMASK(3, 2)
#define SX9324_REG_PROX_CTRL5_FAR_DEBOUNCE_MASK  GENMASK(1, 0)
#define SX9324_REG_PROX_CTRL6		0x36
#define SX9324_REG_PROX_CTRL7		0x37

#define SX9324_REG_ADV_CTRL0		0x40
#define SX9324_REG_ADV_CTRL1		0x41
#define SX9324_REG_ADV_CTRL2		0x42
#define SX9324_REG_ADV_CTRL3		0x43
#define SX9324_REG_ADV_CTRL4		0x44
#define SX9324_REG_ADV_CTRL5		0x45
#define SX9324_REG_ADV_CTRL6		0x46
#define SX9324_REG_ADV_CTRL7		0x47
#define SX9324_REG_ADV_CTRL8		0x48
#define SX9324_REG_ADV_CTRL9		0x49
#define SX9324_REG_ADV_CTRL10		0x4a
#define SX9324_REG_ADV_CTRL11		0x4b
#define SX9324_REG_ADV_CTRL12		0x4c
#define SX9324_REG_ADV_CTRL13		0x4d
#define SX9324_REG_ADV_CTRL14		0x4e
#define SX9324_REG_ADV_CTRL15		0x4f
#define SX9324_REG_ADV_CTRL16		0x50
#define SX9324_REG_ADV_CTRL17		0x51
#define SX9324_REG_ADV_CTRL18		0x52
#define SX9324_REG_ADV_CTRL19		0x53
#define SX9324_REG_ADV_CTRL20		0x54

#define SX9324_REG_PHASE_SEL		0x60

#define SX9324_REG_USEFUL_MSB		0x61
#define SX9324_REG_USEFUL_LSB		0x62

#define SX9324_REG_AVG_MSB		0x63
#define SX9324_REG_AVG_LSB		0x64

#define SX9324_REG_DIFF_MSB		0x65
#define SX9324_REG_DIFF_LSB		0x66

#define SX9324_REG_OFFSET_MSB		0x67
#define SX9324_REG_OFFSET_LSB		0x68

#define SX9324_REG_SAR_MSB		0x69
#define SX9324_REG_SAR_LSB		0x6a

#define SX9324_REG_RESET		0x9f
/* Write this to REG_RESET to do a soft reset. */
#define SX9324_SOFT_RESET		0xde

#define SX9324_REG_WHOAMI		0xfa
#define   SX9324_WHOAMI_VALUE				0x23
#define SX9324_REG_REVISION		0xfe



/* 4 channels, as defined in STAT0: PH0, PH1, PH2 and PH3. */
#define SX9324_NUM_CHANNELS		4
/* 3 CS pins: CS0, CS1, CS2. */
#define SX9324_NUM_PINS			3

struct sx9324_reg_config {
	const char *register_name;
	u8 reg;
	u8 def;
};

struct sx9324_data {
	struct mutex mutex;
	struct i2c_client *client;
	struct iio_trigger *trig;
	struct regmap *regmap;
	struct regulator_bulk_data supplies[2];
	/*
	 * Last reading of the proximity status for each channel.
	 * We only send an event to user space when this changes.
	 */
	unsigned long chan_prox_stat;
	bool trigger_enabled;
	/* Ensure correct alignment of timestamp when present. */
	struct {
#ifndef REMOVE_AFTER_DEBUG
		__be16 channels[SX9324_NUM_CHANNELS + 1];
#else
		__be16 channels[SX9324_NUM_CHANNELS];
#endif
		s64 ts __aligned(8);
	} buffer;
	/* Remember which phases are enabled during a suspend. */
	unsigned int suspend_reg_gnrl_ctrl1;
	struct completion completion;
	unsigned long chan_read;
	unsigned long chan_event;
};

static const struct iio_event_spec sx9324_events[] = {
	{
		.type = IIO_EV_TYPE_THRESH,
		.dir = IIO_EV_DIR_RISING,
		.mask_shared_by_all = BIT(IIO_EV_INFO_PERIOD),
	},
	{
		.type = IIO_EV_TYPE_THRESH,
		.dir = IIO_EV_DIR_FALLING,
		.mask_shared_by_all = BIT(IIO_EV_INFO_PERIOD),
	},
	{
		.type = IIO_EV_TYPE_THRESH,
		.dir = IIO_EV_DIR_EITHER,
		.mask_separate = BIT(IIO_EV_INFO_ENABLE) |
				 BIT(IIO_EV_INFO_HYSTERESIS) |
				 BIT(IIO_EV_INFO_VALUE),
	},
};

#define SX9324_CHANNEL(idx)						\
	{								\
		.type = IIO_PROXIMITY,					\
		.info_mask_separate = BIT(IIO_CHAN_INFO_RAW) |		\
				      BIT(IIO_CHAN_INFO_HARDWAREGAIN),	\
		.info_mask_shared_by_all = BIT(IIO_CHAN_INFO_SAMP_FREQ),\
		.info_mask_separate_available =				\
			BIT(IIO_CHAN_INFO_HARDWAREGAIN),		\
		.indexed = 1,						\
		.channel = idx,						\
		.address = SX9324_REG_DIFF_MSB,				\
		.event_spec = sx9324_events,				\
		.num_event_specs = ARRAY_SIZE(sx9324_events),		\
		.scan_index = idx,					\
		.scan_type = {						\
			.sign = 's',					\
			.realbits = 12,					\
			.storagebits = 16,				\
			.endianness = IIO_BE,				\
		},							\
	}

#ifndef REMOVE_AFTER_DEBUG
/*
 * Add a temperature channel on phase 3. It allows checking if the
 * chip is working properly (even if antennas are not connected, or
 * settings are not right).
 *
 * To enable, bit 6 of Phase 3 as to be set:
 * echo 0x40 > sx9324_AFE_PH3
 */
#define SX9324_TEMP_CHANNEL						\
	{								\
		.type = IIO_TEMP,					\
		.info_mask_separate = BIT(IIO_CHAN_INFO_RAW),		\
		.info_mask_shared_by_type = BIT(IIO_CHAN_INFO_SCALE),	\
		.info_mask_shared_by_all = BIT(IIO_CHAN_INFO_SAMP_FREQ),\
		.channel = 3,						\
		.address = SX9324_REG_USEFUL_MSB,			\
		.scan_index = 4,					\
		.scan_type = {						\
			.sign = 's',					\
			.realbits = 12,					\
			.storagebits = 16,				\
			.endianness = IIO_BE,				\
		},							\
	}
#endif

static const struct iio_chan_spec sx9324_channels[] = {
	SX9324_CHANNEL(0),			/* Phase 0 */
	SX9324_CHANNEL(1),			/* Phase 1 */
	SX9324_CHANNEL(2),			/* Phase 2 */
	SX9324_CHANNEL(3),			/* Phase 3 */
#ifndef REMOVE_AFTER_DEBUG
	SX9324_TEMP_CHANNEL,			/* Temperature on Phase 3 */
	IIO_CHAN_SOFT_TIMESTAMP(5),
#else
	IIO_CHAN_SOFT_TIMESTAMP(5),
#endif
};

static char *sx9324_cs_pin_usage[] = { "HZ", "Input", "Shield", "GND" };

static ssize_t sx9324_phase_configuration_show(struct device *dev,
		struct device_attribute *attr,
		char *buf)
{
	struct iio_dev_attr *this_attr = to_iio_dev_attr(attr);
	struct iio_dev *indio_dev = dev_to_iio_dev(dev);
	struct sx9324_data *data = iio_priv(indio_dev);
	unsigned int val;
	size_t len = 0;
	int i, ret;

	ret = regmap_read(data->regmap, SX9324_REG_AFE_PH0 + this_attr->address, &val);

	for (i = 0; i < SX9324_NUM_PINS ; i++)
		len += scnprintf(buf + len, PAGE_SIZE - len, "%s,",
				 sx9324_cs_pin_usage[(val >> (i*2)) & 0x3]);

	buf[len - 1] = '\n';
	return len;
}

static ssize_t sx9324_phase_configuration_store(struct device *dev,
		struct device_attribute *attr,
		const char *buf,
		size_t len)
{
		return -EINVAL;
}

#define IIO_DEV_ATTR_PHASE_CONFIG(_idx) \
IIO_DEVICE_ATTR(in_proximity_configuration##_idx, 0644, sx9324_phase_configuration_show, \
		sx9324_phase_configuration_store, _idx)

static IIO_DEV_ATTR_PHASE_CONFIG(0);
static IIO_DEV_ATTR_PHASE_CONFIG(1);
static IIO_DEV_ATTR_PHASE_CONFIG(2);
static IIO_DEV_ATTR_PHASE_CONFIG(3);

/*
 * Each entry contains the integer part (val) and the fractional part, in micro
 * seconds. It conforms to the IIO output IIO_VAL_INT_PLUS_MICRO.
 */
static const struct {
	int val;
	int val2;
} sx9324_samp_freq_table[] = {
	{500, 0}, /* 0000: Min (no idle time) */
	{66, 666666}, /* 0001: 15 ms */
	{33, 333333}, /* 0010: 30 ms (Typ.) */
	{22, 222222}, /* 0011: 45 ms */
	{16, 666666}, /* 0100: 60 ms */
	{11, 111111}, /* 0101: 90 ms */
	{8, 333333}, /* 0110: 120 ms */
	{5, 0}, /* 0111: 200 ms */
	{2, 500000}, /* 1000: 400 ms */
	{1, 666666}, /* 1001: 600 ms */
	{1, 250000}, /* 1010: 800 ms */
	{1, 0}, /* 1011: 1 s */
	{0, 500000}, /* 1100: 2 s */
	{8, 333333}, /* 1101: 3 s */
	{0, 250000}, /* 1110: 4 s */
	{0, 200000}, /* 1111: 5 s */
};
static const unsigned int sx9324_scan_period_table[] = {
	2,   15,  30,  45,   60,   90,	 120,  200,
	400, 600, 800, 1000, 2000, 3000, 4000, 5000,
};

static ssize_t sx9324_show_samp_freq_avail(struct device *dev,
					   struct device_attribute *attr,
					   char *buf)
{
	size_t len = 0;
	int i;

	for (i = 0; i < ARRAY_SIZE(sx9324_samp_freq_table); i++)
		len += scnprintf(buf + len, PAGE_SIZE - len, "%d.%d ",
				 sx9324_samp_freq_table[i].val,
				 sx9324_samp_freq_table[i].val2);
	buf[len - 1] = '\n';
	return len;
}
static IIO_DEV_ATTR_SAMP_FREQ_AVAIL(sx9324_show_samp_freq_avail);

static const struct regmap_range sx9324_writable_reg_ranges[] = {
	/*
	 * To set COMPSTAT for compensation, even if datasheet says register is
	 * RO.
	 */
	regmap_reg_range(SX9324_REG_STAT2, SX9324_REG_STAT2),
	regmap_reg_range(SX9324_REG_IRQ_MSK, SX9324_REG_IRQ_CFG2),
	regmap_reg_range(SX9324_REG_GNRL_CTRL0, SX9324_REG_GNRL_CTRL1),
	/* Leave i2c and clock spreading as unavailable */
	regmap_reg_range(SX9324_REG_AFE_CTRL0, SX9324_REG_AFE_CTRL9),
	regmap_reg_range(SX9324_REG_PROX_CTRL0, SX9324_REG_PROX_CTRL7),
	regmap_reg_range(SX9324_REG_ADV_CTRL0, SX9324_REG_ADV_CTRL20),
	regmap_reg_range(SX9324_REG_PHASE_SEL, SX9324_REG_PHASE_SEL),
	regmap_reg_range(SX9324_REG_OFFSET_MSB, SX9324_REG_OFFSET_LSB),
	regmap_reg_range(SX9324_REG_RESET, SX9324_REG_RESET),
};

static const struct regmap_access_table sx9324_writeable_regs = {
	.yes_ranges = sx9324_writable_reg_ranges,
	.n_yes_ranges = ARRAY_SIZE(sx9324_writable_reg_ranges),
};

/*
 * All allocated registers are readable, so we just list unallocated
 * ones.
 */
static const struct regmap_range sx9324_non_readable_reg_ranges[] = {
	regmap_reg_range(SX9324_REG_IRQ_CFG2 + 1, SX9324_REG_GNRL_CTRL0 - 1),
	regmap_reg_range(SX9324_REG_GNRL_CTRL1 + 1, SX9324_REG_AFE_CTRL0 - 1),
	regmap_reg_range(SX9324_REG_AFE_CTRL9 + 1, SX9324_REG_PROX_CTRL0 - 1),
	regmap_reg_range(SX9324_REG_PROX_CTRL7 + 1, SX9324_REG_ADV_CTRL0 - 1),
	regmap_reg_range(SX9324_REG_ADV_CTRL20 + 1, SX9324_REG_PHASE_SEL - 1),
	regmap_reg_range(SX9324_REG_SAR_LSB + 1, SX9324_REG_RESET - 1),
	regmap_reg_range(SX9324_REG_RESET + 1, SX9324_REG_WHOAMI - 1),
	regmap_reg_range(SX9324_REG_WHOAMI + 1, SX9324_REG_REVISION - 1),
};

static const struct regmap_access_table sx9324_readable_regs = {
	.no_ranges = sx9324_non_readable_reg_ranges,
	.n_no_ranges = ARRAY_SIZE(sx9324_non_readable_reg_ranges),
};

static const struct regmap_range sx9324_volatile_reg_ranges[] = {
	regmap_reg_range(SX9324_REG_IRQ_SRC, SX9324_REG_STAT3),
	regmap_reg_range(SX9324_REG_USEFUL_MSB, SX9324_REG_DIFF_LSB),
	regmap_reg_range(SX9324_REG_SAR_MSB, SX9324_REG_SAR_LSB),
	regmap_reg_range(SX9324_REG_WHOAMI, SX9324_REG_WHOAMI),
	regmap_reg_range(SX9324_REG_REVISION, SX9324_REG_REVISION),
};

static const struct regmap_access_table sx9324_volatile_regs = {
	.yes_ranges = sx9324_volatile_reg_ranges,
	.n_yes_ranges = ARRAY_SIZE(sx9324_volatile_reg_ranges),
};

static const struct regmap_config sx9324_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,

	.max_register = SX9324_REG_REVISION,
	.cache_type = REGCACHE_RBTREE,

	.wr_table = &sx9324_writeable_regs,
	.rd_table = &sx9324_readable_regs,
	.volatile_table = &sx9324_volatile_regs,
};

static int sx9324_update_chan_en(struct sx9324_data *data,
				 unsigned long chan_read,
				 unsigned long chan_event)
{
	int ret;
	unsigned long channels = chan_read | chan_event;

	dev_err(&data->client->dev, "curent: read: %01x - event: %01x\n",
			data->chan_read, data->chan_event);
	dev_err(&data->client->dev, "asked: read: %01x - event: %01x\n",
			chan_read, chan_event);
	if ((data->chan_read | data->chan_event) != channels) {
		ret = regmap_update_bits(data->regmap, SX9324_REG_GNRL_CTRL1,
					 SX9324_REG_GNRL_CTRL1_PHEN_MASK,
					 channels);
		if (ret)
			return ret;
	}
	data->chan_read = chan_read;
	data->chan_event = chan_event;
	dev_err(&data->client->dev, "now: read: %01x - event: %01x\n",
			data->chan_read, data->chan_event);
	return 0;
}

static int sx9324_get_read_channel(struct sx9324_data *data, int channel)
{
	return sx9324_update_chan_en(data, data->chan_read | BIT(channel),
				     data->chan_event);
}

static int sx9324_put_read_channel(struct sx9324_data *data, int channel)
{
	return sx9324_update_chan_en(data, data->chan_read & ~BIT(channel),
				     data->chan_event);
}

static int sx9324_get_event_channel(struct sx9324_data *data, int channel)
{
	return sx9324_update_chan_en(data, data->chan_read,
				     data->chan_event | BIT(channel));
}

static int sx9324_put_event_channel(struct sx9324_data *data, int channel)
{
	return sx9324_update_chan_en(data, data->chan_read,
				     data->chan_event & ~BIT(channel));
}

static int sx9324_enable_irq(struct sx9324_data *data, unsigned int irq)
{
	if (!data->client->irq)
		return 0;
	return regmap_update_bits(data->regmap, SX9324_REG_IRQ_MSK, irq, irq);
}

static int sx9324_disable_irq(struct sx9324_data *data, unsigned int irq)
{
	if (!data->client->irq)
		return 0;
	return regmap_update_bits(data->regmap, SX9324_REG_IRQ_MSK, irq, 0);
}

static int sx9324_read_prox_data(struct sx9324_data *data,
				 const struct iio_chan_spec *chan,
				 __be16 *val)
{
	int ret;

	ret = regmap_write(data->regmap, SX9324_REG_PHASE_SEL, chan->channel);
	if (ret < 0)
		return ret;

	return regmap_bulk_read(data->regmap, chan->address, val, sizeof(*val));
}

/*
 * If we have no interrupt support, we have to wait for a scan period
 * after enabling a channel to get a result.
 */
static int sx9324_wait_for_sample(struct sx9324_data *data)
{
	int ret;
	unsigned int val;

	ret = regmap_read(data->regmap, SX9324_REG_GNRL_CTRL0, &val);
	if (ret < 0)
		return ret;
	val = FIELD_GET(SX9324_REG_GNRL_CTRL0_SCANPERIOD_MASK, val);

	msleep(sx9324_scan_period_table[val]);

	return 0;
}

static int sx9324_read_proximity(struct sx9324_data *data,
				 const struct iio_chan_spec *chan,
				 int *val)
{
	int ret;
	__be16 rawval;

	mutex_lock(&data->mutex);

	ret = sx9324_get_read_channel(data, chan->channel);
	if (ret)
		goto out;

	ret = sx9324_enable_irq(data, SX9324_CONVDONE_IRQ);
	if (ret)
		goto out_put_channel;

	mutex_unlock(&data->mutex);

	if (data->client->irq) {
		ret = wait_for_completion_interruptible(&data->completion);
		reinit_completion(&data->completion);
	} else {
		ret = sx9324_wait_for_sample(data);
	}

	mutex_lock(&data->mutex);

	if (ret)
		goto out_disable_irq;

	ret = sx9324_read_prox_data(data, chan, &rawval);
	if (ret)
		goto out_disable_irq;

	*val = sign_extend32(be16_to_cpu(rawval),
			     chan->address == SX9324_REG_DIFF_MSB ? 11 : 15);

	ret = sx9324_disable_irq(data, SX9324_CONVDONE_IRQ);
	if (ret)
		goto out_put_channel;

	ret = sx9324_put_read_channel(data, chan->channel);
	if (ret)
		goto out;

	mutex_unlock(&data->mutex);

	return IIO_VAL_INT;

out_disable_irq:
	sx9324_disable_irq(data, SX9324_CONVDONE_IRQ);
out_put_channel:
	sx9324_put_read_channel(data, chan->channel);
out:
	mutex_unlock(&data->mutex);

	return ret;
}
static int sx9324_read_gain(struct sx9324_data *data,
			    const struct iio_chan_spec *chan, int *val)
{
	unsigned int reg, regval;
	int ret;

	reg = SX9324_REG_PROX_CTRL0 + chan->channel / 2;
	ret = regmap_read(data->regmap, reg, &regval);
	if (ret)
		return ret;

	*val = 1 << FIELD_GET(SX9324_REG_PROX_CTRL0_GAIN_MASK, regval);

	return IIO_VAL_INT;
}

static int sx9324_read_samp_freq(struct sx9324_data *data,
				 int *val, int *val2)
{
	int ret;
	unsigned int regval;

	ret = regmap_read(data->regmap, SX9324_REG_GNRL_CTRL0, &regval);
	if (ret)
		return ret;

	regval = FIELD_GET(SX9324_REG_GNRL_CTRL0_SCANPERIOD_MASK, regval);
	*val = sx9324_samp_freq_table[regval].val;
	*val2 = sx9324_samp_freq_table[regval].val2;

	return IIO_VAL_INT_PLUS_MICRO;
}

static int sx9324_read_raw(struct iio_dev *indio_dev,
			   const struct iio_chan_spec *chan,
			   int *val, int *val2, long mask)
{
	struct sx9324_data *data = iio_priv(indio_dev);
	int ret;

	switch (mask) {
	case IIO_CHAN_INFO_RAW:
		ret = iio_device_claim_direct_mode(indio_dev);
		if (ret)
			return ret;

		ret = sx9324_read_proximity(data, chan, val);
		iio_device_release_direct_mode(indio_dev);
		return ret;
	case IIO_CHAN_INFO_HARDWAREGAIN:
		ret = iio_device_claim_direct_mode(indio_dev);
		if (ret)
			return ret;

		ret = sx9324_read_gain(data, chan, val);
		iio_device_release_direct_mode(indio_dev);
		return ret;
	case IIO_CHAN_INFO_SAMP_FREQ:
		return sx9324_read_samp_freq(data, val, val2);
#ifndef REMOVE_AFTER_DEBUG
	/* For temperature. */
	case IIO_CHAN_INFO_SCALE:
		/* Specification: 47.5 LSB/C, so returns 1/47.5. */
		*val = 0;
		*val2 = 21052;
		return IIO_VAL_INT_PLUS_MICRO;
#endif
	default:
		return -EINVAL;
	}
}

static const int sx9324_gain_vals[] = { 1, 2, 4, 8 };

static int sx9324_read_avail(struct iio_dev *indio_dev,
			     struct iio_chan_spec const *chan,
			     const int **vals, int *type, int *length,
			     long mask)
{
	if (chan->type != IIO_PROXIMITY)
		return -EINVAL;

	switch (mask) {
	case IIO_CHAN_INFO_HARDWAREGAIN:
		*type = IIO_VAL_INT;
		*length = ARRAY_SIZE(sx9324_gain_vals);
		*vals = sx9324_gain_vals;
		return IIO_AVAIL_LIST;
	}

	return -EINVAL;
}

static int sx9324_set_samp_freq(struct sx9324_data *data,
				int val, int val2)
{
	int i, ret;

	for (i = 0; i < ARRAY_SIZE(sx9324_samp_freq_table); i++)
		if (val == sx9324_samp_freq_table[i].val &&
		    val2 == sx9324_samp_freq_table[i].val2)
			break;

	if (i == ARRAY_SIZE(sx9324_samp_freq_table))
		return -EINVAL;

	mutex_lock(&data->mutex);

	ret = regmap_update_bits(
			data->regmap, SX9324_REG_GNRL_CTRL0,
			SX9324_REG_GNRL_CTRL0_SCANPERIOD_MASK, i);

	mutex_unlock(&data->mutex);

	return ret;
}

static irqreturn_t sx9324_irq_handler(int irq, void *private)
{
	struct iio_dev *indio_dev = private;
	struct sx9324_data *data = iio_priv(indio_dev);

	if (data->trigger_enabled)
		iio_trigger_poll(data->trig);

	/*
	 * Even if no event is enabled, we need to wake the thread to
	 * clear the interrupt state by reading SX9324_REG_IRQ_SRC.  It
	 * is not possible to do that here because regmap_read takes a
	 * mutex.
	 */
	return IRQ_WAKE_THREAD;
}

static void sx9324_push_events(struct iio_dev *indio_dev)
{
	int ret;
	unsigned int val, chan;
	struct sx9324_data *data = iio_priv(indio_dev);
	s64 timestamp = iio_get_time_ns(indio_dev);
	unsigned long prox_changed;

	ret = regmap_read(data->regmap, SX9324_REG_STAT0, &val);
	if (ret < 0) {
		dev_err(&data->client->dev, "i2c transfer error in irq\n");
		return;
	}

	/*
	 * Only iterate over channels with changes on proximity status that have
	 * events enabled.
	 */
	prox_changed = (data->chan_prox_stat ^ val) & data->chan_event;

	for_each_set_bit(chan, &prox_changed, SX9324_NUM_CHANNELS) {
		int dir;
		u64 ev;

		dir = (val & BIT(chan)) ? IIO_EV_DIR_FALLING : IIO_EV_DIR_RISING;
		ev = IIO_UNMOD_EVENT_CODE(IIO_PROXIMITY, chan,
					  IIO_EV_TYPE_THRESH, dir);

		iio_push_event(indio_dev, ev, timestamp);
	}
	data->chan_prox_stat = val;
}

static irqreturn_t sx9324_irq_thread_handler(int irq, void *private)
{
	struct iio_dev *indio_dev = private;
	struct sx9324_data *data = iio_priv(indio_dev);
	int ret;
	unsigned int val;

	mutex_lock(&data->mutex);

	ret = regmap_read(data->regmap, SX9324_REG_IRQ_SRC, &val);
	if (ret < 0) {
		dev_err(&data->client->dev, "i2c transfer error in irq\n");
		goto out;
	}

	if (val & (SX9324_CLOSE_IRQ | SX9324_FAR_IRQ))
		sx9324_push_events(indio_dev);

	if (val & SX9324_CONVDONE_IRQ)
		complete(&data->completion);

out:
	mutex_unlock(&data->mutex);

	return IRQ_HANDLED;
}

static int sx9324_read_event_config(struct iio_dev *indio_dev,
				    const struct iio_chan_spec *chan,
				    enum iio_event_type type,
				    enum iio_event_direction dir)
{
	struct sx9324_data *data = iio_priv(indio_dev);

	return !!(data->chan_event & BIT(chan->channel));
}

static int sx9324_write_event_config(struct iio_dev *indio_dev,
				     const struct iio_chan_spec *chan,
				     enum iio_event_type type,
				     enum iio_event_direction dir, int state)
{
	struct sx9324_data *data = iio_priv(indio_dev);
	unsigned int eventirq = SX9324_FAR_IRQ | SX9324_CLOSE_IRQ;
	int ret;

	/* If the state hasn't changed, there's nothing to do. */
	if (!!(data->chan_event & BIT(chan->channel)) == state)
		return 0;

	mutex_lock(&data->mutex);
	if (state) {
		ret = sx9324_get_event_channel(data, chan->channel);
		if (ret)
			goto out_unlock;
		if (!(data->chan_event & ~BIT(chan->channel))) {
			ret = sx9324_enable_irq(data, eventirq);
			if (ret)
				sx9324_put_event_channel(data, chan->channel);
		}
	} else {
		ret = sx9324_put_event_channel(data, chan->channel);
		if (ret)
			goto out_unlock;
		if (!data->chan_event) {
			ret = sx9324_disable_irq(data, eventirq);
			if (ret)
				sx9324_get_event_channel(data, chan->channel);
		}
	}

out_unlock:
	mutex_unlock(&data->mutex);
	return ret;
}

static int sx9324_read_thresh(struct sx9324_data *data,
			      const struct iio_chan_spec *chan, int *val)
{
	unsigned int reg;
	unsigned int regval;
	int ret;

	/*
	 * TODO(gwendal): Depending on the phase function
	 * (proximity/table/body), retrieve the right threshold.
	 */
	reg = SX9324_REG_PROX_CTRL6 + chan->channel / 2;
	ret = regmap_read(data->regmap, reg, &regval);
	if (ret)
		return ret;

	if (regval <= 1)
		*val = regval;
	else
		*val = (regval * regval) / 2;

	return IIO_VAL_INT;
}

static int sx9324_read_hysteresis(struct sx9324_data *data,
				  const struct iio_chan_spec *chan, int *val)
{
	unsigned int regval, pthresh;
	int ret;

	ret = sx9324_read_thresh(data, chan, &pthresh);
	if (ret < 0)
		return ret;

	ret = regmap_read(data->regmap, SX9324_REG_PROX_CTRL5, &regval);
	if (ret)
		return ret;

	regval = FIELD_GET(SX9324_REG_PROX_CTRL5_HYST_MASK, regval);
	if (!regval)
		regval = 5;

	/* regval is at most 5 */
	*val = pthresh >> (5 - regval);

	return IIO_VAL_INT;
}

static int sx9324_read_far_debounce(struct sx9324_data *data, int *val)
{
	unsigned int regval;
	int ret;

	ret = regmap_read(data->regmap, SX9324_REG_PROX_CTRL5, &regval);
	if (ret)
		return ret;

	regval = FIELD_GET(SX9324_REG_PROX_CTRL5_FAR_DEBOUNCE_MASK, regval);
	if (regval)
		*val = 1 << regval;
	else
		*val = 0;

	return IIO_VAL_INT;
}

static int sx9324_read_close_debounce(struct sx9324_data *data, int *val)
{
	unsigned int regval;
	int ret;

	ret = regmap_read(data->regmap, SX9324_REG_PROX_CTRL5, &regval);
	if (ret)
		return ret;

	regval = FIELD_GET(SX9324_REG_PROX_CTRL5_CLOSE_DEBOUNCE_MASK, regval);
	if (regval)
		*val = 1 << regval;
	else
		*val = 0;

	return IIO_VAL_INT;
}

static int sx9324_read_event_val(struct iio_dev *indio_dev,
				 const struct iio_chan_spec *chan,
				 enum iio_event_type type,
				 enum iio_event_direction dir,
				 enum iio_event_info info, int *val, int *val2)
{
	struct sx9324_data *data = iio_priv(indio_dev);

	if (chan->type != IIO_PROXIMITY)
		return -EINVAL;

	switch (info) {
	case IIO_EV_INFO_VALUE:
		return sx9324_read_thresh(data, chan, val);
	case IIO_EV_INFO_PERIOD:
		switch (dir) {
		case IIO_EV_DIR_RISING:
			return sx9324_read_far_debounce(data, val);
		case IIO_EV_DIR_FALLING:
			return sx9324_read_close_debounce(data, val);
		default:
			return -EINVAL;
		}
	case IIO_EV_INFO_HYSTERESIS:
		return sx9324_read_hysteresis(data, chan, val);
	default:
		return -EINVAL;
	}
}

static int sx9324_write_thresh(struct sx9324_data *data,
			       const struct iio_chan_spec *chan, int val)
{
	unsigned int reg;
	int ret, i;

	reg = SX9324_REG_PROX_CTRL6 + chan->channel / 2;

	/*
	 * The threshold has to be computed in user space.
	 * physical threshold == val^2 /2.
	 */
	if (val > 0xff)
		return -EINVAL;

	mutex_lock(&data->mutex);
	ret = regmap_write(data->regmap, reg, val);
	mutex_unlock(&data->mutex);

	return ret;
}

static int sx9324_write_hysteresis(struct sx9324_data *data,
				   const struct iio_chan_spec *chan, int _val)
{
	unsigned int hyst, val = _val;
	int ret, pthresh;

	ret = sx9324_read_thresh(data, chan, &pthresh);
	if (ret < 0)
		return ret;

	if (val == 0)
		hyst = 0;
	else if (val == pthresh >> 2)
		hyst = 3;
	else if (val == pthresh >> 3)
		hyst = 2;
	else if (val == pthresh >> 4)
		hyst = 1;
	else
		return -EINVAL;

	hyst = FIELD_PREP(SX9324_REG_PROX_CTRL5_HYST_MASK, hyst);
	mutex_lock(&data->mutex);
	ret = regmap_update_bits(data->regmap, SX9324_REG_PROX_CTRL5,
				 SX9324_REG_PROX_CTRL5_HYST_MASK, hyst);
	mutex_unlock(&data->mutex);

	return ret;
}

static int sx9324_write_far_debounce(struct sx9324_data *data, int val)
{
	int ret;
	unsigned int regval;

	if (val > 0)
		val = ilog2(val);
	if (!FIELD_FIT(SX9324_REG_PROX_CTRL5_FAR_DEBOUNCE_MASK, val))
		return -EINVAL;

	regval = FIELD_PREP(SX9324_REG_PROX_CTRL5_FAR_DEBOUNCE_MASK, val);

	mutex_lock(&data->mutex);
	ret = regmap_update_bits(data->regmap, SX9324_REG_PROX_CTRL5,
				 SX9324_REG_PROX_CTRL5_FAR_DEBOUNCE_MASK,
				 regval);
	mutex_unlock(&data->mutex);

	return ret;
}

static int sx9324_write_close_debounce(struct sx9324_data *data, int val)
{
	int ret;
	unsigned int regval;

	if (val > 0)
		val = ilog2(val);
	if (!FIELD_FIT(SX9324_REG_PROX_CTRL5_CLOSE_DEBOUNCE_MASK, val))
		return -EINVAL;

	regval = FIELD_PREP(SX9324_REG_PROX_CTRL5_CLOSE_DEBOUNCE_MASK, val);

	mutex_lock(&data->mutex);
	ret = regmap_update_bits(data->regmap, SX9324_REG_PROX_CTRL5,
				 SX9324_REG_PROX_CTRL5_CLOSE_DEBOUNCE_MASK,
				 regval);
	mutex_unlock(&data->mutex);

	return ret;
}

static int sx9324_write_event_val(struct iio_dev *indio_dev,
				  const struct iio_chan_spec *chan,
				  enum iio_event_type type,
				  enum iio_event_direction dir,
				  enum iio_event_info info, int val, int val2)
{
	struct sx9324_data *data = iio_priv(indio_dev);

	if (chan->type != IIO_PROXIMITY)
		return -EINVAL;

	switch (info) {
	case IIO_EV_INFO_VALUE:
		return sx9324_write_thresh(data, chan, val);
	case IIO_EV_INFO_PERIOD:
		switch (dir) {
		case IIO_EV_DIR_RISING:
			return sx9324_write_far_debounce(data, val);
		case IIO_EV_DIR_FALLING:
			return sx9324_write_close_debounce(data, val);
		default:
			return -EINVAL;
		}
	case IIO_EV_INFO_HYSTERESIS:
		return sx9324_write_hysteresis(data, chan, val);
	default:
		return -EINVAL;
	}
}

static int sx9324_write_gain(struct sx9324_data *data,
			    const struct iio_chan_spec *chan, int val)
{
	unsigned int gain, reg;
	int ret;

	gain = ilog2(val);
	reg = SX9324_REG_PROX_CTRL0 + chan->channel / 2;
	gain = FIELD_PREP(SX9324_REG_PROX_CTRL0_GAIN_MASK, gain);

	mutex_lock(&data->mutex);
	ret = regmap_update_bits(data->regmap, reg,
				 SX9324_REG_PROX_CTRL0_GAIN_MASK,
				 gain);
	mutex_unlock(&data->mutex);

	return ret;
}

static int sx9324_write_raw(struct iio_dev *indio_dev,
			    const struct iio_chan_spec *chan, int val, int val2,
			    long mask)
{
	struct sx9324_data *data = iio_priv(indio_dev);

	switch (mask) {
	case IIO_CHAN_INFO_SAMP_FREQ:
		return sx9324_set_samp_freq(data, val, val2);
	case IIO_CHAN_INFO_HARDWAREGAIN:
		return sx9324_write_gain(data, chan, val);
	}

	return -EINVAL;
}

/* TODO(gwendal): for debug only */
#ifndef REMOVE_AFTER_DEBUG
static ssize_t sx9324_show_ctrl_attr(struct device *dev,
				     struct device_attribute *dev_attr,
				     char *buf)
{
	struct iio_dev_attr *this_attr = to_iio_dev_attr(dev_attr);
	struct iio_dev *indio_dev = dev_to_iio_dev(dev);
	struct sx9324_data *data = iio_priv(indio_dev);
	unsigned int val;
	int ret;

	mutex_lock(&data->mutex);
	ret = regmap_read(data->regmap, this_attr->address, &val);
	mutex_unlock(&data->mutex);
	if (ret)
		return ret;

	return scnprintf(buf, PAGE_SIZE, "0x%02X\n", val);
}

static ssize_t sx9324_store_ctrl_attr(struct device *dev,
				      struct device_attribute *dev_attr,
				      const char *buf, size_t len)
{
	struct iio_dev_attr *this_attr = to_iio_dev_attr(dev_attr);
	struct iio_dev *indio_dev = dev_to_iio_dev(dev);
	struct sx9324_data *data = iio_priv(indio_dev);
	u8 val;
	int ret;

	if (kstrtou8(buf, 0, &val))
		return -EINVAL;

	mutex_lock(&data->mutex);
	ret = regmap_write(data->regmap, this_attr->address, val);
	mutex_unlock(&data->mutex);
	if (ret)
		return ret;

	return len;
}

#define SX9324_REG_RW(_regname, _reg) \
IIO_DEVICE_ATTR(sx9324_##_regname, 0644, sx9324_show_ctrl_attr, \
		sx9324_store_ctrl_attr, _reg)

static SX9324_REG_RW(IRQ_SRC, SX9324_REG_IRQ_SRC);
static SX9324_REG_RW(STAT0, SX9324_REG_STAT0);
static SX9324_REG_RW(STAT1, SX9324_REG_STAT1);
static SX9324_REG_RW(STAT2, SX9324_REG_STAT2);
static SX9324_REG_RW(STAT3, SX9324_REG_STAT3);
static SX9324_REG_RW(IRQ_MSK, SX9324_REG_IRQ_MSK);
static SX9324_REG_RW(IRQ_CFG0, SX9324_REG_IRQ_CFG0);
static SX9324_REG_RW(IRQ_CFG1, SX9324_REG_IRQ_CFG1);
static SX9324_REG_RW(IRQ_CFG2, SX9324_REG_IRQ_CFG2);
static SX9324_REG_RW(GNRL_CTRL0, SX9324_REG_GNRL_CTRL0);
static SX9324_REG_RW(GNRL_CTRL1, SX9324_REG_GNRL_CTRL1);
static SX9324_REG_RW(I2C_ADDR, SX9324_REG_I2C_ADDR);
static SX9324_REG_RW(CLK_SPRD, SX9324_REG_CLK_SPRD);
static SX9324_REG_RW(AFE_CTRL0, SX9324_REG_AFE_CTRL0);
static SX9324_REG_RW(AFE_CTRL1, SX9324_REG_AFE_CTRL1);
static SX9324_REG_RW(AFE_CTRL2, SX9324_REG_AFE_CTRL2);
static SX9324_REG_RW(AFE_CTRL3, SX9324_REG_AFE_CTRL3);
static SX9324_REG_RW(AFE_CTRL4, SX9324_REG_AFE_CTRL4);
static SX9324_REG_RW(AFE_CTRL5, SX9324_REG_AFE_CTRL5);
static SX9324_REG_RW(AFE_CTRL6, SX9324_REG_AFE_CTRL6);
static SX9324_REG_RW(AFE_CTRL7, SX9324_REG_AFE_CTRL7);
static SX9324_REG_RW(AFE_PH0, SX9324_REG_AFE_PH0);
static SX9324_REG_RW(AFE_PH1, SX9324_REG_AFE_PH1);
static SX9324_REG_RW(AFE_PH2, SX9324_REG_AFE_PH2);
static SX9324_REG_RW(AFE_PH3, SX9324_REG_AFE_PH3);
static SX9324_REG_RW(AFE_CTRL8, SX9324_REG_AFE_CTRL8);
static SX9324_REG_RW(AFE_CTRL9, SX9324_REG_AFE_CTRL9);
static SX9324_REG_RW(PROX_CTRL0, SX9324_REG_PROX_CTRL0);
static SX9324_REG_RW(PROX_CTRL1, SX9324_REG_PROX_CTRL1);
static SX9324_REG_RW(PROX_CTRL2, SX9324_REG_PROX_CTRL2);
static SX9324_REG_RW(PROX_CTRL3, SX9324_REG_PROX_CTRL3);
static SX9324_REG_RW(PROX_CTRL4, SX9324_REG_PROX_CTRL4);
static SX9324_REG_RW(PROX_CTRL5, SX9324_REG_PROX_CTRL5);
static SX9324_REG_RW(PROX_CTRL6, SX9324_REG_PROX_CTRL6);
static SX9324_REG_RW(PROX_CTRL7, SX9324_REG_PROX_CTRL7);
static SX9324_REG_RW(ADV_CTRL0, SX9324_REG_ADV_CTRL0);
static SX9324_REG_RW(ADV_CTRL1, SX9324_REG_ADV_CTRL1);
static SX9324_REG_RW(ADV_CTRL2, SX9324_REG_ADV_CTRL2);
static SX9324_REG_RW(ADV_CTRL3, SX9324_REG_ADV_CTRL3);
static SX9324_REG_RW(ADV_CTRL4, SX9324_REG_ADV_CTRL4);
static SX9324_REG_RW(ADV_CTRL5, SX9324_REG_ADV_CTRL5);
static SX9324_REG_RW(ADV_CTRL6, SX9324_REG_ADV_CTRL6);
static SX9324_REG_RW(ADV_CTRL7, SX9324_REG_ADV_CTRL7);
static SX9324_REG_RW(ADV_CTRL8, SX9324_REG_ADV_CTRL8);
static SX9324_REG_RW(ADV_CTRL9, SX9324_REG_ADV_CTRL9);
static SX9324_REG_RW(ADV_CTRL10, SX9324_REG_ADV_CTRL10);
static SX9324_REG_RW(ADV_CTRL11, SX9324_REG_ADV_CTRL11);
static SX9324_REG_RW(ADV_CTRL12, SX9324_REG_ADV_CTRL12);
static SX9324_REG_RW(ADV_CTRL13, SX9324_REG_ADV_CTRL13);
static SX9324_REG_RW(ADV_CTRL14, SX9324_REG_ADV_CTRL14);
static SX9324_REG_RW(ADV_CTRL15, SX9324_REG_ADV_CTRL15);
static SX9324_REG_RW(ADV_CTRL16, SX9324_REG_ADV_CTRL16);
static SX9324_REG_RW(ADV_CTRL17, SX9324_REG_ADV_CTRL17);
static SX9324_REG_RW(ADV_CTRL18, SX9324_REG_ADV_CTRL18);
static SX9324_REG_RW(ADV_CTRL19, SX9324_REG_ADV_CTRL19);
static SX9324_REG_RW(ADV_CTRL20, SX9324_REG_ADV_CTRL20);
static SX9324_REG_RW(WHOAMI, SX9324_REG_WHOAMI);

#endif  /* REMOVE_AFTER_DEBUG */

static struct attribute *sx9324_attributes[] = {
	&iio_dev_attr_sampling_frequency_available.dev_attr.attr,
	&iio_dev_attr_in_proximity_configuration0.dev_attr.attr,
	&iio_dev_attr_in_proximity_configuration1.dev_attr.attr,
	&iio_dev_attr_in_proximity_configuration2.dev_attr.attr,
	&iio_dev_attr_in_proximity_configuration3.dev_attr.attr,
#ifndef REMOVE_AFTER_DEBUG
	&iio_dev_attr_sx9324_IRQ_SRC.dev_attr.attr,
	&iio_dev_attr_sx9324_STAT0.dev_attr.attr,
	&iio_dev_attr_sx9324_STAT1.dev_attr.attr,
	&iio_dev_attr_sx9324_STAT2.dev_attr.attr,
	&iio_dev_attr_sx9324_STAT3.dev_attr.attr,
	&iio_dev_attr_sx9324_IRQ_MSK.dev_attr.attr,
	&iio_dev_attr_sx9324_IRQ_CFG0.dev_attr.attr,
	&iio_dev_attr_sx9324_IRQ_CFG1.dev_attr.attr,
	&iio_dev_attr_sx9324_IRQ_CFG2.dev_attr.attr,
	&iio_dev_attr_sx9324_GNRL_CTRL0.dev_attr.attr,
	&iio_dev_attr_sx9324_GNRL_CTRL1.dev_attr.attr,
	&iio_dev_attr_sx9324_I2C_ADDR.dev_attr.attr,
	&iio_dev_attr_sx9324_CLK_SPRD.dev_attr.attr,
	&iio_dev_attr_sx9324_AFE_CTRL0.dev_attr.attr,
	&iio_dev_attr_sx9324_AFE_CTRL1.dev_attr.attr,
	&iio_dev_attr_sx9324_AFE_CTRL2.dev_attr.attr,
	&iio_dev_attr_sx9324_AFE_CTRL3.dev_attr.attr,
	&iio_dev_attr_sx9324_AFE_CTRL4.dev_attr.attr,
	&iio_dev_attr_sx9324_AFE_CTRL5.dev_attr.attr,
	&iio_dev_attr_sx9324_AFE_CTRL6.dev_attr.attr,
	&iio_dev_attr_sx9324_AFE_CTRL7.dev_attr.attr,
	&iio_dev_attr_sx9324_AFE_PH0.dev_attr.attr,
	&iio_dev_attr_sx9324_AFE_PH1.dev_attr.attr,
	&iio_dev_attr_sx9324_AFE_PH2.dev_attr.attr,
	&iio_dev_attr_sx9324_AFE_PH3.dev_attr.attr,
	&iio_dev_attr_sx9324_AFE_CTRL8.dev_attr.attr,
	&iio_dev_attr_sx9324_AFE_CTRL9.dev_attr.attr,
	&iio_dev_attr_sx9324_PROX_CTRL0.dev_attr.attr,
	&iio_dev_attr_sx9324_PROX_CTRL1.dev_attr.attr,
	&iio_dev_attr_sx9324_PROX_CTRL2.dev_attr.attr,
	&iio_dev_attr_sx9324_PROX_CTRL3.dev_attr.attr,
	&iio_dev_attr_sx9324_PROX_CTRL4.dev_attr.attr,
	&iio_dev_attr_sx9324_PROX_CTRL5.dev_attr.attr,
	&iio_dev_attr_sx9324_PROX_CTRL6.dev_attr.attr,
	&iio_dev_attr_sx9324_PROX_CTRL7.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL0.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL1.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL2.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL3.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL4.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL5.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL6.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL7.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL8.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL9.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL10.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL11.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL12.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL13.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL14.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL15.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL16.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL17.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL18.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL19.dev_attr.attr,
	&iio_dev_attr_sx9324_ADV_CTRL20.dev_attr.attr,
	&iio_dev_attr_sx9324_WHOAMI.dev_attr.attr,
#endif  /* REMOVE_AFTER_DEBUG */
	NULL
};

static const struct attribute_group sx9324_attribute_group = {
	.attrs = sx9324_attributes,
};

static const struct iio_info sx9324_info = {
	.attrs = &sx9324_attribute_group,
	.read_raw = sx9324_read_raw,
	.read_avail = sx9324_read_avail,
	.read_event_value = sx9324_read_event_val,
	.write_raw = sx9324_write_raw,
	.write_event_value = sx9324_write_event_val,
	.read_event_config = sx9324_read_event_config,
	.write_event_config = sx9324_write_event_config,
};

static int sx9324_set_trigger_state(struct iio_trigger *trig, bool state)
{
	struct iio_dev *indio_dev = iio_trigger_get_drvdata(trig);
	struct sx9324_data *data = iio_priv(indio_dev);
	int ret = 0;

	mutex_lock(&data->mutex);

	if (state)
		ret = sx9324_enable_irq(data, SX9324_CONVDONE_IRQ);
	else if (!data->chan_read)
		ret = sx9324_disable_irq(data, SX9324_CONVDONE_IRQ);
	if (ret)
		goto out;

	data->trigger_enabled = state;

out:
	mutex_unlock(&data->mutex);

	return ret;
}

static const struct iio_trigger_ops sx9324_trigger_ops = {
	.set_trigger_state = sx9324_set_trigger_state,
};

static irqreturn_t sx9324_trigger_handler(int irq, void *private)
{
	struct iio_poll_func *pf = private;
	struct iio_dev *indio_dev = pf->indio_dev;
	struct sx9324_data *data = iio_priv(indio_dev);
	int bit, ret, i = 0;
	__be16 val;

	mutex_lock(&data->mutex);

	for_each_set_bit(bit, indio_dev->active_scan_mask,
			 indio_dev->masklength) {
		ret = sx9324_read_prox_data(data, &indio_dev->channels[bit],
					    &val);
		if (ret < 0)
			goto out;

		data->buffer.channels[i++] = val;
	}

	iio_push_to_buffers_with_timestamp(indio_dev, &data->buffer,
					   pf->timestamp);

out:
	mutex_unlock(&data->mutex);

	iio_trigger_notify_done(indio_dev->trig);

	return IRQ_HANDLED;
}

static int sx9324_buffer_preenable(struct iio_dev *indio_dev)
{
	struct sx9324_data *data = iio_priv(indio_dev);
	unsigned long channels = 0;
	int bit, ret;

	mutex_lock(&data->mutex);
	for_each_set_bit(bit, indio_dev->active_scan_mask,
			 indio_dev->masklength)
		__set_bit(indio_dev->channels[bit].channel, &channels);

	ret = sx9324_update_chan_en(data, channels, data->chan_event);
	mutex_unlock(&data->mutex);
	return ret;
}

static int sx9324_buffer_postdisable(struct iio_dev *indio_dev)
{
	struct sx9324_data *data = iio_priv(indio_dev);
	int ret;

	mutex_lock(&data->mutex);
	ret = sx9324_update_chan_en(data, 0, data->chan_event);
	mutex_unlock(&data->mutex);
	return ret;
}

static const struct iio_buffer_setup_ops sx9324_buffer_setup_ops = {
	.preenable = sx9324_buffer_preenable,
	.postdisable = sx9324_buffer_postdisable,
};

/* Activate all channels and perform an initial compensation. */
static int sx9324_init_compensation(struct iio_dev *indio_dev)
{
	struct sx9324_data *data = iio_priv(indio_dev);
	int ret;
	unsigned int val;
	unsigned int ctrl0;

	/* run the compensation phase on all channels */
	ret = regmap_update_bits(data->regmap, SX9324_REG_STAT2,
				 SX9324_REG_STAT2_COMPSTAT_MASK,
				 SX9324_REG_STAT2_COMPSTAT_MASK);
	if (ret)
		return ret;

	ret = regmap_read_poll_timeout(data->regmap, SX9324_REG_STAT2, val,
				       !(val & SX9324_REG_STAT2_COMPSTAT_MASK),
				       20000, 2000000);
	if (ret == -ETIMEDOUT)
		dev_err(&data->client->dev,
			"initial compensation timed out: 0x%02x\n",
			val);
	return ret;
}


static int sx9324_init_device(struct iio_dev *indio_dev)
{
	struct device *dev = &indio_dev->dev;
	struct sx9324_data *data = iio_priv(indio_dev);
	int ret;
	unsigned int val;

	ret = regmap_write(data->regmap, SX9324_REG_IRQ_MSK, 0);
	if (ret < 0)
		return ret;

	ret = regmap_write(data->regmap, SX9324_REG_RESET,
			   SX9324_SOFT_RESET);
	if (ret < 0)
		return ret;

	// wait for the reset to be completed
	usleep_range(10000, 20000);

	ret = regmap_write(data->regmap, SX9324_REG_RESET, 0);
	if (ret < 0)
		return ret;

	ret = regmap_read(data->regmap, SX9324_REG_IRQ_SRC, &val);
	if (ret < 0)
		return ret;

	/* Program some sane defaults. */

	return sx9324_init_compensation(indio_dev);
}

static int sx9324_set_indio_dev_name(struct device *dev,
				     struct iio_dev *indio_dev,
				     unsigned int whoami)
{
	unsigned int long ddata;

	ddata = (uintptr_t)device_get_match_data(dev);
	if (ddata != whoami) {
		dev_err(dev, "WHOAMI does not match device data: %u\n", whoami);
		return -ENODEV;
	}

	switch (whoami) {
	case SX9324_WHOAMI_VALUE:
		indio_dev->name = "sx9324";
		break;
	default:
		dev_err(dev, "unexpected WHOAMI response: %u\n", whoami);
		return -ENODEV;
	}

	return 0;
}

static void sx9324_regulator_disable(void *_data)
{
	struct sx9324_data *data = _data;

	regulator_bulk_disable(ARRAY_SIZE(data->supplies), data->supplies);
}

static int sx9324_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct iio_dev *indio_dev;
	struct sx9324_data *data;
	unsigned int whoami;
	int ret;

	indio_dev = devm_iio_device_alloc(&client->dev, sizeof(*data));
	if (indio_dev == NULL)
		return -ENOMEM;

	data = iio_priv(indio_dev);
	data->client = client;
	data->supplies[0].supply = "vdd";
	data->supplies[1].supply = "svdd";
	mutex_init(&data->mutex);
	init_completion(&data->completion);

	data->regmap = devm_regmap_init_i2c(client, &sx9324_regmap_config);
	if (IS_ERR(data->regmap))
		return PTR_ERR(data->regmap);

	ret = devm_regulator_bulk_get(dev, ARRAY_SIZE(data->supplies),
				      data->supplies);
	if (ret)
		return ret;

	ret = regulator_bulk_enable(ARRAY_SIZE(data->supplies), data->supplies);
	if (ret)
		return ret;
	/* Must wait for Tpor time after initial power up */
	usleep_range(1000, 1100);

	ret = devm_add_action_or_reset(dev, sx9324_regulator_disable, data);
	if (ret)
		return ret;

	ret = regmap_read(data->regmap, SX9324_REG_WHOAMI, &whoami);
	if (ret) {
		dev_err(dev, "error in reading WHOAMI register: %d", ret);
		return ret;
	}

	ret = sx9324_set_indio_dev_name(dev, indio_dev, whoami);
	if (ret)
		return ret;

	ACPI_COMPANION_SET(&indio_dev->dev, ACPI_COMPANION(dev));
	indio_dev->channels = sx9324_channels;
	indio_dev->num_channels = ARRAY_SIZE(sx9324_channels);
	indio_dev->info = &sx9324_info;
	indio_dev->modes = INDIO_DIRECT_MODE;
	i2c_set_clientdata(client, indio_dev);

	ret = sx9324_init_device(indio_dev);
	if (ret < 0) {
		dev_err(dev, "tried to init sx9324 - error %d\n",
			ret);
		return ret;
	}

	if (client->irq <= 0)
		dev_warn(dev, "no valid irq found\n");
	else {
		ret = devm_request_threaded_irq(dev, client->irq,
				sx9324_irq_handler, sx9324_irq_thread_handler,
				IRQF_TRIGGER_LOW | IRQF_ONESHOT,
				SX9324_IRQ_NAME, indio_dev);
		if (ret < 0)
			return ret;

		data->trig = devm_iio_trigger_alloc(dev,
				"%s-dev%d", indio_dev->name, indio_dev->id);
		if (!data->trig)
			return -ENOMEM;

		data->trig->dev.parent = dev;
		data->trig->ops = &sx9324_trigger_ops;
		iio_trigger_set_drvdata(data->trig, indio_dev);

		ret = devm_iio_trigger_register(dev, data->trig);
		if (ret)
			return ret;
	}

	ret = devm_iio_triggered_buffer_setup(dev, indio_dev,
					      NULL, sx9324_trigger_handler,
					      &sx9324_buffer_setup_ops);
	if (ret < 0)
		return ret;

	ret = devm_iio_device_register(dev, indio_dev);
	if (ret < 0)
		return ret;

	return 0;
}

static int __maybe_unused sx9324_suspend(struct device *dev)
{
	struct iio_dev *indio_dev = i2c_get_clientdata(to_i2c_client(dev));
	struct sx9324_data *data = iio_priv(indio_dev);
	unsigned int regval;
	int ret;

	mutex_lock(&data->mutex);
	ret = regmap_read(data->regmap, SX9324_REG_GNRL_CTRL1, &regval);

	data->suspend_reg_gnrl_ctrl1 =
		FIELD_GET(SX9324_REG_GNRL_CTRL1_PHEN_MASK, regval);

	if (ret < 0)
		goto out;

	// disable all phases, send the device to sleep
	ret = regmap_update_bits(data->regmap, SX9324_REG_GNRL_CTRL1,
			SX9324_REG_GNRL_CTRL1, 0);

out:
	mutex_unlock(&data->mutex);
	return ret;
}

static int __maybe_unused sx9324_resume(struct device *dev)
{
	struct iio_dev *indio_dev = i2c_get_clientdata(to_i2c_client(dev));
	struct sx9324_data *data = iio_priv(indio_dev);
	int ret;

	mutex_lock(&data->mutex);
	ret = regmap_update_bits(data->regmap, SX9324_REG_GNRL_CTRL1,
				 SX9324_REG_GNRL_CTRL1_PHEN_MASK,
				 data->suspend_reg_gnrl_ctrl1);
	mutex_unlock(&data->mutex);

	return ret;
}

static const struct dev_pm_ops sx9324_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(sx9324_suspend, sx9324_resume)
};

static const struct acpi_device_id sx9324_acpi_match[] = {
	{ "STH9324", SX9324_WHOAMI_VALUE},
	{ },
};
MODULE_DEVICE_TABLE(acpi, sx9324_acpi_match);

static const struct of_device_id sx9324_of_match[] = {
	{ .compatible = "semtech,sx9324", (void *)SX9324_WHOAMI_VALUE},
	{ }
};
MODULE_DEVICE_TABLE(of, sx9324_of_match);

static const struct i2c_device_id sx9324_id[] = {
	{"sx9324", SX9324_WHOAMI_VALUE},
	{ },
};
MODULE_DEVICE_TABLE(i2c, sx9324_id);

static struct i2c_driver sx9324_driver = {
	.driver = {
		.name	= SX9324_DRIVER_NAME,
		.acpi_match_table = ACPI_PTR(sx9324_acpi_match),
		.of_match_table = of_match_ptr(sx9324_of_match),
		.pm = &sx9324_pm_ops,

		/*
		 * Lots of i2c transfers in probe + over 200 ms waiting in
		 * sx9324_init_compensation() mean a slow probe; prefer async
		 * so we don't delay boot if we're builtin to the kernel.
		 */
		.probe_type = PROBE_PREFER_ASYNCHRONOUS,
	},
	.probe_new	= sx9324_probe,
	.id_table	= sx9324_id,
};
module_i2c_driver(sx9324_driver);

MODULE_AUTHOR("Gwendal Grignou <gwendal@chromium.org>");
MODULE_DESCRIPTION("Driver for Semtech SX9324 proximity sensor");
MODULE_LICENSE("GPL v2");
