// SPDX-License-Identifier: GPL-2.0
//
// Copyright (C) 2018 Google, Inc

#include <linux/delay.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mfd/cros_ec.h>
#include <linux/mfd/cros_ec_commands.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/remoteproc.h>
#include <linux/slab.h>
#include <linux/spi/spi.h>
#include <linux/platform_data/mtk_rproc.h>

/**
 * struct cros_ec_scp - information about a SCP running EC-style firmware using
 * IPI to communicate.
 *
 * @scp_pdev: SCP platform device we are connected to.
 * @rproc: The remoteproc structure for the target.
 * @xfer_completion: Used in cros_ec_pkt_xfer_scp to indicate the transfer has
 *      completed.
 * @ec_dev: The cros_ec device registered.
 * @subdev: The subdev for remoteproc that this driver is using.
 */
struct cros_ec_scp {
	struct platform_device *scp_pdev;
	struct rproc *rproc;
	struct completion xfer_completion;
	struct cros_ec_device *ec_dev;
	struct rproc_subdev subdev;
};

/**
 * cros_ec_cmd_xfer_scp - Transfer a message over IPI and receive the reply
 *
 * @ec_dev: ChromeOS EC device
 * @ec_msg: Message to transfer
 */
static int cros_ec_cmd_xfer_scp(struct cros_ec_device *ec_dev,
				struct cros_ec_command *ec_msg)
{
	return -EINVAL;
}

/**
 * cros_ec_pkt_xfer_scp - Transfer a packet over SPI and receive the reply
 *
 * @ec_dev: ChromeOS EC device
 * @ec_msg: Message to transfer
 */
static int cros_ec_pkt_xfer_scp(struct cros_ec_device *ec_dev,
				struct cros_ec_command *ec_msg)
{
	struct ec_host_response *response;
	struct cros_ec_scp *ec_scp = ec_dev->priv;
	struct platform_device *scp_pdev = ec_scp->scp_pdev;
	int len;
	u8 sum;
	int ret;
	int i;
	unsigned long ms;

	ec_msg->result = 0;
	len = cros_ec_prepare_tx(ec_dev, ec_msg);
	dev_dbg(ec_dev->dev, "prepared, len=%d\n", len);

	reinit_completion(&ec_scp->xfer_completion);

	ret = scp_ipi_send(scp_pdev, IPI_HOST_CMD, ec_dev->dout, len, 1);

	if (ret) {
		dev_err(ec_dev->dev, "IPI send failed\n");
		return ret;
	}

	// TODO: How long should we wait?
	ms = wait_for_completion_timeout(&ec_scp->xfer_completion,
					 msecs_to_jiffies(200));

	if (ms == 0) {
		dev_err(ec_dev->dev, "IPI transfer timed out\n");
		return -ETIMEDOUT;
	}

	/* check response error code */
	response = (struct ec_host_response *)ec_dev->din;
	ec_msg->result = response->result;

	ret = cros_ec_check_result(ec_dev, ec_msg);
	if (ret)
		goto exit;

	if (len > ec_msg->insize) {
		dev_err(ec_dev->dev, "packet too long (%d bytes, expected %d)",
			response->data_len, ec_msg->insize);
		ret = -EMSGSIZE;
		goto exit;
	}

	/* copy response packet payload and compute checksum */
	memcpy(ec_msg->data, ec_dev->din + sizeof(*response),
	       response->data_len);

	sum = 0;
	for (i = 0; i < sizeof(*response) + response->data_len; i++)
		sum += ec_dev->din[i];

	if (sum) {
		dev_err(ec_dev->dev, "bad packet checksum, calculated %x\n",
			sum);
		ret = -EBADMSG;
		goto exit;
	}

	ret = len;
exit:
	// TODO: Is this needed for SCP?
	if (ec_msg->command == EC_CMD_REBOOT_EC)
		msleep(EC_REBOOT_DELAY_MS);

	return ret;
}

static void cros_ec_scp_handle_ipi(void *data, unsigned int len, void *priv) {
	struct cros_ec_device *ec_dev = priv;
	struct cros_ec_scp *ec_scp = ec_dev->priv;

	if (len > ec_dev->din_size) {
		// TODO: What to do if the received len is too large??
		return;
	}

	// TODO: Eliminate this copy? Or change this to memcpy_fromio when
	// there's no copy in mtk_rproc.c.
	memcpy(ec_dev->din, data, len);
	complete(&ec_scp->xfer_completion);
}

static int cros_ec_scp_start(struct rproc_subdev *subdev)
{
	struct cros_ec_scp *ec_scp =
		container_of(subdev, struct cros_ec_scp, subdev);
	struct cros_ec_device *ec_dev = ec_scp->ec_dev;
	int ret;

	ret = cros_ec_register(ec_dev);
	if (ret)
		return ret;

	return 0;
}

