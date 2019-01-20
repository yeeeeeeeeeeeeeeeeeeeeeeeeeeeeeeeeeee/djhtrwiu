// SPDX-License-Identifier: GPL-2.0
/*
 * ISHTP client driver for ISH firmware loading
 *
 * Copyright (c) 2018, Intel Corporation.
 */

//RSK: TODO: Remove all the debug defines here for final release 
#define DEBUG
#define MY_ISH_DEBUG				0
#define MY_ISH_DEBUG_FS				1

#include <linux/debugfs.h>	//TODO: RSK
#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/mfd/cros_ec.h>
#include <linux/mfd/cros_ec_commands.h>
#include <linux/module.h>
#include <linux/pci.h>
#include <linux/property.h>
#include <linux/sched.h>
#include <linux/slab.h>

#include "../../drivers/hid/intel-ish-hid/ishtp/client.h"
#include "../../drivers/hid/intel-ish-hid/ishtp/ishtp-dev.h"

/* ISH TX/RX ring buffer pool size */
#define LOADER_CL_RX_RING_SIZE			32
#define LOADER_CL_TX_RING_SIZE			16


/* ISH Loader Host Commands */
enum hostif_commands {
	CROS_EC_CMD_HOST2ISH = 0,
	/*TODO Add CROS_EC_CMD_ISH2HOST if require */
};

/* Command bit mask */
#define	CMD_MASK				GENMASK(6, 0)
#define	IS_RESPONSE				BIT(7)

/*
 * ISH firmware max delay for one time sending failure is 1Hz,
 * and firmware will retry 2 times, so 3Hz is used for timeout.
 */
#define ISHTP_SEND_TIMEOUT			(3 * HZ)

/* ISH Transport Loader client unique GUID */
static const uuid_le cros_ec_ishtp_guid = UUID_LE(0x7b7154d0, 0x56f4, 0x4bdc,
						0xb0, 0xd8, 0x9e, 0x7c, 0xda,
						0xe0, 0xd6, 0xa0);

struct cros_ec_ishtp_msg_hdr {
	u8 command;
	u8 status;
	u8 reserved[2];
} __packed;

struct cros_ec_ishtp_out_msg {
	struct cros_ec_ishtp_msg_hdr hdr;
	u8 protocol_version;
	struct ec_host_request ec_request;
} __packed;

struct cros_ec_ishtp_in_msg {
	struct cros_ec_ishtp_msg_hdr hdr;
	struct ec_host_response ec_response;
} __packed;

/**
 * struct ishtp_cl_data - Encapsulate per ISH TP Client
 * @cros_ec_ishtp_cl	ISH transport firmware client information
 * @init_done:		Init process completed successfully
 * @suspended:		System is under suspend state or in progress
 * @bad_recv_cnt:	Running count of packets received with error
 *
 * This structure is used to store completion flags per client
 */
struct ishtp_cl_data {
	struct ishtp_cl *cros_ec_ishtp_cl;
	struct ishtp_cl_device *cl_device;

	/* completion flags */
	bool init_done;
	bool flag_response;
	bool suspended;

	/* Wait queue for ISHFW message event */
	wait_queue_head_t wait_for_response;

	struct work_struct work_ishtp_reset;
	struct cros_ec_device *ec_dev;

	/* put ish client buffer here, then free after copy */
	struct ishtp_cl_rb *incoming_msg_buf;

	/* Statistics */
	unsigned int bad_recv_cnt;
};

void dump_ec_request_pkt(struct ishtp_cl_data *client_data,
			 struct cros_ec_ishtp_out_msg *in_out);
void dump_ec_response_pkt(struct ishtp_cl_data *client_data,
			 struct cros_ec_ishtp_in_msg *in_msg);

//TODO:Implement debugfs for initial testing
#if MY_ISH_DEBUG_FS
// Globals
static u32 dbgfs_old_value = 0;
struct dentry *ish_dbg_fs_dir;
struct ishtp_cl_data *global_cros_ec_ishtp_cl_data;

