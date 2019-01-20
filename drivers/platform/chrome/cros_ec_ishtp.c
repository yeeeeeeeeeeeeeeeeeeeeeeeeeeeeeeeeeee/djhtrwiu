// SPDX-License-Identifier: GPL-2.0
/*
 * ISHTP client driver for talking to the ChromeOS EC
 * firmware running on Intel Integrated Sensor Hub (ISH),
 * using the ISH Transport protocol (ISH-TP).
 *
 * Copyright (c) 2019, Intel Corporation.
 */

#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/mfd/core.h>
#include <linux/mfd/cros_ec.h>
#include <linux/mfd/cros_ec_commands.h>
#include <linux/module.h>
#include <linux/pci.h>
#include <linux/intel-ish-client-if.h>
#include <linux/property.h>
#include <linux/sched.h>
#include <linux/slab.h>

/* ISH TX/RX ring buffer pool size */
#define LOADER_CL_RX_RING_SIZE			2
#define LOADER_CL_TX_RING_SIZE			1

/* ISH Loader Host Commands */
enum heci_cros_ec_channel {
	CROS_EC_COMMAND = 1, /* initiated from AP */
	CROS_MKBP_EVENT = 2, /* initiated from EC */
};

/*
 * ISH firmware max delay for one time sending failure is 1Hz,
 * and firmware will retry 2 times, so 3Hz is used for timeout.
 */
#define ISHTP_SEND_TIMEOUT			(3 * HZ)

/* ISH Transport Loader client unique GUID */
static const guid_t cros_ec_ishtp_guid =
	GUID_INIT(0x7b7154d0, 0x56f4, 0x4bdc,
		  0xb0, 0xd8, 0x9e, 0x7c, 0xda,	0xe0, 0xd6, 0xa0);

struct cros_ec_ishtp_msg_hdr {
	u8 channel;
	u8 status;
	u8 reserved[2];
} __packed;

struct cros_ec_ishtp_out_msg {
	struct cros_ec_ishtp_msg_hdr hdr;
	struct ec_host_request ec_request;
} __packed;

struct cros_ec_ishtp_in_msg {
	struct cros_ec_ishtp_msg_hdr hdr;
	struct ec_host_response ec_response;
} __packed;

#define IN_MSG_EC_RESPONSE_PREAMBLE					\
	offsetof(struct cros_ec_ishtp_in_msg, ec_response)

#define OUT_MSG_EC_REQUEST_PREAMBLE					\
	offsetof(struct cros_ec_ishtp_out_msg, ec_request)

#define cl_data_to_dev(client_data) ishtp_device((client_data)->cl_device)

/*
 * The semaphore is used to prevent message tx/rx while the
 * ishtp client is being initialized or undergoing reset.
 *
 * The readers are the kernel function calls responsibile
 * for IA->ISH and ISH->AP messaging.
 *
 * The writers are .reset() and .probe() function.
 */
DECLARE_RWSEM(init_lock);

/**
 * struct ishtp_cl_data - Encapsulate per ISH TP Client
 * @cros_ec_ishtp_cl:	ISHTP firmware client instance
 * @cl_device:		ISHTP client device instance
 * @flag_response:	Response received and copied to @incoming_msg_buf
 * @wait_for_response:	Wait queue for firmware response
 * @work_ishtp_reset:	Work queue reset handling
 * @work_ec_evt:	Work queue for EC events
 * @ec_dev:		cros EC MFD device
 * @bad_recv_cnt:       Running count of packets received with error
 * @incoming_msg_buf:	ISH client response buffer pointer
 *
 * This structure is used to store per client data
 */
struct ishtp_cl_data {
	struct ishtp_cl *cros_ec_ishtp_cl;
	struct ishtp_cl_device *cl_device;

	/* flags */
	bool flag_response;

	/* Copy "status" received in firmware response here */
	u8 response_status;

	/* Wait queue for ISHFW message event */
	wait_queue_head_t wait_for_response;

	struct work_struct work_ishtp_reset;
	struct work_struct work_ec_evt;
	struct cros_ec_device *ec_dev;

	/* put ish client buffer here, then free after copy */
	struct ishtp_cl_rb *incoming_msg_buf;

	/* Statistics */
	unsigned int bad_recv_cnt;
};