static void cros_ec_scp_stop(struct rproc_subdev *subdev, bool crashed)
{
	struct cros_ec_scp *ec_scp =
		container_of(subdev, struct cros_ec_scp, subdev);
	struct cros_ec_device *ec_dev = ec_scp->ec_dev;

	cros_ec_remove(ec_dev);
}

static int cros_ec_scp_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct platform_device *scp_pdev;
	phandle rproc_phandle;
	struct rproc *scp_rproc;

	struct cros_ec_scp *ec_scp;
	struct cros_ec_device *ec_dev;
	int ret;

	dev_info(dev, "in cros_ec_scp_probe\n");

	scp_pdev = to_platform_device(dev->parent);
	if (!scp_pdev) {
		dev_err(dev, "could not get scp platform device");
		return -EPROBE_DEFER;
	}

	// TODO: Change this to use parent node, and remove the mediatek,rproc.
	if (of_property_read_u32(dev->of_node, "mediatek,rproc",
				 &rproc_phandle)) {
		dev_err(&pdev->dev, "could not get rproc phandle\n");
		return -ENODEV;
	}

	scp_rproc = rproc_get_by_phandle(rproc_phandle);
	if (!scp_rproc) {
		dev_err(&pdev->dev, "could not get rproc handle\n");

		return -EPROBE_DEFER;
	}

	dev_info(dev, "cros_ec_scp probed! yay!");

	ec_scp = devm_kzalloc(dev, sizeof(*ec_scp), GFP_KERNEL);
	if (ec_scp == NULL)
		return -ENOMEM;

	ec_dev = devm_kzalloc(dev, sizeof(*ec_dev), GFP_KERNEL);
	if (!ec_dev)
		return -ENOMEM;

	ec_scp->ec_dev = ec_dev;
	ec_scp->rproc = scp_rproc;
	ec_scp->scp_pdev = scp_pdev;
	ec_scp->subdev.start = cros_ec_scp_start;
	ec_scp->subdev.stop = cros_ec_scp_stop;
	init_completion(&ec_scp->xfer_completion);

	ec_dev->dev = dev;
	ec_dev->priv = ec_scp;
	ec_dev->cmd_xfer = cros_ec_cmd_xfer_scp;
	ec_dev->pkt_xfer = cros_ec_pkt_xfer_scp;
	ec_dev->phys_name = dev_name(&ec_scp->scp_pdev->dev);
	ec_dev->din_size = sizeof(struct ec_host_response) +
			   sizeof(struct ec_response_get_protocol_info);
	ec_dev->dout_size = sizeof(struct ec_host_request);
	platform_set_drvdata(pdev, ec_dev);

	ret = scp_ipi_register(scp_pdev, IPI_HOST_CMD,
			       cros_ec_scp_handle_ipi, "scp_host_command",
			       ec_dev);
	if (ret)
		return ret;

	rproc_add_subdev(scp_rproc, &ec_scp->subdev);

	return 0;
}

static int cros_ec_scp_remove(struct platform_device *pdev)
{
	struct cros_ec_device *ec_dev = platform_get_drvdata(pdev);
	struct cros_ec_scp *ec_scp = ec_dev->priv;

	rproc_put(ec_scp->rproc);

	return 0;
}

#ifdef CONFIG_PM_SLEEP
// TODO: These probably need fixing.
static int cros_ec_scp_suspend(struct device *dev)
{
	struct cros_ec_device *ec_dev = dev_get_drvdata(dev);

	return cros_ec_suspend(ec_dev);
}

static int cros_ec_scp_resume(struct device *dev)
{
	struct cros_ec_device *ec_dev = dev_get_drvdata(dev);

	return cros_ec_resume(ec_dev);
}

static SIMPLE_DEV_PM_OPS(cros_ec_scp_pm_ops, cros_ec_scp_suspend,
			 cros_ec_scp_resume);
#endif

static const struct of_device_id cros_ec_scp_of_match[] = {
	{ .compatible = "google,cros-ec-scp", },
	{ /* sentinel */ },
};
MODULE_DEVICE_TABLE(of, cros_ec_scp_of_match);

static struct platform_driver cros_ec_driver_scp = {
	.driver	= {
		.name	= "cros-ec-scp",
		.of_match_table = of_match_ptr(cros_ec_scp_of_match),
		.pm	= &cros_ec_scp_pm_ops,
	},
	.probe		= cros_ec_scp_probe,
	.remove		= cros_ec_scp_remove,
};

module_platform_driver(cros_ec_driver_scp);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("ChromeOS EC multi function device (SCP)");