static void convert_ec_request_to_v3(struct ishtp_cl_data *client_data,
				     struct cros_ec_ishtp_out_msg *out_msg,
				     struct cros_ec_command *msg);

static void ish_cros_ec_host_dbgfs(u32 dbfs_val)
{
	int rv;
	struct cros_ec_ishtp_out_msg *out_msg = NULL;
	struct ishtp_cl_data *client_data = global_cros_ec_ishtp_cl_data;
	struct ishtp_cl *cros_ec_ishtp_cl = client_data->cros_ec_ishtp_cl;

	int len, packet_len;
	struct cros_ec_command *msg = NULL;
	struct ec_params_hello *hello_params;
	struct ec_response_hello *hello_response;

	//TODO: Send command via debugfs for intial testing
	switch(dbfs_val) {
	case 1:
		/* EC_CMD_HELLO */
		len = max(sizeof(*hello_params), sizeof(*hello_response));
		msg = kzalloc(sizeof(*msg) + len, GFP_KERNEL);
		if (!msg) {
			rv = -ENOMEM;
			goto end_error;
		}
		msg->version = 0;
		msg->command = EC_CMD_HELLO;
		hello_params = (struct ec_params_hello *)msg->data;
		msg->outsize = sizeof(*hello_params);
		hello_response = (struct ec_response_hello *)msg->data;
		msg->insize = sizeof(*hello_response);

		hello_params->in_data = 0xa0b0c0d0;

		packet_len = sizeof(struct cros_ec_ishtp_out_msg) +
					msg->outsize;

		out_msg = kzalloc(packet_len, GFP_KERNEL);
		if (!out_msg) {
			rv = -ENOMEM;
			goto end_error;
		}

		/* Protocol conversion */
		convert_ec_request_to_v3(client_data, out_msg, msg);

		/* Send to ISH */
		client_data->flag_response = false;
		rv = ishtp_cl_send(cros_ec_ishtp_cl,
				(u8 *)out_msg,
				packet_len);
		if (rv) {
			dev_err(&client_data->cl_device->dev,
				"ishtp_cl_send error %d\n", rv);
			goto end_error;
		}
		wait_event_interruptible_timeout(client_data->wait_for_response,
						 client_data->flag_response,
						 ISHTP_SEND_TIMEOUT);
		if (!client_data->flag_response) {
			dev_err(&client_data->cl_device->dev,
				"Timed out for flag_response\n");
			rv = -ETIMEDOUT;
			goto end_error;
		}
		//in_msg = client_data->in_msg;

		break;

	case 9:
		/* Register croc_ec_dev */
		rv = cros_ec_register(client_data->ec_dev);
		if (rv)
			dev_err(&client_data->cl_device->dev,
				"ERROR: cannot register EC\n");
		break;

	default:
		break;
	}

end_error:
	kfree(msg);
	kfree(out_msg);
	return;
}

static int ish_cros_ec_cl_dbg_show(struct seq_file *s, void *unused)
{
        seq_printf(s, "ish_cros_ec\t : %d\n", dbgfs_old_value);
        return 0;
}

static ssize_t ish_cros_ec_cl_dbg_write(struct file *file, const char __user
*userbuf, size_t count, loff_t *ppos)
{
	int err = 0;
        u32 val, buf_size;

        buf_size = count < 64 ? count : 64;

        if (kstrtou32_from_user(userbuf, buf_size, 10, &val)) {
                err = -EFAULT;
                goto out_unlock;
        }

        if (val < 0 || val > 0xf) {
                err = -EINVAL;
                goto out_unlock;
        }

	dbgfs_old_value = val;

	// Call debugfs callback
	ish_cros_ec_host_dbgfs(val);

out_unlock:
        return err == 0 ? count : err;
}

static int ish_cros_ec_cl_dbg_open(struct inode *inode, struct file *file)
{
        return single_open(file, ish_cros_ec_cl_dbg_show, inode->i_private);
}

static const struct file_operations ish_cros_ec_cl_dbg_ops = {
        .open           = ish_cros_ec_cl_dbg_open,
        .read           = seq_read,
	.write		= ish_cros_ec_cl_dbg_write,
        .llseek         = seq_lseek,
        .release        = single_release,
};

