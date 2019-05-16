/*
 * A V4L2 driver for dongwoon DW9768 lens.
 *
 * Based on dongwoon DW9768 Lens Driver
 * Copyright (C) 2019 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation version 2.
 *
 * This program is distributed .as is. WITHOUT ANY WARRANTY of any
 * kind, whether express or implied; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */


#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/regulator/consumer.h>

#include <linux/pm_runtime.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-subdev.h>


#define DW9768_VOLTAGE_ANALOG		2800000
#define DW9768_NAME					"dw9768"
#define DW9768_MAX_FOCUS_POS		1023
/*
 * This sets the minimum granularity for the focus positions.
 * A value of 1 gives maximum accuracy for a desired focus position
 */
#define DW9768_FOCUS_STEPS			1
/*
 * This acts as the minimum granularity of lens movement.
 * Keep this value power of 2, so the control steps can be
 * uniformly adjusted for gradual lens movement, with desired
 * number of control steps.
 */
#define DW9768_CTRL_STEPS			16
#define DW9768_CTRL_DELAY_US		5000
/*
 * S[3:2] = 0x00, codes per step for "Linear Slope Control"
 * S[1:0] = 0x00, step period
 */
#define DW9768_DEFAULT_S 			0x0
#define DW9768_VAL(data, s) 		((data) << 8 | (s))

#define DW9768_REG_DAC_MSB			0x03
#define DW9768_REG_DAC_LSB			0x04
#define DW9768_REG_NULL				0xFF

#define DW9768_DAC_SHIFT			8

#define DW9768_REG_VALUE_08BIT		1
#define DW9768_REG_VALUE_16BIT		2

/* dw9768 device structure */
struct dw9768_device {
	struct v4l2_ctrl_handler ctrls;
	struct v4l2_subdev sd;
	struct regulator *analog_regulator;
	struct mutex power_lock;

	u16 current_val;
	int power_count;
	bool standby;
};

static inline struct dw9768_device *to_dw9768_vcm(struct v4l2_ctrl *ctrl)
{
	return container_of(ctrl->handler, struct dw9768_device, ctrls);
}

static inline struct dw9768_device *sd_to_dw9768_vcm(struct v4l2_subdev *subdev)
{
	return container_of(subdev, struct dw9768_device, sd);
}

static int dw9768_i2c_write(struct dw9768_device *dw9768_dev, u8 *data, int wr_len)
{
	struct i2c_client *client = v4l2_get_subdevdata(&dw9768_dev->sd);
	struct i2c_msg msg;
	int ret;
	u8 *w_buf = NULL;

	if (!client->adapter)
		return -ENODEV;

	memset(&msg, 0, sizeof(struct i2c_msg));

	w_buf = kzalloc(wr_len, GFP_KERNEL);
	if (!w_buf)
		return -1;

	memcpy(w_buf, data, wr_len);

	msg.addr  = client->addr;
	msg.flags = 0;
	msg.len   = wr_len;
	msg.buf   = w_buf;

	ret = i2c_transfer(client->adapter, &msg, 1);
	if (ret < 0) {
		dev_err(&client->dev, "write failed, error %d\n", ret);
		return ret;
	}

	kfree(w_buf);

	return 0;
}

static int dw9768_release(struct dw9768_device *dw9768_dev)
{
	struct i2c_client *client = v4l2_get_subdevdata(&dw9768_dev->sd);
	int ret;
	unsigned char i;

	char puSendCmdArray[4][2] = {
		{0x02, 0x00}, {DW9768_REG_NULL, DW9768_REG_NULL},
		{0x01, 0x00}, {DW9768_REG_NULL, DW9768_REG_NULL},
	};

	for (i = 0; i < 4; i++) {
		if (puSendCmdArray[i][0] != DW9768_REG_NULL) {
			ret = dw9768_i2c_write(dw9768_dev,
					   puSendCmdArray[i], DW9768_REG_VALUE_16BIT);
			if (ret) {
				dev_err_once(&client->dev, "%s I2C failure: %d", __func__, ret);
				return -1;
			}
		} else
			usleep_range(DW9768_CTRL_DELAY_US, DW9768_CTRL_DELAY_US + 10);
	}

	dev_info(&client->dev, "DW9768 VCM Release End!!!\n");

	return 0;
}

static int dw9768_init(struct dw9768_device *dw9768_dev)
{
	struct i2c_client *client = v4l2_get_subdevdata(&dw9768_dev->sd);
	int ret;
	unsigned char i;

	char puSendCmdArray[5][2] = {
		{0x02, 0x02}, {DW9768_REG_NULL, DW9768_REG_NULL},
		{0x06, 0x41}, {0x07, 0x39}, {DW9768_REG_NULL, DW9768_REG_NULL},
	};

	for (i = 0; i < 5; i++) {
		if (puSendCmdArray[i][0] != DW9768_REG_NULL) {
			ret = dw9768_i2c_write(dw9768_dev,
					   puSendCmdArray[i], DW9768_REG_VALUE_16BIT);
			if (ret) {
				dev_err_once(&client->dev, "%s I2C failure: %d", __func__, ret);
				return -1;
			}
		} else
			usleep_range(DW9768_CTRL_DELAY_US, DW9768_CTRL_DELAY_US + 10);
	}

	dev_info(&client->dev, "DW9768 VCM Initial End!!!\n");

	return 0;
}

