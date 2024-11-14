// SPDX-License-Identifier: GPL-2.0
/*
 * hello_module kernel module
 * A chardev driver as per the Semihalf Linux Training Script.
 * Not a platform driver, should be loaded with modprobe or insmod.
 * Daniel Balint <dbalint@google.com>
 */

#include "linux/printk.h"
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>

#define HELLO_ERASE	_IO('d', 0x01)
#define HELLO_SIZE	_IOR('d', 0x02, size_t)
#define MAX_BUF_SIZE 1024

/* Device data */
struct hello {
	struct miscdevice misc;
	char buf[MAX_BUF_SIZE];
	size_t buf_size;
};

static struct hello *hello_data;

/* File operations */
static ssize_t hello_read(struct file *file, char __user *user_buf,
			       size_t size, loff_t *offset)
{
	struct hello *data = file->private_data;
	ssize_t off, len;

	off = *offset;
	len = min(data->buf_size - off, size);
	if (len <= 0)
		return 0;

	if (copy_to_user(user_buf, data->buf + off, len))
		return -EFAULT;

	*offset += len;

	return len;
}

static ssize_t hello_write(struct file *file, const char __user *user_buf,
				size_t size, loff_t *offset)
{
	struct hello *data = file->private_data;
	ssize_t off, len;

	off = *offset;
	len = min((ssize_t)MAX_BUF_SIZE - off, (ssize_t) size);
	if (len <= 0)
		return 0;

	if (copy_from_user(data->buf + off, user_buf, len))
		return -EFAULT;

	data->buf_size = off + len;
	*offset += len;

	return len;
}

static int hello_release(struct inode *inode, struct file *file)
{
	file->private_data = NULL;

    return 0;
}

static int hello_open(struct inode *inode, struct file *file)
{
	file->private_data = hello_data;

	return 0;
}

static long hello_ioctl(struct file *file, unsigned int cmd,
			     unsigned long arg)
{
	struct hello *data = file->private_data;

	switch (cmd) {
	case HELLO_ERASE:
		memset(data->buf, 0, MAX_BUF_SIZE);
		data->buf_size = 0;
		break;
	case HELLO_SIZE:
		if (copy_to_user((void __user *)arg, &data->buf_size, sizeof(size_t)))
			return -EFAULT;
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

const struct file_operations hello_fops = {
	.owner = THIS_MODULE,
	.read = hello_read,
	.write = hello_write,
	.release = hello_release,
	.open = hello_open,
	.unlocked_ioctl = hello_ioctl,
};

/* Module init and exit */
static int hello_init(void)
{
	hello_data = kzalloc(sizeof(struct hello), GFP_KERNEL);

	if (!hello_data)
		return -ENOMEM;

	/* Init hello device data */
	strncpy(hello_data->buf, "Hello, Kernel!", sizeof(hello_data->buf));
	hello_data->buf_size = strlen(hello_data->buf) + 1;

	hello_data->misc.name = "hello";
	hello_data->misc.minor = MISC_DYNAMIC_MINOR;
	hello_data->misc.fops = &hello_fops;

	/* Register hello misdc device */
	int ret = misc_register(&hello_data->misc);
	if (ret) {
		pr_err("Failed to register hello misc device\n");
		kfree(hello_data);
		return ret;
	}

	pr_info("Hello, Kernel!\n");

	return 0;
}

static void hello_exit(void)
{
	misc_deregister(&hello_data->misc);
	pr_info("hello device unregistered\n");

	kfree(hello_data);
	pr_info("Hello Module exit\n");
}

module_init(hello_init);
module_exit(hello_exit);

MODULE_DESCRIPTION("Hello char device driver for a training exercise");
MODULE_AUTHOR("Daniel Balint <dbalint@google.com>");
MODULE_LICENSE("GPL");
