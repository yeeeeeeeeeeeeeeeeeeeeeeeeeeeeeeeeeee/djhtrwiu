#include <linux/init.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regulator/consumer.h>

struct hub_regulator {
	struct regulator *vdd_reg;
	bool enabled;
};

static ssize_t enabled_show(struct device *dev, struct device_attribute *attr,
		char *buf)
{
	struct hub_regulator *hr = dev_get_drvdata(dev);

	return sprintf(buf, "%d\n", hr->enabled);
}

static ssize_t enabled_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct hub_regulator *hr = dev_get_drvdata(dev);
	unsigned int enable;
	int ret;

	ret = sscanf(buf, "%u", &enable);
	if (ret != 1 || enable > 1)
		return -EINVAL;

	if (enable == hr->enabled)
		return 0;

	if (enable)
		ret = regulator_enable(hr->vdd_reg);
	else
		ret = regulator_disable(hr->vdd_reg);

	if (!ret)
		hr->enabled = enable;
	else
		dev_err(dev, "failed to %s regulator: %d\n",
			enable? "enable" : "disable", ret);

	return count;
}

static DEVICE_ATTR_RW(enabled);

static int hub_regulator_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct hub_regulator *hr;
	int err;

	hr = devm_kzalloc(dev, sizeof(*hr), GFP_KERNEL);
	if (!hr)
		return -ENOMEM;

	platform_set_drvdata(pdev, hr);

	hr->vdd_reg = devm_regulator_get(dev, "vdd");
	if (IS_ERR(hr->vdd_reg)) {
		err = PTR_ERR(hr->vdd_reg);
		dev_err(dev, "failed to get regulator: %d\n", err);
		return err;
	}

	/*
	 * need to enable it even though it's enabled at boot, otherwise
	 * _disable() is unhappy.
	 */
	err = regulator_enable(hr->vdd_reg);
	if (err) {
		dev_err(dev, "failed to enable regulator: %d\n", err);
		return err;
	}

	hr->enabled = true;

	err = sysfs_create_file(&dev->kobj, &dev_attr_enabled.attr);
	if (err) {
		dev_err(dev, "Failed to create sysfs attribute: %d\n", err);
		return err;
	}

	return 0;
}

static const struct of_device_id hub_regulator_dt_match[] = {
	{ .compatible = "hub_regulator" },
	{}
};
MODULE_DEVICE_TABLE(of, hub_regulator_dt_match);

static struct platform_driver hub_regulator_driver = {
	.probe = hub_regulator_probe,
	.driver = {
		.name = "hub_regulator",
		.of_match_table = hub_regulator_dt_match,
	},
};

static int __init hub_regulator_init(void)
{
	return platform_driver_register(&hub_regulator_driver);
}

postcore_initcall(hub_regulator_init);
