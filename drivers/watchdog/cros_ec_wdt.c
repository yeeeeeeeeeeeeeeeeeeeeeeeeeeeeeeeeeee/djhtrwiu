// SPDX-License-Identifier: GPL-2.0-or-later

#include <linux/slab.h>
#include <linux/err.h>
#include <linux/of_device.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/platform_data/cros_ec_commands.h>
#include <linux/platform_data/cros_ec_proto.h>
#include <linux/platform_device.h>
#include <linux/watchdog.h>
#include <linux/uaccess.h>

#ifdef CONFIG_CROS_EC_WATCHDOG_KUNIT_TESTS
#include <kunit/test.h>
#include "../platform/chrome/cros_ec_proto_test_util.h"
#endif

#define CROS_EC_WATCHDOG_DEFAULT_TIME 30 /* seconds */

#define DEV_NAME "cros-ec-wdt-dev"
#define DRV_NAME "cros-ec-wdt-drv"

static int cros_ec_wdt_ping(struct watchdog_device *wdd);
static int cros_ec_wdt_start(struct watchdog_device *wdd);
static int cros_ec_wdt_stop(struct watchdog_device *wdd);
static int cros_ec_wdt_set_timeout(struct watchdog_device *wdd, unsigned int t);

struct cros_ec_wdt_data {
	bool start_on_resume;
	bool keepalive_on;
	struct cros_ec_device *cros_ec;
	struct watchdog_device *wdd;
};
static struct cros_ec_wdt_data wd_data;

#ifdef CONFIG_CROS_EC_WATCHDOG_KUNIT_TESTS

#define BUFSIZE 512

struct cros_ec_wdt_test_priv {
	struct cros_ec_device ec_dev;
	struct cros_ec_wdt_data wd_data;
	u8 dout[BUFSIZE];
	u8 din[BUFSIZE];
	struct cros_ec_command *msg;
	u8 _msg[BUFSIZE];
};

#endif

static const struct watchdog_info cros_ec_wdt_ident = {
	.options          = WDIOF_SETTIMEOUT | WDIOF_KEEPALIVEPING | WDIOF_MAGICCLOSE,
	.firmware_version = 0,
	.identity         = DRV_NAME,
};

static const struct watchdog_ops cros_ec_wdt_ops = {
	.owner		 = THIS_MODULE,
	.ping		 = cros_ec_wdt_ping,
	.start		 = cros_ec_wdt_start,
	.stop		 = cros_ec_wdt_stop,
	.set_timeout = cros_ec_wdt_set_timeout,
};

static struct watchdog_device cros_ec_wdd = {
	.info = &cros_ec_wdt_ident,
	.ops = &cros_ec_wdt_ops,
	.timeout = CROS_EC_WATCHDOG_DEFAULT_TIME,
	.bootstatus = EC_HANG_DETECT_AP_BOOT_NORMAL
};

static int cros_ec_wdt_send_hang_detect(struct cros_ec_wdt_data *wd_data,
					uint16_t command,
					uint16_t reboot_timeout_sec,
					uint32_t *status)
{
	int ret;

	struct {
		struct cros_ec_command msg;
		union {
			struct ec_params_hang_detect req;
			struct ec_response_hang_detect resp;
		};
	} __packed buf = {
		.msg = {
			.version = 0,
			.command = EC_CMD_HANG_DETECT,
			.insize  = (command == EC_HANG_DETECT_CMD_GET_STATUS) ?
				   sizeof(struct ec_response_hang_detect) :
				   0,
			.outsize = sizeof(struct ec_params_hang_detect),
		},
		.req = {
			.command = command,
			.reboot_timeout_sec = reboot_timeout_sec,
		}
	};

	ret = cros_ec_cmd_xfer_status(wd_data->cros_ec, &buf.msg);
	if (ret < 0) {
		dev_warn(wd_data->wdd->parent,
				 "cros_ec_cmd_xfer_status failed(%d) command (%04x) reboot_timeout_sec(%ds)",
				 ret, command, reboot_timeout_sec);
		return ret;
	}

	if (status && (command == EC_HANG_DETECT_CMD_GET_STATUS)) {
		*status = buf.resp.status;
		dev_info(wd_data->wdd->parent, "EC Watchdog boot status (%d)",
				 buf.resp.status);
	}

	return 0;
}