/**
 * report_bad_packets() Report bad packets
 * @cros_ec_ishtp_cl:	Client instance to get stats
 * @recv_buf:		Raw received host interface message
 *
 * Dumps error in case bad packet is received
 */
static void report_bad_packet(struct ishtp_cl *cros_ec_ishtp_cl,
			      void *recv_buf)
{
	struct cros_ec_ishtp_msg_hdr *hdr = recv_buf;
	struct ishtp_cl_data *client_data =
		ishtp_get_client_data(cros_ec_ishtp_cl);

	client_data->bad_recv_cnt++;
	dev_err(cl_data_to_dev(client_data),
		"BAD packet: command=%02lx status=%02x total_bad=%u\n",
		hdr->status, client_data->bad_recv_cnt);
}

/**
 * ish_hw_reset()	Reset ISH HW in bad state
 * @cros_ec_ishtp_cl:	Client instance to get stats
 *
 * Reset ISH HW in bad state
 */
static inline void cros_ec_ish_hw_reset(struct ishtp_cl *cros_ec_ishtp_cl)
{
	struct ishtp_cl_data *client_data =
		ishtp_get_client_data(cros_ec_ishtp_cl);

	dev_err(cl_data_to_dev(client_data), "Error: Reset ISH\n");
	ish_hw_reset(ishtp_get_ishtp_device(cros_ec_ishtp_cl));
}

/**
 * cros_ec_ishtp_cl_evt_handler - ISH->AP event handler
 * @cros_ec_ishtp_cl:	Client instance to get stats
 *
 * Reset ISH HW in bad state
 */
static void cros_ec_ishtp_cl_evt_handler(struct work_struct *work)
{
	struct ishtp_cl_data *client_data =
		container_of(work, struct ishtp_cl_data, work_ec_evt);
	struct cros_ec_device *ec_dev = client_data->ec_dev;

	if (cros_ec_get_next_event(ec_dev, NULL) > 0) {
		blocking_notifier_call_chain(&ec_dev->event_notifier,
					     0, ec_dev);
	}
}

/**
 * cros_ec_ishtp_cl_send() - Send message from host to firmware
 * @client_data:	Client data instance
 * @msg			Message buffer to send
 * @msg_size		Size of message
 *
 * Send message from host to firmware
 */
static int cros_ec_ishtp_cl_send(struct ishtp_cl_data *client_data,
				 u8 *msg, size_t msg_size, bool *flag)
{
	int rv = 0;
	struct ishtp_cl *cros_ec_ishtp_cl = client_data->cros_ec_ishtp_cl;

	*flag = false;
	rv = ishtp_cl_send(cros_ec_ishtp_cl, msg, msg_size);
	if (rv) {
		dev_err(cl_data_to_dev(client_data),
			"ishtp_cl_send error %d\n", rv);
		return rv;
	}

	wait_event_interruptible_timeout(client_data->wait_for_response,
					 *flag,
					 ISHTP_SEND_TIMEOUT);
	if (!*flag)
		return -ETIMEDOUT;

	if (client_data->response_status) {
		dev_err(cl_data_to_dev(client_data),
			"firmware returned status %d\n",
			client_data->response_status);
		return -EIO;
	}

	return 0;
}

/**
 * cros_ec_ishtp_process_recv() - Received and parse incoming packet
 * @cros_ec_ishtp_cl:	Client instance to get stats
 * @incoming_msg_buf:	Host interface message buffer
 *
 * Parse the incoming packet. If it is a response packet then it will update
 * per instance flags and wake up the caller waiting to for the response. If
 * it is an event packet then it will schedule event work
 */
static void cros_ec_ishtp_process_recv(struct ishtp_cl *cros_ec_ishtp_cl,
				       struct ishtp_cl_rb *incoming_msg_buf)
{
	struct ishtp_cl_data *client_data =
		ishtp_get_client_data(cros_ec_ishtp_cl);
	struct cros_ec_ishtp_in_msg *in_msg =
		(struct cros_ec_ishtp_in_msg *)incoming_msg_buf->buffer.data;
	size_t data_len = incoming_msg_buf->buffer.size;

	dev_dbg(cl_data_to_dev(client_data),
		"channel=%02lx status=%02x\n",
		in_msg->hdr.channel, in_msg->hdr.status);

