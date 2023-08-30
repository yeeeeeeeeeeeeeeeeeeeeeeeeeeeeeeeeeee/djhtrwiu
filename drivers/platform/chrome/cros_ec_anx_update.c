// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright(c) 2023, Analogix Semiconductor.
 *
 * This driver provides the ability to perform firmware updates for
 * the analogix anx7452 retimer through the Chrome OS EC.
 */

#include <linux/acpi.h>
#include <linux/cdev.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/iopoll.h>
#include <linux/miscdevice.h>
#include <linux/platform_data/cros_ec_anx_update.h>
#include <linux/platform_data/cros_ec_commands.h>
#include <linux/platform_data/cros_ec_proto.h>
#include <linux/platform_device.h>

#define RETIMER_NAME_MAX	64

#define RT_BUF_SLICE_NUM	4
#define RT_BUF_LENGTH	16
#define MAX_BUF_LENGTH		256

#define ANX7452_FLASH_MODE      0x1F
#define DISABLE_FW_VER_CHK      0x10
#define ANX7452_FLASH_OCM_VER	0x40
#define ANX7452_UPDATE_ADDR_L   0x4B
#define ANX7452_UPDATE_ADDR_M   0x4C
#define ANX7452_UPDATE_ADDR_H   0x4D
#define ANX7452_UPDATE_OP       0x49
#define FLASH_UPDATE_DONE       0x01
#define ANX7452_UPDATE_STATUS   0x4A
#define FLASH_UPDATE_SUCC       0x07
#define ANX7452_UPDATE_MODE     0x4E
#define FLASH_WRITE_DONE        0x10
#define FLASH_UPDATE_EN         0x80
#define FLASH_BUFFER            0x60
#define ANX7452_UPDATE_ERR      0xD8

#define DRV_NAME "cros-ec-anx-update"

struct retimer_private {
	struct cros_ec_dev *ec;
	struct device *dev;
	struct cdev cdev;
	u32 port_num; /* USBC port */
	u32 slave_addr; /* retimer I2C slave 7bit address */
	u32 current_chunks;
	u8 name[RETIMER_NAME_MAX];
	bool used;
};

/* Platform-specific data for the Chrome OS EC Retimer firmware update */
struct cros_ec_anx_data {
	struct device *dev;
	struct cros_ec_dev *ec;
	dev_t dev_id;
	int major_id;
	u8 count;
	struct retimer_private rt[EC_USB_PD_MAX_PORTS];
};

static long cros_ec_anx_i2c_write(struct retimer_private *rt,
				  u8 offset,
				  u8 len,
				  u8 *data)
{
	long size;
	struct cros_ec_dev *ec = rt->ec;
	u8 buf[MAX_BUF_LENGTH];
	struct ec_params_i2c_passthru *params;
	struct ec_response_i2c_passthru *resp;
	struct ec_params_i2c_passthru_msg *msg;
	u8 *pdata;

	params = (struct ec_params_i2c_passthru *)buf;
	resp = (struct ec_response_i2c_passthru *)buf;
	msg = params->msg;

	params->port = rt->port_num;
	params->num_msgs = 1;
	/* File msg[0] */
	msg->addr_flags = rt->slave_addr;
	msg->len = len + 1;

	/* header length */
	size = sizeof(*params) + params->num_msgs * sizeof(*msg);
	pdata = (u8 *)params + size;
	/* Fill I2C write data: set I2C offset */
	*pdata++ = offset;
	/* Fill I2C write data: copy I2C payload */
	memcpy(pdata, data, len);

	return cros_ec_cmd(ec->ec_dev, 0, EC_CMD_I2C_PASSTHRU,
			   params, size + len + 1, resp, sizeof(*resp));
}