/*
 * Power handling
 */
static int dw9768_power_off(struct dw9768_device *dw9768_dev, bool standby)
{
	struct i2c_client *client = v4l2_get_subdevdata(&dw9768_dev->sd);
	int ret = 0;

	/*
	 * Go to standby first as real power off my be denied by the hardware
	 * (single power line control for both dw9768_dev and sensor).
	 */
	if (standby) {
		dw9768_dev->standby = true;
		ret = dw9768_release(dw9768_dev);
		if (ret)
			dev_err(&client->dev, "dw9768_release failed!\n");
	}
	ret = regulator_disable(dw9768_dev->analog_regulator);
	if (ret)
		return ret;

	return 0;
}

static int dw9768_power_on(struct dw9768_device *dw9768_dev, bool restore)
{
	int ret;

	ret = regulator_enable(dw9768_dev->analog_regulator);
	if (ret < 0)
		return ret;

	if (restore) {
		/* Restore the hardware settings. */
		dw9768_dev->standby = false;
		ret = dw9768_init(dw9768_dev);
		if (ret < 0)
			goto fail;
	}

	return 0;

fail:
	dw9768_dev->standby = true;
	regulator_disable(dw9768_dev->analog_regulator);

	return ret;
}

/*
 * Calculate status word and write it to the device based on current
 * values of V4L2 controls. It is assumed that the stored V4L2 control
 * values are properly limited and rounded.
 */
static int dw9768_update_hw(struct dw9768_device *dw9768_dev, u16 val)
{
	struct i2c_client *client = v4l2_get_subdevdata(&dw9768_dev->sd);
	int ret;
	unsigned char i;

	char puSendCmdArray[2][2] = {
		{DW9768_REG_DAC_MSB, (char)(val >> DW9768_DAC_SHIFT)},
		{DW9768_REG_DAC_LSB, (char)(val & 0xFF)},
	};

	dw9768_dev->current_val = val;

	for (i = 0; i < 2; i++) {
		ret = dw9768_i2c_write(dw9768_dev,
			puSendCmdArray[i], DW9768_REG_VALUE_16BIT);
		if (ret) {
			dev_err_once(&client->dev, "%s I2C failure: %d", __func__, ret);
			return -1;
		}
	}

	return 0;
}

static int dw9768_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct dw9768_device *dw9768_dev = to_dw9768_vcm(ctrl);

	if (ctrl->id == V4L2_CID_FOCUS_ABSOLUTE)
		return dw9768_update_hw(dw9768_dev, ctrl->val);

	return 0;
}

static const struct v4l2_ctrl_ops dw9768_vcm_ctrl_ops = {
	.s_ctrl = dw9768_set_ctrl,
};

static int
dw9768_set_power(struct v4l2_subdev *subdev, int on)
{
	struct dw9768_device *dw9768_dev = sd_to_dw9768_vcm(subdev);
	int ret = 0;

	mutex_lock(&dw9768_dev->power_lock);

	/*
	 * If the power count is modified from 0 to != 0 or from != 0 to 0,
	 * update the power state.
	 */
	if (dw9768_dev->power_count == !on) {
		ret = on ? dw9768_power_on(dw9768_dev, true) :
			dw9768_power_off(dw9768_dev, true);
		if (ret < 0)
			goto done;
	}

	/* Update the power count. */
	dw9768_dev->power_count += on ? 1 : -1;
	WARN_ON(dw9768_dev->power_count < 0);

done:
	mutex_unlock(&dw9768_dev->power_lock);
	return ret;
}

static int dw9768_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	return dw9768_set_power(sd, 1);
}

static int dw9768_close(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	return dw9768_set_power(sd, 0);
}

static const struct v4l2_subdev_internal_ops dw9768_int_ops = {
	.open = dw9768_open,
	.close = dw9768_close,
};

static const struct v4l2_subdev_ops dw9768_ops = { };

static void dw9768_subdev_cleanup(struct dw9768_device *dw9768_dev)
{
	v4l2_async_unregister_subdev(&dw9768_dev->sd);
	v4l2_ctrl_handler_free(&dw9768_dev->ctrls);
	media_entity_cleanup(&dw9768_dev->sd.entity);
}