static int cros_ec_wdt_ping(struct watchdog_device *wdd)
{
	struct cros_ec_wdt_data *wd_data = watchdog_get_drvdata(wdd);
	int ret;

	ret = cros_ec_wdt_send_hang_detect(wd_data, EC_HANG_DETECT_CMD_RELOAD,
					   0, NULL);
	if (ret < 0)
		dev_err(wdd->parent, "%s failed (%d)", __func__, ret);
	else
		wd_data->keepalive_on = true;

	return ret;
}

static int cros_ec_wdt_start(struct watchdog_device *wdd)
{
	struct cros_ec_wdt_data *wd_data = watchdog_get_drvdata(wdd);
	int ret = 0;

	/* Prepare watchdog on EC side */
	ret = cros_ec_wdt_send_hang_detect(wd_data,
					EC_HANG_DETECT_CMD_SET_TIMEOUT,
					wdd->timeout,
					NULL);
	if (ret < 0)
		dev_err(wdd->parent, "%s failed (%d)", __func__, ret);

	return ret;
}

static int cros_ec_wdt_stop(struct watchdog_device *wdd)
{
	struct cros_ec_wdt_data *wd_data = watchdog_get_drvdata(wdd);
	int ret = 0;

	if (wd_data->keepalive_on) {
		wd_data->keepalive_on = false;
		ret = cros_ec_wdt_send_hang_detect(wd_data, EC_HANG_DETECT_CMD_CANCEL,
						0, NULL);
		if (ret < 0)
			dev_err(wdd->parent, "%s failed (%d)", __func__, ret);
	}

	return ret;
}

static int cros_ec_wdt_set_timeout(struct watchdog_device *wdd, unsigned int t)
{
	struct cros_ec_wdt_data *wd_data = watchdog_get_drvdata(wdd);
	int ret;

	if (t < EC_HANG_DETECT_MIN_TIMEOUT) {
		dev_err(wdd->parent,
				"%s failed, requested timeout is lower than min(%d < %d)",
				__func__, t, EC_HANG_DETECT_MIN_TIMEOUT);
		return -EINVAL;
	}

	ret = cros_ec_wdt_send_hang_detect(wd_data,
					   EC_HANG_DETECT_CMD_SET_TIMEOUT,
					   t, NULL);
	if (ret < 0)
		dev_err(wdd->parent, "%s failed (%d)", __func__, ret);
	else
		wdd->timeout = t;

	return ret;
}

static int cros_ec_wdt_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	/* We need to get a reference to cros_ec_devices
	 * (provides communication layer) which is a parent of
	 * the cros-ec-dev (our parent)
	 */
	struct cros_ec_device *cros_ec = dev_get_drvdata(dev->parent->parent);
	int ret = 0;
	uint32_t bootstatus;

	if (!cros_ec) {
		ret = -ENODEV;
		dev_err_probe(dev, ret, "There is no coresponding EC device!");
		return ret;
	}

	cros_ec_wdd.parent = &pdev->dev;
	wd_data.cros_ec = cros_ec;
	wd_data.wdd = &cros_ec_wdd;
	wd_data.start_on_resume = false;
	wd_data.keepalive_on = false;
	wd_data.wdd->timeout = CROS_EC_WATCHDOG_DEFAULT_TIME;

	watchdog_stop_on_reboot(&cros_ec_wdd);
	watchdog_stop_on_unregister(&cros_ec_wdd);
	watchdog_set_drvdata(&cros_ec_wdd, &wd_data);
	platform_set_drvdata(pdev, &wd_data);

	/* Get current AP boot status */
	ret = cros_ec_wdt_send_hang_detect(&wd_data, EC_HANG_DETECT_CMD_GET_STATUS, 0,
					   &bootstatus);
	if (ret < 0) {
		dev_err_probe(dev, ret, "Couldn't get AP boot status from EC");
		return ret;
	}

	/*
	 * If bootstatus is not EC_HANG_DETECT_AP_BOOT_NORMAL
	 * it mens EC has rebooted the AP due to watchdog timeout.
	 * Lets translate it to watchdog core status code.
	 */
	if (bootstatus != EC_HANG_DETECT_AP_BOOT_NORMAL)
		wd_data.wdd->bootstatus = WDIOF_CARDRESET;

	ret = watchdog_register_device(&cros_ec_wdd);
	if (ret < 0)
		dev_err_probe(dev, ret, "Couldn't get AP boot status from EC");

	return ret;
}

