// SPDX-License-Identifier: GPL-2.0
/*
 * UCSI driver for usermode implementations (for testing).
 *
 * Copyright 2023 Google LLC.
 * Author: Abhishek Pandit-Subedi <abhishekpandit@google.com>
 */

#include <linux/cdev.h>
#include <linux/container_of.h>
#include <linux/fs.h>
#include <linux/module.h>
#include <linux/mod_devicetable.h>
#include <linux/platform_device.h>
#include <linux/printk.h>
#include <linux/poll.h>
#include <linux/wait.h>

#include "ucsi.h"

#define IOCTL_TRANSFER _IOW('U', 1, struct transfer_data)

// Structure for transferring data between user space and kernel space
struct transfer_data {
    int num_bytes;
    int done;
	int data_index;
    char data[255];
};
struct um_message_skeleton {
	uint8_t type;
	uint32_t offset;
	uint32_t data_length;
	uint8_t data[];
} __packed;

struct um_message_list_entry {
	struct list_head list;
	uint32_t message_length;
	struct um_message_skeleton message;
} __packed;

struct comp_entry {
	struct list_head list;
	struct um_message_list_entry *msg;
	struct completion comp;
	uint32_t offset;
};

#define MAX_DATA_SIZE 256
#define MAX_MESSAGE_DATA_SIZE                                                  \
	(MAX_DATA_SIZE + sizeof(struct um_message_skeleton))

struct ucsi_um_test_data {
	struct device *dev;
	struct ucsi *ucsi;
	struct completion complete;
	unsigned long flags;

	// Lock access between device and driver access.
	// Always hold this when modifying lists and responses.
	struct mutex lock;

	struct class *c;
	struct device *d;
	struct cdev cdev;
	struct file *fd;

	// Data waiting to be read (from userspace).
	struct wait_queue_head read_q;
	struct list_head read_list;

	// Data waiting to be written (from userspace)
	// Completion vars used to notify waiting ucsi
	// readers and pass responses
	struct list_head comp_list;

	struct work_struct work;
	uint8_t work_type;
};

#define UM_TEST_MESSAGE_NOTIFY 0x1
#define UM_TEST_MESSAGE_READ 0x2
#define UM_TEST_MESSAGE_READ_RSP 0x3
#define UM_TEST_MESSAGE_WRITE 0x4
#define UM_TEST_MESSAGE_USERSPACE_READY 0x5
#define UM_TEST_MESSAGE_USERSPACE_CLOSING 0x6

#define CHARDEV_NAME "ucsi_um_test"

// Completion timeout in milliseconds
#define COMPLETION_TMO_MS 2500

// Forward declare.
static int ucsi_um_test_read(struct ucsi *ucsi, unsigned int offset, void *val,
			     size_t val_len)
{
	struct ucsi_um_test_data *udata = ucsi_get_drvdata(ucsi);
	unsigned long tmo = msecs_to_jiffies(COMPLETION_TMO_MS);
	struct um_message_list_entry *msg;
	struct comp_entry *comp;
	int len, ret = 0;

	if (!udata->fd)
		return -EINVAL;

	msg = devm_kzalloc(udata->dev, sizeof(struct um_message_list_entry) * 2,
			   GFP_KERNEL);
	if (!msg)
		return -ENOMEM;

	comp = devm_kzalloc(udata->dev, sizeof(struct comp_entry), GFP_KERNEL);
	if (!comp) {
		devm_kfree(udata->dev, msg);
		return -ENOMEM;
	}

	msg->message_length = sizeof(struct um_message_skeleton);
	msg->message.type = UM_TEST_MESSAGE_READ;
	msg->message.offset = offset;
	msg->message.data_length = val_len;

	init_completion(&comp->comp);
	comp->offset = offset;
	comp->msg = NULL;

	/*
	 *  Send message to userspace and wait for response. Send also
	 *  comp_entry for signalling this thread and passing the response.
	 */
	mutex_lock(&udata->lock);
	list_add_tail(&msg->list, &udata->read_list);
	list_add_tail(&comp->list, &udata->comp_list);
	mutex_unlock(&udata->lock);
	wake_up_interruptible(&udata->read_q);

	if (!wait_for_completion_timeout(&comp->comp, tmo)) {
		ret = -ETIMEDOUT;
		goto end;
	}

	/* We received the response */
	msg = comp->msg;
	if (!msg) {
		pr_err("Rcv msg is NULL. Expected offset=0x%x", comp->offset);
		goto end;
	}

	len = msg->message.data_length;
	if (len > val_len) {
		pr_err("Received msg is too big. Msg length=0x%x, buffer length=0x%lx",
		       len, val_len);
		len = val_len;
	}

	memcpy(val, msg->message.data, len);
	devm_kfree(udata->dev, msg);
end:
	devm_kfree(udata->dev, comp);
	return ret;
}

