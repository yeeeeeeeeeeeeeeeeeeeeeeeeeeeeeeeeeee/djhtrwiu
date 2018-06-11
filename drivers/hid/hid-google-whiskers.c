// SPDX-License-Identifier: GPL-2.0+
//
// HID driver for Google Whiskers device.
//
// Copyright (c) 2018 Google Inc.

#include <linux/acpi.h>
#include <linux/hid.h>
#include <linux/leds.h>
#include <linux/mfd/cros_ec.h>
#include <linux/mfd/cros_ec_commands.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/usb.h>
#include <asm/unaligned.h>

#include "hid-ids.h"
#include "hid-google-hammer.h"

struct whiskers_ec {
	struct input_dev *input;
	bool base_present;
	bool base_folded;
	struct notifier_block notifier;
};

static struct whiskers_ec whiskers_ec;
static DEFINE_MUTEX(whiskers_ec_lock);

static int whiskers_ec_query_base(struct cros_ec_device *ec_dev, bool get_state,
				  bool *state)
{
	struct ec_params_mkbp_info *params;
	struct cros_ec_command *msg;
	u32 result;
	int ret;

	msg = kzalloc(sizeof(*msg) + max(sizeof(result), sizeof(*params)),
		      GFP_KERNEL);
	if (!msg)
		return -ENOMEM;

	msg->command = EC_CMD_MKBP_INFO;
	msg->version = 1;
	msg->outsize = sizeof(*params);
	msg->insize = sizeof(result);
	params = (struct ec_params_mkbp_info *)msg->data;
	params->info_type = get_state ?
		EC_MKBP_INFO_CURRENT : EC_MKBP_INFO_SUPPORTED;
	params->event_type = EC_MKBP_EVENT_SWITCH;

	ret = cros_ec_cmd_xfer(ec_dev, msg);
	if (ret < 0) {
		dev_warn(ec_dev->dev, "transfer error: %d\n", ret);
	} else if (msg->result == EC_RES_INVALID_VERSION) {
		/* With older ECs we just return 0 for everything */
		ret = 0;
	} else if (msg->result != EC_RES_SUCCESS) {
		dev_warn(ec_dev->dev, "error getting info: %d\n", msg->result);
		ret = -EPROTO;
	} else if (ret != sizeof(result)) {
		dev_warn(ec_dev->dev, "wrong result size: %d != %zu\n",
			 ret, sizeof(result));
		ret = -EPROTO;
	} else {
		result = get_unaligned_le32(msg->data);
		ret = result & BIT(EC_MKBP_TABLET_MODE); // FIXME: new bit
	}

	kfree(msg);

	return ret;
}

static int whiskers_ec_notify(struct notifier_block *nb,
			      unsigned long queued_during_suspend,
			      void *_notify)
{
//	struct whiskers_ec *whiskers_ec = container_of(nb, struct whiskers_ec,
//						       notifier);
	struct cros_ec_device *ec = _notify;
	bool base_present;
	int error;

	switch (ec->event_data.event_type) {
	case EC_MKBP_EVENT_SWITCH:
		error = whiskers_ec_query_base(ec, true, &base_present);
		if (error)
			break;

		mutex_lock(&whiskers_ec_lock);
		/*
		 * While input layer dedupes the events, we do not want to
		 * disrupt the state reported by the base by overriding it
		 * with state reported by the LID. Only report changes, as
		 * we assume that on attach the base is not folded.
		 */
		if (base_present != whiskers_ec.base_present) {
			input_report_switch(whiskers_ec.input,
					    SW_TABLET_MODE, !base_present);
			input_sync(whiskers_ec.input);
			whiskers_ec.base_present = base_present;
		}

		mutex_unlock(&whiskers_ec_lock);
		break;
	}

	return NOTIFY_OK;
}

static __maybe_unused int whiskers_ec_resume(struct device *dev)
{
	struct cros_ec_device *ec = dev_get_drvdata(dev->parent);
	int error;

	mutex_lock(&whiskers_ec_lock);

	error = whiskers_ec_query_base(ec, true, &whiskers_ec.base_present);
	if (!error) {
		input_report_switch(whiskers_ec.input, SW_TABLET_MODE,
				    !whiskers_ec.base_present ||
						whiskers_ec.base_folded);
		input_sync(whiskers_ec.input);
	}

	mutex_unlock(&whiskers_ec_lock);

	return 0;
}

static const SIMPLE_DEV_PM_OPS(whiskers_ec_pm_ops, NULL, whiskers_ec_resume);

