// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */
#include <linux/gpio.h>
#include <linux/io.h>
#include <linux/platform_device.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/delay.h>
#include <linux/init.h>
#include <linux/completion.h>
#include <linux/usb/typec.h>
#include <linux/usb/typec_mux.h>
#include <linux/usb/typec_dp.h>

#define UDS_USLEEP_MIN	3000
#define UDS_USLEEP_MAX	4000

extern struct completion mux_completion;

/* MT6983 uds_V1 offset = [11]
 * MT6985 uds_V2 offset = [18] dp 4-lanes offset = [19]
 * MT8189 uds_V3 offset = [7]  dp 4-lanes offset = [8]
 * MT8189 uds_V4 offset = [24]
 * Reserved for future platform.
 */

struct uds_port_data {
	bool dp_connected;
	struct typec_mux_dev *typec_mux;
	struct usb_dp_selector *uds;
	u8 port_num;
};

struct usb_dp_selector {
	struct device *dev;
	struct typec_switch_dev *sw;
	struct typec_mux_dev *mux;
	struct mutex lock;
	void __iomem *selector_reg_address;
	int uds_ver;

	int hpd_state;
	struct delayed_work check_wk;
	int num_typec_switches;

	struct uds_port_data *typec_ports;
};

static inline void uds_setbits(void __iomem *base, u32 bits)
{
	void __iomem *addr = base;
	u32 tmp = readl(addr);

	writel((tmp | (bits)), addr);
}

static inline void uds_clrbits(void __iomem *base, u32 bits)
{
	void __iomem *addr = base;
	u32 tmp = readl(addr);

	writel((tmp & ~(bits)), addr);
}

static void uds_unregister_typec_switches(struct usb_dp_selector *uds)
{
	int i;

	for (i = 0; i < uds->num_typec_switches; i++)
		typec_mux_unregister(uds->typec_ports[i].typec_mux);
}

static void uds_typec_ports_update(struct usb_dp_selector *uds)
{
	static bool uds_mux_completion_initialized = false;
	usleep_range(UDS_USLEEP_MIN, UDS_USLEEP_MAX);

	if (uds->typec_ports[0].dp_connected && uds->typec_ports[1].dp_connected)
		/* Both ports available, do nothing to retain the current one. */
		return;
	else if (uds->typec_ports[0].dp_connected)
		uds_clrbits(uds->selector_reg_address, BIT(7));
	else if (uds->typec_ports[1].dp_connected)
		uds_setbits(uds->selector_reg_address, BIT(7));

	usleep_range(UDS_USLEEP_MIN, UDS_USLEEP_MAX);

	/* check mux_completion if initialized */
	if (!uds_mux_completion_initialized) {
		dev_dbg(uds->dev, "Initializing mux_completion\n");
		init_completion(&mux_completion);
		uds_mux_completion_initialized = true;
	}

	complete(&mux_completion);
}

static int uds_mux_set(struct typec_mux_dev *mux,
				struct typec_mux_state *state)
{
	struct uds_port_data *data = NULL;
	struct usb_dp_selector *uds = NULL;

	data = typec_mux_get_drvdata(mux);
	if (!data)
		return 0;

	uds = data->uds;

	if (uds->num_typec_switches == 1)
		return 0;

	if (data->port_num > uds->num_typec_switches)
		return 0;

	mutex_lock(&uds->lock);

	data->dp_connected = (state->alt && state->alt->svid == USB_TYPEC_DP_SID &&
		state->alt->mode == USB_TYPEC_DP_MODE);

	if (data->dp_connected) {
		dev_dbg(uds->dev, "mux_set dp_connected: c0=%d, c1=%d\n",
		uds->typec_ports[0].dp_connected, uds->typec_ports[1].dp_connected);
		uds_typec_ports_update(uds);
	}

	mutex_unlock(&uds->lock);
	return 0;
}

static int uds_register_mode_switch(struct device *dev, struct device_node *node,
	struct usb_dp_selector *uds)
{
	struct uds_port_data *port_data;
	struct typec_mux_desc mux_desc = {};
	char name[32];
	u32 port_num;
	int ret;

