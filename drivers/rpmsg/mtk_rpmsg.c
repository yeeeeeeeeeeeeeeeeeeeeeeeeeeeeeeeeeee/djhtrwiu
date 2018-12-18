// SPDX-License-Identifier: GPL-2.0
//
// Copyright (C) 2018 Google, Inc

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_data/mtk_scp.h>
#include <linux/platform_device.h>
#include <linux/remoteproc.h>
#include <linux/workqueue.h>

#include "rpmsg_internal.h"

// TODO: This driver is built on top of scp_ipi_register / scp_ipi_send in
// mtk_scp.h. It's probably better to move the implementation of register /
// send to here instead of in remoteproc/mtk_scp.c
// TODO: Do we need some sort of vring for performance? We may be able to get
// rid of this file if so, but that would require SCP firmware support too.

struct mtk_rpmsg_device {
	struct rpmsg_device rpdev;

	struct platform_device *scp_pdev;
};

struct mtk_rpmsg_endpoint {
	struct rpmsg_endpoint ept;
	u32 ipi_id;
	struct platform_device *scp_pdev;
};

// TODO: Naming is hard...
struct mtk_rpmsg_drvdata {
	struct rproc *scp_rproc;
	struct rpmsg_endpoint *ns_ept;
};

struct mtk_register_device_work {
	struct work_struct register_work;
	struct platform_device *scp_pdev;
	char name[RPMSG_NAME_SIZE];
	u32 addr;
};

/**
 * TODO: This is copied from virtio_rpmsg_bus.
 * struct rpmsg_ns_msg - dynamic name service announcement message
 * @name: name of remote service that is published
 * @addr: address of remote service that is published
 *
 * This message is sent across to publish a new service, or announce
 * about its removal. When we receive these messages, an appropriate
 * rpmsg channel (i.e device) is created/destroyed. In turn, the ->probe()
 * or ->remove() handler of the appropriate rpmsg driver will be invoked
 * (if/as-soon-as one is registered).
 */
struct rpmsg_ns_msg {
	char name[RPMSG_NAME_SIZE];
	u32 addr;
} __packed;

#define to_scp_device(r)	container_of(r, struct mtk_rpmsg_device, rpdev)
#define to_scp_endpoint(r)	container_of(r, struct mtk_rpmsg_endpoint, ept)

static const struct rpmsg_endpoint_ops mtk_rpmsg_endpoint_ops;

static int __mtk_rpmsg_send(struct mtk_rpmsg_endpoint *mept, void *data,
			   int len, bool wait)
{
	// TODO: The "wait" is not same as what scp_ipi_send's "wait" means, so
	// this is not correct.
	// (first wait for there's space of tx buffer, second wait for the ack
	// from scp.)
	return scp_ipi_send(mept->scp_pdev, mept->ipi_id, data, len,
			    wait ? 200 : 0);
}

static void __ept_release(struct kref *kref)
{
	struct rpmsg_endpoint *ept = container_of(kref, struct rpmsg_endpoint,
						  refcount);
	kfree(to_scp_endpoint(ept));
}

static void mtk_rpmsg_ipi_handler(void *data, unsigned int len, void *priv)
{
	struct mtk_rpmsg_endpoint *mept = priv;
	struct rpmsg_endpoint *ept = &mept->ept;

	// TODO: What if the cb() returns error?
	(*ept->cb)(ept->rpdev, data, len, ept->priv, mept->ipi_id);
}

static struct rpmsg_endpoint *
__rpmsg_create_ept(struct platform_device *scp_pdev, struct rpmsg_device *rpdev,
		   rpmsg_rx_cb_t cb, void *priv,
		   struct rpmsg_channel_info chinfo)
{
	struct mtk_rpmsg_endpoint *mept;
	struct rpmsg_endpoint *ept;

	// TODO: Is using src as IPI id "correct"?
	u32 id = chinfo.src;
	int ret;

	mept = kzalloc(sizeof(*mept), GFP_KERNEL);
	if (!mept)
		return NULL;
	mept->ipi_id = id;
	mept->scp_pdev = scp_pdev;

	ept = &mept->ept;
	kref_init(&ept->refcount);

	ept->rpdev = rpdev;
	ept->cb = cb;
	ept->priv = priv;
	ept->ops = &mtk_rpmsg_endpoint_ops;