static void ish_cros_ec_cl_dbgfs_unregister(void)
{
        debugfs_remove_recursive(ish_dbg_fs_dir);
}

static int ish_cros_ec_cl_dbgfs_register(struct ishtp_cl_data *client_data)
{
        struct dentry *file;

        ish_dbg_fs_dir = debugfs_create_dir("intel_cros_ec_ishtp", NULL);
        if (IS_ERR_OR_NULL(ish_dbg_fs_dir))
                return -ENOMEM;

        file = debugfs_create_file("cros_ec_ish",
                                   S_IFREG | S_IRUGO, ish_dbg_fs_dir,
				   client_data, &ish_cros_ec_cl_dbg_ops);
        if (!file)
                goto err;

        return 0;
err:
	ish_cros_ec_cl_dbgfs_unregister();
        return -ENODEV;
}

//RSK: end of debugfs
#endif

void dump_ec_request_pkt(struct ishtp_cl_data *client_data,
			 struct cros_ec_ishtp_out_msg *out_msg)
{
#if MY_ISH_DEBUG
	int i;
#endif
	dev_dbg(&client_data->cl_device->dev,
		"out_msg-> struct_version=0x%x checksum=0x%x COMMAND=0x%x command_version=0x%x data_len=0x%x reserved=0x%x\n",
		out_msg->ec_request.struct_version,
		out_msg->ec_request.checksum,
		out_msg->ec_request.command,
		out_msg->ec_request.command_version,
		out_msg->ec_request.data_len,
		out_msg->ec_request.reserved);

#if MY_ISH_DEBUG
	for (i = 0; 
	     i < sizeof(struct cros_ec_ishtp_out_msg) + out_msg->ec_request.data_len; 
	     i++)
		dev_dbg(&client_data->cl_device->dev,
			"out_msg %d: 0x%02x ", i, *((u8 *)out_msg + i));
#endif
}

void dump_ec_response_pkt(struct ishtp_cl_data *client_data,
			  struct cros_ec_ishtp_in_msg *in_msg)
{
#if MY_ISH_DEBUG
	int i;
#endif
	dev_dbg(&client_data->cl_device->dev,
		"in_msg-> struct_version=0x%x checksum=0x%x RESULT=0x%x data_len=0x%x reserved=0x%x\n",
		in_msg->ec_response.struct_version,
		in_msg->ec_response.checksum,
		in_msg->ec_response.result,
		in_msg->ec_response.data_len,
		in_msg->ec_response.reserved);

#if MY_ISH_DEBUG
	for (i = 0;
	     i < sizeof(struct cros_ec_ishtp_in_msg) + in_msg->ec_response.data_len;
	     i++)
		dev_dbg(&client_data->cl_device->dev,
			"in_msg %d: 0x%02x ", i, *((u8 *)in_msg + i));
#endif
}

/**
 * report_bad_packets() - Report bad packets
 * @cros_ec_ishtp_cl:	Client instance to get stats
 * @recv_buf:		Raw received host interface message
 *
 * Dumps error in case bad packet is received
 */
static void report_bad_packet(struct ishtp_cl *cros_ec_ishtp_cl,
				     void *recv_buf)
{
	struct cros_ec_ishtp_msg_hdr *hdr = recv_buf;
	struct ishtp_cl_data *client_data = cros_ec_ishtp_cl->client_data;

	dev_err(&client_data->cl_device->dev,
		"BAD packet: command=%02lx is_response=%u status=%02x total_bad=%u\n",
		hdr->command & CMD_MASK,
		hdr->command & IS_RESPONSE ? 1 : 0,
		hdr->status,
		client_data->bad_recv_cnt);
}

/**
 * process_recv() - Received and parse incoming packet
 * @cros_ec_ishtp_cl:	Client instance to get stats
 * @recv_buf:		Raw received host interface message
 * @data_len:		length of the message
 *
 * Parse the incoming packet. If it is a response packet then it will update
 * per instance flags and wake up the caller waiting to for the response.
 */
