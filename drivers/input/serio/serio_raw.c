/*
 * Raw serio device providing access to a raw byte stream from underlying
 * serio port. Closely emulates behavior of pre-2.6 /dev/psaux device
 *
 * Copyright (c) 2004 Dmitry Torokhov
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 as published by
 * the Free Software Foundation.
 */

#include <linux/kref.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/poll.h>
#include <linux/module.h>
#include <linux/serio.h>
#include <linux/init.h>
#include <linux/major.h>
#include <linux/device.h>
#include <linux/miscdevice.h>
#include <linux/wait.h>
#include <linux/mutex.h>
#include <linux/debugfs.h>

#define DRIVER_DESC	"Raw serio driver"

MODULE_AUTHOR("Dmitry Torokhov <dtor@mail.ru>");
MODULE_DESCRIPTION(DRIVER_DESC);
MODULE_LICENSE("GPL");

#define SERIO_RAW_QUEUE_LEN	64
struct queue {
	unsigned char queue[SERIO_RAW_QUEUE_LEN];
	unsigned int tail, head;
	wait_queue_head_t wait;
};

struct serio_raw {
	struct queue queue, debug_user, debug_device;

	char name[16];
	struct kref kref;
	struct serio *serio;
	struct miscdevice dev;
	struct list_head client_list;
	struct list_head node;
	bool dead;
	u32 replay;  /* not bool because debugfs_create_bool() takes u32 */

	struct dentry *dentry;
};

struct serio_raw_client {
	struct fasync_struct *fasync;
	struct serio_raw *serio_raw;
	struct list_head node;
};

static DEFINE_MUTEX(serio_raw_mutex);
static LIST_HEAD(serio_raw_list);

/*********************************************************************
 *             Interface with queue                                  *
 *********************************************************************/

static void queue_init(struct queue *queue)
{
	init_waitqueue_head(&queue->wait);
}

static void queue_clear(struct queue *queue)
{
	queue->head = queue->tail = 0;
}

static bool queue_available(struct queue *queue)
{
	return queue->head != queue->tail;
}

static void queue_wakeup(struct queue *queue)
{
	wake_up_interruptible(&queue->wait);
}

static bool queue_fetch_byte(struct queue *queue, char *c)
{
	bool available;

	available = queue_available(queue);
	if (available) {
		*c = queue->queue[queue->tail];
		queue->tail = (queue->tail + 1) % SERIO_RAW_QUEUE_LEN;
	}

	return available;
}

static ssize_t queue_read(struct queue *queue,
		char __user *buffer, size_t count, bool *dead, bool nonblock,
		bool (*fetch_byte)(struct queue *, char *))
{
	int retval;
	ssize_t read;
	char uninitialized_var(c);

	if (*dead)
		return -ENODEV;

	if (!queue_available(queue) && nonblock)
		return -EAGAIN;

	retval = wait_event_interruptible(queue->wait,
			queue_available(queue) || *dead);
	if (retval)
		return retval;

	if (*dead)
		return -ENODEV;

	retval = 0;
	for (read = 0; read < count && fetch_byte(queue, &c); read++)
		if (put_user(c, buffer++)) {
			retval = -EFAULT;
			break;
		}

	return read ?: retval;
}

static bool queue_write_byte(struct queue *queue, char c)
{
	unsigned int head;
	bool may_write;

	queue->queue[queue->head] = c;
	head = (queue->head + 1) % SERIO_RAW_QUEUE_LEN;
	may_write = head != queue->tail;
	if (may_write)
		queue->head = head;

	return may_write;
}

static unsigned int queue_poll(struct queue *queue, struct file *file,
		poll_table *wait, bool *dead)
{
	unsigned int mask;

	poll_wait(file, &queue->wait, wait);

	mask = *dead ? POLLHUP | POLLERR : POLLOUT | POLLWRNORM;
	if (queue_available(queue))
		mask |= POLLIN | POLLRDNORM;

	return mask;
}


/*********************************************************************
 *             Interface with userspace (file operations)            *
 *********************************************************************/

static int serio_raw_fasync(int fd, struct file *file, int on)
{
	struct serio_raw_client *client = file->private_data;

	return fasync_helper(fd, file, on, &client->fasync);
}