	ret = of_property_read_u32(node, "reg", &port_num);
	dev_dbg(dev, "register port_num: %d\n", port_num);
	if (ret)
		return ret;

	if (port_num >= uds->num_typec_switches) {
		dev_err(dev, " %s Invalid port number specified: %d\n", __func__, port_num);
		return -EINVAL;
	}

	port_data = &uds->typec_ports[port_num];
	port_data->uds = uds;
	port_data->port_num = port_num;
	mux_desc.fwnode = &node->fwnode;
	mux_desc.drvdata = port_data;
	snprintf(name, sizeof(name), "%s-%u", node->name, port_num);
	mux_desc.name = name;
	mux_desc.set = uds_mux_set;

	port_data->typec_mux = typec_mux_register(dev, &mux_desc);
	if (IS_ERR(port_data->typec_mux)) {
		ret = PTR_ERR(port_data->typec_mux);
		dev_err(dev, "Mode switch register for port %d failed: %d\n", port_num, ret);
	}

	return ret;
}

static int uds_register_typec_switches(struct device *device, struct usb_dp_selector *uds)
{
	struct device_node *of, *sw;
	int ret = 0;

	of = of_get_child_by_name(device->of_node, "switches");
	if (!of)
		return -ENODEV;

	uds->num_typec_switches = of_get_child_count(of);
	dev_dbg(device, "uds->num_typec_switches: %d\n", uds->num_typec_switches);
	if (uds->num_typec_switches <= 0)
		return -ENODEV;

	uds->typec_ports = devm_kzalloc(device,
					uds->num_typec_switches *
					sizeof(struct uds_port_data),
		GFP_KERNEL);
	if (!uds->typec_ports)
		return -ENOMEM;

	/* register for C0 and C1 */
	for_each_available_child_of_node(of, sw) {
		if (!of_property_read_bool(sw, "mode-switch"))
			continue;
		ret = uds_register_mode_switch(device, sw, uds);
		if (ret) {
			dev_err(device, "Failed to register node switch: %d", ret);
			of_node_put(sw);
			break;
		}
	}

	if (ret)
		uds_unregister_typec_switches(uds);

	return ret;
}

static int usb_dp_selector_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct usb_dp_selector *uds;
	int ret;

	uds = devm_kzalloc(&pdev->dev, sizeof(*uds), GFP_KERNEL);
	if (!uds)
		return -ENOMEM;

	uds->dev = dev;
	mutex_init(&uds->lock);

	uds->selector_reg_address = devm_platform_ioremap_resource_byname(pdev, "usb_dp_reg");
	if (IS_ERR(uds->selector_reg_address))
		return PTR_ERR(uds->selector_reg_address);

	ret = device_property_read_u32(dev, "mediatek,uds-ver", &uds->uds_ver);

	if (ret) {
		uds->uds_ver = 1;
		dev_warn(dev, "used default usb_dp selector reg version = %d\n", uds->uds_ver);
	} else {
		dev_dbg(dev, "uds-ver = %d\n", uds->uds_ver);
	}

	ret = uds_register_typec_switches(dev, uds);
	if (ret) {
		if (ret != -ENODEV)
			dev_err(dev, "Didn't register Type C switches, err: %d\n", ret);
	}

	platform_set_drvdata(pdev, uds);
	dev_dbg(dev, " usb_dp_selector probe done\n");
	return 0;
}

static void usb_dp_selector_remove(struct platform_device *pdev)
{
	struct usb_dp_selector *uds = platform_get_drvdata(pdev);

	typec_mux_unregister(uds->mux);
	typec_switch_unregister(uds->sw);
	dev_dbg(&pdev->dev, " usb_dp_selector remove done\n");
}

static const struct of_device_id usb_dp_selector_ids[] = {
	{.compatible = "mediatek,usb_dp_selector",},
	{},
};

static struct platform_driver usb_dp_selector_driver = {
	.driver = {
		.name = "usb_dp_selector",
		.of_match_table = usb_dp_selector_ids,
	},
	.probe = usb_dp_selector_probe,
	.remove = usb_dp_selector_remove,
};

module_platform_driver(usb_dp_selector_driver);

MODULE_DESCRIPTION("Type-C DP/USB selector");
MODULE_LICENSE("GPL");
