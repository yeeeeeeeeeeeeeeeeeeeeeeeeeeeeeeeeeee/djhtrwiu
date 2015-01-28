/*
 * cros_ec_otg - Chrome OS EC OTG Driver
 *
 * Copyright (C) 2015 Google, Inc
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
 */


#include <linux/kernel.h>
#include <linux/kobject.h>
#include <linux/mfd/cros_ec.h>
#include <linux/mfd/cros_ec_commands.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/usb/otg.h>
#include <linux/workqueue.h>

#define CROS_EC_OTG_POLLING_DELAY msecs_to_jiffies(1000)

enum cros_ec_otg_data_role {
	DATA_ROLE_UFP = 0,
	DATA_ROLE_DFP = 1
};

struct cros_ec_otg {
	struct device *dev;
	struct cros_ec_device *ec;
	struct usb_phy phy;
	struct delayed_work poll_work;
	struct workqueue_struct *poll_workqueue;

	int role;
};

/**
 * cros_ec_pd_command - Send a command to the EC. Returns 0 on success,
 * <0 on failure.
 *
 * @dev: PD device
 * @ec_dev: pointer to cros_ec_device structure to talk to the physical device
 * @command: EC command
 * @version: EC command version
 * @outdata: EC command output data
 * @outsize: Size of outdata
 * @indata: EC command input data
 * @insize: Size of indata
 */
static int cros_ec_pd_command(struct device *dev,
			      struct cros_ec_device *ec_dev,
			      int command,
			      int version,
			      uint8_t *outdata,
			      int outsize,
			      uint8_t *indata,
			      int insize)
{
	struct cros_ec_command msg = {0};
	int ret;

	msg.version = version;
	msg.command = command; /* offset removed here */
	msg.outdata = outdata;
	msg.outsize = outsize;
	msg.indata = indata;
	msg.insize = insize;

	ret = cros_ec_cmd_xfer(ec_dev, &msg);
	if (ret < 0) {
		dev_err(dev, "Command xfer error (err:%d)\n", ret);
		return ret;
	} else if (msg.result) {
		return -EECRESULT - msg.result;
	} else {
		return EC_RES_SUCCESS;
	}
}

/**
 * cros_ec_get_role - Get info about a possible PD device attached to a
 * given port. Returns 0 on success, <0 on failure.
 *
 * @dev: PD device
 * @ec_dev: pointer to cros_ec_device structure to talk to the physical device
 * @port: Port # on device
 */
static int cros_ec_otg_get_role(struct device *dev,
				struct cros_ec_device *ec_dev,
				int port,
				int *role)
{
	struct ec_params_usb_pd_control pd_control;
	struct ec_response_usb_pd_control_v1 resp;
	int ret;

	pd_control.port = port;
	pd_control.role = USB_PD_CTRL_ROLE_NO_CHANGE;
	pd_control.mux = USB_PD_CTRL_MUX_NO_CHANGE;
	ret = cros_ec_pd_command(dev, ec_dev, EC_CMD_USB_PD_CONTROL, 1,
				 (uint8_t *)&pd_control, sizeof(pd_control),
				 (uint8_t *)&resp, sizeof(resp));
	if (ret < 0)
		return ret;
	*role = (resp.role >> 1 & 0x1) == 0x1 ? DATA_ROLE_DFP : DATA_ROLE_UFP;

	return ret;
}

/**
 * cros_ec_pd_get_num_ports - Get number of EC charge ports.
 * Returns 0 on success, <0 on failure.
 *
 * @dev: PD device
 * @ec_dev: pointer to cros_ec_device structure to talk to the physical device
 * @num_ports: Holds number of ports, on command success
 */
static int cros_ec_pd_get_num_ports(struct device *dev,
				    struct cros_ec_device *ec_dev,
				    int *num_ports)
{
	struct ec_response_usb_pd_ports resp;
	int ret;

	ret = cros_ec_pd_command(dev, ec_dev, EC_CMD_USB_PD_PORTS,
				 0, NULL, 0,
				 (uint8_t *)&resp, sizeof(resp));
	if (ret == EC_RES_SUCCESS)
		*num_ports = resp.num_ports;
	return ret;
}

static int cros_ec_otg_set_peripheral(struct usb_otg *otg,
				      struct usb_gadget *gadget)
{
	if (!otg)
		return -ENODEV;

	otg->gadget = gadget;
	if (!gadget)
		otg->phy->state = OTG_STATE_UNDEFINED;

	return 0;
}

static int cros_ec_otg_set_host(struct usb_otg *otg, struct usb_bus *host)
{
	if (!otg)
		return -ENODEV;

	otg->host = host;
	if (!host)
		otg->phy->state = OTG_STATE_UNDEFINED;

	return 0;
}

