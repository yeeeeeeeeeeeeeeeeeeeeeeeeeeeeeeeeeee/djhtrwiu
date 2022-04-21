// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2021, MediaTek Inc.
 * Copyright (c) 2021, Intel Corporation.
 *
 * Authors: Haijun Lio <haijun.liu@mediatek.com>
 * Contributors: Amir Hanania <amir.hanania@intel.com>
 *               Chiranjeevi Rapolu <chiranjeevi.rapolu@intel.com>
 *               Eliot Lee <eliot.lee@intel.com>
 *               Moises Veleta <moises.veleta@intel.com>
 *               Ricardo Martinez<ricardo.martinez@linux.intel.com>
 *               Sreehari Kancharla <sreehari.kancharla@intel.com>
 */

#include <linux/bitfield.h>
#include <linux/cdev.h>
#include <linux/mutex.h>
#include <linux/poll.h>
#include <linux/skbuff.h>
#include <linux/spinlock.h>

#include "t7xx_state_monitor.h"
#include "t7xx_port.h"
#include "t7xx_port_proxy.h"

/* Coupled with HW - indicates if there is data following the CCCI header or not */
#define CCCI_HEADER_NO_DATA	0xffffffff
#define CCCI_H_ELEN          128
#define CCCI_H_LEN           16

static __poll_t t7xx_port_char_poll(struct file *fp, struct poll_table_struct *poll)
{
	struct t7xx_port *port;
	struct t7xx_port_conf *port_conf;
	enum md_state md_state;
	__poll_t mask = 0;

	port = fp->private_data;
	md_state = t7xx_fsm_get_md_state(port->t7xx_dev->md->fsm_ctl);
	poll_wait(fp, &port->rx_wq, poll);

	spin_lock_irq(&port->rx_wq.lock);
	if (!skb_queue_empty(&port->rx_skb_list))
		mask |= EPOLLIN | EPOLLRDNORM;

	spin_unlock_irq(&port->rx_wq.lock);
	if (t7xx_port_write_room_to_md(port) > 0)
		mask |= EPOLLOUT | EPOLLWRNORM;

	port_conf = port->port_conf;
	if (port_conf->rx_ch == PORT_CH_UART1_RX &&
	    md_state != MD_STATE_READY &&
	    md_state != MD_STATE_EXCEPTION) {
		/* notify MD logger to save its log before md_init kills it */
		mask |= EPOLLERR;
		dev_err(port->dev, "poll error for MD logger at state: %d, mask: %u\n",
			md_state, mask);
	}

	return mask;
}

/**
 * t7xx_port_char_open() - open char port
 * @inode: pointer to inode structure
 * @file: pointer to file structure
 *
 * Open a char port using pre-defined md_ccci_ports structure in port_proxy
 *
 * Return: 0 for success, -EINVAL for failure
 */
static int t7xx_port_char_open(struct inode *inode, struct file *file)
{
	int major = imajor(inode);
	int minor = iminor(inode);
	struct t7xx_port *port;

	port = port_proxy_get_port(major, minor);

	if (!port)
		return -EINVAL;

	atomic_inc(&port->usage_cnt);
	file->private_data = port;
	return nonseekable_open(inode, file);
}

static int t7xx_port_char_close(struct inode *inode, struct file *file)
{
	struct t7xx_port *port;
	struct sk_buff *skb;

	port = file->private_data;
	/* decrease usage count, so when we ask again,
	 * the packet can be dropped in recv_request.
	 */
	atomic_dec(&port->usage_cnt);

	/* purge RX request list */
	spin_lock_irq(&port->rx_wq.lock);
	while ((skb = __skb_dequeue(&port->rx_skb_list)) != NULL)
		dev_kfree_skb(skb);

	spin_unlock_irq(&port->rx_wq.lock);
	return 0;
}