	/* Proceed only if reset-init is not in progress */
	if (!down_read_trylock(&init_lock)) {
		dev_warn(cl_data_to_dev(client_data),
			 "Host is not ready to receive incoming messages\n");
		return;
	}

	/* Sanity checks */
	if (data_len < sizeof(struct cros_ec_ishtp_msg_hdr)) {
		dev_err(cl_data_to_dev(client_data),
			"data size %zu is less than header %zu\n",
			data_len,
			sizeof(struct cros_ec_ishtp_msg_hdr));
		goto end_error;
	}

	switch (in_msg->hdr.channel) {
	case CROS_EC_COMMAND:
		/* Sanity checks */
		if (client_data->flag_response) {
			dev_err(cl_data_to_dev(client_data),
				"Device overrun. Can handle only one host command at a time\n");
			goto end_error;

		} else if (!incoming_msg_buf->buffer.data) {
			dev_err(cl_data_to_dev(client_data),
				"Error: rb_in_proc->buffer.data is empty\n");
			goto end_error;

		} else {
			/* Copy "status" received from firmware, here */
			client_data->response_status = in_msg->hdr.status;
			/*
			 * Let's the bottom half of the response handler copy
			 * memory from ISH ring then recycle it.
			 */
			client_data->incoming_msg_buf = incoming_msg_buf;
			incoming_msg_buf = NULL;
			client_data->flag_response = true;
			wake_up_interruptible(&client_data->wait_for_response);
		}

		break;

	case CROS_MKBP_EVENT:
		/*
		 * The event system doesn't have any data that we need so
		 * recycle the incoming_msg_buf
		 */
		ishtp_cl_io_rb_recycle(incoming_msg_buf);
		schedule_work(&client_data->work_ec_evt);
		break;

	default:
		dev_err(cl_data_to_dev(client_data),
			"Invalid channel=%02lx\n",
			in_msg->hdr.channel);
		break;
	}

	/* If we didn't pass the buffer onwards, free it here */
	if (incoming_msg_buf)
		ishtp_cl_io_rb_recycle(incoming_msg_buf);

	up_read(&init_lock);

	return;

end_error:
	report_bad_packet(cros_ec_ishtp_cl, in_msg);
	cros_ec_ish_hw_reset(cros_ec_ishtp_cl);
	/* If we didn't pass the buffer onwards, free it here */
	if (incoming_msg_buf)
		ishtp_cl_io_rb_recycle(incoming_msg_buf);

	up_read(&init_lock);
}

/**
 * cros_ec_ishtp_cl_event_cb() - bus driver callback for incoming message
 * @cl_device:		ISHTP client device for which this message is targeted
 *
 * Remove the packet from the list and process the message by calling
 * cros_ec_ishtp_process_recv.
 */
