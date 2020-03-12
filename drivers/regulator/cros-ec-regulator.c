// SPDX-License-Identifier: GPL-2.0
//
// Copyright 2020 Google LLC.

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/machine.h>
#include <linux/regulator/of_regulator.h>
#include <linux/platform_data/cros_ec_proto.h>
#include <linux/slab.h>
#include <linux/of.h>

struct cros_ec_regulator_data {
	struct regulator_desc desc;
	struct regulator_dev *dev;
	struct cros_ec_device *ec_dev;

	u32 index;

	u32 *voltages;
	int num_voltages;
};

/*
 * TODO(pihsun): This is picked from the series
 * https://lore.kernel.org/patchwork/project/lkml/list/?series=428457, we can
 * use it directly after that series is merged.
 */
static int cros_ec_cmd(struct cros_ec_device *ec, u32 version, u32 command,
		       void *outdata, u32 outsize, void *indata, u32 insize)
{
	struct cros_ec_command *msg;
	int ret;

	msg = kzalloc(sizeof(*msg) + max(outsize, insize), GFP_KERNEL);
	if (!msg)
		return -ENOMEM;

	msg->version = version;
	msg->command = command;
	msg->outsize = outsize;
	msg->insize = insize;

	if (outdata && outsize > 0)
		memcpy(msg->data, outdata, outsize);

	ret = cros_ec_cmd_xfer_status(ec, msg);
	if (ret < 0) {
		dev_warn(ec->dev, "Command failed: %d\n", msg->result);
		goto cleanup;
	}

	if (insize)
		memcpy(indata, msg->data, insize);

cleanup:
	kfree(msg);
	return ret;
}

static int cros_ec_regulator_enable(struct regulator_dev *dev)
{
	struct cros_ec_regulator_data *data = rdev_get_drvdata(dev);
	struct ec_params_regulator_set_enable cmd = {
		.index = data->index,
		.enabled = 1,
	};

	return cros_ec_cmd(data->ec_dev, 0, EC_CMD_REGULATOR_SET_ENABLE, &cmd,
			  sizeof(cmd), NULL, 0);
}

static int cros_ec_regulator_disable(struct regulator_dev *dev)
{
	struct cros_ec_regulator_data *data = rdev_get_drvdata(dev);
	struct ec_params_regulator_set_enable cmd = {
		.index = data->index,
		.enabled = 0,
	};

	return cros_ec_cmd(data->ec_dev, 0, EC_CMD_REGULATOR_SET_ENABLE, &cmd,
			  sizeof(cmd), NULL, 0);
}

static int cros_ec_regulator_is_enabled(struct regulator_dev *dev)
{
	struct cros_ec_regulator_data *data = rdev_get_drvdata(dev);
	struct ec_params_regulator_is_enabled cmd = {
		.index = data->index,
	};
	struct ec_response_regulator_is_enabled resp;
	int ret;

	ret = cros_ec_cmd(data->ec_dev, 0, EC_CMD_REGULATOR_IS_ENABLED, &cmd,
			  sizeof(cmd), &resp, sizeof(resp));
	if (ret < 0)
		return ret;
	return resp.enabled;
}

static int cros_ec_regulator_list_voltage(struct regulator_dev *dev,
					  unsigned int selector)
{
	struct cros_ec_regulator_data *data = rdev_get_drvdata(dev);

	if (selector >= data->num_voltages)
		return -EINVAL;

	return data->voltages[selector];
}

static int cros_ec_regulator_get_voltage_sel(struct regulator_dev *dev)
{
	struct cros_ec_regulator_data *data = rdev_get_drvdata(dev);
	struct ec_params_regulator_get_voltage cmd = {
		.index = data->index,
	};
	struct ec_response_regulator_get_voltage resp;
	int ret;

	ret = cros_ec_cmd(data->ec_dev, 0, EC_CMD_REGULATOR_GET_VOLTAGE, &cmd,
			  sizeof(cmd), &resp, sizeof(resp));
	if (ret < 0)
		return ret;
	return resp.selector;
}