static ssize_t t7xx_port_char_read(struct file *file, char __user *buf, size_t count, loff_t *ppos)
{
	bool full_req_done = false;
	struct t7xx_port *port;
	int ret = 0, read_len;
	struct sk_buff *skb;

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
	} else {
		read_len = count;
	}

	spin_unlock_irq(&port->rx_wq.lock);
	if (copy_to_user(buf, skb->data, read_len)) {
		dev_err(port->dev, "read on %s, copy to user failed, %d/%zu\n",
			port->port_conf->name, read_len, count);
		ret = -EFAULT;
	}

	skb_pull(skb, read_len);
	if (full_req_done)
		dev_kfree_skb(skb);

	return ret ? ret : read_len;
}

static ssize_t t7xx_port_char_write(struct file *file, const char __user *buf,
				    size_t count, loff_t *ppos)
{
	size_t actual_count, alloc_size, txq_mtu;
	int i, multi_packet = 1;
	struct t7xx_port *port;
	struct t7xx_port_conf *port_conf;
	enum md_state md_state;
	struct sk_buff *skb;
	bool blocking;
	int ret;

	blocking = !(file->f_flags & O_NONBLOCK);
	port = file->private_data;
	port_conf = port->port_conf;
	md_state = t7xx_fsm_get_md_state(port->t7xx_dev->md->fsm_ctl);

	if (md_state == MD_STATE_WAITING_FOR_HS1 || md_state == MD_STATE_WAITING_FOR_HS2) {
		dev_warn(port->dev, "port: %s ch: %d, write fail when md_state: %d\n",
			 port_conf->name, port_conf->tx_ch, md_state);
		return -ENODEV;
	}

	if (t7xx_port_write_room_to_md(port) <= 0 && !blocking)
		return -EAGAIN;

	txq_mtu = t7xx_port_mtu(port);
	if (port_conf->is_early_port) {
		actual_count = count > txq_mtu ? txq_mtu : count;
		alloc_size = actual_count;
	} else {
		actual_count = (count + CCCI_H_ELEN) > txq_mtu ? (txq_mtu - CCCI_H_ELEN) : count;
		alloc_size = actual_count + CCCI_H_ELEN;
		if (count + CCCI_H_ELEN > txq_mtu && (port_conf->tx_ch == PORT_CH_MBIM_TX ||
						      (port_conf->tx_ch >= PORT_CH_DSS0_TX &&
						       port_conf->tx_ch <= PORT_CH_DSS7_TX))) {
			multi_packet = (count + txq_mtu - CCCI_H_ELEN - 1) /
					(txq_mtu - CCCI_H_ELEN);
		}
	}

	for (i = 0; i < multi_packet; i++) {

		if (multi_packet > 1 && multi_packet == i + 1) {
			actual_count = count % (txq_mtu - CCCI_H_ELEN);
			alloc_size = actual_count + CCCI_H_ELEN;
		}

		skb = __dev_alloc_skb(alloc_size, GFP_KERNEL);
		if (!skb) {
			ret = -ENOMEM;
			goto err_out;
		}

		/* Get the user data, no need to validate the data since the driver is just
		 * passing it to the device.
		 */
		if (port_conf->is_early_port) {
			ret = copy_from_user(skb_put(skb, actual_count), buf, actual_count);
			if (ret) {
				ret = -EFAULT;
				goto err_out;
			}
			ret = t7xx_port_send_raw_skb(port, skb);
		} else {
			skb_reserve(skb, CCCI_H_ELEN);
			ret = copy_from_user(skb_put(skb, actual_count),
					     buf + i * (txq_mtu - CCCI_H_ELEN), actual_count);
			if (ret) {
				ret = -EFAULT;
				goto err_out;
			}

			ret = t7xx_port_send_skb(port, skb, 0, 0);
		}

		if (ret) {
			if (ret == -EBUSY && !blocking)
				ret = -EAGAIN;

			goto err_out;
		}

		if (multi_packet == 1)
			return actual_count;
		else if (multi_packet == i + 1)
			return count;
	}

err_out:
	dev_err(port->dev, "write error done on %s, size: %zu, ret: %d\n",
		port_conf->name, actual_count, ret);
	dev_kfree_skb(skb);
	return ret;
}

static const struct file_operations char_fops = {
	.owner = THIS_MODULE,
	.open = &t7xx_port_char_open,
	.read = &t7xx_port_char_read,
	.write = &t7xx_port_char_write,
	.release = &t7xx_port_char_close,
	.poll = &t7xx_port_char_poll,
};