static void cros_ec_ishtp_cl_event_cb(struct ishtp_cl_device *cl_device)
{
	struct ishtp_cl_rb *rb_in_proc;
	struct ishtp_cl	*cros_ec_ishtp_cl = ishtp_get_drvdata(cl_device);

	while ((rb_in_proc = ishtp_cl_rx_get_rb(cros_ec_ishtp_cl)) != NULL) {
		/* decide what to do with received data */
		cros_ec_ishtp_process_recv(cros_ec_ishtp_cl, rb_in_proc);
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
	int rv;
	struct ishtp_device *dev;
	struct ishtp_fw_client *fw_client;
	struct ishtp_cl_data *client_data =
		ishtp_get_client_data(cros_ec_ishtp_cl);

	dev_dbg(cl_data_to_dev(client_data), "reset flag: %d\n", reset);

	rv = ishtp_cl_link(cros_ec_ishtp_cl);
	if (rv) {
		dev_err(cl_data_to_dev(client_data),
			"ishtp_cl_link failed\n");
		return rv;
	}

	dev = ishtp_get_ishtp_device(cros_ec_ishtp_cl);

	/* Connect to FW client */
	ishtp_set_tx_ring_size(cros_ec_ishtp_cl, LOADER_CL_TX_RING_SIZE);
	ishtp_set_rx_ring_size(cros_ec_ishtp_cl, LOADER_CL_RX_RING_SIZE);

	fw_client = ishtp_fw_cl_get_client(dev, &cros_ec_ishtp_guid);
	if (!fw_client) {
		dev_err(cl_data_to_dev(client_data),
			"ish client uuid not found\n");
		rv = -ENOENT;
		goto err_cl_unlink;
	}

	ishtp_cl_set_fw_client_id(cros_ec_ishtp_cl,
				  ishtp_get_fw_client_id(fw_client));
	ishtp_set_connection_state(cros_ec_ishtp_cl, ISHTP_CL_CONNECTING);

	rv = ishtp_cl_connect(cros_ec_ishtp_cl);
	if (rv) {
		dev_err(cl_data_to_dev(client_data),
			"client connect fail\n");
		goto err_cl_unlink;
	}

	dev_dbg(cl_data_to_dev(client_data), "client connected\n");

	/* Register read callback */
	ishtp_register_event_cb(client_data->cl_device,
				cros_ec_ishtp_cl_event_cb);
	dev_dbg(cl_data_to_dev(client_data), "successful init\n");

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

static int cros_ec_ishtp_check_pkt(struct cros_ec_device *ec_dev,
				   const struct cros_ec_ishtp_in_msg *in_msg,
				   struct cros_ec_command *msg)
{
	u8 sum = 0;
	int i, rv, offset;

	/* check response error code */
	msg->result = in_msg->ec_response.result;
	rv = cros_ec_check_result(ec_dev, msg);
	if (rv)
		return rv;

	/* copy response packet payload and compute checksum */
	for (i = 0; i < sizeof(struct ec_host_response); i++)
		sum += ((u8 *)in_msg)[IN_MSG_EC_RESPONSE_PREAMBLE + i];

	offset = sizeof(struct cros_ec_ishtp_in_msg);
	for (i = 0; i < in_msg->ec_response.data_len; i++)
		sum += msg->data[i] = ((u8 *)in_msg)[offset + i];

	if (sum) {
		dev_err(ec_dev->dev, "bad received packet checksum %d\n", sum);
		return -EBADMSG;
	}

	if (in_msg->ec_response.data_len > msg->insize) {
		dev_err(ec_dev->dev, "packet too long (%d bytes, expected %d)",
			in_msg->ec_response.data_len, msg->insize);
		return -ENOSPC;
	}

	return 0;
}

static int cros_ec_pkt_xfer_ish(struct cros_ec_device *ec_dev,
				struct cros_ec_command *msg)
{
	int rv;
	size_t packet_len;
	struct cros_ec_ishtp_in_msg *in_msg;
	struct cros_ec_ishtp_out_msg *out_msg;
	struct ishtp_cl *cros_ec_ishtp_cl = ec_dev->priv;
	struct ishtp_cl_data *client_data =
		ishtp_get_client_data(cros_ec_ishtp_cl);

	/* Proceed only if reset-init is not in progress */
	if (!down_read_trylock(&init_lock)) {
		dev_warn(cl_data_to_dev(client_data),
			 "Host is not ready to send messages to ISH. Try again\n");
		return -EAGAIN;
	}

	packet_len = sizeof(struct cros_ec_ishtp_out_msg) + msg->outsize;

	/* Prepare the package to be sent over ISH TP */
	ec_dev->dout += OUT_MSG_EC_REQUEST_PREAMBLE;
	cros_ec_prepare_tx(ec_dev, msg);
	ec_dev->dout -= OUT_MSG_EC_REQUEST_PREAMBLE;

	out_msg = (struct cros_ec_ishtp_out_msg *)ec_dev->dout;
	out_msg->hdr.channel = CROS_EC_COMMAND;
	out_msg->hdr.status = 0;

	dev_dbg(cl_data_to_dev(client_data),
		"out_msg: struct_ver=0x%x checksum=0x%x command=0x%x command_ver=0x%x data_len=0x%x\n",
		out_msg->ec_request.struct_version,
		out_msg->ec_request.checksum,
		out_msg->ec_request.command,
		out_msg->ec_request.command_version,
		out_msg->ec_request.data_len);

	/* Send command to ISH EC firmware and read answer */
	rv = cros_ec_ishtp_cl_send(client_data, ec_dev->dout, packet_len,
				   &client_data->flag_response);
	if (rv) {
		if (rv == -ETIMEDOUT)
			dev_err(cl_data_to_dev(client_data),
				"Timed out for flag_response\n");
		goto end_error;
	}

	in_msg = (void *)client_data->incoming_msg_buf->buffer.data;
	rv = cros_ec_ishtp_check_pkt(ec_dev, in_msg, msg);

	/* Free ISH buffer once copied into msg response above */
	ishtp_cl_io_rb_recycle(client_data->incoming_msg_buf);
	client_data->incoming_msg_buf = NULL;

	if (rv)
		goto end_error;

	rv = in_msg->ec_response.data_len;

	dev_dbg(cl_data_to_dev(client_data),
		"in_msg: struct_ver=0x%x checksum=0x%x result=0x%x data_len=0x%x\n",
		in_msg->ec_response.struct_version,
		in_msg->ec_response.checksum,
		in_msg->ec_response.result,
		in_msg->ec_response.data_len);

end_error:
	if (msg->command == EC_CMD_REBOOT_EC)
		msleep(EC_REBOOT_DELAY_MS);

	up_read(&init_lock);

	return rv;
}

static int cros_ec_dev_init(struct ishtp_cl_data *client_data)
{
	int rv;
	struct cros_ec_device *ec_dev;
	struct device *dev = cl_data_to_dev(client_data);

	/* Register croc_ec_dev */
	ec_dev = devm_kzalloc(dev, sizeof(*ec_dev), GFP_KERNEL);
	if (!ec_dev)
		return -ENOMEM;

	client_data->ec_dev = ec_dev;
	dev->driver_data = ec_dev;

	ec_dev->dev = dev;
	ec_dev->priv = client_data->cros_ec_ishtp_cl;
	ec_dev->irq = 0;
	ec_dev->cmd_xfer = NULL;
	ec_dev->pkt_xfer = cros_ec_pkt_xfer_ish;
	ec_dev->phys_name = dev_name(dev);
	ec_dev->din_size = sizeof(struct cros_ec_ishtp_in_msg) +
			   sizeof(struct ec_response_get_protocol_info);
	ec_dev->dout_size = sizeof(struct cros_ec_ishtp_out_msg);

	rv = cros_ec_register(ec_dev);
	if (rv) {
		dev_err(dev, "cannot register EC\n");
		return rv;
	}

	return 0;
}

static void cros_ec_ishtp_cl_reset_handler(struct work_struct *work)
{
	int rv;
	struct ishtp_cl_data *client_data;
	struct ishtp_cl *cros_ec_ishtp_cl;
	struct ishtp_cl_device *cl_device;

	client_data = container_of(work, struct ishtp_cl_data,
				   work_ishtp_reset);

	/* Lock for reset to complete */
	down_write(&init_lock);

	cros_ec_ishtp_cl = client_data->cros_ec_ishtp_cl;
	cl_device = client_data->cl_device;

	dev_dbg(cl_data_to_dev(client_data), "%s\n", __func__);

	mfd_remove_devices(client_data->ec_dev->dev);
	cros_ec_ishtp_cl_deinit(cros_ec_ishtp_cl);

	cros_ec_ishtp_cl = ishtp_cl_allocate(cl_device);
	if (!cros_ec_ishtp_cl) {
		up_write(&init_lock);
		return;
	}

	ishtp_set_drvdata(cl_device, cros_ec_ishtp_cl);
	ishtp_set_client_data(cros_ec_ishtp_cl, client_data);
	client_data->cros_ec_ishtp_cl = cros_ec_ishtp_cl;

	rv = cros_ec_ishtp_cl_init(cros_ec_ishtp_cl, 1);
	if (rv) {
		ishtp_cl_free(cros_ec_ishtp_cl);
		dev_err(cl_data_to_dev(client_data), "Reset Failed\n");
		up_write(&init_lock);
		return;
	}
	ishtp_get_device(cl_device);

	up_write(&init_lock);

	/* Register croc_ec_dev */
	rv = cros_ec_dev_init(client_data);
	if (rv) {
		dev_err(cl_data_to_dev(client_data), "Reset Failed\n");
		return;
	}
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
	int rv;
	struct ishtp_cl *cros_ec_ishtp_cl;
	struct ishtp_cl_data *client_data;

	client_data = devm_kzalloc(ishtp_device(cl_device),
				   sizeof(*client_data), GFP_KERNEL);
	if (!client_data)
		return -ENOMEM;

	/* Lock for init to complete */
	down_write(&init_lock);

	cros_ec_ishtp_cl = ishtp_cl_allocate(cl_device);
	if (!cros_ec_ishtp_cl) {
		rv = -ENOMEM;
		goto end_ishtp_cl_alloc_error;
	}

	ishtp_set_drvdata(cl_device, cros_ec_ishtp_cl);
	ishtp_set_client_data(cros_ec_ishtp_cl, client_data);
	client_data->cros_ec_ishtp_cl = cros_ec_ishtp_cl;
	client_data->cl_device = cl_device;

	init_waitqueue_head(&client_data->wait_for_response);

	INIT_WORK(&client_data->work_ishtp_reset,
		  cros_ec_ishtp_cl_reset_handler);
	INIT_WORK(&client_data->work_ec_evt,
		  cros_ec_ishtp_cl_evt_handler);

	rv = cros_ec_ishtp_cl_init(cros_ec_ishtp_cl, 0);
	if (rv)
		goto end_ishtp_cl_init_error;

	ishtp_get_device(cl_device);

	up_write(&init_lock);

	/* Register croc_ec_dev */
	rv = cros_ec_dev_init(client_data);
	if (rv)
		goto end_cros_ec_dev_init_error;

	return 0;

end_cros_ec_dev_init_error:
	ishtp_set_connection_state(cros_ec_ishtp_cl, ISHTP_CL_DISCONNECTING);
	ishtp_cl_disconnect(cros_ec_ishtp_cl);
	ishtp_put_device(cl_device);
	cros_ec_ishtp_cl_deinit(cros_ec_ishtp_cl);
	return rv;

end_ishtp_cl_init_error:
	ishtp_cl_free(cros_ec_ishtp_cl);
end_ishtp_cl_alloc_error:
	up_write(&init_lock);
	return rv;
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
	struct ishtp_cl_data *client_data;
	struct ishtp_cl	*cros_ec_ishtp_cl = ishtp_get_drvdata(cl_device);

	client_data = ishtp_get_client_data(cros_ec_ishtp_cl);

	cancel_work_sync(&client_data->work_ishtp_reset);
	cancel_work_sync(&client_data->work_ec_evt);
	ishtp_set_connection_state(cros_ec_ishtp_cl, ISHTP_CL_DISCONNECTING);
	ishtp_cl_disconnect(cros_ec_ishtp_cl);
	ishtp_put_device(cl_device);
	cros_ec_ishtp_cl_deinit(cros_ec_ishtp_cl);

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

	client_data = ishtp_get_client_data(cros_ec_ishtp_cl);

	schedule_work(&client_data->work_ishtp_reset);

	return 0;
}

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
	struct ishtp_cl_device *cl_device = dev_get_drvdata(device);
	struct ishtp_cl	*cros_ec_ishtp_cl = ishtp_get_drvdata(cl_device);

	client_data = ishtp_get_client_data(cros_ec_ishtp_cl);

	return cros_ec_suspend(client_data->ec_dev);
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
	struct ishtp_cl_device *cl_device = dev_get_drvdata(device);
	struct ishtp_cl	*cros_ec_ishtp_cl = ishtp_get_drvdata(cl_device);

	client_data = ishtp_get_client_data(cros_ec_ishtp_cl);

	return cros_ec_resume(client_data->ec_dev);
}

static SIMPLE_DEV_PM_OPS(cros_ec_ishtp_pm_ops, cros_ec_ishtp_cl_suspend,
			 cros_ec_ishtp_cl_resume);

static struct ishtp_cl_driver	cros_ec_ishtp_cl_driver = {
	.name = "cros-ec-ishtp",
	.guid = &cros_ec_ishtp_guid,
	.probe = cros_ec_ishtp_cl_probe,
	.remove = cros_ec_ishtp_cl_remove,
	.reset = cros_ec_ishtp_cl_reset,
	.driver = {
		.pm = &cros_ec_ishtp_pm_ops,
	},
};

static int __init cros_ec_ishtp_init(void)
{
	return ishtp_cl_driver_register(&cros_ec_ishtp_cl_driver, THIS_MODULE);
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