static int ucsi_um_test_async_write(struct ucsi *ucsi, unsigned int offset,
				    const void *val, size_t val_len)
{
	struct ucsi_um_test_data *udata = ucsi_get_drvdata(ucsi);
	struct um_message_list_entry *msg;

	if (!udata->fd)
		return -EINVAL;

	if (val_len > MAX_DATA_SIZE) {
		pr_err("Can't write %d bytes. Too big.\n", (int)val_len);
		return -EINVAL;
	}

	msg = devm_kzalloc(udata->dev,
			   (val_len + sizeof(struct um_message_list_entry)) * 2,
			   GFP_KERNEL);
	if (!msg)
		return -ENOMEM;

	msg->message_length = val_len + sizeof(struct um_message_skeleton);
	msg->message.type = UM_TEST_MESSAGE_WRITE;
	msg->message.offset = offset;
	msg->message.data_length = val_len;
	memcpy(msg->message.data, val, val_len);

	// Send message to userspace and complete.
	mutex_lock(&udata->lock);
	list_add_tail(&msg->list, &udata->read_list);
	mutex_unlock(&udata->lock);

	wake_up_interruptible(&udata->read_q);

	return 0;
}

static int ucsi_um_test_sync_write(struct ucsi *ucsi, unsigned int offset,
				   const void *val, size_t val_len)
{
	struct ucsi_um_test_data *udata = ucsi_get_drvdata(ucsi);
	unsigned long tmo = msecs_to_jiffies(COMPLETION_TMO_MS);
	int ret;

	if (!udata->fd)
		return -EINVAL;

	set_bit(COMMAND_PENDING, &udata->flags);

	ret = ucsi_um_test_async_write(ucsi, offset, val, val_len);
	if (ret)
		goto out;

	if (!wait_for_completion_timeout(&udata->complete, tmo))
		ret = -ETIMEDOUT;

out:
	clear_bit(COMMAND_PENDING, &udata->flags);
	return ret;
}

static long device_ioctl(struct file *fd, unsigned int ioctl_num, unsigned long ioctl_param) {
    struct transfer_data data;
	int ret;

    switch (ioctl_num) {
        case IOCTL_TRANSFER:
            if (copy_from_user(&data, (struct transfer_data *)ioctl_param, sizeof(struct transfer_data))) {
                return -EFAULT;
            }

            // Your code to handle the data, in this example, just printing it
            printk(KERN_INFO "index: %d done: %d Received %d bytes: %.*s\n", data.data_index, data.done,data.num_bytes, data.num_bytes, data.data);

			struct ucsi_um_test_data *udata = fd->private_data;			
			ret = ucsi_um_test_async_write(udata->ucsi, UCSIv2_MESSAGE_OUT, &data.data, data.num_bytes);
			if (ret) {
            	printk(KERN_ERR "message out write failed");
				return -EFAULT; // TODO: change
			}
			u64 ctrl=0;
			ctrl|=0x19;
			ctrl|=data.num_bytes<<8;
			if (data.done) {
				ctrl|=(u64)1<<40;
			}
			ctrl|=(u64)(data.data_index%256)<<33;
			ret = ucsi_um_test_sync_write(udata->ucsi, UCSI_CONTROL, &ctrl, sizeof(ctrl));
			if (ret) {
            	printk(KERN_ERR "ctrl write failed");
				return -EFAULT;
			}
			break;
        default:
            return -ENOTTY;
    }

    return 0;
}