static int t7xx_port_char_init(struct t7xx_port *port)
{
	struct cdev *dev;
	struct t7xx_port_conf *port_conf = port->port_conf;

	port->rx_length_th = RX_QUEUE_MAXLEN;
	dev = cdev_alloc();
	if (!dev)
		return -ENOMEM;

	dev->ops = &char_fops;
	dev->owner = THIS_MODULE;
	if (cdev_add(dev, MKDEV(port_conf->major, port_conf->minor_base + port_conf->minor), 1)) {
		kobject_put(&dev->kobj);
		return -ENOMEM;
	}

	port->cdev = dev;
	return 0;
}

static void t7xx_port_char_uninit(struct t7xx_port *port)
{
	unsigned long flags;
	struct sk_buff *skb;
	struct t7xx_port_conf *port_conf = port->port_conf;

	if (port->cdev) {
		if (port->chn_crt_stat) {
			t7xx_port_unregister_device(port_conf->major,
										port_conf->minor_base + port_conf->minor);
			spin_lock(&port->port_update_lock);
			port->chn_crt_stat = false;
			spin_unlock(&port->port_update_lock);
		}

		cdev_del(port->cdev);
		port->cdev = NULL;
	}

	/* interrupts need to be disabled */
	spin_lock_irqsave(&port->rx_wq.lock, flags);
	while ((skb = __skb_dequeue(&port->rx_skb_list)) != NULL)
		dev_kfree_skb(skb);
	spin_unlock_irqrestore(&port->rx_wq.lock, flags);
}

static int t7xx_port_char_recv_skb(struct t7xx_port *port, struct sk_buff *skb)
{
	struct t7xx_port_conf *port_conf = port->port_conf;

	if (!port->chan_enable) {
		dev_kfree_skb_any(skb);
		dev_err_ratelimited(port->dev,
				    "port %s is not enabled, dropping packets\n", port_conf->name);
		return 0;
	}
	if (!atomic_read(&port->usage_cnt)) {
		dev_kfree_skb_any(skb);
		dev_err_ratelimited(port->dev,
				    "port %s is not opened, dropping packets\n", port_conf->name);
		return 0;
	}

	return t7xx_port_enqueue_skb(port, skb);
}

static int t7xx_port_status_update(struct t7xx_port *port)
{
	struct t7xx_port_conf *port_conf = port->port_conf;

	if (port->chan_enable) {
		int ret;

		if (port->chn_crt_stat)
			return 0;

		ret = t7xx_port_register_device(port_conf->name, port_conf->major,
										port_conf->minor_base + port_conf->minor);
		if (ret)
			return ret;

		port->chn_crt_stat = true;
		return 0;
	}

	port->chn_crt_stat = false;
	t7xx_port_unregister_device(port_conf->major, port_conf->minor_base + port_conf->minor);
	return 0;
}

static int t7xx_port_char_enable_chl(struct t7xx_port *port)
{
	spin_lock(&port->port_update_lock);
	if (port->chan_enable) {
		spin_unlock(&port->port_update_lock);
		return 0;
	}
	port->chan_enable = true;
	spin_unlock(&port->port_update_lock);

	return t7xx_port_status_update(port);
}

static int t7xx_port_char_disable_chl(struct t7xx_port *port)
{
	spin_lock(&port->port_update_lock);
	if (!port->chan_enable) {
		spin_unlock(&port->port_update_lock);
		return 0;
	}
	port->chan_enable = false;
	spin_unlock(&port->port_update_lock);

	return t7xx_port_status_update(port);
}

static void t7xx_port_char_md_state_notify(struct t7xx_port *port, unsigned int state)
{
	if (state == MD_STATE_READY)
		t7xx_port_status_update(port);
}

struct port_ops char_port_ops = {
	.init = &t7xx_port_char_init,
	.recv_skb = &t7xx_port_char_recv_skb,
	.uninit = &t7xx_port_char_uninit,
	.enable_chl = &t7xx_port_char_enable_chl,
	.disable_chl = &t7xx_port_char_disable_chl,
	.md_state_notify = &t7xx_port_char_md_state_notify,
};
