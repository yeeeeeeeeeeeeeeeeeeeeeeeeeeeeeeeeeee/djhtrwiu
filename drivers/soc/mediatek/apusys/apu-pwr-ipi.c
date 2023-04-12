// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#include <linux/completion.h>
#include <linux/device.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of_device.h>
#include <linux/rpmsg.h>

#include "apu-pwr.h"

#define to_rpmsg_driver(__drv) container_of(__drv, struct rpmsg_driver, drv)
#define tx_to_apu_power(__d) \
	container_of(__d, struct apu_power, tx_rpmsg_driver)

struct apu_power_rpmsg {
	struct rpmsg_endpoint *ept;
	struct rpmsg_device *rpdev;
	struct mutex lock;
	struct completion comp;
	enum apupwr_rpmsg_cmd curr_rpmsg_cmd;
	int initialized;
};

enum apupwr_rpmsg_cmd get_curr_rpmsg_cmd(struct apu_power *apupwr)
{
	struct rpmsg_device *rpdev = apupwr->tx_rpmsg_device;
	struct apu_power_rpmsg *power_rpmsg = dev_get_drvdata(&rpdev->dev);

	if (!power_rpmsg || !power_rpmsg->initialized) {
		dev_err(&rpdev->dev, "%s: rpmsg not valid\n", __func__);
		return APUPWR_RPMSG_CMD_MAX;
	}

	return power_rpmsg->curr_rpmsg_cmd;
}

int apu_power_tx_send(struct apu_power *apupwr,
		      struct apupwr_rpmsg_data *rpmsg_data,
		      int timeout)
{
	struct rpmsg_device *rpdev = apupwr->tx_rpmsg_device;
	struct apu_power_rpmsg *power_rpmsg;
	int ret = 0;

	if (!rpdev) {
		dev_err(&rpdev->dev, "%s: rpmsg not valid\n", __func__);
		ret = -EINVAL;
		return ret;
	}

	power_rpmsg = dev_get_drvdata(&rpdev->dev);
	if (!power_rpmsg || !power_rpmsg->initialized) {
		dev_err(&rpdev->dev, "%s: rpmsg not valid\n", __func__);
		ret = -EINVAL;
		return ret;
	}

	mutex_lock(&power_rpmsg->lock);
	reinit_completion(&power_rpmsg->comp);

	power_rpmsg->curr_rpmsg_cmd = rpmsg_data->cmd;
	ret = rpmsg_send(power_rpmsg->ept, (void*)rpmsg_data,
			 sizeof(struct apupwr_rpmsg_data));

	if (ret) {
		dev_err(&rpdev->dev,
			"%s: failed to send msg to remote, ret=%d\n",
			__func__, ret);
		goto out;
	}

	if (timeout > 0) {
		ret = wait_for_completion_interruptible_timeout(
				&power_rpmsg->comp,
				msecs_to_jiffies(timeout));

		if (ret <= 0) {
			dev_err(&rpdev->dev,
				"%s waiting for ack interrupted or timeout, ret=%d\n",
				__func__, ret);
			goto out;
		}
	}

out:
	mutex_unlock(&power_rpmsg->lock);
	return ret;
}

static int apu_power_tx_callback(struct rpmsg_device *rpdev, void *data,
		int len, void *priv, u32 src)
{
	struct device *dev = &rpdev->dev;
	struct apu_power_rpmsg *power_rpmsg = dev_get_drvdata(&rpdev->dev);
	struct rpmsg_driver *rpdrv = to_rpmsg_driver(rpdev->dev.driver);
	struct apu_power *apupwr = tx_to_apu_power(rpdrv);
	int cmd = (int)power_rpmsg->curr_rpmsg_cmd;
	int tbl_size = 0;
	int total_tbl_size = 0;
	struct tiny_dvfs_opp_tbl *tmp_opp_tbl;
	int ret = 0;

	if (!len) {
		dev_err(dev, "apu power rpmsg received empty rply\n");
		complete(&power_rpmsg->comp);
		return -EINVAL;
	}

	switch ((enum apupwr_rpmsg_cmd)cmd) {
	case APUPWR_DEV_CTL:
	case APUPWR_DEV_SET_OPP:
	case APUPWR_PWR_PROFILING:
	case APUPWR_DPIDLE_SKIP:
		/* do nothing */
		break;
	case APUPWR_DUMP_OPP_TBL:
		tbl_size = ((struct tiny_dvfs_opp_tbl *)data)->tbl_size;
		total_tbl_size = sizeof(*apupwr->opp_tbl) +
				tbl_size * sizeof(struct tiny_dvfs_opp_entry);
		if (len != total_tbl_size) {
			dev_err(dev, "%s: invalid size: len=%d, total_tbl_size=%d\n",
				__func__, len, total_tbl_size);
			ret = -EINVAL;
			break;
		}

		if (!apupwr->opp_tbl)
			apupwr->opp_tbl = kzalloc(sizeof(*apupwr->opp_tbl) + \
						  total_tbl_size, GFP_KERNEL);
		else if (apupwr->opp_tbl->tbl_size < tbl_size) {
			dev_info(dev, "%s: size mismatch, opp_tbl->tbl_size=%d, tbl_size=%d\n",
				__func__, apupwr->opp_tbl->tbl_size, tbl_size);
			tmp_opp_tbl = kzalloc(total_tbl_size, GFP_KERNEL);
			memcpy(tmp_opp_tbl, apupwr->opp_tbl,
			       sizeof(*apupwr->opp_tbl));
			kfree(apupwr->opp_tbl);
			apupwr->opp_tbl = tmp_opp_tbl;
		}

		if (IS_ERR_OR_NULL(apupwr->opp_tbl))
			return -EINVAL;

		memcpy(apupwr->opp_tbl, data, total_tbl_size);
		break;
	case APUPWR_CURR_STATUS:
		if (len == sizeof(apupwr->curr_info)) {
			memcpy(&apupwr->curr_info,
			       (struct apu_power_curr_info *)data, len);
		} else {
			dev_err(dev, "%s: invalid size: %d/%ld\n",
				__func__, len, sizeof(apupwr->curr_info));
			ret = -EINVAL;
		}
		break;
	default:
		dev_err(dev, "%s: invalid cmd: %d\n", __func__, cmd);
		ret = -EINVAL;
		break;
	}
	complete(&power_rpmsg->comp);

	return ret;
}