static struct serio_raw *serio_raw_locate(int minor)
{
	struct serio_raw *serio_raw;

	list_for_each_entry(serio_raw, &serio_raw_list, node) {
		if (serio_raw->dev.minor == minor)
			return serio_raw;
	}

	return NULL;
}

static int serio_raw_open(struct inode *inode, struct file *file)
{
	struct serio_raw *serio_raw;
	struct serio_raw_client *client;
	int retval;

	retval = mutex_lock_interruptible(&serio_raw_mutex);
	if (retval)
		return retval;

	serio_raw = serio_raw_locate(iminor(inode));
	if (!serio_raw) {
		retval = -ENODEV;
		goto out;
	}

	if (serio_raw->dead) {
		retval = -ENODEV;
		goto out;
	}

	client = kzalloc(sizeof(struct serio_raw_client), GFP_KERNEL);
	if (!client) {
		retval = -ENOMEM;
		goto out;
	}

	client->serio_raw = serio_raw;
	file->private_data = client;

	kref_get(&serio_raw->kref);

	serio_pause_rx(serio_raw->serio);
	list_add_tail(&client->node, &serio_raw->client_list);
	serio_continue_rx(serio_raw->serio);

out:
	mutex_unlock(&serio_raw_mutex);
	return retval;
}

static void serio_raw_free(struct kref *kref)
{
	struct serio_raw *serio_raw =
			container_of(kref, struct serio_raw, kref);

	put_device(&serio_raw->serio->dev);
	kfree(serio_raw);
}

static int serio_raw_release(struct inode *inode, struct file *file)
{
	struct serio_raw_client *client = file->private_data;
	struct serio_raw *serio_raw = client->serio_raw;

	serio_pause_rx(serio_raw->serio);
	list_del(&client->node);
	serio_continue_rx(serio_raw->serio);

	kfree(client);

	kref_put(&serio_raw->kref, serio_raw_free);

	return 0;
}

static bool serio_raw_fetch_byte(struct queue *queue, char *c)
{
	struct serio_raw *serio_raw;
	bool available;

	serio_raw = container_of(queue, struct serio_raw, queue);
	serio_pause_rx(serio_raw->serio);
	available = queue_fetch_byte(queue, c);
	serio_continue_rx(serio_raw->serio);

	return available;
}

static ssize_t serio_raw_read(struct file *file, char __user *buffer,
			      size_t count, loff_t *ppos)
{
	struct serio_raw_client *client = file->private_data;
	struct serio_raw *serio_raw = client->serio_raw;
	struct queue *queue = &serio_raw->queue;

	return queue_read(queue, buffer, count,
			&serio_raw->dead, file->f_flags & O_NONBLOCK,
			serio_raw_fetch_byte);
}

static ssize_t serio_raw_write_mainloop(struct serio_raw *serio_raw,
		const char __user *buffer, size_t count,
		int (*step)(struct serio_raw *, void *, unsigned char),
		void (*atexit)(struct serio_raw *, void *),
		void *cxt)
{
	ssize_t written = 0;
	int retval;
	unsigned char c;

	retval = mutex_lock_interruptible(&serio_raw_mutex);
	if (retval)
		return retval;

	if (serio_raw->dead) {
		retval = -ENODEV;
		goto out;
	}

	if (count > 32)
		count = 32;

	while (count--) {
		if (get_user(c, buffer++)) {
			retval = -EFAULT;
			goto out_atexit;
		}
		retval = step(serio_raw, cxt, c);
		if (retval)
			goto out_atexit;
		written++;
	}

out_atexit:
	atexit(serio_raw, cxt);
out:
	mutex_unlock(&serio_raw_mutex);
	return written ?: retval;
}

static int serio_raw_write_step(struct serio_raw *serio_raw,
		void *wakeup, unsigned char data)
{
	*(bool *)wakeup |= queue_write_byte(&serio_raw->debug_user, data);

	if (!serio_raw->replay && serio_write(serio_raw->serio, data))
		return -EIO;

	return 0;
}