static void process_recv(struct ishtp_cl *cros_ec_ishtp_cl,
			 struct ishtp_cl_rb *incoming_msg_buf)
{
	size_t data_len = incoming_msg_buf->buffer.size;
	struct cros_ec_ishtp_in_msg *in_msg;
	struct cros_ec_ishtp_msg_hdr *hdr =
		(void *)incoming_msg_buf->buffer.data;
	struct ishtp_cl_data *client_data = cros_ec_ishtp_cl->client_data;

	dev_dbg(&client_data->cl_device->dev,
		"command=%02lx is_response=%u status=%02x\n",
		hdr->command & CMD_MASK,
		hdr->command & IS_RESPONSE ? 1 : 0,
		hdr->status);

	/* Sanity checks */
	if (data_len < sizeof(struct cros_ec_ishtp_msg_hdr)) {
		dev_err(&client_data->cl_device->dev,
			"data size %zu is less than header %zu\n",
			data_len,
			sizeof(struct cros_ec_ishtp_msg_hdr));
		client_data->bad_recv_cnt++;
		report_bad_packet(cros_ec_ishtp_cl, hdr);
		ish_hw_reset(cros_ec_ishtp_cl->dev);
		return;
	}

	switch (hdr->command & CMD_MASK) {
	case CROS_EC_CMD_HOST2ISH:
		in_msg = (struct cros_ec_ishtp_in_msg *)
				incoming_msg_buf->buffer.data;
		/* Sanity checks */
		if (!(in_msg->hdr.command & IS_RESPONSE)) {
			dev_err(&client_data->cl_device->dev,
				"Illegal CROS_EC_CMD_HOST2ISH response\n");
			client_data->bad_recv_cnt++;
			report_bad_packet(cros_ec_ishtp_cl, hdr);
			ish_hw_reset(cros_ec_ishtp_cl->dev);

		} else if (in_msg->hdr.status) {
			dev_err(&client_data->cl_device->dev,
				"CROS_EC_CMD_HOST2ISH returned status %d\n",
				hdr->status);
			client_data->bad_recv_cnt++;
			report_bad_packet(cros_ec_ishtp_cl, hdr);
			ish_hw_reset(cros_ec_ishtp_cl->dev);

		} else {
			dump_ec_response_pkt(client_data, in_msg);

			if (client_data->flag_response) {
				dev_err(&client_data->cl_device->dev,
					"Device overrun. Cannot handle more than one host command at a time\n");
				goto process_recv_done;
			}

			client_data->incoming_msg_buf = incoming_msg_buf;
			incoming_msg_buf = NULL;
			client_data->flag_response = true;
			wake_up_interruptible(&client_data->wait_for_response);
		}

		break;

	default:
		dev_err(&client_data->cl_device->dev,
			"Invalid command=%02lx\n",
			hdr->command & CMD_MASK);
		client_data->bad_recv_cnt++;
		report_bad_packet(cros_ec_ishtp_cl, hdr);
		ish_hw_reset(cros_ec_ishtp_cl->dev);
		break;
	}

process_recv_done:
	/* If we didn't pass the buffer onwards, free it here */
	if (incoming_msg_buf)
		ishtp_cl_io_rb_recycle(incoming_msg_buf);
}

/**
 * cros_ec_ishtp_cl_event_cb() - bus driver callback for incoming message
 * @device:	Pointer to the the ishtp client device for which this
 *		message is targeted
 *
 * Remove the packet from the list and process the message by calling
 * process_recv
 */
static void cros_ec_ishtp_cl_event_cb(struct ishtp_cl_device *cl_device)
{
	struct ishtp_cl_rb *rb_in_proc;
	struct ishtp_cl	*cros_ec_ishtp_cl = ishtp_get_drvdata(cl_device);

	while ((rb_in_proc = ishtp_cl_rx_get_rb(cros_ec_ishtp_cl)) != NULL) {
		if (!rb_in_proc->buffer.data)
			return;

		/* decide what to do with received data */
		process_recv(cros_ec_ishtp_cl, rb_in_proc);

		/* let bottom half recycle the buffer  when finished copying data */
	}
}