	ret = scp_ipi_register(scp_pdev, id, mtk_rpmsg_ipi_handler, chinfo.name,
			       mept);
	if (ret) {
		dev_err(&scp_pdev->dev, "ipi register failed, id = %d", id);
		kref_put(&ept->refcount, __ept_release);
		return NULL;
	}

	return ept;
}

static struct rpmsg_endpoint *
mtk_rpmsg_create_ept(struct rpmsg_device *rpdev, rpmsg_rx_cb_t cb, void *priv,
		     struct rpmsg_channel_info chinfo)
{
	struct platform_device *scp_pdev = to_scp_device(rpdev)->scp_pdev;
	return __rpmsg_create_ept(scp_pdev, rpdev, cb, priv, chinfo);
}

static void mtk_rpmsg_destroy_ept(struct rpmsg_endpoint *ept)
{
	kref_put(&ept->refcount, __ept_release);
}

static int mtk_rpmsg_send(struct rpmsg_endpoint *ept, void *data, int len)
{
	struct mtk_rpmsg_endpoint *mept = to_scp_endpoint(ept);

	return __mtk_rpmsg_send(mept, data, len, true);
}

static int mtk_rpmsg_trysend(struct rpmsg_endpoint *ept, void *data, int len)
{
	struct mtk_rpmsg_endpoint *mept = to_scp_endpoint(ept);

	return __mtk_rpmsg_send(mept, data, len, false);
}

static const struct rpmsg_device_ops mtk_rpmsg_device_ops = {
	.create_ept = mtk_rpmsg_create_ept,
	/* .announce_create = mtk_rpmsg_announce_create, */
};

static const struct rpmsg_endpoint_ops mtk_rpmsg_endpoint_ops = {
	.destroy_ept = mtk_rpmsg_destroy_ept,
	.send = mtk_rpmsg_send,
	.trysend = mtk_rpmsg_trysend,
};

static void mtk_rpmsg_release_device(struct device *dev)
{
	struct rpmsg_device *rpdev = to_rpmsg_device(dev);
	struct mtk_rpmsg_device *mdev = to_scp_device(rpdev);

	kfree(mdev);
}

static void mtk_register_device_work_function(struct work_struct *register_work)
{
	struct mtk_rpmsg_device *mdev;
	struct rpmsg_device *rpdev;

	struct mtk_register_device_work *work = container_of(
		register_work, struct mtk_register_device_work, register_work);
	struct platform_device *scp_pdev = work->scp_pdev;

	int ret;

	dev_info(&scp_pdev->dev, "inside mtk_register_device_work_function, addr = %d, name = %s\n", work->addr, work->name);
	mdev = kzalloc(sizeof(*mdev), GFP_KERNEL);
	if (!mdev) {
		goto free_work;
	}

	mdev->scp_pdev = scp_pdev;

	rpdev = &mdev->rpdev;
	rpdev->ops = &mtk_rpmsg_device_ops;
	rpdev->src = work->addr;
	rpdev->dst = RPMSG_ADDR_ANY;
	strncpy(rpdev->id.name, work->name, RPMSG_NAME_SIZE);

	rpdev->dev.parent = &scp_pdev->dev;
	rpdev->dev.release = mtk_rpmsg_release_device;

	ret = rpmsg_register_device(rpdev);

	if (ret) {
		dev_err(&scp_pdev->dev, "rpmsg register device failed\n");
		goto free_work;
	}
	return;

free_work:
	// TODO: Is it reasonable to free the work itself in the handler?
	kfree(register_work);
}

static int mtk_rpmsg_create_device(struct platform_device *scp_pdev,
				    char *name, u32 addr)
{
	struct mtk_register_device_work *work;

	// This is called in interrupt context from name service callback.
	work = kzalloc(sizeof(*work), GFP_ATOMIC);
	if (!work)
		return -ENOMEM;

	INIT_WORK(&work->register_work, mtk_register_device_work_function);
	work->scp_pdev = scp_pdev;
	strncpy(work->name, name, RPMSG_NAME_SIZE);
	work->addr = addr;
	dev_info(&scp_pdev->dev, "rpmsg schedule_work\n");
	// rpmsg_register_device can't be called in interrupt context, so need
	// to schedule a work for it.
	// TODO: Or should we change mtk_scp to call the callback in
	// non-interrupt context?
	schedule_work(&work->register_work);
	return 0;
}