static void serio_raw_write_atexit(struct serio_raw *serio_raw, void *wakeup)
{
	if (*(bool *)wakeup)
		queue_wakeup(&serio_raw->debug_user);
}

static ssize_t serio_raw_write(struct file *file, const char __user *buffer,
			       size_t count, loff_t *ppos)
{
	struct serio_raw_client *client = file->private_data;
	struct serio_raw *serio_raw = client->serio_raw;
	bool wakeup = false;

	return serio_raw_write_mainloop(serio_raw, buffer, count,
			serio_raw_write_step, serio_raw_write_atexit,
			(void *)&wakeup);
}

static unsigned int serio_raw_poll(struct file *file, poll_table *wait)
{
	struct serio_raw_client *client = file->private_data;
	struct serio_raw *serio_raw = client->serio_raw;
	struct queue *queue = &serio_raw->queue;

	return queue_poll(queue, file, wait, &serio_raw->dead);
}

static const struct file_operations serio_raw_fops = {
	.owner		= THIS_MODULE,
	.open		= serio_raw_open,
	.release	= serio_raw_release,
	.read		= serio_raw_read,
	.write		= serio_raw_write,
	.poll		= serio_raw_poll,
	.fasync		= serio_raw_fasync,
	.llseek		= noop_llseek,
};


/*********************************************************************
 *             Interface with debugfs (file operations)              *
 *********************************************************************/

static int debug_open(struct serio_raw *serio_raw, struct file *file,
		struct queue *queue)
{
	queue_clear(queue);
	file->private_data = serio_raw;
	kref_get(&serio_raw->kref);

	return 0;
}

static int debug_user_open(struct inode *inode, struct file *file)
{
	struct serio_raw *serio_raw = inode->i_private;
	return debug_open(serio_raw, file, &serio_raw->debug_user);
}

static int debug_device_open(struct inode *inode, struct file *file)
{
	struct serio_raw *serio_raw = inode->i_private;
	return debug_open(serio_raw, file, &serio_raw->debug_device);
}

static int debug_release(struct inode *inode, struct file *file)
{
	struct serio_raw *serio_raw = file->private_data;

	file->private_data = NULL;
	kref_put(&serio_raw->kref, serio_raw_free);

	return 0;
}

static ssize_t debug_user_read(struct file *file,
		char __user *buffer, size_t count, loff_t *ppos)
{
	struct serio_raw *serio_raw = file->private_data;
	struct queue *queue = &serio_raw->debug_user;

	return queue_read(queue, buffer, count,
			&serio_raw->dead, file->f_flags & O_NONBLOCK,
			queue_fetch_byte);
}

static ssize_t debug_device_read(struct file *file,
		char __user *buffer, size_t count, loff_t *ppos)
{
	struct serio_raw *serio_raw = file->private_data;
	struct queue *queue = &serio_raw->debug_device;

	return queue_read(queue, buffer, count,
			&serio_raw->dead, file->f_flags & O_NONBLOCK,
			queue_fetch_byte);
}

static ssize_t debug_user_write(struct file *file,
		const char __user *buffer, size_t count, loff_t *ppos)
{
	struct serio_raw *serio_raw = file->private_data;
	struct serio_raw_client *client;
	size_t written = 0;

	if (!serio_raw->replay)
		return -EIO;

	serio_pause_rx(serio_raw->serio);

	for (written = 0; written < count; written++)
		if (!queue_write_byte(&serio_raw->queue, buffer[written]))
			break;
	if (written) {
		list_for_each_entry(client, &serio_raw->client_list, node)
			kill_fasync(&client->fasync, SIGIO, POLL_IN);
		queue_wakeup(&serio_raw->queue);
	}

	serio_continue_rx(serio_raw->serio);
	return written ?: -EIO;
}

static int debug_device_write_step(struct serio_raw *serio_raw,
		void *cxt, unsigned char data)
{
	if (serio_write(serio_raw->serio, data))
		return -EIO;
	return 0;
}

static void debug_device_write_atexit(struct serio_raw *serio_raw, void *cxt) {}