/**
 * cros_ec_ishtp_cl_init() - Init function for ISHTP client
 * @cros_ec_ishtp_cl:	ISHTP client instance
 * @reset:		true if called for init after reset
 *
 * This function complete the initializtion of the client.
 *
 * Return: 0 on success, non zero on error
 */
static int cros_ec_ishtp_cl_init(struct ishtp_cl *cros_ec_ishtp_cl, int reset)
{
	struct ishtp_device *dev;
	struct ishtp_cl_data *client_data = cros_ec_ishtp_cl->client_data;
	struct ishtp_fw_client *fw_client;
	int rv;

	dev_dbg(&client_data->cl_device->dev, "reset flag: %d\n", reset);

	rv = ishtp_cl_link(cros_ec_ishtp_cl, ISHTP_HOST_CLIENT_ID_ANY);
	if (rv) {
		dev_err(&client_data->cl_device->dev,
			"ishtp_cl_link failed\n");
		return	-ENOMEM;
	}

	client_data->init_done = 0;

	dev = cros_ec_ishtp_cl->dev;

	/* Connect to FW client */
	cros_ec_ishtp_cl->rx_ring_size = LOADER_CL_RX_RING_SIZE;
	cros_ec_ishtp_cl->tx_ring_size = LOADER_CL_TX_RING_SIZE;

	fw_client = ishtp_fw_cl_get_client(dev, &cros_ec_ishtp_guid);
	if (!fw_client) {
		dev_err(&client_data->cl_device->dev,
			"ish client uuid not found\n");
		return -ENOENT;
	}

	cros_ec_ishtp_cl->fw_client_id = fw_client->client_id;
	cros_ec_ishtp_cl->state = ISHTP_CL_CONNECTING;

	rv = ishtp_cl_connect(cros_ec_ishtp_cl);
	if (rv) {
		dev_err(&client_data->cl_device->dev,
			"client connect fail\n");
		goto err_cl_unlink;
	}

	dev_dbg(&client_data->cl_device->dev, "client connected\n");

	/* Register read callback */
	ishtp_register_event_cb(cros_ec_ishtp_cl->device,
				cros_ec_ishtp_cl_event_cb);

	client_data->init_done = 1;
	client_data->suspended = false;
	dev_dbg(&client_data->cl_device->dev, "successful init\n");

	return 0;

err_cl_unlink:
	ishtp_cl_unlink(cros_ec_ishtp_cl);
	return rv;
}

/**
 * cros_ec_ishtp_cl_deinit() - Deinit function for ISHTP client
 * @cros_ec_ishtp_cl:	ISHTP client instance
 *
 * Unlink and free cros_ec client
 */
static void cros_ec_ishtp_cl_deinit(struct ishtp_cl *cros_ec_ishtp_cl)
{
	ishtp_cl_unlink(cros_ec_ishtp_cl);
	ishtp_cl_flush_queues(cros_ec_ishtp_cl);

	/* disband and free all Tx and Rx client-level rings */
	ishtp_cl_free(cros_ec_ishtp_cl);
}

static void convert_ec_request_to_v3(struct ishtp_cl_data *client_data,
				     struct cros_ec_ishtp_out_msg *out_msg,
				     struct cros_ec_command *msg)
{
	int i, offset, sum = 0;

	/* Prepare package to be sent over ISH TP */
	out_msg->hdr.command = CROS_EC_CMD_HOST2ISH;
	out_msg->hdr.status = 0;
	out_msg->protocol_version = EC_COMMAND_PROTOCOL_3;

	out_msg->ec_request.struct_version = EC_HOST_REQUEST_VERSION;
	out_msg->ec_request.checksum = 0;
	out_msg->ec_request.command = msg->command;
	out_msg->ec_request.command_version = msg->version;
	out_msg->ec_request.reserved = 0;
	out_msg->ec_request.data_len = msg->outsize;

