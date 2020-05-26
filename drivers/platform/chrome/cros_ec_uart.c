// SPDX-License-Identifier: GPL-2.0-only
/*
 * UART interface for ChromeOS Embedded Controller
 *
 * Copyright (C) 2012 Google, Inc
 */

#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_data/cros_ec_commands.h>
#include <linux/platform_data/cros_ec_proto.h>
#include <linux/platform_device.h>
#include <linux/regulator/consumer.h>
#include <linux/serdev.h>
#include <linux/slab.h>
#include <uapi/linux/sched/types.h>

/*
 * The EC is unresponsive for a time after a reboot command.  Add a
 * simple delay to make sure that the bus stays locked.
 */
#define EC_REBOOT_DELAY_MS		50

/*
 *
 */
#define EC_UART_SEND_TIMEOUT			(3 * HZ)

/*
 * TODO: Write comments and tune this timing
 */
#define EC_UART_RECOVERY_TIME_NS	(200 * 1000)

/**
 * struct response_info - Encapsulate EC response related
 *			information for passing between function
 *			cros_ec_pkt_xfer_uart() and ec_uart_receive_packet()
 *			callback.
 * @data:		Copy the data received from firmware here.
 * @max_size:		Max size allocated for the @data buffer. If the
 *			received data exceeds this value, we log an
 *			error.
 * @size:		Actual size of data received from firmware.
 * @error:		0 for success, negative error code for a
 *			failure in function process_recv().
 * @expected_id:	Expected id for response that we are waiting on.
 * @received:		Set to true on receiving a valid firmware
 *			response to host command
 * @wait_queue:		Wait queue for Host firmware loading where the
 *			client sends message to ISH firmware and waits
 *			for response
 */
struct response_info {
	void *data;
	size_t max_size;
	size_t size;
	size_t eclen;
	int error;
	u8 expected_id;
	bool received;
	wait_queue_head_t wait_queue;
};

/**
 * struct cros_ec_uart - information about a uart-connected EC
 *
 * @serdev_device: serdev uart device we are connected to
 * @last_transfer_ns: time that we last finished a transfer.
 * @start_of_msg_delay: used to set the delay_usecs on the spi_transfer that
 *      is sent when we want to turn on CS at the start of a transaction.
 * @end_of_msg_delay: used to set the delay_usecs on the spi_transfer that
 *      is sent when we want to turn off CS at the end of a transaction.
 * @high_pri_worker: Used to schedule high priority work.
 */
struct cros_ec_uart {
	struct serdev_device *serdev;
	s64 last_transfer_ns;
	struct response_info response;
};

/* TODO: 256 B is not enough which force serial controller
 * for multiple callback
 */
static int cros_ec_uart_rx_pkt(struct serdev_device *serdev,
				const u8 *data,
				size_t count)
{
	struct ec_host_response *response;
	struct cros_ec_device *ec_dev =   serdev_device_get_drvdata(serdev);
	struct cros_ec_uart *ec_uart = ec_dev->priv;

	if ((ec_uart->response.size == 0) &&
	    (ec_uart->response.received == false))
	{
		memcpy((void *)ec_uart->response.data, (void *)data, count);
		ec_uart->response.size = count;
		response = (struct ec_host_response *)data;
		ec_uart->response.eclen = response->data_len +
			sizeof(*response);
	} else if (ec_uart->response.received == false)
	{
	   memcpy((void *)ec_uart->response.data + ec_uart->response.size,
	   	(void *)data, count);
	   ec_uart->response.size += count;
	}

	if (ec_uart->response.size == ec_uart->response.eclen)
	{
		ec_uart->response.received = true;
		/* Wake the calling thread */
		wake_up_interruptible(&ec_uart->response.wait_queue);
	}


	/* TODO: check if need to handle error. ec_uart->response.error */

	return count;
}

static int cros_ec_uart_pkt_xfer(struct cros_ec_device *ec_dev,
				struct cros_ec_command *ec_msg)
{
	struct cros_ec_uart *ec_uart = ec_dev->priv;
	struct serdev_device *serdev = ec_uart->serdev;
	unsigned int len;
	int ret;
	unsigned long delay;
	int i;
	u8 sum = 0;
	struct ec_host_response *response;

	/* Prepare an outgoing message in the output buffer */
	len = cros_ec_prepare_tx(ec_dev, ec_msg);
	dev_dbg(ec_dev->dev, "prepared, len=%d\n", len);

	/* Wait here for sometime if too soon to start another txn */
	delay = ktime_get_ns() - ec_uart->last_transfer_ns;
	if (delay < EC_UART_RECOVERY_TIME_NS)
		ndelay(EC_UART_RECOVERY_TIME_NS - delay);

	/* Setup for incoming response */
	ec_uart->response.data = ec_dev->din;
	ec_uart->response.max_size = ec_dev->din_size;
	ec_uart->response.size = 0;
	ec_uart->response.eclen = 0;
	ec_uart->response.error = 0;
	//ec_uart->response.expected_id = ++current_id;
	ec_uart->response.received = false;

	/* Write serial device buffer */
	ret = serdev_device_write_buf(serdev, ec_dev->dout, len);
	if (ret < 0 || ret < len) {
		dev_err(&serdev->dev,
			"Unable to write data to serial device %s",
			dev_name(&serdev->dev));

		/* Flush serial device */
		serdev_device_write_flush(serdev);
		ret = -EAGAIN;
		goto exit;
	}

