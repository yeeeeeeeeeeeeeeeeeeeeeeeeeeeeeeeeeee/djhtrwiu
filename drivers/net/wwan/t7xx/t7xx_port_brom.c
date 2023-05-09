// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2022, Intel Corporation.
 */

#include "t7xx_port_brom.h"
#include "t7xx_port_devlink.h"
#include "t7xx_port_proxy.h"

static int t7xx_port_brom_open(struct inode *inode, struct file *file)
{
	struct t7xx_brom *brom;
	struct t7xx_port *port;

	brom = container_of(inode->i_cdev, struct t7xx_brom, cdev);
	port = brom->port;
	if (!port)
		return -EINVAL;

	atomic_inc(&port->usage_cnt);
	file->private_data = port;

	return nonseekable_open(inode, file);;
}

static int t7xx_port_brom_close(struct inode *inode, struct file *file)
{
	struct t7xx_port *port;

	port = file->private_data;
	atomic_dec(&port->usage_cnt);

	skb_queue_purge(&port->rx_skb_list);

	return 0;
}

static ssize_t t7xx_port_brom_read(struct file *file, char __user *buf, size_t count, loff_t *ppos)
{
	bool full_req_done = false;
	struct t7xx_port *port;
	struct sk_buff *skb;
	int ret = 0, read_len;

	port = file->private_data;
	spin_lock_irq(&port->rx_wq.lock);
	if (skb_queue_empty(&port->rx_skb_list)) {
		if (file->f_flags & O_NONBLOCK) {
			spin_unlock_irq(&port->rx_wq.lock);
			return -EAGAIN;
		}

		ret = wait_event_interruptible_locked_irq(port->rx_wq,
							  !skb_queue_empty(&port->rx_skb_list));
		if (ret == -ERESTARTSYS) {
			spin_unlock_irq(&port->rx_wq.lock);
			return -EINTR;
		}
	}

	skb = skb_peek(&port->rx_skb_list);

	if (count >= skb->len) {
		read_len = skb->len;
		full_req_done = true;
		__skb_unlink(skb, &port->rx_skb_list);
	} else
		read_len = count;

	spin_unlock_irq(&port->rx_wq.lock);
	if (copy_to_user(buf, skb->data, read_len)) {
		dev_err(port->dev, "copy to user failed, %d/%zu\n", read_len, count);
		ret = -EFAULT;
	}

	skb_pull(skb, read_len);
	if (full_req_done)
		dev_kfree_skb_any(skb);

	return ret ? ret : read_len;
}

static ssize_t t7xx_port_brom_write(struct file *file, const char __user *buf, size_t count,
				    loff_t *ppos)
{
	struct cldma_ctrl *md_ctrl;
	struct cldma_queue *queue;
	int ret, txq_mtu, tx_qno;
	struct t7xx_port *port;
	enum cldma_id path_id;
	struct sk_buff *skb;
	bool blocking;
	size_t len;

	blocking = !(file->f_flags & O_NONBLOCK);
	port = file->private_data;
	path_id = port->port_conf->path_id;
	md_ctrl = port->t7xx_dev->md->md_ctrl[path_id];
	tx_qno = t7xx_port_get_queue_no(port);

	queue = &md_ctrl->txq[tx_qno];
	if (!queue)
		return -EINVAL;

	if (queue->budget < MAX_TX_BUDGET && !blocking)
		return -EAGAIN;

	txq_mtu = t7xx_get_port_mtu(port);
	if (txq_mtu < 0)
		return -EINVAL;

	len = min_t(size_t, count, txq_mtu);
	skb = __dev_alloc_skb(len, GFP_KERNEL);
	if (!skb)
		return -ENOMEM;

	ret = copy_from_user(skb_put(skb, len), buf, len);
	if (ret) {
		dev_err(port->dev, "copy_from_user error: %zu, ret: %d\n", len, ret);
		dev_kfree_skb(skb);
		return ret;
	}

	ret = t7xx_port_send_raw_skb(port, skb);
	if (ret) {
		dev_err(port->dev, "write error on size: %zu, ret: %d\n", len, ret);
		dev_kfree_skb(skb);
		return ret;
	}

	return len;
}