	/* copy message payload and compute checksum */
	offset = offsetof(struct cros_ec_ishtp_out_msg, ec_request);
	for (i = 0; i < sizeof(struct ec_host_request); i++)
		sum += ((u8 *)out_msg)[offset + i];

	offset = sizeof(struct cros_ec_ishtp_out_msg);
	for (i = 0; i < msg->outsize; i++)
		sum += ((u8 *)out_msg)[offset + i] = msg->data[i];

	sum = 0x100 - (sum & 0xFF);
	out_msg->ec_request.checksum = sum;

	dump_ec_request_pkt(client_data, out_msg);
}

static int convert_ec_response_to_v3(struct cros_ec_device *ec_dev,
				struct cros_ec_ishtp_in_msg *in_msg,
				struct cros_ec_command *msg)
{
	int i, rv, offset, sum = 0;
	struct ishtp_cl *cros_ec_ishtp_cl = ec_dev->priv;
	struct ishtp_cl_data *client_data = cros_ec_ishtp_cl->client_data;

	/* check response error code */
	msg->result = in_msg->ec_response.result;
	rv = cros_ec_check_result(ec_dev, msg);
	if (rv)
		return rv;
	if (msg->result)
		dev_dbg(&client_data->cl_device->dev,
			"ec_response result = %d\n",
			msg->result);

	/* copy response packet payload and compute checksum */
	offset = offsetof(struct cros_ec_ishtp_in_msg, ec_response);
	for (i = 0; i < sizeof(struct ec_host_response); i++)
		sum += ((u8 *)in_msg)[offset + i];

	offset = sizeof(struct cros_ec_ishtp_in_msg);
	for (i = 0; i < in_msg->ec_response.data_len; i++)
		sum += msg->data[i] = ((u8 *)in_msg)[offset + i];

	if (sum & 0xFF) {
		dev_err(ec_dev->dev, "bad received packet checksum\n");
		return -EBADMSG;
	}

	if (in_msg->ec_response.data_len > msg->insize) {
		dev_err(ec_dev->dev, "packet too long (%d bytes, expected %d)",
			in_msg->ec_response.data_len, msg->insize);
		return -ENOSPC;
	}

	return 0;
}

static int cros_ec_xfer_ish_v3(struct cros_ec_device *ec_dev,
				struct cros_ec_command *msg)
{
	int rv;
	size_t packet_len;
	struct cros_ec_ishtp_in_msg *in_msg = NULL;
	struct cros_ec_ishtp_out_msg *out_msg = NULL;
	struct ishtp_cl *cros_ec_ishtp_cl = ec_dev->priv;
	struct ishtp_cl_data *client_data = cros_ec_ishtp_cl->client_data;

	//TODO: Check for max supported size by ISHTP

	packet_len = sizeof(struct cros_ec_ishtp_out_msg) +
			    msg->outsize;

	out_msg = kzalloc(packet_len, GFP_KERNEL);
	if (!out_msg) {
		rv = -ENOMEM;
		goto end_error;
	}

	/* Protocol conversion */
	convert_ec_request_to_v3(client_data, out_msg, msg);

	/* send command to EC and read answer */
	client_data->flag_response = false;
	rv = ishtp_cl_send(cros_ec_ishtp_cl,
			   (unsigned char *)out_msg,
			   packet_len);
	if (rv) {
		dev_err(&client_data->cl_device->dev,
			"ishtp_cl_send error %d\n", rv);
		goto end_error;
	}

	wait_event_interruptible_timeout(client_data->wait_for_response,
					 client_data->flag_response,
					 ISHTP_SEND_TIMEOUT);

	if (!client_data->flag_response) {
		dev_err(&client_data->cl_device->dev,
			"Timed out for flag_response\n");
		rv = -ETIMEDOUT;
		goto end_error;
	}

	if (!client_data->incoming_msg_buf) {
		// TODO Error
		goto end_error;
	}

	in_msg = (void *)client_data->incoming_msg_buf->buffer.data;
	rv = convert_ec_response_to_v3(ec_dev, in_msg, msg);

	/* Free ISH buffer once copied into msg response above */
	ishtp_cl_io_rb_recycle(client_data->incoming_msg_buf);