static int cros_ec_wdt_remove(struct platform_device *pdev)
{
	struct cros_ec_wdt_data *wd_data = platform_get_drvdata(pdev);

	watchdog_unregister_device(wd_data->wdd);

	return 0;
}

static void cros_ec_wdt_shutdown(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct cros_ec_wdt_data *wd_data = platform_get_drvdata(pdev);
	int ret;

	/*
	 * Clean only bootstatus flag.
	 * EC wdt is are already stopped by watchdog framework.
	 */
	ret = cros_ec_wdt_send_hang_detect(wd_data,
					   EC_HANG_DETECT_CMD_CLEAR_STATUS, 0, NULL);
	if (ret < 0)
		dev_err(dev, "%s failed (%d)", __func__, ret);

	watchdog_unregister_device(wd_data->wdd);
}

static int __maybe_unused cros_ec_wdt_suspend(struct platform_device *pdev, pm_message_t state)
{
	struct device *dev = &pdev->dev;
	struct cros_ec_wdt_data *wd_data = platform_get_drvdata(pdev);
	int ret;

	if (watchdog_active(wd_data->wdd)) {
		ret = cros_ec_wdt_send_hang_detect(wd_data,
						   EC_HANG_DETECT_CMD_CANCEL, 0, NULL);
		if (ret < 0)
			dev_err(dev, "%s failed (%d)", __func__, ret);
		wd_data->start_on_resume = true;
	}

	return 0;
}

static int __maybe_unused cros_ec_wdt_resume(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct cros_ec_wdt_data *wd_data = platform_get_drvdata(pdev);
	int ret;

	/* start_on_resume is only set if watchdog was active
	 * when device was going to sleep
	 */
	if (wd_data->start_on_resume) {
		/* On resume we just need to setup a EC watchdog the same way as
		 * in cros_ec_wdt_start(). When userspace resumes from suspend
		 * the watchdog app should just start petting the watchdog again.
		 */
		ret = cros_ec_wdt_start(wd_data->wdd);
		if (ret < 0)
			dev_err(dev, "%s failed (%d)", __func__, ret);

		wd_data->start_on_resume = false;
	}

	return 0;
}

static struct platform_driver cros_ec_wdt_driver = {
	.probe		= cros_ec_wdt_probe,
	.remove		= cros_ec_wdt_remove,
	.shutdown	= cros_ec_wdt_shutdown,
	.suspend	= pm_ptr(cros_ec_wdt_suspend),
	.resume		= pm_ptr(cros_ec_wdt_resume),
	.driver		= {
		.name	= DRV_NAME,
	},
};

module_platform_driver(cros_ec_wdt_driver);

#ifdef CONFIG_CROS_EC_WATCHDOG_KUNIT_TESTS

static void cros_ec_wdt_test_send_hang_detect(struct kunit *test)
{
	struct cros_ec_wdt_test_priv *priv = test->priv;
	struct cros_ec_wdt_data *wd_data = &priv->wd_data;
	struct ec_xfer_mock *mock;
	uint32_t status;
	int ret;

	{
		struct ec_hang_detect_resp *data;

		mock = cros_kunit_ec_xfer_mock_add(test, sizeof(*data));
		KUNIT_ASSERT_PTR_NE(test, mock, NULL);

		data = (struct ec_hang_detect_resp *)mock->o_data;
		data->status = EC_HANG_DETECT_AP_BOOT_NORMAL;
	}

	ret = cros_ec_wdt_send_hang_detect(wd_data, EC_HANG_DETECT_CMD_GET_STATUS, 0, &status);
	KUNIT_EXPECT_EQ(test, ret, 0);
	KUNIT_EXPECT_EQ(test, status, EC_HANG_DETECT_AP_BOOT_NORMAL);

	{
		struct ec_hang_detect_resp *data;

		mock = cros_kunit_ec_xfer_mock_add(test, sizeof(*data));
		KUNIT_ASSERT_PTR_NE(test, mock, NULL);

		data = (struct ec_hang_detect_resp *)mock->o_data;
		data->status = EC_HANG_DETECT_AP_BOOT_EC_WDT;
	}

	ret = cros_ec_wdt_send_hang_detect(wd_data, EC_HANG_DETECT_CMD_GET_STATUS, 0, &status);
	KUNIT_EXPECT_EQ(test, ret, 0);
	KUNIT_EXPECT_EQ(test, status, EC_HANG_DETECT_AP_BOOT_EC_WDT);

	{
		struct ec_hang_detect_resp *data;

		mock = cros_kunit_ec_xfer_mock_add(test, sizeof(*data));
		KUNIT_ASSERT_PTR_NE(test, mock, NULL);

		data = (struct ec_hang_detect_resp *)mock->o_data;
		data->status = 21;
	}

	ret = cros_ec_wdt_send_hang_detect(wd_data, EC_HANG_DETECT_CMD_GET_STATUS, 0, &status);
	KUNIT_EXPECT_EQ(test, ret, 0);
	KUNIT_EXPECT_EQ(test, status, 21);

}

