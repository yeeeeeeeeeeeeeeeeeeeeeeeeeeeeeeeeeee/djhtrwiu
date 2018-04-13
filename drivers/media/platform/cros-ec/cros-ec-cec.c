// SPDX-License-Identifier: GPL-2.0+
/*
 * CEC driver for Chrome OS Embedded Controller
 *
 * Copyright (c) 2018 BayLibre, SAS
 * Author: Neil Armstrong <narmstrong@baylibre.com>
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/cec.h>
#include <linux/slab.h>
#include <linux/interrupt.h>
#include <media/cec.h>
#include <media/cec-notifier.h>
#include <linux/mfd/cros_ec.h>
#include <linux/mfd/cros_ec_commands.h>

#define DRV_NAME	"cros-ec-cec"

/**
 * struct cros_ec_cec - Driver data for EC CEC
 *
 * @cros_ec: Pointer to EC device
 * @cec: Pointer to CEC device
 * @notifier: Notifier info for responding to EC events
 * @adap: CEC adapter
 * @rc_msg: storage for a received message
 */
struct cros_ec_cec {
	struct cros_ec_device *cros_ec;
	struct notifier_block notifier;
	struct cec_adapter *adap;
	struct cec_msg rx_msg;
};

static int cros_ec_cec_read_msg(struct cros_ec_device *cros_ec,
				u8 *cec_msg, u8 *cec_msg_len)
{
	int ret;
	struct {
		struct cros_ec_command msg;
		struct ec_params_cec_msg data;
	} __packed msg;

	memset(&msg, 0, sizeof(msg));
	msg.msg.command = EC_CMD_CEC_READ_MSG;
	msg.msg.insize = sizeof(msg.data);

	ret = cros_ec_cmd_xfer_status(cros_ec, &msg.msg);

	if (ret < 0) {
		dev_err(cros_ec->dev,
			"error reading CEC msg from EC: %d\n",
			ret);
		return ret;
	}

	if (msg.data.msg_len > MAX_CEC_MSG_LEN) {
		dev_err(cros_ec->dev,
			"error received CEC msg length from EC: %d\n",
			msg.data.msg_len);
		return -EIO;
	}

	memcpy(cec_msg, msg.data.msg, msg.data.msg_len);
	*cec_msg_len = msg.data.msg_len;

	return 0;
}

static int cros_ec_cec_write_msg(struct cros_ec_device *cros_ec,
				 const u8 *cec_msg, const u8 cec_msg_len)
{
	int ret = 0;
	struct {
		struct cros_ec_command msg;
		struct ec_params_cec_msg data;
	} __packed msg;

	if (cec_msg_len > MAX_CEC_MSG_LEN)
		return -EINVAL;

	memset(&msg, 0, sizeof(msg));
	msg.msg.command = EC_CMD_CEC_WRITE_MSG;
	msg.msg.outsize = sizeof(msg.data);
	memcpy(msg.data.msg, cec_msg, cec_msg_len);
	msg.data.msg_len = cec_msg_len;

	ret = cros_ec_cmd_xfer_status(cros_ec, &msg.msg);
	if (ret < 0) {
		dev_err(cros_ec->dev,
			"error writting CEC msg on EC: %d\n", ret);
		return ret;
	}

	return 0;
}

static int cros_ec_cec_set_logaddr(struct cros_ec_device *cros_ec,
				   const u8 log_addr)
{
	int ret = 0;
	struct {
		struct cros_ec_command msg;
		struct ec_params_cec_addr data;
	} __packed msg;

	memset(&msg, 0, sizeof(msg));
	msg.msg.command = EC_CMD_CEC_SET_LOGICAL_ADDR;
	msg.msg.outsize = sizeof(msg.data);
	msg.data.logical_addr = log_addr;

	ret = cros_ec_cmd_xfer_status(cros_ec, &msg.msg);
	if (ret < 0) {
		dev_err(cros_ec->dev,
			"error setting CEC logical address on EC: %d\n", ret);
		return ret;
	}

	return 0;
}

static void handle_cec_event(struct cros_ec_cec *cros_ec_cec, uint32_t events)
{
	int ret;

	if (events & EC_MKBP_CEC_SEND_OK)
		cec_transmit_attempt_done(cros_ec_cec->adap,
					  CEC_TX_STATUS_OK);

	if (events & EC_MKBP_CEC_SEND_FAILED)
		cec_transmit_attempt_done(cros_ec_cec->adap,
					  CEC_TX_STATUS_NACK);

	if (events & EC_MKBP_CEC_HAVE_DATA) {
		u8 len;

		ret = cros_ec_cec_read_msg(cros_ec_cec->cros_ec,
					   cros_ec_cec->rx_msg.msg, &len);
		if (!ret) {
			cros_ec_cec->rx_msg.len = len;
			cec_received_msg(cros_ec_cec->adap,
					 &cros_ec_cec->rx_msg);
		}
	}
}