static void ucsi_um_test_notify(struct ucsi_um_test_data *udata)
{
	u32 cci;
	int ret;

	ret = ucsi_um_test_read(udata->ucsi, UCSI_CCI, &cci, sizeof(cci));
	if (ret)
		return;

	if (UCSI_CCI_CONNECTOR(cci))
		ucsi_connector_change(udata->ucsi, UCSI_CCI_CONNECTOR(cci));

	if (test_bit(COMMAND_PENDING, &udata->flags) &&
	    cci & (UCSI_CCI_ACK_COMPLETE | UCSI_CCI_COMMAND_COMPLETE))
		complete(&udata->complete);
}

struct ucsi_operations ucsi_um_test_ops = {
	.read = ucsi_um_test_read,
	.async_write = ucsi_um_test_async_write,
	.sync_write = ucsi_um_test_sync_write,
};

ssize_t ucsi_um_test_device_read(struct file *fd, char __user *ubuf,
				 size_t buf_len, loff_t *offset)
{
	struct um_message_list_entry *msg;
	struct ucsi_um_test_data *udata = fd->private_data;
	ssize_t bytes_read;

	if (udata == NULL)
		return -ENOENT;

	if (buf_len < sizeof(struct um_message_skeleton))
		return -ENOMEM;

	mutex_lock(&udata->lock);

	// Check if we need to block.
	if (list_empty(&udata->read_list)) {
		// Non-blocking should exit right here.
		if (fd->f_flags & O_NONBLOCK) {
			mutex_unlock(&udata->lock);
			return -EWOULDBLOCK;
		}

		mutex_unlock(&udata->lock);

		// Otherwise, wait on the read_q.
		wait_event_interruptible(udata->read_q,
					 !list_empty(&udata->read_list));

		mutex_lock(&udata->lock);
	}

	if (!list_empty(&udata->read_list)) {
		// Grab the message
		msg = list_first_entry(&udata->read_list,
				       struct um_message_list_entry, list);
		list_del(&msg->list);
		mutex_unlock(&udata->lock);

		bytes_read = msg->message_length;
		if (bytes_read > buf_len)
			bytes_read = buf_len;

		if (bytes_read > MAX_MESSAGE_DATA_SIZE ||
		    copy_to_user(ubuf, &(msg->message), bytes_read) != 0) {
			pr_err("Failed to copy %d bytes to userspace\n",
			       (int)bytes_read);
			bytes_read = -EFAULT;
		}

		// Free message and return bytes read.
		devm_kfree(udata->dev, msg);
		return bytes_read;
	}
	mutex_unlock(&udata->lock);

	return 0;
}
ssize_t ucsi_um_test_device_write(struct file *fd, const char __user *ubuf,
				  size_t buf_len, loff_t *offset)
{
	struct ucsi_um_test_data *udata = fd->private_data;
	struct um_message_list_entry *msg;
	bool comp_found = false;
	struct comp_entry *comp;
	ssize_t bytes_written;

	if (udata == NULL)
		return -ENOENT;

	if (buf_len > MAX_MESSAGE_DATA_SIZE) {
		pr_err("Input buffer is too large %d\n", (int)buf_len);
		return -EINVAL;
	}

	if (buf_len <= sizeof(struct um_message_skeleton)) {
		bytes_written = sizeof(struct um_message_list_entry);
	} else {
		// Difference between message skeleton and list entry.
		bytes_written = buf_len + sizeof(struct um_message_list_entry) -
				sizeof(struct um_message_skeleton);
	}

	msg = devm_kzalloc(udata->dev, bytes_written * 2, GFP_KERNEL);
	if (!msg)
		return -ENOMEM;

	if (copy_from_user(&(msg->message), ubuf, buf_len) != 0) {
		pr_err("Failed to copy %d bytes from user\n", (int)buf_len);
		return -EFAULT;
	}

	// Validate the input data. We only expect notify + read_rsp so
	// data_length must match allocated buffer.
	if (buf_len !=
	    msg->message.data_length + sizeof(struct um_message_skeleton)) {
		pr_err("Message from userspace bad: Want %lu vs actual %d\n",
		       (msg->message.data_length +
			sizeof(struct um_message_skeleton)),
		       (int)bytes_written);
		devm_kfree(udata->dev, msg);
		return -EINVAL;
	}

	msg->message_length = buf_len;

	// Handle messages
	switch (msg->message.type) {
	case UM_TEST_MESSAGE_NOTIFY:
		mutex_lock(&udata->lock);
		udata->work_type = msg->message.type;
		mutex_unlock(&udata->lock);

		devm_kfree(udata->dev, msg);
		schedule_work(&udata->work);
		break;
	case UM_TEST_MESSAGE_READ_RSP:
		mutex_lock(&udata->lock);

		list_for_each_entry(comp, &udata->comp_list, list)
			if (msg->message.offset == comp->offset) {
				comp_found = true;
				break;
			}

		if (!comp_found) {
			pr_err("Didn't find the completion to signal the waiter.");
			devm_kfree(udata->dev, msg);
			return -ENOENT;
		}

		list_del(&comp->list);
		comp->msg = msg;
		mutex_unlock(&udata->lock);

		complete(&comp->comp);
		break;
	case UM_TEST_MESSAGE_USERSPACE_READY:
		mutex_lock(&udata->lock);
		udata->work_type = msg->message.type;
		mutex_unlock(&udata->lock);

		devm_kfree(udata->dev, msg);
		schedule_work(&udata->work);
		break;
	case UM_TEST_MESSAGE_USERSPACE_CLOSING:
		mutex_lock(&udata->lock);
		udata->work_type = msg->message.type;
		mutex_unlock(&udata->lock);

		devm_kfree(udata->dev, msg);
		schedule_work(&udata->work);
		fallthrough;
	default:
		pr_err("Not expecting a write of type %d", msg->message.type);
		devm_kfree(udata->dev, msg);
		break;
	}

	return bytes_written;
}