static void cros_ec_otg_check(struct work_struct *work)
{
	struct cros_ec_otg *cros_otg = container_of(to_delayed_work(work),
						    struct cros_ec_otg,
						    poll_work);
	struct device *dev = cros_otg->dev;
	struct cros_ec_device *ec = cros_otg->ec;
	int err;
	int role;

	err = cros_ec_otg_get_role(dev, ec, 0, &role);
	if (err)
		dev_err(dev, "failed getting role err = %d\n", err);

	if (cros_otg->role != role) {
		dev_info(dev, "role switch! role = %s\n",
			 role == DATA_ROLE_UFP ? "UFP" : "DFP");
		cros_otg->role = role;
	}

	/* requeue */
	queue_delayed_work(cros_otg->poll_workqueue,
			   &cros_otg->poll_work,
			   CROS_EC_OTG_POLLING_DELAY);
}

static ssize_t cros_ec_otg_show_role(struct device *dev,
				     struct device_attribute *attr,
				     char *buf)
{
	int ret = 0;
	int role = 0;
	struct cros_ec_otg *cros_otg = dev_get_drvdata(dev);

	ret = cros_ec_otg_get_role(dev, cros_otg->ec, 0, &role);
	if (ret) {
		dev_err(dev, "failed getting role ret = %d\n", ret);
		return ret;
	}

	return scnprintf(buf, PAGE_SIZE, "%s\n", DATA_ROLE_DFP == role ? "DFP"
								       : "UFP");
}

static DEVICE_ATTR(role, S_IRUGO, cros_ec_otg_show_role, NULL);

static struct attribute *cros_ec_otg_sysfs_entries[] = {
	&dev_attr_role.attr,
	NULL,
};

static const struct attribute_group cros_ec_otg_sysfs_group = {
	.attrs = cros_ec_otg_sysfs_entries,
};

static int cros_ec_otg_probe(struct platform_device *pdev)
{
	struct cros_ec_otg *cros_otg;
	struct cros_ec_device *ec = dev_get_drvdata(pdev->dev.parent);
	struct device *dev = &pdev->dev;
	struct usb_otg *otg;
	int numports = 0;
	int ret = 0;
	int role;

	ret = cros_ec_pd_get_num_ports(dev, ec, &numports);
	if (ret) {
		dev_err(dev, "failed getting number of ports! ret = %d\n", ret);
		return -ENODEV;
	}

	if (numports != 1) {
		/* If we don't have exactly one port, fail */
		dev_err(dev, "This driver only supports exactly one port\n");
		return -ENODEV;
	}

	cros_otg = devm_kzalloc(dev, sizeof(*cros_otg), GFP_KERNEL);
	if (!cros_otg)
		return -ENOMEM;

	otg = devm_kzalloc(&pdev->dev, sizeof(*otg), GFP_KERNEL);
	if (!otg)
		return -ENOMEM;

	cros_otg->dev = dev;
	cros_otg->ec = ec;

	cros_otg->phy.dev = &pdev->dev;
	cros_otg->phy.label = "cros-ec-otg";
	cros_otg->phy.otg = otg;

	otg->phy = &cros_otg->phy;
	otg->set_host = cros_ec_otg_set_host;
	otg->set_peripheral = cros_ec_otg_set_peripheral;

	platform_set_drvdata(pdev, cros_otg);

	ret = usb_add_phy(&cros_otg->phy, USB_PHY_TYPE_USB2);
	if (ret) {
		dev_err(&pdev->dev, "cannot register USB transceiver: %d\n",
			ret);
	}

	/* create sysfs group for development */
	if (sysfs_create_group(&pdev->dev.kobj, &cros_ec_otg_sysfs_group))
		dev_err(dev, "error creating sysfs entries.\n");

	ret = cros_ec_otg_get_role(dev, ec, 0, &role);
	if (ret) {
		dev_err(dev, "failed getting role ret = %d\n", ret);
		return ret;
	}
	cros_otg->role = role;

	/* Poll for data role state periodically */
	INIT_DELAYED_WORK(&cros_otg->poll_work, cros_ec_otg_check);
	cros_otg->poll_workqueue = create_singlethread_workqueue("cros_otg");
	queue_delayed_work(cros_otg->poll_workqueue,
			   &cros_otg->poll_work,
			   CROS_EC_OTG_POLLING_DELAY);

	return 0;
}


static int cros_ec_otg_remove(struct platform_device *pdev)
{
	sysfs_remove_group(&pdev->dev.kobj, &cros_ec_otg_sysfs_group);
	return 0;
}

#ifdef CONFIG_OF
static const struct of_device_id cros_ec_otg_of_match[] = {
	{ .compatible = "google,cros-ec-otg" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, cros_ec_otg_of_match);
#endif /* CONFIG_OF */

static struct platform_driver cros_ec_otg_driver = {
	.driver = {
		.name  = "cros-ec-otg",
		.of_match_table = of_match_ptr(cros_ec_otg_of_match),
	},
	.remove  = cros_ec_otg_remove,
	.probe   = cros_ec_otg_probe,
};

module_platform_driver(cros_ec_otg_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("ChromeOS Embedded Controller OTG driver");