static int cros_ec_regulator_set_voltage_sel(struct regulator_dev *dev,
					     unsigned int selector)
{
	struct cros_ec_regulator_data *data = rdev_get_drvdata(dev);
	struct ec_params_regulator_set_voltage cmd = {
		.index = data->index,
		.selector = selector,
	};

	if (selector >= data->num_voltages)
		return -EINVAL;

	return cros_ec_cmd(data->ec_dev, 0, EC_CMD_REGULATOR_SET_VOLTAGE, &cmd,
			   sizeof(cmd), NULL, 0);
}

static struct regulator_ops cros_ec_regulator_voltage_ops = {
	.enable = cros_ec_regulator_enable,
	.disable = cros_ec_regulator_disable,
	.is_enabled = cros_ec_regulator_is_enabled,
	.list_voltage = cros_ec_regulator_list_voltage,
	.get_voltage_sel = cros_ec_regulator_get_voltage_sel,
	.set_voltage_sel = cros_ec_regulator_set_voltage_sel,
};

static int cros_ec_regulator_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;
	struct cros_ec_regulator_data *drvdata;
	struct regulator_init_data *init_data;
	struct regulator_config cfg = {};
	struct regulator_desc *desc;
	int ret;

	drvdata = devm_kzalloc(
		&pdev->dev, sizeof(struct cros_ec_regulator_data), GFP_KERNEL);
	if (!drvdata)
		return -ENOMEM;

	desc = &drvdata->desc;

	init_data = of_get_regulator_init_data(dev, np, desc);
	if (!init_data)
		return -EINVAL;

	/* TODO(pihsun): naming */
	ret = of_property_read_u32(np, "index", &drvdata->index);
	if (ret < 0)
		return ret;

	/*
	 * TODO(pihsun): The list of voltages are now read from device tree.
	 * Should this list come from querying EC instead?
	 */
	drvdata->num_voltages = of_property_count_u32_elems(np, "states");
	if (drvdata->num_voltages < 0) {
		dev_err(dev, "No 'states' property found\n");
		return -EINVAL;
	}

	drvdata->voltages = devm_kcalloc(dev, drvdata->num_voltages,
					 sizeof(u32), GFP_KERNEL);
	if (!drvdata->voltages)
		return -ENOMEM;

	ret = of_property_read_u32_array(np, "states", drvdata->voltages,
					 drvdata->num_voltages);
	if (ret < 0)
		return ret;

	desc->name = kstrdup(init_data->constraints.name, GFP_KERNEL);
	if (!desc->name)
		return -ENOMEM;

	desc->owner = THIS_MODULE;
	desc->type = REGULATOR_VOLTAGE;
	desc->ops = &cros_ec_regulator_voltage_ops;
	desc->n_voltages = drvdata->num_voltages;

	cfg.dev = &pdev->dev;
	cfg.init_data = init_data;
	cfg.driver_data = drvdata;
	cfg.of_node = np;

	drvdata->ec_dev = dev_get_drvdata(dev->parent);
	drvdata->dev = regulator_register(&drvdata->desc, &cfg);
	if (IS_ERR(drvdata->dev)) {
		ret = PTR_ERR(drvdata->dev);
		dev_err(&pdev->dev, "Failed to register regulator: %d\n", ret);
		goto free_name;
	}

	platform_set_drvdata(pdev, drvdata);

	return 0;

free_name:
	kfree(desc->name);
	return ret;
}

static int cros_ec_regulator_remove(struct platform_device *pdev)
{
	struct cros_ec_regulator_data *drvdata = platform_get_drvdata(pdev);

	kfree(drvdata->desc.name);

	return 0;
}

#if defined(CONFIG_OF)
static const struct of_device_id regulator_cros_ec_of_match[] = {
	{ .compatible = "regulator-cros-ec", },
	{},
};
MODULE_DEVICE_TABLE(of, regulator_cros_ec_of_match);
#endif

static struct platform_driver cros_ec_regulator_driver = {
	.probe		= cros_ec_regulator_probe,
	.remove		= cros_ec_regulator_remove,
	.driver		= {
		.name		= "cros-ec-regulator",
		.of_match_table = of_match_ptr(regulator_cros_ec_of_match),
	},
};

module_platform_driver(cros_ec_regulator_driver);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("ChromeOS EC controlled regulator");