__poll_t ucsi_um_test_device_poll(struct file *fd,
				  struct poll_table_struct *pts)
{
	struct ucsi_um_test_data *udata = fd->private_data;
	__poll_t mask = 0;

	if (udata) {
		poll_wait(fd, &udata->read_q, pts);
		mask |= POLLIN | POLLOUT;
	}

	return mask;
}

static int ucsi_um_test_device_open(struct inode *inode, struct file *fd)
{
	int ret = 0;

	struct ucsi_um_test_data *udata =
		container_of(inode->i_cdev, struct ucsi_um_test_data, cdev);

	if (!udata) {
		pr_err("Couldn't access private data from inode.\n");
		return -EINVAL;
	}

	if (udata->ucsi) {
		fd->private_data = udata;
		return 0;
		//return -EALREADY;
	}

	// Save file + assign private data.
	udata->fd = fd;
	fd->private_data = udata;

	return ret;
}

static int ucsi_um_test_device_ready(struct ucsi_um_test_data *udata)
{
	int ret;

	udata->ucsi = ucsi_create(udata->dev, &ucsi_um_test_ops);
	if (IS_ERR(udata->ucsi))
		return PTR_ERR(udata->ucsi);

	ucsi_set_drvdata(udata->ucsi, udata);

	ret = ucsi_register(udata->ucsi);
	if (ret) {
		ucsi_destroy(udata->ucsi);
		udata->ucsi = NULL;
	}

	return ret;
}

static int ucsi_um_test_device_closing(struct ucsi_um_test_data *udata)
{
	ucsi_unregister(udata->ucsi);
	ucsi_destroy(udata->ucsi);
	udata->ucsi = NULL;

	return 0;
}

static int ucsi_um_test_device_release(struct inode *inode, struct file *fd)
{
	struct ucsi_um_test_data *udata =
		container_of(inode->i_cdev, struct ucsi_um_test_data, cdev);

	if (!udata) {
		pr_err("Couldn't access private data from inode.");
		return -EINVAL;
	}

	/*
	// Clear fd first since it's no longer valid for traffic.
	udata->fd = NULL;

	if (udata->ucsi)
		ucsi_um_test_device_closing(udata);
	*/
	return 0;
}