static int __whiskers_ec_probe(struct platform_device *pdev)
{
	struct cros_ec_device *ec = dev_get_drvdata(pdev->dev.parent);
	struct input_dev *input;
	bool base_supported;
	int error;

	error = whiskers_ec_query_base(ec, false, &base_supported);
	if (error)
		return error;

	if (!base_supported)
		return -ENXIO;

	input = devm_input_allocate_device(&pdev->dev);
	if (!input)
		return -ENOMEM;

	input->name = "Tablet Mode Switch";

	input->id.bustype = BUS_HOST;
	input->id.version = 1;
	input->id.product = 0;

	input_set_capability(input, EV_SW, SW_TABLET_MODE);

	error = input_register_device(input);
	if (error) {
		dev_err(&pdev->dev, "cannot register input device\n");
		return error;
	}

	/* Seed the state */
	whiskers_ec.base_folded = false;
	whiskers_ec_query_base(ec, true, &whiskers_ec.base_present);
	input_report_switch(input, SW_TABLET_MODE, !whiskers_ec.base_present);

	whiskers_ec.notifier.notifier_call = whiskers_ec_notify;
	error = blocking_notifier_chain_register(&ec->event_notifier,
					         &whiskers_ec.notifier);
	if (error) {
		dev_err(&pdev->dev, "cannot register notifier: %d\n", error);
		return error;
	}

	whiskers_ec.input = input;
	return 0;
}

static int whiskers_ec_probe(struct platform_device *pdev)
{
	int retval;

	mutex_lock(&whiskers_ec_lock);

	if (whiskers_ec.input) {
		retval = -EBUSY;
		goto out;
	}

	retval = __whiskers_ec_probe(pdev);

out:
	mutex_unlock(&whiskers_ec_lock);
	return retval;
}

static int whiskers_ec_remove(struct platform_device *pdev)
{
	struct cros_ec_device *ec = dev_get_drvdata(pdev->dev.parent);

	mutex_lock(&whiskers_ec_lock);

	blocking_notifier_chain_unregister(&ec->event_notifier,
					   &whiskers_ec.notifier);
	whiskers_ec.input = NULL;

	mutex_unlock(&whiskers_ec_lock);

	return 0;
}

static const struct acpi_device_id whiskers_ec_acpi_ids[] = {
	{ "GOOG0007", 0 }, /* FIXME: new ID */
	{ }
};
MODULE_DEVICE_TABLE(acpi, whiskers_ec_acpi_ids);

static struct platform_driver whiskers_ec_driver = {
	.probe	= whiskers_ec_probe,
	.remove	= whiskers_ec_remove,
	.driver	= {
		.name			= "whiskers_ec",
		.acpi_match_table	= ACPI_PTR(whiskers_ec_acpi_ids),
		.pm			= &whiskers_ec_pm_ops,
	},
};

static int whiskers_event(struct hid_device *hid, struct hid_field *field,
			struct hid_usage *usage, __s32 value)
{
	if (usage->hid == 0xffd10019) {
		mutex_lock(&whiskers_ec_lock);
		/*
		 * We should not get event if base is detached, but in case
		 * we happen to service HID and EC notifications out of order
		 * let's still check the "base present" flag.
		 */
		if (whiskers_ec.input && whiskers_ec.base_present) {
			input_report_switch(whiskers_ec.input,
					    SW_TABLET_MODE, value);
			input_sync(whiskers_ec.input);
		}

		whiskers_ec.base_folded = !!value;

		mutex_unlock(&whiskers_ec_lock);
		return 1; /* We handled this event */
	}

	return 0;
}

static const struct hid_device_id whiskers_hid_devices[] = {
	{ HID_DEVICE(BUS_USB, HID_GROUP_GENERIC_OVERRIDE,
		     USB_VENDOR_ID_GOOGLE, USB_DEVICE_ID_GOOGLE_WHISKERS) },
	{ }
};
MODULE_DEVICE_TABLE(hid, whiskers_hid_devices);

static struct hid_driver whiskers_hid_driver = {
	.name			= "whiskers",
	.id_table		= whiskers_hid_devices,
	.input_configured	= hammer_input_configured,
	.event			= whiskers_event,
};

static int __init whiskers_init(void)
{
	int error;

	error = platform_driver_register(&whiskers_ec_driver);
	if (error)
		return error;

	error = hid_register_driver(&whiskers_hid_driver);
	if (error) {
		platform_driver_unregister(&whiskers_ec_driver);
		return error;
	}

	return 0;
}
module_init(whiskers_init);

static void __exit whiskers_exit(void)
{
	hid_unregister_driver(&whiskers_hid_driver);
	platform_driver_unregister(&whiskers_ec_driver);
}
module_exit(whiskers_exit);

MODULE_LICENSE("GPL");