static int dw9768_init_controls(struct dw9768_device *dw9768_dev)
{
	struct v4l2_ctrl_handler *hdl = &dw9768_dev->ctrls;
	const struct v4l2_ctrl_ops *ops = &dw9768_vcm_ctrl_ops;

	v4l2_ctrl_handler_init(hdl, 1);

	v4l2_ctrl_new_std(hdl, ops, V4L2_CID_FOCUS_ABSOLUTE,
			  0, DW9768_MAX_FOCUS_POS, DW9768_FOCUS_STEPS, 0);

	if (hdl->error) {
		dev_err(dw9768_dev->sd.dev, "%s fail error: 0x%x\n",
			__func__, hdl->error);
		return hdl->error;
	}

	dw9768_dev->sd.ctrl_handler = hdl;

	return 0;
}

static int dw9768_probe(struct i2c_client *client,
			const struct i2c_device_id *id)
{
	struct device *dev = &client->dev;
	struct dw9768_device *dw9768_dev;
	int rval;

	dev_info(dev, "dw9768_probe probe ++\n");

	dw9768_dev = devm_kzalloc(&client->dev, sizeof(*dw9768_dev),
				  GFP_KERNEL);
	if (!dw9768_dev)
		return -ENOMEM;

	dw9768_dev->analog_regulator = devm_regulator_get(dev, "afvdd");
	if (IS_ERR(dw9768_dev->analog_regulator)) {
		dev_err(dev, "cannot get analog regulator\n");
		return PTR_ERR(dw9768_dev->analog_regulator);
	}

	rval = regulator_set_voltage(dw9768_dev->analog_regulator,
				    DW9768_VOLTAGE_ANALOG,
				    DW9768_VOLTAGE_ANALOG);
	if (rval < 0) {
		dev_err(dev, "cannot set analog voltage\n");
		return rval;
	}

	mutex_init(&dw9768_dev->power_lock);

	v4l2_i2c_subdev_init(&dw9768_dev->sd, client, &dw9768_ops);
	dw9768_dev->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	dw9768_dev->sd.internal_ops = &dw9768_int_ops;

	rval = dw9768_init_controls(dw9768_dev);
	if (rval)
		goto err_cleanup;

	rval = media_entity_pads_init(&dw9768_dev->sd.entity, 0, NULL);
	if (rval < 0)
		goto err_cleanup;

	dw9768_dev->sd.entity.function = MEDIA_ENT_F_LENS;

	rval = v4l2_async_register_subdev(&dw9768_dev->sd);
	if (rval < 0)
		goto err_cleanup;

	pm_runtime_set_active(dev);
	pm_runtime_enable(dev);
	pm_runtime_idle(dev);

	dev_info(dev, "dw9768_probe probe --\n");

	return 0;

err_cleanup:
	mutex_destroy(&dw9768_dev->power_lock);
	dw9768_subdev_cleanup(dw9768_dev);
	dev_err(dev, "Probe failed: %d\n", rval);
	return rval;
}

static int dw9768_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct dw9768_device *dw9768_dev = sd_to_dw9768_vcm(sd);

	pm_runtime_disable(&client->dev);
	dw9768_subdev_cleanup(dw9768_dev);

	return 0;
}

/*
 * This function sets the vcm position, so it consumes least current
 * The lens position is gradually moved in units of DW9768_CTRL_STEPS,
 * to make the movements smoothly.
 */
static int __maybe_unused dw9768_vcm_suspend(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct dw9768_device *dw9768_dev = sd_to_dw9768_vcm(sd);

	if (!dw9768_dev->power_count)
		return 0;

	return dw9768_power_off(dw9768_dev, false);
}

/*
 * This function sets the vcm position to the value set by the user
 * through v4l2_ctrl_ops s_ctrl handler
 * The lens position is gradually moved in units of DW9768_CTRL_STEPS,
 * to make the movements smoothly.
 */
static int __maybe_unused dw9768_vcm_resume(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct dw9768_device *dw9768_dev = sd_to_dw9768_vcm(sd);
	
	if (!dw9768_dev->power_count)
		return 0;

	return dw9768_power_on(dw9768_dev, true);
}

static const struct i2c_device_id dw9768_id_table[] = {
	{ DW9768_NAME, 0 },
	{ { 0 } }
};
MODULE_DEVICE_TABLE(i2c, dw9768_id_table);

static const struct of_device_id dw9768_of_table[] = {
	{ .compatible = "dongwoon,dw9768" },
	{ { 0 } }
};
MODULE_DEVICE_TABLE(of, dw9768_of_table);

static const struct dev_pm_ops dw9768_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(dw9768_vcm_suspend, dw9768_vcm_resume)
	SET_RUNTIME_PM_OPS(dw9768_vcm_suspend, dw9768_vcm_resume, NULL)
};

static struct i2c_driver dw9768_i2c_driver = {
	.driver = {
		.name = DW9768_NAME,
		.pm = &dw9768_pm_ops,
		.of_match_table = dw9768_of_table,
	},
	.probe = dw9768_probe,
	.remove = dw9768_remove,
	.id_table = dw9768_id_table,
};

module_i2c_driver(dw9768_i2c_driver);

MODULE_DESCRIPTION("DW9768 VCM driver");
MODULE_LICENSE("GPL v2");