static int cros_ec_cec_event(struct notifier_block *nb,
	unsigned long queued_during_suspend, void *_notify)
{
	struct cros_ec_cec *cros_ec_cec;
	struct cros_ec_device *cros_ec;

	cros_ec_cec = container_of(nb, struct cros_ec_cec, notifier);
	cros_ec = cros_ec_cec->cros_ec;

	if (cros_ec->event_data.event_type == EC_MKBP_EVENT_CEC) {
		handle_cec_event(cros_ec_cec, cros_ec->event_data.data.cec);
		return NOTIFY_OK;
	} else {
		return NOTIFY_DONE;
	}
}

static int cros_ec_cec_set_log_addr(struct cec_adapter *adap, u8 logical_addr)
{
	struct cros_ec_cec *cros_ec_cec = adap->priv;

	return cros_ec_cec_set_logaddr(cros_ec_cec->cros_ec, logical_addr);
}

static int cros_ec_cec_transmit(struct cec_adapter *adap, u8 attempts,
				u32 signal_free_time, struct cec_msg *msg)
{
	struct cros_ec_cec *cros_ec_cec = adap->priv;

	return cros_ec_cec_write_msg(cros_ec_cec->cros_ec, msg->msg, msg->len);
}

static int cros_ec_cec_adap_enable(struct cec_adapter *adap, bool enable)
{
	/* Nothing to do */
	return 0;
}

static const struct cec_adap_ops cros_ec_cec_ops = {
	.adap_enable = cros_ec_cec_adap_enable,
	.adap_log_addr = cros_ec_cec_set_log_addr,
	.adap_transmit = cros_ec_cec_transmit,
};

#ifdef CONFIG_PM_SLEEP
static int cros_ec_cec_suspend(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct cros_ec_cec *cros_ec_cec = dev_get_drvdata(&pdev->dev);

	if (device_may_wakeup(dev))
		enable_irq_wake(cros_ec_cec->cros_ec->irq);

	return 0;
}

static int cros_ec_cec_resume(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct cros_ec_cec *cros_ec_cec = dev_get_drvdata(&pdev->dev);

	if (device_may_wakeup(dev))
		disable_irq_wake(cros_ec_cec->cros_ec->irq);

	return 0;
}
#endif

static SIMPLE_DEV_PM_OPS(cros_ec_cec_pm_ops,
	cros_ec_cec_suspend, cros_ec_cec_resume);

static int cros_ec_cec_probe(struct platform_device *pdev)
{
	struct cros_ec_dev *ec_dev = dev_get_drvdata(pdev->dev.parent);
	struct cros_ec_device *cros_ec = ec_dev->ec_dev;
	struct cros_ec_cec *cros_ec_cec;
	int ret;

	cros_ec_cec = devm_kzalloc(&pdev->dev, sizeof(*cros_ec_cec),
				   GFP_KERNEL);
	if (!cros_ec_cec)
		return -ENOMEM;

	platform_set_drvdata(pdev, cros_ec_cec);
	cros_ec_cec->cros_ec = cros_ec;

	ret = device_init_wakeup(&pdev->dev, 1);
	if (ret) {
		dev_err(&pdev->dev, "failed to initialize wakeup\n");
		return ret;
	}

	/*
	 * CEC_CAP_PHYS_ADDR caps should be removed when a cec notifier is
	 * available for example when a drm driver can provide edid
	 */
	cros_ec_cec->adap = cec_allocate_adapter(&cros_ec_cec_ops, cros_ec_cec,
						 DRV_NAME, CEC_CAP_DEFAULTS |
						 CEC_CAP_PHYS_ADDR, 1);
	if (IS_ERR(cros_ec_cec->adap))
		return PTR_ERR(cros_ec_cec->adap);

	cros_ec_cec->adap->owner = THIS_MODULE;

	/* Get CEC events from the EC. */
	cros_ec_cec->notifier.notifier_call = cros_ec_cec_event;
	ret = blocking_notifier_chain_register(&cros_ec->event_notifier,
					       &cros_ec_cec->notifier);
	if (ret) {
		dev_err(&pdev->dev, "failed to register notifier\n");
		cec_delete_adapter(cros_ec_cec->adap);
		return ret;
	}

	ret = cec_register_adapter(cros_ec_cec->adap, &pdev->dev);
	if (ret < 0) {
		cec_delete_adapter(cros_ec_cec->adap);
		return ret;
	}

	return 0;
}

static int cros_ec_cec_remove(struct platform_device *pdev)
{
	struct cros_ec_cec *cros_ec_cec = platform_get_drvdata(pdev);
	struct device *dev = &pdev->dev;
	int ret;

	ret = blocking_notifier_chain_unregister(
			&cros_ec_cec->cros_ec->event_notifier,
			&cros_ec_cec->notifier);

	if (ret) {
		dev_err(dev, "failed to unregister notifier\n");
		return ret;
	}

	cec_unregister_adapter(cros_ec_cec->adap);

	return 0;
}

static struct platform_driver cros_ec_cec_driver = {
	.probe = cros_ec_cec_probe,
	.remove  = cros_ec_cec_remove,
	.driver = {
		.name = DRV_NAME,
		.pm = &cros_ec_cec_pm_ops,
	},
};

module_platform_driver(cros_ec_cec_driver);

MODULE_DESCRIPTION("CEC driver for Chrome OS ECs");
MODULE_AUTHOR("Neil Armstrong <narmstrong@baylibre.com>");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:" DRV_NAME);