const struct file_operations ucsi_um_test_fops = {
	.read = ucsi_um_test_device_read,
	.write = ucsi_um_test_device_write,
	.poll = ucsi_um_test_device_poll,
	.open = ucsi_um_test_device_open,
	.release = ucsi_um_test_device_release,
	.unlocked_ioctl = device_ioctl,
};

static void ucsi_um_test_work(struct work_struct *work)
{
	struct ucsi_um_test_data *udata =
		container_of(work, struct ucsi_um_test_data, work);
	uint8_t work_type;

	mutex_lock(&udata->lock);
	work_type = udata->work_type;
	udata->work_type = 0;
	mutex_unlock(&udata->lock);

	switch (work_type) {
	case UM_TEST_MESSAGE_NOTIFY:
		ucsi_um_test_notify(udata);
		break;
	case UM_TEST_MESSAGE_USERSPACE_READY:
		ucsi_um_test_device_ready(udata);
		break;
	case UM_TEST_MESSAGE_USERSPACE_CLOSING:
		ucsi_um_test_device_closing(udata);
		break;

	// Do nothing
	default:
		break;
	}
}

static int ucsi_um_test_probe(struct platform_device *pdev)
{
	struct ucsi_um_test_data *udata;
	dev_t dev_num;
	int ret;

	pr_info("Probed ucsi_um_test.Compiled:20:40: ");

	// Allocate and init our data.
	udata = devm_kzalloc(&pdev->dev, sizeof(*udata), GFP_KERNEL);
	if (!udata)
		return -ENOMEM;

	init_completion(&udata->complete);
	init_waitqueue_head(&udata->read_q);
	INIT_WORK(&udata->work, ucsi_um_test_work);
	INIT_LIST_HEAD(&udata->read_list);
	INIT_LIST_HEAD(&udata->comp_list);
	mutex_init(&udata->lock);

	udata->dev = &pdev->dev;
	platform_set_drvdata(pdev, udata);

	// Initialize character device.
	cdev_init(&udata->cdev, &ucsi_um_test_fops);

	// Dynamic major allocation.
	ret = alloc_chrdev_region(&dev_num, 0, 1, CHARDEV_NAME);
	if (ret) {
		pr_err("Failed to allocate chrdev region\n");
		return ret;
	}

	udata->c = class_create("um_test");
	if (!udata->c)
		return -ENOMEM;

	// Add a new character device.
	ret = cdev_add(&udata->cdev, dev_num, 1);
	if (ret) {
		pr_err("Failed to add cdev\n");
		return ret;
	}

	udata->d = device_create(udata->c, udata->dev, dev_num, udata,
				 "ucsi_um_test-%d", 0);
	if (!udata->d) {
		pr_err("Failed to create device\n");
		return ERR_PTR(udata->d);
	}

	return 0;
}

static int ucsi_um_test_remove(struct platform_device *pdev)
{
	pr_err("Removed ucsi_um_test");

	// struct ucsi_um_test_data *udata = platform_get_drvdata(pdev);
	// TODO - clean up
	// if (udata) {
	// }
	return 0;
}

static struct platform_device_id ucsi_um_test_id_table[] = {
	{ .name = "ucsi_um_test_device", .driver_data = NULL },
	{},
};

static struct platform_driver ucsi_um_test_driver = {
	.driver = {
		.name = "ucsi_um_test",
	},
	.probe = ucsi_um_test_probe,
	.remove = ucsi_um_test_remove,
	.id_table = ucsi_um_test_id_table,
};

static struct platform_device fixed_pdev = {
	.name = "ucsi_um_test_device",
};

static int ucsi_um_test_init(void)
{
	int ret = platform_device_register(&fixed_pdev);

	if (ret)
		return ret;

	// Register platform driver which will probe the fixed device.
	return platform_driver_probe(&ucsi_um_test_driver, ucsi_um_test_probe);
}

module_init(ucsi_um_test_init);

MODULE_AUTHOR("Abhishek Pandit-Subedi <abhishekpandit@google.com>");
MODULE_DESCRIPTION("UCSI Usermode Interface Driver for Testing");
MODULE_LICENSE("GPL v2");