static void cros_ec_wdt_test_ping(struct kunit *test)
{
	struct cros_ec_wdt_test_priv *priv = test->priv;
	struct cros_ec_wdt_data *wd_data = &priv->wd_data;
	struct ec_xfer_mock *mock;
	int ret;

	{
		mock = cros_kunit_ec_xfer_mock_addx(test, 0, EC_RES_INVALID_COMMAND, 0);
		KUNIT_ASSERT_PTR_NE(test, mock, NULL);
	}

	ret = cros_ec_wdt_ping(wd_data->wdd);
	KUNIT_EXPECT_EQ(test, ret, -EOPNOTSUPP);

	{
		mock = cros_kunit_ec_xfer_mock_addx(test, 0, EC_RES_INVALID_COMMAND, 0);
		KUNIT_ASSERT_PTR_NE(test, mock, NULL);
	}

	ret = cros_ec_wdt_ping(wd_data->wdd);
	KUNIT_EXPECT_EQ(test, ret, -EOPNOTSUPP);
}

static void cros_ec_wdt_test_start(struct kunit *test)
{
	struct cros_ec_wdt_test_priv *priv = test->priv;
	struct cros_ec_wdt_data *wd_data = &priv->wd_data;
	struct ec_xfer_mock *mock;
	int ret;

	{
		mock = cros_kunit_ec_xfer_mock_addx(test, 0, EC_RES_INVALID_COMMAND, 0);
		KUNIT_ASSERT_PTR_NE(test, mock, NULL);
	}

	ret = cros_ec_wdt_start(wd_data->wdd);
	KUNIT_EXPECT_EQ(test, ret, -EOPNOTSUPP);

	{
		mock = cros_kunit_ec_xfer_mock_addx(test, -EIO, EC_RES_SUCCESS, 0);
		KUNIT_ASSERT_PTR_NE(test, mock, NULL);
	}

	ret = cros_ec_wdt_start(wd_data->wdd);
	KUNIT_EXPECT_EQ(test, ret, 0);
}

static void cros_ec_wdt_test_stop(struct kunit *test)
{
	struct cros_ec_wdt_test_priv *priv = test->priv;
	struct cros_ec_wdt_data *wd_data = &priv->wd_data;
	struct ec_xfer_mock *mock;
	int ret;

	{
		mock = cros_kunit_ec_xfer_mock_addx(test, 0, EC_RES_INVALID_COMMAND, 0);
		KUNIT_ASSERT_PTR_NE(test, mock, NULL);
	}

	ret = cros_ec_wdt_stop(wd_data->wdd);
	KUNIT_EXPECT_EQ(test, ret, -EOPNOTSUPP);
	KUNIT_EXPECT_EQ(test, wd_data->keepalive_on, true);

	{
		mock = cros_kunit_ec_xfer_mock_addx(test, -EIO, EC_RES_SUCCESS, 0);
		KUNIT_ASSERT_PTR_NE(test, mock, NULL);
	}

	ret = cros_ec_wdt_stop(wd_data->wdd);
	KUNIT_EXPECT_EQ(test, ret, 0);
	KUNIT_EXPECT_EQ(test, wd_data->keepalive_on, false);
}