void apu_power_test_ipi_wakeup_apu(struct apu_power *apupwr)
{
	struct apupwr_rpmsg_data rpmsg_data;

	memset(&rpmsg_data, 0, sizeof(struct apupwr_rpmsg_data));
	rpmsg_data.cmd = APUPWR_CURR_STATUS;
	rpmsg_data.data0 = 0x0; /* pseudo data */
	apu_power_tx_send(apupwr, &rpmsg_data, 100);
}

static int apu_power_tx_probe(struct rpmsg_device *rpdev)
{
	struct device *dev = &rpdev->dev;
	struct rpmsg_channel_info chinfo = {};
	struct rpmsg_endpoint *ept;
	struct apu_power_rpmsg *power_rpmsg;
	struct rpmsg_driver *rpdrv = to_rpmsg_driver(rpdev->dev.driver);
	struct apu_power *apupwr = tx_to_apu_power(rpdrv);

	dev_info(dev, "%s: name=%s, src=%d\n", __func__,
			rpdev->id.name, rpdev->src);

	power_rpmsg = devm_kzalloc(dev,
				   sizeof(struct apu_power_rpmsg), GFP_KERNEL);
	if (!power_rpmsg)
		return -ENOMEM;

	strscpy(chinfo.name, rpdev->id.name, RPMSG_NAME_SIZE);
	chinfo.src = rpdev->src;
	chinfo.dst = RPMSG_ADDR_ANY;
	ept = rpmsg_create_ept(rpdev, apu_power_tx_callback, NULL, chinfo);
	if (!ept) {
		dev_err(dev, "failed to create ept\n");
		return -ENODEV;
	}

	init_completion(&power_rpmsg->comp);
	mutex_init(&power_rpmsg->lock);
	power_rpmsg->ept = ept;
	power_rpmsg->rpdev = rpdev;
	power_rpmsg->initialized = 1;

	dev_set_drvdata(dev, power_rpmsg);
	apupwr->tx_rpmsg_device = rpdev;

	return 0;
}

static void apu_power_tx_remove(struct rpmsg_device *rpdev)
{
	struct apu_power_rpmsg *power_rpmsg = dev_get_drvdata(&rpdev->dev);
	struct rpmsg_driver *rpdrv = to_rpmsg_driver(rpdev->dev.driver);
	struct apu_power *apupwr = tx_to_apu_power(rpdrv);

	rpmsg_destroy_ept(power_rpmsg->ept);
	apupwr->tx_rpmsg_device = NULL;
}


static const struct of_device_id apupwr_tx_rpmsg_of_match[] = {
	{ .compatible = "mediatek,apupwr-tx-rpmsg", },
	{ },
};

static struct rpmsg_driver pwr_tx_rpmsg_drv = {
	.drv	= {
		.name	= "apupwr-tx-rpmsg",
		.owner = THIS_MODULE,
		.of_match_table = apupwr_tx_rpmsg_of_match,
	},
	.probe = apu_power_tx_probe,
	.remove = apu_power_tx_remove,
};

int apu_power_ipi_init(struct device *dev)
{
	struct apu_power *apupwr = dev_get_drvdata(dev);

	apupwr->tx_rpmsg_driver = pwr_tx_rpmsg_drv;
	return register_rpmsg_driver(&apupwr->tx_rpmsg_driver);
}

void apu_power_ipi_exit(struct device *dev)
{
	struct apu_power *apupwr = dev_get_drvdata(dev);

	unregister_rpmsg_driver(&apupwr->tx_rpmsg_driver);
}