static long cros_ec_anx_i2c_read(struct retimer_private *rt,
				 u8 offset,
				 u8 len,
				 u8 *data)
{
	long size;
	int ret;
	struct cros_ec_dev *ec = rt->ec;
	u8 buf[MAX_BUF_LENGTH];
	struct ec_params_i2c_passthru *params;
	struct ec_response_i2c_passthru *resp;
	struct ec_params_i2c_passthru_msg *msg;
	u8 *pdata;

	params = (struct ec_params_i2c_passthru *)buf;
	resp = (struct ec_response_i2c_passthru *)buf;
	msg = params->msg;

	params->port = rt->port_num;
	params->num_msgs = 2;
	/* File msg[0] */
	msg->addr_flags = rt->slave_addr;
	msg->len = 1;

	/* header length */
	size = sizeof(*params) + params->num_msgs * sizeof(*msg);
	pdata = (u8 *)params + size;
	/* Fill I2C write data: set I2C offset */
	*pdata++ = offset;

	/* File msg[1] */
	msg++;
	msg->addr_flags = rt->slave_addr | EC_I2C_FLAG_READ;
	msg->len = len;

	ret = cros_ec_cmd(ec->ec_dev, 0, EC_CMD_I2C_PASSTHRU,
			  params, size + 1, resp, sizeof(*resp) + len);
	if (ret < 0)
		return ret;

	memcpy(data, resp->data, len);

	return 0;
}

static long cros_ec_anx_ioctl_get_ver(struct retimer_private *rt,
				      void __user *arg)
{
	long ret;
	u8 data[MAX_BUF_LENGTH];

	ret = cros_ec_anx_i2c_read(rt, ANX7452_FLASH_OCM_VER, 2, data);
	if (ret < 0) {
		dev_err(rt->dev, "I2C read 2 bytes from 0x%x failed: %ld\n",
			ANX7452_FLASH_OCM_VER, ret);
		return ret;
	}

	if (copy_to_user(arg, data, 2))
		return -EFAULT;

	return 0;
}

static long cros_ec_anx_ioctl_init(struct retimer_private *rt)
{
	struct device *dev = rt->dev;
	u8 data[MAX_BUF_LENGTH];
	long ret;

	rt->current_chunks = 0;

	/* Enable firmware update */
	data[0] = FLASH_UPDATE_EN;
	ret = cros_ec_anx_i2c_write(rt, ANX7452_UPDATE_MODE, 1, data);
	if (ret < 0) {
		dev_err(dev, "I2C write 1 byte to 0x%x failed: %ld\n",
			ANX7452_UPDATE_MODE, ret);
		return ret;
	}

	memset(data, 0, sizeof(data));
	/* Set flash address */
	ret = cros_ec_anx_i2c_write(rt, ANX7452_UPDATE_ADDR_L, 3, data);
	if (ret < 0) {
		dev_err(dev, "I2C write 3 bytes to 0x%x failed: %ld\n",
			ANX7452_UPDATE_ADDR_L, ret);
		return ret;
	}

	data[0] = DISABLE_FW_VER_CHK;
	ret = cros_ec_anx_i2c_write(rt, ANX7452_FLASH_MODE, 1, data);
	if (ret < 0) {
		dev_err(dev, "I2C write 1 byte to 0x%x failed: %ld\n",
			ANX7452_FLASH_MODE, ret);
		return ret;
	}

	dev_dbg(dev, "Retimer firmware update initial finish\n");

	return 0;
}

static long cros_ec_anx_get_update_mode(struct retimer_private *rt)
{
	long ret;
	u8 data;
	struct device *dev = rt->dev;

	ret = cros_ec_anx_i2c_read(rt, ANX7452_UPDATE_MODE, 1, &data);
	if (ret < 0) {
		dev_err(dev, "I2C read 1 byte from 0x%x failed: %ld\n",
			ANX7452_UPDATE_MODE, ret);
		return ret;
	}

	return data;
}

static long cros_ec_anx_ioctl_write(struct retimer_private *rt,
				    void __user *arg)
{
	struct device *dev = rt->dev;
	struct anx_retimer_firmware_data arf;
	long ret, val;

	if (copy_from_user(&arf, arg, sizeof(arf)))
		return -EFAULT;

	if (arf.current_chunks != rt->current_chunks)
		return -EINVAL;

	for (int i = 0; i < RT_BUF_SLICE_NUM; i++) {
		ret = cros_ec_anx_i2c_write(rt, FLASH_BUFFER,
					    RT_BUF_LENGTH,
					    &arf.data[i * RT_BUF_LENGTH]);
		if (ret < 0) {
			dev_err(dev, "I2C write 16 bytes to 0x%x failed: %ld\n",
				FLASH_BUFFER, ret);
			return ret;
		}
	}

	ret = readx_poll_timeout(cros_ec_anx_get_update_mode, rt, val,
				 ((val == -EIO) || (val & FLASH_WRITE_DONE)),
				 2000, 2000 * 100);
	if (ret) {
		dev_err(dev, "I2C read 1 byte from 0x%x failed: %ld\n",
			ANX7452_UPDATE_MODE, ret);
		return ret;
	}

	dev_dbg(dev, "Chunks: %d \tretimer write finish\n", arf.current_chunks);
	arf.current_chunks++;

	return 0;
}