static ssize_t debug_device_write(struct file *file,
		const char __user *buffer, size_t count, loff_t *ppos)
{
	struct serio_raw *serio_raw = file->private_data;

	if (!serio_raw->replay)
		return -EIO;

	return serio_raw_write_mainloop(serio_raw, buffer, count,
			debug_device_write_step, debug_device_write_atexit,
			NULL);
}

static unsigned int debug_user_poll(struct file *file, poll_table *wait)
{
	struct serio_raw *serio_raw = file->private_data;
	struct queue *queue = &serio_raw->debug_user;

	return queue_poll(queue, file, wait, &serio_raw->dead);
}

static unsigned int debug_device_poll(struct file *file, poll_table *wait)
{
	struct serio_raw *serio_raw = file->private_data;
	struct queue *queue = &serio_raw->debug_device;

	return queue_poll(queue, file, wait, &serio_raw->dead);
}

static const struct file_operations debug_user_fops = {
	.owner		= THIS_MODULE,
	.open		= debug_user_open,
	.release	= debug_release,
	.read		= debug_user_read,
	.write		= debug_user_write,
	.poll		= debug_user_poll,
	.llseek		= noop_llseek,
};

static const struct file_operations debug_device_fops = {
	.owner		= THIS_MODULE,
	.open		= debug_device_open,
	.release	= debug_release,
	.read		= debug_device_read,
	.write		= debug_device_write,
	.poll		= debug_device_poll,
	.llseek		= noop_llseek,
};


/*********************************************************************
 *                   Interface with serio port                       *
 *********************************************************************/

static irqreturn_t serio_raw_interrupt(struct serio *serio, unsigned char data,
					unsigned int dfl)
{
	struct serio_raw *serio_raw = serio_get_drvdata(serio);
	struct serio_raw_client *client;

	/* we are holding serio->lock here so we are protected */

	if (queue_write_byte(&serio_raw->debug_device, data))
		queue_wakeup(&serio_raw->debug_device);

	if (!serio_raw->replay && queue_write_byte(&serio_raw->queue, data)) {
		list_for_each_entry(client, &serio_raw->client_list, node)
			kill_fasync(&client->fasync, SIGIO, POLL_IN);
		queue_wakeup(&serio_raw->queue);
	}

	return IRQ_HANDLED;
}

static int serio_raw_debug_init(struct serio_raw *serio_raw)
{
	serio_raw->dentry = debugfs_create_dir(serio_raw->name, NULL);
	if (!serio_raw->dentry)
		return -ENOENT;

	if (!debugfs_create_bool("replay", 0600, serio_raw->dentry,
				&serio_raw->replay))
		goto err;
	if (!debugfs_create_file("user", 0600, serio_raw->dentry, serio_raw,
				&debug_user_fops))
		goto err;
	if (!debugfs_create_file("device", 0600, serio_raw->dentry, serio_raw,
				&debug_device_fops))
		goto err;

	queue_init(&serio_raw->debug_user);
	queue_init(&serio_raw->debug_device);

	return 0;

err:
	debugfs_remove_recursive(serio_raw->dentry);
	return -ENOENT;
}

static void serio_raw_debug_cleanup(struct serio_raw *serio_raw)
{
	debugfs_remove_recursive(serio_raw->dentry);
}