	wait_event_interruptible_timeout(ec_uart->response.wait_queue,
					 ec_uart->response.received,
					 EC_UART_SEND_TIMEOUT);
	if (!ec_uart->response.received) {
		/* TODO: handle properly*/
		dev_err(&serdev->dev, "cros_ec_uart Timed out for response\n");
		ret = -ETIMEDOUT;
		goto exit;
	}

	/* check response error code */
	response = (struct ec_host_response *)ec_dev->din;
	ec_msg->result = response->result;

	for (i = 0; i < sizeof(*response); i++)
		sum += ec_dev->din[i];

	/* copy response packet payload and compute checksum */
	memcpy(ec_msg->data, ec_dev->din + sizeof(*response), response->data_len);
	for (i = 0; i < response->data_len; i++)
		sum += ec_msg->data[i];

	if (sum) {
		dev_err(ec_dev->dev,
			"bad packet checksum, calculated %x\n",
			sum);
		ret = -EBADMSG;
		goto exit;
	}

	ret = response->data_len;

exit:
	/* TODO: Handle this */
	if (ec_msg->command == EC_CMD_REBOOT_EC)
		msleep(EC_REBOOT_DELAY_MS);

	return ret;
}


static const struct serdev_device_ops cros_ec_uart_client_ops = {
	.receive_buf = cros_ec_uart_rx_pkt,
};

static int cros_ec_uart_probe(struct serdev_device *serdev)
{
	struct device *dev = &serdev->dev;
	struct cros_ec_device *ec_dev = NULL;
	struct cros_ec_uart *ec_uart;
	int ret;

	ec_uart = devm_kzalloc(dev, sizeof(*ec_uart), GFP_KERNEL);
	if (ec_uart == NULL)
		return -ENOMEM;

	ec_dev = devm_kzalloc(dev, sizeof(*ec_dev), GFP_KERNEL);
	if (!ec_dev)
		return -ENOMEM;

	ec_uart->serdev = serdev;

	/* Open the serial device */
	ret = serdev_device_open(ec_uart->serdev);
	if (ret) {
		dev_err(dev,"Unable to open UART device %s",
			dev_name(&serdev->dev));
		return ret;
	}

	/* Set cros_ec_device in serdev drvdata */
	serdev_device_set_drvdata(serdev, ec_dev);

	serdev_device_set_client_ops(serdev, &cros_ec_uart_client_ops);

	/* Initialize wait queue */
	init_waitqueue_head(&ec_uart->response.wait_queue);

	/* Initialize last_transfer_ns */
	ec_uart->last_transfer_ns = ktime_get_ns();

	/* Set baud rate of serial device */
	/* TODO: Value should be read from ACPI table */
	ret = serdev_device_set_baudrate(serdev, 3000000);
	if (ret < 0) {
		dev_err(dev, "Failed to set up host baud rate (%d)", ret);
		return ret;
	}

	/* Set flow control of serial device */
	/* TODO: Value should be read from ACPI table */
	serdev_device_set_flow_control(serdev, false);

	/* Initialize ec_dev with  */
	ec_dev->phys_name = dev_name(&ec_uart->serdev->dev);
	ec_dev->dev = dev;
	ec_dev->priv = ec_uart;
	ec_dev->irq = serdev_acpi_get_irq(serdev);
	ec_dev->pkt_xfer = cros_ec_uart_pkt_xfer;
	ec_dev->din_size = sizeof(struct ec_host_response) +
			   sizeof(struct ec_response_get_protocol_info);
	ec_dev->dout_size = sizeof(struct ec_host_request);

	/* Register a new cros_ec device */
	ret = cros_ec_register(ec_dev);
	if (ret) {
		dev_err(dev, "Cannot register EC device\n");
		return ret;
	}

	return 0;
}

static void cros_ec_uart_remove(struct serdev_device *serdev)
{
	struct cros_ec_device *ec_dev = serdev_device_get_drvdata(serdev);

	cros_ec_unregister(ec_dev);
};

#ifdef CONFIG_PM_SLEEP
static int cros_ec_uart_suspend(struct device *dev)
{
	struct cros_ec_device *ec_dev = dev_get_drvdata(dev);

	return cros_ec_suspend(ec_dev);
}

static int cros_ec_uart_resume(struct device *dev)
{
	struct cros_ec_device *ec_dev = dev_get_drvdata(dev);

	return cros_ec_resume(ec_dev);
}
#endif

static const struct dev_pm_ops cros_ec_uart_pm_ops = {
	SET_LATE_SYSTEM_SLEEP_PM_OPS(cros_ec_uart_suspend, cros_ec_uart_resume)
};

static const struct of_device_id cros_ec_uart_of_match[] = {
	{ .compatible = "google,cros-ec-uart" },
	{},
};
MODULE_DEVICE_TABLE(of, cros_ec_uart_of_match);
			 
static struct serdev_device_driver cros_ec_uart_driver = {
	.driver	= {
		.name	= "cros-ec-uart",
		.of_match_table = cros_ec_uart_of_match,
		.pm	= &cros_ec_uart_pm_ops,
	},
	.probe		= cros_ec_uart_probe,
	.remove		= cros_ec_uart_remove,
};

module_serdev_device_driver(cros_ec_uart_driver);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("UART interface for ChromeOS Embedded Controller");