static void cros_ec_wdt_test_set_timeout(struct kunit *test)
{
	struct cros_ec_wdt_test_priv *priv = test->priv;
	struct cros_ec_wdt_data *wd_data = &priv->wd_data;
	struct ec_xfer_mock *mock;
	int ret;

	{
		mock = cros_kunit_ec_xfer_mock_addx(test, 0, EC_RES_INVALID_COMMAND, 0);
		KUNIT_ASSERT_PTR_NE(test, mock, NULL);
	}

	ret = cros_ec_wdt_set_timeout(wd_data->wdd, CROS_EC_WATCHDOG_DEFAULT_TIME + 1);
	KUNIT_EXPECT_EQ(test, ret, -EOPNOTSUPP);
	KUNIT_EXPECT_EQ(test, wd_data->wdd->timeout, CROS_EC_WATCHDOG_DEFAULT_TIME);

	{
		mock = cros_kunit_ec_xfer_mock_addx(test, -EIO, EC_RES_SUCCESS, 0);
		KUNIT_ASSERT_PTR_NE(test, mock, NULL);
	}

	ret = cros_ec_wdt_set_timeout(wd_data->wdd, CROS_EC_WATCHDOG_DEFAULT_TIME + 1);
	KUNIT_EXPECT_EQ(test, ret, 0);
	KUNIT_EXPECT_EQ(test, wd_data->wdd->timeout, CROS_EC_WATCHDOG_DEFAULT_TIME + 1);

}

static void cros_ec_wdt_test_release(struct device *dev)
{
}

static int cros_ec_wdt_test_init(struct kunit *test)
{
	struct cros_ec_wdt_test_priv *priv;
	struct cros_ec_device *ec_dev;

	priv = kunit_kzalloc(test, sizeof(*priv), GFP_KERNEL);
        KUNIT_ASSERT_NOT_ERR_OR_NULL(test, priv);
	test->priv = priv;

	ec_dev->dev = kunit_kzalloc(test, sizeof(*ec_dev->dev), GFP_KERNEL);
        KUNIT_ASSERT_NOT_ERR_OR_NULL(test, ec_dev->dev);

	device_initialize(ec_dev->dev);
	dev_set_name(ec_dev->dev, "cros_ec_wdt_test");

	ec_dev = &priv->ec_dev;
	ec_dev->dout = (u8 *)priv->dout;
	ec_dev->dout_size = ARRAY_SIZE(priv->dout);
	ec_dev->din = (u8 *)priv->din;
	ec_dev->din_size = ARRAY_SIZE(priv->din);
	ec_dev->proto_version = EC_HOST_REQUEST_VERSION;
	ec_dev->dev->release = cros_ec_wdt_test_release;
	ec_dev->cmd_xfer = cros_kunit_ec_xfer_mock;
	ec_dev->pkt_xfer = cros_kunit_ec_xfer_mock;
	mutex_init(&ec_dev->lock);

	priv->msg = (struct cros_ec_command *)priv->_msg;

	cros_kunit_mock_reset();

	return 0;
}

static void cros_ec_wdt_test_exit(struct kunit *test)
{
	struct cros_ec_wdt_test_priv *priv = test->priv;
	struct cros_ec_device *ec_dev = &priv->ec_dev;

	put_device(ec_dev->dev);
}

static struct kunit_case cros_ec_wdt_test_cases[] = {
	KUNIT_CASE(cros_ec_wdt_test_send_hang_detect),
	KUNIT_CASE(cros_ec_wdt_test_ping),
	KUNIT_CASE(cros_ec_wdt_test_start),
	KUNIT_CASE(cros_ec_wdt_test_stop),
	KUNIT_CASE(cros_ec_wdt_test_set_timeout),
	{}
};

static struct kunit_suite cros_ec_wdt_test_suite = {
	.name = "cros_ec_wdt_test",
	.init = cros_ec_wdt_test_init,
	.exit = cros_ec_wdt_test_exit,
	.test_cases = cros_ec_wdt_test_cases,
};

kunit_test_suite(cros_ec_wdt_test_suite);

#endif

MODULE_ALIAS("platform:" DRV_NAME);
MODULE_DESCRIPTION("Cros EC Watchdog Device Driver");
MODULE_LICENSE("GPL");