static int serio_raw_connect(struct serio *serio, struct serio_driver *drv)
{
	static atomic_t serio_raw_no = ATOMIC_INIT(0);
	struct serio_raw *serio_raw;
	int err;

	serio_raw = kzalloc(sizeof(struct serio_raw), GFP_KERNEL);
	if (!serio_raw) {
		dev_dbg(&serio->dev, "can't allocate memory for a device\n");
		return -ENOMEM;
	}

	snprintf(serio_raw->name, sizeof(serio_raw->name),
		 "serio_raw%ld", (long)atomic_inc_return(&serio_raw_no) - 1);
	kref_init(&serio_raw->kref);
	INIT_LIST_HEAD(&serio_raw->client_list);
	queue_init(&serio_raw->queue);

	serio_raw->serio = serio;
	get_device(&serio->dev);

	serio_set_drvdata(serio, serio_raw);

	err = serio_open(serio, drv);
	if (err)
		goto err_free;

	err = mutex_lock_killable(&serio_raw_mutex);
	if (err)
		goto err_close;

	list_add_tail(&serio_raw->node, &serio_raw_list);
	mutex_unlock(&serio_raw_mutex);

	serio_raw->dev.minor = PSMOUSE_MINOR;
	serio_raw->dev.name = serio_raw->name;
	serio_raw->dev.parent = &serio->dev;
	serio_raw->dev.fops = &serio_raw_fops;

	err = misc_register(&serio_raw->dev);
	if (err) {
		serio_raw->dev.minor = MISC_DYNAMIC_MINOR;
		err = misc_register(&serio_raw->dev);
	}

	if (err) {
		dev_err(&serio->dev,
			"failed to register raw access device for %s\n",
			serio->phys);
		goto err_unlink;
	}

	if (serio_raw_debug_init(serio_raw))
		dev_warn(&serio->dev, "failed to register debugfs for %s\n",
				serio->phys);

	dev_info(&serio->dev, "raw access enabled on %s (%s, minor %d)\n",
		 serio->phys, serio_raw->name, serio_raw->dev.minor);
	return 0;

err_unlink:
	list_del_init(&serio_raw->node);
err_close:
	serio_close(serio);
err_free:
	serio_set_drvdata(serio, NULL);
	kref_put(&serio_raw->kref, serio_raw_free);
	return err;
}

static int serio_raw_reconnect(struct serio *serio)
{
	struct serio_raw *serio_raw = serio_get_drvdata(serio);
	struct serio_driver *drv = serio->drv;

	if (!drv || !serio_raw) {
		dev_dbg(&serio->dev,
			"reconnect request, but serio is disconnected, ignoring...\n");
		return -1;
	}

	/*
	 * Nothing needs to be done here, we just need this method to
	 * keep the same device.
	 */
	return 0;
}

/*
 * Wake up users waiting for IO so they can disconnect from
 * dead device.
 */
static void serio_raw_hangup(struct serio_raw *serio_raw)
{
	struct serio_raw_client *client;

	serio_pause_rx(serio_raw->serio);
	list_for_each_entry(client, &serio_raw->client_list, node)
		kill_fasync(&client->fasync, SIGIO, POLL_HUP);
	serio_continue_rx(serio_raw->serio);

	queue_wakeup(&serio_raw->queue);
}


static void serio_raw_disconnect(struct serio *serio)
{
	struct serio_raw *serio_raw = serio_get_drvdata(serio);

	misc_deregister(&serio_raw->dev);

	mutex_lock(&serio_raw_mutex);
	serio_raw->dead = true;
	list_del_init(&serio_raw->node);
	mutex_unlock(&serio_raw_mutex);

	serio_raw_hangup(serio_raw);

	serio_raw_debug_cleanup(serio_raw);

	serio_close(serio);
	kref_put(&serio_raw->kref, serio_raw_free);

	serio_set_drvdata(serio, NULL);
}

static struct serio_device_id serio_raw_serio_ids[] = {
	{
		.type	= SERIO_8042,
		.proto	= SERIO_ANY,
		.id	= SERIO_ANY,
		.extra	= SERIO_ANY,
	},
	{
		.type	= SERIO_8042_XL,
		.proto	= SERIO_ANY,
		.id	= SERIO_ANY,
		.extra	= SERIO_ANY,
	},
	{ 0 }
};

MODULE_DEVICE_TABLE(serio, serio_raw_serio_ids);

static struct serio_driver serio_raw_drv = {
	.driver		= {
		.name	= "serio_raw",
	},
	.description	= DRIVER_DESC,
	.id_table	= serio_raw_serio_ids,
	.interrupt	= serio_raw_interrupt,
	.connect	= serio_raw_connect,
	.reconnect	= serio_raw_reconnect,
	.disconnect	= serio_raw_disconnect,
	.manual_bind	= true,
};

static int __init serio_raw_init(void)
{
	return serio_register_driver(&serio_raw_drv);
}

static void __exit serio_raw_exit(void)
{
	serio_unregister_driver(&serio_raw_drv);
}

module_init(serio_raw_init);
module_exit(serio_raw_exit);