static long cros_ec_anx_get_update_status(struct retimer_private *rt)
{
	long ret;
	u8 data;
	struct device *dev = rt->dev;

	ret = cros_ec_anx_i2c_read(rt, ANX7452_UPDATE_STATUS, 1, &data);
	if (ret < 0) {
		dev_err(dev, "I2C read 1 byte from 0x%x failed: %ld\n",
			ANX7452_UPDATE_STATUS, ret);
		return ret;
	}

	return data;
}

static long cros_ec_anx_ioctl_write_done(struct retimer_private *rt)
{
	struct device *dev = rt->dev;
	u8 data;
	long ret, val;

	data = FLASH_UPDATE_DONE;
	ret = cros_ec_anx_i2c_write(rt, ANX7452_UPDATE_OP, 1, &data);
	if (ret < 0) {
		dev_err(dev, "I2C write 1 byte to 0x%x failed: %ld\n",
			ANX7452_UPDATE_OP, ret);
		return ret;
	}

	ret = readx_poll_timeout(cros_ec_anx_get_update_status, rt, val,
				 ((val == -EIO) ||
				  ((val & FLASH_UPDATE_SUCC) ==
				   FLASH_UPDATE_SUCC)),
				 2000, 2000 * 100);
	if (ret) {
		dev_dbg(dev, "I2C read 1 byte from 0x%x failed: %ld\n",
			ANX7452_UPDATE_STATUS, ret);
		return ret;
	}

	ret = cros_ec_anx_i2c_read(rt, ANX7452_UPDATE_ERR, 1, &data);
	if (ret < 0) {
		dev_err(dev, "I2C read 1 byte from 0x%x failed: %ld\n",
			ANX7452_UPDATE_ERR, ret);
		return ret;
	}

	if (data & 0xF0) {
		dev_dbg(dev, "Firmware update failed: 0x%x\n", data & 0xF0);
		return -EFAULT;
	}

	rt->current_chunks = 0;

	dev_dbg(dev, "Retimer firmware update finish\n");

	return 0;
}

static int cros_ec_anx_open(struct inode *inode, struct file *fp)
{
	struct cdev *cdev = inode->i_cdev;
	struct retimer_private *rt = container_of(cdev,
						  struct retimer_private,
						  cdev);

	fp->private_data = rt;
	if (rt->used)
		return -EBUSY;

	rt->used = true;

	return 0;
}

static int cros_ec_anx_release(struct inode *inode, struct file *fp)
{
	struct retimer_private *rt = fp->private_data;

	rt->used = false;

	return 0;
}

static long cros_ec_anx_ioctl(struct file *fp,
			      unsigned int cmd, unsigned long arg)
{
	struct retimer_private *rt = fp->private_data;

	if (_IOC_TYPE(cmd) != RETIMER_IOC)
		return -ENOTTY;

	switch (cmd) {
	case CMD_RETIMER_GET_VER:
		return cros_ec_anx_ioctl_get_ver(rt, (void __user *)arg);
	case CMD_RETIMER_INIT:
		return cros_ec_anx_ioctl_init(rt);
	case CMD_RETIMER_WRITE:
		return cros_ec_anx_ioctl_write(rt, (void __user *)arg);
	case CMD_RETIMER_WRITE_DONE:
		return cros_ec_anx_ioctl_write_done(rt);
	}

	return -ENOTTY;
}

/*
 * Retimer file operation structure
 */
static const struct file_operations retimer_fops = {
	.owner          = THIS_MODULE,
	.open           = cros_ec_anx_open,
	.unlocked_ioctl = cros_ec_anx_ioctl,
	.release        = cros_ec_anx_release,
};

