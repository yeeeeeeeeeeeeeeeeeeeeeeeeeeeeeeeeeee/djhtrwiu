/* Copyright (c) 2012 The Chromium OS Authors. All rights reserved.
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#include <linux/delay.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/platform_device.h>
#include <linux/backlight.h>
#include <linux/err.h>
#include <linux/slab.h>

/* I/O addresses for LPC commands */
#define EC_LPC_ADDR_KERNEL_DATA   0x62
#define EC_LPC_ADDR_KERNEL_CMD    0x66
#define EC_LPC_ADDR_KERNEL_PARAM 0x800
#define EC_PARAM_SIZE          128  /* Size of each param area in bytes */

/* LPC command status byte masks */
/* Host has written a command/data byte and the EC hasn't read it yet */
#define EC_LPC_STATUS_FROM_HOST   0x02
/* EC is processing a command */
#define EC_LPC_STATUS_PROCESSING  0x04

/* EC is busy.  This covers both the EC processing a command, and the host has
 * written a new command but the EC hasn't picked it up yet. */
#define EC_LPC_STATUS_BUSY_MASK \
	(EC_LPC_STATUS_FROM_HOST | EC_LPC_STATUS_PROCESSING)

/* PWM commands */

/* Get keyboard backlight */
#define EC_CMD_PWM_GET_KEYBOARD_BACKLIGHT 0x22
struct ec_response_pwm_get_keyboard_backlight {
	uint8_t percent;
} __packed;

/* Set keyboard backlight */
#define EC_CMD_PWM_SET_KEYBOARD_BACKLIGHT 0x23
struct ec_params_pwm_set_keyboard_backlight {
	uint8_t percent;
} __packed;

/* Waits for the EC to be unbusy.  Returns 0 if unbusy, non-zero if
 * timeout. */
static int wait_for_ec(int status_addr, int timeout_usec)
{
	int i;
	for (i = 0; i < timeout_usec; i += 10) {
		udelay(10);  /* Delay first, in case we just sent a command */
		if (!(inb(status_addr) & EC_LPC_STATUS_BUSY_MASK))
			return 0;
	}
	return -1;  /* Timeout */
}

/* Sends a command to the EC.  Returns the command status code, or
 * -1 if other error. */
static int ec_command(int command, const void *indata, int insize,
		      void *outdata, int outsize) {
	uint8_t *d;
	int i;

	int cmd_addr = EC_LPC_ADDR_KERNEL_CMD;
	int data_addr = EC_LPC_ADDR_KERNEL_DATA;
	int param_addr = EC_LPC_ADDR_KERNEL_PARAM;

	if (insize > EC_PARAM_SIZE || outsize > EC_PARAM_SIZE) {
		printk(KERN_ERR "Data size too big\n");
		return -1;
	}

	if (wait_for_ec(cmd_addr, 1000000)) {
		printk(KERN_ERR "Timeout waiting for EC ready\n");
		return -1;
	}

	/* Write data, if any */
	/* TODO: optimized copy using outl() */
	for (i = 0, d = (uint8_t *)indata; i < insize; i++, d++)
		outb(*d, param_addr + i);

	outb(command, cmd_addr);

	if (wait_for_ec(cmd_addr, 1000000)) {
		printk(KERN_ERR "Timeout waiting for EC response\n");
		return -1;
	}

	/* Check result */
	i = inb(data_addr);
	if (i) {
		printk(KERN_ERR "EC returned error result code %d\n", i);
		return i;
	}

	/* Read data, if any */
	/* TODO: optimized copy using outl() */
	for (i = 0, d = (uint8_t *)outdata; i < outsize; i++, d++)
		*d = inb(param_addr + i);

	return 0;
}

static int keyboard_backlight_update_status(struct backlight_device *device)
{
	struct ec_params_pwm_set_keyboard_backlight params;
	params.percent = device->props.brightness;
	ec_command(EC_CMD_PWM_SET_KEYBOARD_BACKLIGHT, &params, sizeof(params),
		   NULL, 0);
	return 0;
}

static int keyboard_backlight_get_brightness(struct backlight_device *device)
{
	struct ec_response_pwm_get_keyboard_backlight response;
	ec_command(EC_CMD_PWM_GET_KEYBOARD_BACKLIGHT, NULL, 0, &response,
		   sizeof(response));
	return response.percent;
}

static const struct backlight_ops keyboard_backlight_ops = {
	.update_status	= keyboard_backlight_update_status,
	.get_brightness	= keyboard_backlight_get_brightness,
};

static int keyboard_backlight_probe(struct platform_device *pdev)
{
	struct backlight_properties props;
	struct backlight_device *bl;

	memset(&props, 0, sizeof(struct backlight_properties));
	props.type = BACKLIGHT_FIRMWARE;
	props.max_brightness = 100;
	bl = backlight_device_register("keyboard_backlight", &pdev->dev, NULL,
				       &keyboard_backlight_ops, &props);
	if (IS_ERR(bl)) {
		dev_err(&pdev->dev, "failed to register backlight\n");
		return PTR_ERR(bl);
	}

	bl->props.brightness = bl->props.max_brightness;
	backlight_update_status(bl);

	platform_set_drvdata(pdev, bl);
	return 0;
}

static int keyboard_backlight_remove(struct platform_device *pdev)
{
	backlight_device_unregister(platform_get_drvdata(pdev));
	return 0;
}

#ifdef CONFIG_PM
static int keyboard_backlight_suspend(struct platform_device *pdev,
				 pm_message_t state)
{
	struct backlight_device *bl = platform_get_drvdata(pdev);
	int saved_brightness = bl->props.brightness;

	bl->props.brightness = 0;
	backlight_update_status(bl);
	bl->props.brightness = saved_brightness;
	return 0;
}

static int keyboard_backlight_resume(struct platform_device *pdev)
{
	struct backlight_device *bl = platform_get_drvdata(pdev);

	backlight_update_status(bl);
	return 0;
}

static SIMPLE_DEV_PM_OPS(keyboard_backlight_pm, keyboard_backlight_suspend,
			 keyboard_backlight_resume);
#define KEYBOARD_BACKLIGHT_PM (&keyboard_backlight_pm);
#else
#define KEYBOARD_BACKLIGHT_PM NULL
#endif  /* CONFIG_PM */

static struct platform_driver keyboard_backlight_driver = {
	.driver		= {
		.name	= "keyboard-backlight",
		.owner	= THIS_MODULE,
		.pm	= KEYBOARD_BACKLIGHT_PM,
	},
	.probe		= keyboard_backlight_probe,
	.remove		= keyboard_backlight_remove,
};

static int __init keyboard_backlight_init(void)
{
	return platform_driver_register(&keyboard_backlight_driver);
}
module_init(keyboard_backlight_init);

static void __exit keyboard_backlight_exit(void)
{
	platform_driver_unregister(&keyboard_backlight_driver);
}
module_exit(keyboard_backlight_exit);

MODULE_AUTHOR("Simon Que <sque@chromium.org>");
MODULE_DESCRIPTION("Keyboard Backlight Driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:keyboard-backlight");