	if (rv)
		goto end_error;

	rv = in_msg->ec_response.data_len;

end_error:
	kfree(in_msg);
	kfree(out_msg);
	if (msg->command == EC_CMD_REBOOT_EC)
		msleep(EC_REBOOT_DELAY_MS);

	return rv;
}

static int cros_ec_pkt_xfer_ish(struct cros_ec_device *ec_dev,
				struct cros_ec_command *msg)
{
	//return -ENOMEM;

	return cros_ec_xfer_ish_v3(ec_dev, msg);
}

/**
 * cros_ec_ishtp_cl_probe() - ISHTP client driver probe
 * @cl_device:		ISHTP client device instance
 *
 * This function gets called on device create on ISHTP bus
 *
 * Return: 0 on success, non zero on error
 */
static int cros_ec_ishtp_cl_probe(struct ishtp_cl_device *cl_device)
{
	struct ishtp_cl *cros_ec_ishtp_cl;
	struct ishtp_cl_data *client_data;
	struct device *dev = &cl_device->dev;
	struct cros_ec_device *ec_dev = NULL;

	int rv;

	if (!cl_device)
		return	-ENODEV;

	if (uuid_le_cmp(cros_ec_ishtp_guid,
			cl_device->fw_client->props.protocol_name) != 0)
		return	-ENODEV;

	client_data = devm_kzalloc(&cl_device->dev, sizeof(*client_data),
				   GFP_KERNEL);
	if (!client_data)
		return -ENOMEM;

	cros_ec_ishtp_cl = ishtp_cl_allocate(cl_device->ishtp_dev);
	if (!cros_ec_ishtp_cl)
		return -ENOMEM;

	ishtp_set_drvdata(cl_device, cros_ec_ishtp_cl);
	cros_ec_ishtp_cl->client_data = client_data;
	client_data->cros_ec_ishtp_cl = cros_ec_ishtp_cl;
	client_data->cl_device = cl_device;

	rv = cros_ec_ishtp_cl_init(cros_ec_ishtp_cl, 0);
	if (rv) {
		ishtp_cl_free(cros_ec_ishtp_cl);
		return rv;
	}
	ishtp_get_device(cl_device);

	init_waitqueue_head(&client_data->wait_for_response);

#if MY_ISH_DEBUG_FS
	//RSK: TODO: We register debugfs we can send
	// test commands during initial phase
	global_cros_ec_ishtp_cl_data = client_data;
	rv = ish_cros_ec_cl_dbgfs_register(client_data);
	if (rv < 0)
		return rv;
#endif

	/* Register croc_ec_dev */
	ec_dev = devm_kzalloc(dev, sizeof(*ec_dev), GFP_KERNEL);
	if (!ec_dev)
		return -ENOMEM;

	client_data->ec_dev = ec_dev;
	cl_device->dev.driver_data = ec_dev;

	ec_dev->dev = dev;
	ec_dev->priv = cros_ec_ishtp_cl;
	ec_dev->irq = 0;
	ec_dev->cmd_xfer = NULL;
	ec_dev->pkt_xfer = cros_ec_pkt_xfer_ish;
	ec_dev->phys_name = dev_name(&cl_device->dev);
	ec_dev->din_size = sizeof(struct cros_ec_ishtp_in_msg) +
			   sizeof(struct ec_response_get_protocol_info);
	ec_dev->dout_size = sizeof(struct cros_ec_ishtp_out_msg);

	//TODO: Not registering here yet. Need to resolve few failures
	// For testing register via debugfs (reboots!)
	// echo 9 > /sys/kernel/debug/intel_cros_ec_ishtp/cros_ec_ish

#if 0
	rv = cros_ec_register(ec_dev);
	if (rv) {
		dev_err(dev, "cannot register EC\n");
		return rv;
	}
#endif

	return 0;
}

/**
 * cros_ec_ishtp_cl_remove() - ISHTP client driver remove
 * @cl_device:		ISHTP client device instance
 *
 * This function gets called on device remove on ISHTP bus
 *
 * Return: 0
 */