int t7xx_brom_init(struct t7xx_pci_dev *t7xx_dev)
{
	struct device *dev = &t7xx_dev->pdev->dev;
	struct t7xx_brom *brom;

	brom = devm_kzalloc(dev, sizeof(*brom), GFP_KERNEL);
	if (!brom)
		return -ENOMEM;

	t7xx_dev->brom = brom;
	brom->t7xx_dev = t7xx_dev;

	return 0;
}
void t7xx_brom_uninit(struct t7xx_pci_dev *t7xx_dev)
{
	struct device *dev = &t7xx_dev->pdev->dev;

	devm_kfree(dev, t7xx_dev->brom);
}

static const struct file_operations char_brom_fops = {
	.owner = THIS_MODULE,
	.open = &t7xx_port_brom_open,
	.read = &t7xx_port_brom_read,
	.write = &t7xx_port_brom_write,
	.release = &t7xx_port_brom_close,
};

static int port_brom_init(struct t7xx_port *port)
{
	enum cldma_id path_id = port->port_conf->path_id;
	struct t7xx_brom *brom = port->t7xx_dev->brom;
	struct cldma_ring brom_tx_ring;
	struct device *dev;
	int ret = 0;
	int tx_qno;

	port->rx_length_th = T7XX_MAX_QUEUE_LENGTH;

	cdev_init(&port->t7xx_dev->brom->cdev, &char_brom_fops);
	port->t7xx_dev->brom->cdev.owner = THIS_MODULE;

	ret = alloc_chrdev_region(&port->t7xx_dev->brom->dev_brom, 0, 1, "brom_dl");
	if (ret) {
		dev_err(port->dev, "alloc_chrdev_region fail, ret=%d\n", ret);
		return ret;
	}

	ret = cdev_add(&port->t7xx_dev->brom->cdev, port->t7xx_dev->brom->dev_brom, 1);
	if (ret) {
		dev_err(port->dev, "cdev_add fail, ret=%d\n", ret);
		goto fail_cdev_add;
	}

	port->t7xx_dev->brom->brom_class = class_create(THIS_MODULE,"brom_class");
	if (IS_ERR(port->t7xx_dev->brom->brom_class)) {
		ret = PTR_ERR(port->t7xx_dev->brom->brom_class);
		dev_err(port->dev, "brom class creation fail, ret=%d\n", ret);
		goto fail_class_create;
	}

	dev = device_create(port->t7xx_dev->brom->brom_class, NULL, port->t7xx_dev->brom->dev_brom, NULL,
				"brom_download");
	if (IS_ERR(dev)) {
		ret = PTR_ERR(dev);
		dev_err(port->dev, "device creation fail, ret=%d\n", ret);
		goto fail_device_create;
	}

	brom->port = port;
	brom->t7xx_dev->md = port->t7xx_dev->md;
	brom->t7xx_dev->md->md_ctrl[path_id] = port->t7xx_dev->md->md_ctrl[path_id];
	brom->t7xx_dev->md->fsm_ctl = port->t7xx_dev->md->fsm_ctl;

	tx_qno = t7xx_port_get_queue_no(port);
	brom_tx_ring = port->t7xx_dev->md->md_ctrl[path_id]->tx_ring[tx_qno];
	brom->t7xx_dev->md->md_ctrl[path_id]->tx_ring[tx_qno] = brom_tx_ring;

	return ret;

fail_device_create:
	class_destroy(port->t7xx_dev->brom->brom_class);
fail_class_create:
	cdev_del(&port->t7xx_dev->brom->cdev);
fail_cdev_add:
	unregister_chrdev_region(port->t7xx_dev->brom->dev_brom, 1);
	return ret;
}

static void port_brom_uninit(struct t7xx_port *port)
{

	device_destroy(port->t7xx_dev->brom->brom_class, port->t7xx_dev->brom->dev_brom);
	class_destroy(port->t7xx_dev->brom->brom_class);
	cdev_del(&port->t7xx_dev->brom->cdev);
	unregister_chrdev_region(port->t7xx_dev->brom->dev_brom, 1);

	skb_queue_purge(&port->rx_skb_list);
}

struct port_ops brom_port_ops = {
	.init = &port_brom_init,
	.recv_skb = &t7xx_port_enqueue_skb,
	.uninit = &port_brom_uninit,
	.enable_chl = &t7xx_port_enable_chl,
	.disable_chl = &t7xx_port_disable_chl,
};