static int mtk_rpmsg_ns_cb(struct rpmsg_device *rpdev, void *data, int len,
			   void *priv, u32 src)
{
	struct rpmsg_ns_msg *msg = data;
	struct platform_device *scp_pdev = priv;
	struct device *dev = &scp_pdev->dev;

	int ret;

	if (len != sizeof(*msg)) {
		dev_err(dev, "malformed ns msg (%d)\n", len);
		return -EINVAL;
	}

	/*
	 * the name service ept does _not_ belong to a real rpmsg channel,
	 * and is handled by the rpmsg bus itself.
	 * for sanity reasons, make sure a valid rpdev has _not_ sneaked
	 * in somehow.
	 */
	if (rpdev) {
		dev_err(dev, "anomaly: ns ept has an rpdev handle\n");
		return -EINVAL;
	}

	/* don't trust the remote processor for null terminating the name */
	msg->name[RPMSG_NAME_SIZE - 1] = '\0';

	// TODO: Do we need to support destroying rpmsg_device?
	dev_info(dev, "creating channel %s addr 0x%x\n", msg->name, msg->addr);

	ret = mtk_rpmsg_create_device(scp_pdev, msg->name, msg->addr);
	if (ret) {
		dev_err(dev, "create rpmsg device failed\n");
		return ret;
	}

	return 0;
}

static int mtk_rpmsg_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct platform_device *scp_pdev;
	struct rproc *scp_rproc;
	struct mtk_rpmsg_drvdata *drvdata;
	struct rpmsg_channel_info chinfo;

	int ret;

	scp_pdev = to_platform_device(dev->parent);
	if (!scp_pdev) {
		dev_err(dev, "could not get scp platform device");
		return -EPROBE_DEFER;
	}

	scp_rproc = scp_get_rproc(scp_pdev);
	if (!scp_rproc) {
		dev_err(&pdev->dev, "could not get rproc handle\n");
		return -EPROBE_DEFER;
	}

	drvdata = devm_kzalloc(dev, sizeof(*drvdata), GFP_KERNEL);
	if (!drvdata)
		return -ENOMEM;

	drvdata->scp_rproc = scp_rproc;

	chinfo.src = IPI_NS_SERVICE;
	strncpy(chinfo.name, "name-service", RPMSG_NAME_SIZE);
	/* a dedicated endpoint handles the name service msgs */
	drvdata->ns_ept = __rpmsg_create_ept(scp_pdev, NULL, mtk_rpmsg_ns_cb,
					     scp_pdev, chinfo);
	if (!drvdata->ns_ept) {
		dev_err(dev, "failed to create name service endpoint\n");
		return -ENOMEM;
	}

	platform_set_drvdata(pdev, drvdata);

	ret = rproc_boot(scp_rproc);
	if (ret) {
		goto release_ns_ept;
	}

	return 0;

release_ns_ept:
	kref_put(&drvdata->ns_ept->refcount, __ept_release);
	return ret;
}

static int mtk_rpmsg_remove(struct platform_device *pdev)
{
	struct mtk_rpmsg_drvdata *drvdata = platform_get_drvdata(pdev);
	struct rproc *scp_rproc = drvdata->scp_rproc;

	rproc_shutdown(scp_rproc);
	rproc_put(scp_rproc);

	kref_put(&drvdata->ns_ept->refcount, __ept_release);

	return 0;
}

static const struct of_device_id mtk_rpmsg_of_match[] = {
	{ .compatible = "mediatek,mt8183-rpmsg" },
	{},
};
MODULE_DEVICE_TABLE(of, mtk_rpmsg_of_match);

static struct platform_driver mtk_rpmsg_driver = {
	.probe = mtk_rpmsg_probe,
	.remove = mtk_rpmsg_remove,
	.driver = {
		.name = "mtk-rpmsg",
		.of_match_table = of_match_ptr(mtk_rpmsg_of_match),
	},
};

// TODO: other rpmsg drivers does register on subsys_initcall.
module_platform_driver(mtk_rpmsg_driver);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("MediaTek scp control driver");