int cros_ec_anx_init(struct cros_ec_anx_data *rt_data)
{
	struct device *dev = rt_data->dev;
	struct fwnode_handle *fwnode;
	const char *port_prop;
	int port_num, i = 0;
	u32 val = 0;
	int ret;

	port_num = device_get_child_node_count(dev);
	if (port_num == 0) {
		dev_err(dev, "No retimer entries found.\n");
		return -ENODEV;
	}

	dev_dbg(dev, "Found %d retimers\n", port_num);

	if (port_num > EC_USB_PD_MAX_PORTS) {
		dev_err(dev, "More retimer than can be supported.\n");
		return -EINVAL;
	}

	rt_data->count = port_num;

	port_prop = dev->of_node ? "reg" : "port-number";
	device_for_each_child_node(dev, fwnode) {
		ret = fwnode_property_read_u32(fwnode, port_prop, &val);
		if (ret) {
			dev_err(dev, "No port-number for port\n");
			return ret;
		}

		if (val >= EC_USB_PD_MAX_PORTS) {
			dev_err(dev, "Invalid port number.\n");
			return -EINVAL;
		}

		rt_data->rt[i].port_num = val;
		ret = fwnode_property_read_u32(fwnode,
					       "retimer-slave-addr", &val);
		if (ret) {
			dev_err(dev, "No retimer slave address for port\n");
			return ret;
		}

		rt_data->rt[i].slave_addr = val;
		snprintf(rt_data->rt[i].name, RETIMER_NAME_MAX,
			 "%s-%d", DRV_NAME, i);
		cdev_init(&rt_data->rt[i].cdev, &retimer_fops);
		cdev_set_parent(&rt_data->rt[i].cdev, &dev->kobj);
		rt_data->rt[i].cdev.owner = THIS_MODULE;
		ret = cdev_add(&rt_data->rt[i].cdev, MKDEV(rt_data->major_id, i), 1);
		if (ret) {
			dev_err(dev, "Create char device failed\n");
			return ret;
		}
		rt_data->rt[i].ec = rt_data->ec;
		rt_data->rt[i].dev = rt_data->dev;
		i++;
	}

	return 0;
}

static void cros_ec_anx_free_chr_devices(struct cros_ec_anx_data *rt_data)
{
	int i = 0;

	for (; i < rt_data->count; i++) {
		if (rt_data->rt[i].ec) {
			cdev_del(&rt_data->rt[i].cdev);
			memset(&rt_data->rt[i],
			       0, sizeof(struct retimer_private));
		}
	}

	unregister_chrdev_region(rt_data->dev_id, EC_USB_PD_MAX_PORTS);
}

static int cros_ec_anx_remove(struct platform_device *pdev)
{
	struct cros_ec_anx_data *rt_data = dev_get_drvdata(&pdev->dev);

	cros_ec_anx_free_chr_devices(rt_data);

	return 0;
}

static int cros_ec_anx_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct cros_ec_anx_data *rt_data;
	int ret;

	rt_data = devm_kzalloc(dev, sizeof(*rt_data), GFP_KERNEL);
	if (!rt_data)
		return -ENOMEM;

	rt_data->dev = dev;
	rt_data->ec = dev_get_drvdata(dev->parent);

	ret = alloc_chrdev_region(&rt_data->dev_id, 0,
				  EC_USB_PD_MAX_PORTS, DRV_NAME);
	if (ret)
		return ret;

	rt_data->major_id = MAJOR(rt_data->dev_id);
	ret = cros_ec_anx_init(rt_data);
	if (ret) {
		dev_err(dev, "Failed to get retimer info: %d\n", ret);
		goto fail_init;
	}

	platform_set_drvdata(pdev, rt_data);

	return 0;

fail_init:
	cros_ec_anx_free_chr_devices(rt_data);

	return ret;
}

#ifdef CONFIG_ACPI
static const struct acpi_device_id cros_ec_anx_acpi_id[] = {
	{ "GOOG0015", 0 },
	{}
};
MODULE_DEVICE_TABLE(acpi, cros_ec_anx_acpi_id);
#endif

static struct platform_driver cros_ec_anx_retimer_driver = {
	.driver	= {
		.name = DRV_NAME,
		.acpi_match_table = ACPI_PTR(cros_ec_anx_acpi_id),
	},
	.probe = cros_ec_anx_probe,
	.remove = cros_ec_anx_remove,
};

module_platform_driver(cros_ec_anx_retimer_driver);

MODULE_AUTHOR("Xin Ji <xji@analogixsemi.com>");
MODULE_DESCRIPTION("Chrome OS EC ANX7452 Retimer firmware update");
MODULE_LICENSE("GPL");