static int cros_ec_ishtp_cl_remove(struct ishtp_cl_device *cl_device)
{
	struct ishtp_cl	*cros_ec_ishtp_cl = ishtp_get_drvdata(cl_device);

	cros_ec_ishtp_cl->state = ISHTP_CL_DISCONNECTING;
	ishtp_cl_disconnect(cros_ec_ishtp_cl);
	ishtp_put_device(cl_device);
	cros_ec_ishtp_cl_deinit(cros_ec_ishtp_cl);
	cros_ec_ishtp_cl = NULL;

	//TODO: cros_ec_remove();

	return 0;
}

/**
 * cros_ec_ishtp_cl_reset() - ISHTP client driver reset
 * @cl_device:		ISHTP client device instance
 *
 * This function gets called on device reset on ISHTP bus
 *
 * Return: 0
 */
static int cros_ec_ishtp_cl_reset(struct ishtp_cl_device *cl_device)
{
	struct ishtp_cl_data *client_data;
	struct ishtp_cl	*cros_ec_ishtp_cl = ishtp_get_drvdata(cl_device);

	client_data = cros_ec_ishtp_cl->client_data;

	dev_dbg(&client_data->cl_device->dev, "%s\n", __func__);

	schedule_work(&client_data->work_ishtp_reset);

	return 0;
}

#define to_ishtp_cl_device(d) container_of(d, struct ishtp_cl_device, dev)

/**
 * cros_ec_ishtp_cl_suspend() - ISHTP client driver suspend
 * @device:	device instance
 *
 * This function gets called on system suspend
 *
 * Return: 0
 */
static int __maybe_unused cros_ec_ishtp_cl_suspend(struct device *device)
{
	struct ishtp_cl_data *client_data;
	struct ishtp_cl_device *cl_device = to_ishtp_cl_device(device);
	struct ishtp_cl	*cros_ec_ishtp_cl = ishtp_get_drvdata(cl_device);

	client_data = cros_ec_ishtp_cl->client_data;

	client_data->suspended = true;

	//TODO: cros_ec_suspend();

	return 0;
}

/**
 * cros_ec_ishtp_cl_resume() - ISHTP client driver resume
 * @device:	device instance
 *
 * This function gets called on system resume
 *
 * Return: 0
 */
static int __maybe_unused cros_ec_ishtp_cl_resume(struct device *device)
{
	struct ishtp_cl_data *client_data;
	struct ishtp_cl_device *cl_device = to_ishtp_cl_device(device);
	struct ishtp_cl	*cros_ec_ishtp_cl = ishtp_get_drvdata(cl_device);

	client_data = cros_ec_ishtp_cl->client_data;

	client_data->suspended = false;

	//TODO: cros_ec_resume();

	return 0;
}

static SIMPLE_DEV_PM_OPS(cros_ec_ishtp_pm_ops, cros_ec_ishtp_cl_suspend,
			 cros_ec_ishtp_cl_resume);

static struct ishtp_cl_driver	cros_ec_ishtp_cl_driver = {
	.name = "cros-ec-ishtp",
	.probe = cros_ec_ishtp_cl_probe,
	.remove = cros_ec_ishtp_cl_remove,
	.reset = cros_ec_ishtp_cl_reset,
	.driver = {
		.pm = &cros_ec_ishtp_pm_ops,
	},
};

static int __init cros_ec_ishtp_init(void)
{
	/* Register ISHTP client device driver with ISHTP Bus */
	return ishtp_cl_driver_register(&cros_ec_ishtp_cl_driver);
}

static void __exit cros_ec_ishtp_exit(void)
{
	ishtp_cl_driver_unregister(&cros_ec_ishtp_cl_driver);
}

late_initcall(cros_ec_ishtp_init);
module_exit(cros_ec_ishtp_exit);

MODULE_DESCRIPTION("ChromeOS EC ISHTP Client Driver");
MODULE_AUTHOR("Rushikesh S Kadam <rushikesh.s.kadam@intel.com>");

MODULE_LICENSE("GPL v2");
MODULE_ALIAS("ishtp:*");
