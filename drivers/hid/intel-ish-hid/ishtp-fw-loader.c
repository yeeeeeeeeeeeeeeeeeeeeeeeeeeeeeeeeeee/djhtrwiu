// SPDX-License-Identifier: GPL-2.0
/*
 * ISHTP client driver for ISH firmware loading
 *
 * Copyright (c) 2018, Intel Corporation.
 */

#include <linux/delay.h>
#include <linux/dmi.h>
#include <linux/firmware.h>
#include <linux/module.h>
#include <linux/pci.h>
#include <linux/property.h>
#include <linux/sched.h>
#include <linux/slab.h>

#include "ipc/hw-ish.h"
#include "ishtp/client.h"
#include "ishtp/ishtp-dev.h"

/* ISH TX/RX ring buffer pool size */
#define LOADER_CL_RX_RING_SIZE			32
#define LOADER_CL_TX_RING_SIZE			16

/* ISH Loader Protocol Version */
#define LOADER_PROTOCOL_VERSION_1		1

/*
 * ISH Shim Loader reserves 4 Kb buffer in SRAM. The buffer is used
 * to temporarily hold the data transferred from host to Shim FW.
 * Each IPC transfer is 128 bytse (= 4 bytes header + 124 bytes payload)
 * So the 4 Kb buffer can hold at max 32 IPC transfers, with max paylaod
 * of 3968 bytes (= 32 x 124 payload)
 */
#define LOADER_SHIM_IPC_BUF_SIZE		3986

/* ISH Loader Host Commands */
enum ish_loader_commands {
	LOADER_CMD_XFER_QUERY = 0,
	LOADER_CMD_XFER_FRAGMENT,
	LOADER_CMD_START,
};

/* Command bit mask */
#define	CMD_MASK				GENMASK(6, 0)
#define	IS_RESPONSE				BIT(7)

/*
 * ISH firmware max delay for one time sending failure is 1Hz,
 * and firmware will retry 2 times, so 3Hz is used for timeout.
 */
#define ISHTP_SEND_TIMEOUT			(3 * HZ)

/* Loader transfer mode */
#define LOADER_XFER_MODE_DMA			BIT(0)
#define LOADER_XFER_MODE_IPC			BIT(1)

/* ISH Transport Loader client unique GUID */
static const guid_t loader_ishtp_guid =
	GUID_INIT(0xc804d06a, 0x55bd, 0x4ea7,
		  0xad, 0xed, 0x1e, 0x31, 0x22, 0x8c, 0x76, 0xdc);

#define FILENAME_SIZE				255

/**
 * struct loader_msg_hdr - Command header for ISH Loader commands.
 * @command:		One of the LOADER_* commands. Bit 7 is the response.
 * @status:		Command response status. Non 0, is error condition.
 *
 * This structure is used as header for every command/data sent to ISH
 * Loader.
 */

struct ish_fw_version {
	u16 major;
	u16 minor;
	u16 hotfix;
	u16 build;
};

union loader_version {
	u32 value;
	struct {
		u8 major;
		u8 minor;
		u8 hotfix;
		u8 build;
	};
};

struct loader_msg_hdr {
	u8 command;
	u8 reserved[2];
	u8 status;
};

struct loader_capability {
	u32 max_fw_image_size;
	u32 xfer_mode;
	u32 max_dma_buf_size; /* only for dma mode, multiples of 4096 */
};

struct loader_xfer_query {
	struct loader_msg_hdr hdr;
	u32 image_size;
};

struct loader_xfer_query_ack {
	struct loader_msg_hdr hdr;
	struct ish_fw_version ish_fw_version;
	u32 protocol_version;
	union loader_version ldr_version;
	struct loader_capability ldr_capability;
};

struct loader_xfer_fragment {
	struct loader_msg_hdr hdr;
	u32 xfer_mode;
	u32 offset;
	u32 size;
	u32 is_last;
};

struct loader_xfer_fragment_ack {
	struct loader_xfer_fragment fragment;
};

struct loader_xfer_ipc_fragment {
	struct loader_xfer_fragment fragment;
	u8 data[] ____cacheline_aligned; /* variable len payload here */
};

struct loader_xfer_dma_fragment {
	struct loader_xfer_fragment fragment;
	u64 ddr_phys_addr;
} __packed;

struct loader_start {
	struct loader_msg_hdr hdr;
};

/* ISH version for Host FW load */
struct ish_version {
	/* SoC ISH IP version */
	char ish_ip_version[FILENAME_SIZE];
	/* Platform variant */
	char platform_variant[FILENAME_SIZE];
};

/**
 * struct ishtp_cl_data - Encapsulate per ISH TP Client
 * @init_done:		Init process completed successfully
 * @flag_xfer_query	LOADER_CMD_XFER_QUERY completed successfully
 * @flag_xfer_frag	LOADER_CMD_XFER_FRAGMENT completed successfully
 * @flag_start		LOADER_CMD_START command completed successfully
 * @suspended:		System is under suspend state or in progress
 * @ldr_cmd_resp_wait:	Wait queue for Host FW loading, where the
 *			client send message to ISH FW and wait for response
 * @loader_ishtp_cl	ISH transport firmware client information
 * @bad_recv_cnt:	Running count of packets received with error
 *
 * This structure is used to store completion flags per client
 */
struct ishtp_cl_data {
	struct ishtp_cl *loader_ishtp_cl;
	struct ishtp_cl_device *cl_device;

	/* completion flags */
	bool init_done;
	bool flag_xfer_query;
	bool flag_xfer_frag;
	bool flag_start;
	bool suspended;

	/* FW loader properties */
	struct ish_fw_version ish_fw_version;
	u8 protocol_version;
	union loader_version ldr_version;
	struct loader_capability ldr_capability;

	/* Wait queue for ISHFW message event */
	wait_queue_head_t ldr_cmd_resp_wait;

	struct work_struct work_ishtp_reset;
	struct work_struct work_fw_load;

	/* Statistics */
	unsigned int bad_recv_cnt;
};

/**
 * get_ish_hw_version() - Determines the ISH HW IP version
 * @client_data		client data instance
 * @ish_version		Returns ISH HW IP information
 *
 * Returns false if the SoC does not support host FW load
 */
static bool get_ish_hw_version(struct ishtp_cl_data *client_data,
			       struct ish_version *version)
{
	struct ishtp_cl_device *cl_device = client_data->cl_device;
	unsigned short pci_devid = cl_device->ishtp_dev->pdev->device;

	switch (pci_devid) {
	case SPT_Ax_DEVICE_ID:
		/* Sunrispoint PCH (Skylake & Kabylake SoCs) */
		strcpy(version->ish_ip_version, "3.0");
		break;
	case APL_Ax_DEVICE_ID:
	case GLK_Ax_DEVICE_ID:
		/* Apollolake & Geminilake PCH */
		strcpy(version->ish_ip_version, "4.0");
		break;
	case CNL_Ax_DEVICE_ID:
		/* Canonlake PCH */
		strcpy(version->ish_ip_version, "5.0");
		break;
	default:
		/* Not all SoCs support host FW load for ISH */
		dev_err(&cl_device->dev, "Unsupported SoC PCH devid %04x\n",
			pci_devid);
		return false;
	}

	return true;
}

/**
 * get_platform_variant() - Determines the platform variant
 * @client_data		client data instance
 * @ish_version		Returns platform variant information
 *
 * Queries the firmware-name device property, which is a UUID to
 * uniquely identifiy the platform.
 *
 * Returns false if the firmware-name device property is
 * unavailable
 */
static bool get_platform_variant(struct ishtp_cl_data *client_data,
				 struct ish_version *version)
{
//TODO: RSK: Use platform name from smbios for now
#if 0
	int rv;
	const char *val;

	struct ishtp_cl_device *cl_device = client_data->cl_device;
	struct device *dev = cl_device->ishtp_dev->devc;

	rv = device_property_read_string(dev, "firmware-name", &val);
	if (rv < 0) {
		dev_err(&cl_device->dev,
			"Require ISH firmware-name device property\n");
		return false;
	}
#else
	const char *board_name = NULL, *board_version = NULL;

	/* Read Baseboard name & version */
	board_name = dmi_get_system_info(DMI_BOARD_NAME);
	board_version = dmi_get_system_info(DMI_BOARD_VERSION);

	if (board_name && board_version)
		snprintf(version->platform_variant,
			 sizeof(version->platform_variant),
			 "%s%s", board_name, board_version);
	else
		/* If no Baseboard info available, load "generic" FW */
		strcpy(version->platform_variant, "generic");
#endif

	return true;
}

/**
 * loader_report_bad_packets() - Report bad packets
 * @loader_ishtp_cl:	Client instance to get stats
 * @recv_buf:		Raw received host interface message
 *
 * Dumps error in case bad packet is received
 */
static void loader_report_bad_packet(struct ishtp_cl *loader_ishtp_cl,
				     void *recv_buf)
{
	struct loader_msg_hdr *hdr = recv_buf;
	struct ishtp_cl_data *client_data = loader_ishtp_cl->client_data;

	dev_err(&client_data->cl_device->dev,
		"BAD packet: command=%02lx is_response=%u status=%02x total_bad=%u\n",
		hdr->command & CMD_MASK,
		hdr->command & IS_RESPONSE ? 1 : 0,
		hdr->status,
		client_data->bad_recv_cnt);
}

/**
 * ish_loader_process_recv() - Received and parse incoming packet
 * @loader_ishtp_cl:	Client instance to get stats
 * @recv_buf:		Raw received host interface message
 * @data_len:		length of the message
 *
 * Parse the incoming packet. If it is a response packet then it will update
 * per instance flags and wake up the caller waiting to for the response.
 */
static void ish_loader_process_recv(struct ishtp_cl *loader_ishtp_cl,
				    void *recv_buf, size_t data_len)
{
	struct loader_msg_hdr *hdr = recv_buf;
	struct loader_xfer_query_ack *ldr_xfer_query_ack;
	struct ishtp_cl_data *client_data = loader_ishtp_cl->client_data;

	dev_dbg(&client_data->cl_device->dev,
		"command=%02lx is_response=%u status=%02x\n",
		hdr->command & CMD_MASK,
		hdr->command & IS_RESPONSE ? 1 : 0,
		hdr->status);

	/* Sanity checks */
	if (data_len < sizeof(struct loader_msg_hdr)) {
		dev_err(&client_data->cl_device->dev,
			"data size %zu is less than header %zu\n",
			data_len,
			sizeof(struct loader_msg_hdr));
		client_data->bad_recv_cnt++;
		loader_report_bad_packet(loader_ishtp_cl, hdr);
		ish_hw_reset(loader_ishtp_cl->dev);
		return;
	}

	switch (hdr->command & CMD_MASK) {
	case LOADER_CMD_XFER_QUERY:
		ldr_xfer_query_ack = recv_buf;
		/* Sanity checks */
		if (!(ldr_xfer_query_ack->hdr.command & IS_RESPONSE)) {
			dev_err(&client_data->cl_device->dev,
				"Illegal LOADER_CMD_XFER_QUERY response\n");
			client_data->bad_recv_cnt++;
			loader_report_bad_packet(loader_ishtp_cl, hdr);
			ish_hw_reset(loader_ishtp_cl->dev);

		} else if (ldr_xfer_query_ack->hdr.status) {
			dev_err(&client_data->cl_device->dev,
				"LOADER_CMD_XFER_QUERY returned status %d\n",
				hdr->status);
			client_data->bad_recv_cnt++;
			loader_report_bad_packet(loader_ishtp_cl, hdr);
			ish_hw_reset(loader_ishtp_cl->dev);

		} else {
			client_data->ish_fw_version =
					ldr_xfer_query_ack->ish_fw_version;
			client_data->protocol_version =
					ldr_xfer_query_ack->protocol_version;
			client_data->ldr_version =
					ldr_xfer_query_ack->ldr_version;
			client_data->ldr_capability =
					ldr_xfer_query_ack->ldr_capability;

			dev_dbg(&client_data->cl_device->dev,
				"ish_fw_version: major=%d minor=%d hotfix=%d build=%d\n",
				client_data->ish_fw_version.major,
				client_data->ish_fw_version.minor,
				client_data->ish_fw_version.hotfix,
				client_data->ish_fw_version.build);

			dev_dbg(&client_data->cl_device->dev,
				"protocol_version=0x%x loader_version=%d\n",
				client_data->protocol_version,
				client_data->ldr_version.value);

			dev_dbg(&client_data->cl_device->dev,
				"loader_capability: max_fw_image_size=0x%x xfer_mode=%d max_dma_buf_size=0x%x\n",
				client_data->ldr_capability.max_fw_image_size,
				client_data->ldr_capability.xfer_mode,
				client_data->ldr_capability.max_dma_buf_size);

			client_data->flag_xfer_query = true;
			wake_up_interruptible(&client_data->ldr_cmd_resp_wait);
		}

		break;

	case LOADER_CMD_XFER_FRAGMENT:
		/* Sanity checks */
		if (!(hdr->command & IS_RESPONSE)) {
			dev_err(&client_data->cl_device->dev,
				"Illegal LOADER_CMD_XFER_FRAGMENT response\n");
			client_data->bad_recv_cnt++;
			loader_report_bad_packet(loader_ishtp_cl, hdr);
			ish_hw_reset(loader_ishtp_cl->dev);

		} else if (hdr->status) {
			dev_err(&client_data->cl_device->dev,
				"LOADER_CMD_XFER_FRAGMENT returned status %d\n",
				hdr->status);
			client_data->bad_recv_cnt++;
			loader_report_bad_packet(loader_ishtp_cl, hdr);
			ish_hw_reset(loader_ishtp_cl->dev);

		} else {
			client_data->flag_xfer_frag = true;
			wake_up_interruptible(&client_data->ldr_cmd_resp_wait);
		}

		break;

	case LOADER_CMD_START:
		/* Sanity checks */
		if (!(hdr->command & IS_RESPONSE)) {
			dev_err(&client_data->cl_device->dev,
				"Illegal LOADER_CMD_START response\n");
			client_data->bad_recv_cnt++;
			loader_report_bad_packet(loader_ishtp_cl, hdr);
			ish_hw_reset(loader_ishtp_cl->dev);

		} else if (hdr->status) {
			dev_err(&client_data->cl_device->dev,
				"LOADER_CMD_START returned status %d\n",
				hdr->status);
			client_data->bad_recv_cnt++;
			loader_report_bad_packet(loader_ishtp_cl, hdr);
			ish_hw_reset(loader_ishtp_cl->dev);

		} else {
			client_data->flag_start = true;
			wake_up_interruptible(&client_data->ldr_cmd_resp_wait);
		}

		break;

	default:
		dev_err(&client_data->cl_device->dev,
			"Invalid command=%02lx\n",
			hdr->command & CMD_MASK);
		client_data->bad_recv_cnt++;
		loader_report_bad_packet(loader_ishtp_cl, hdr);
		ish_hw_reset(loader_ishtp_cl->dev);
		break;
	}
}

/**
 * ish_loader_cl_event_cb() - bus driver callback for incoming message
 * @device:	Pointer to the the ishtp client device for which this
 *		message is targeted
 *
 * Remove the packet from the list and process the message by calling
 * ish_loader_process_recv
 */
static void ish_loader_cl_event_cb(struct ishtp_cl_device *cl_device)
{
	size_t r_length;
	struct ishtp_cl_rb *rb_in_proc;
	struct ishtp_cl_data *client_data;
	struct ishtp_cl	*loader_ishtp_cl = ishtp_get_drvdata(cl_device);

	client_data = loader_ishtp_cl->client_data;

	while ((rb_in_proc = ishtp_cl_rx_get_rb(loader_ishtp_cl)) != NULL) {
		if (!rb_in_proc->buffer.data)
			return;

		r_length = rb_in_proc->buf_idx;

		/* decide what to do with received data */
		ish_loader_process_recv(loader_ishtp_cl,
					rb_in_proc->buffer.data,
					r_length);

		ishtp_cl_io_rb_recycle(rb_in_proc);
	}
}

static int ish_fw_xfer_ipc(struct ishtp_cl_data *client_data,
			   const struct firmware *fw, size_t fw_size)
{
	int rv = 0;
	u32 fragment_offset, fragment_size;
	u32 buf_max_size, payload_max_size;

	struct loader_xfer_ipc_fragment *ldr_xfer_ipc_frag;
	struct ishtp_cl *loader_ishtp_cl = client_data->loader_ishtp_cl;

	buf_max_size = LOADER_SHIM_IPC_BUF_SIZE;
	payload_max_size = buf_max_size -
				offsetof(struct loader_xfer_ipc_fragment,
					 data);

	ldr_xfer_ipc_frag = kzalloc(buf_max_size, GFP_KERNEL);
	if (!ldr_xfer_ipc_frag) {
		rv = -ENOMEM;
		goto end_error;
	}

	fragment_offset = 0;

	while (fragment_offset < fw_size) {
		client_data->flag_xfer_frag = false;
		ldr_xfer_ipc_frag->fragment.hdr.command =
				LOADER_CMD_XFER_FRAGMENT;
		ldr_xfer_ipc_frag->fragment.offset = fragment_offset;
		ldr_xfer_ipc_frag->fragment.xfer_mode = LOADER_XFER_MODE_IPC;

		if (fw_size - fragment_offset <= payload_max_size) {
			fragment_size = fw_size - fragment_offset;
			ldr_xfer_ipc_frag->fragment.is_last = 1;
		} else {
			fragment_size = payload_max_size;
			ldr_xfer_ipc_frag->fragment.is_last = 0;
		}

		ldr_xfer_ipc_frag->fragment.size = fragment_size;
		memcpy(ldr_xfer_ipc_frag->data,
		       &fw->data[fragment_offset], fragment_size);

		dev_dbg(&client_data->cl_device->dev,
			"ldr_xfer_ipc_frag: xfer_mode=%d offset=0x%08x size=0x%08x is_last=%d\n",
			ldr_xfer_ipc_frag->fragment.xfer_mode,
			ldr_xfer_ipc_frag->fragment.offset,
			ldr_xfer_ipc_frag->fragment.size,
			ldr_xfer_ipc_frag->fragment.is_last);

		rv = ishtp_cl_send(loader_ishtp_cl,
				   (unsigned char *)ldr_xfer_ipc_frag,
				   buf_max_size);
		if (rv) {
			dev_err(&client_data->cl_device->dev,
				"ishtp_cl_send error %d\n", rv);
			goto end_err_mem_release;
		}

		wait_event_interruptible_timeout(client_data->ldr_cmd_resp_wait,
						 client_data->flag_xfer_frag,
						 ISHTP_SEND_TIMEOUT);
		if (!client_data->flag_xfer_frag) {
			dev_err(&client_data->cl_device->dev,
				"Timed out for flag_xfer_frag\n");
			rv = -ETIMEDOUT;
			goto end_err_mem_release;
		}

		fragment_offset += fragment_size;
	}

end_err_mem_release:
	kfree(ldr_xfer_ipc_frag);
end_error:
	return rv;
}

/**
 * ish_fw_xfer_dma() - Loads ISH firmware using dma
 * @client_data:	client data instance
 * @fw:			poiner to fw data struct in host memory
 *
 * This function loads the ISH firmware from host to ISH SRAM using DMA
 *
 * Return: 0 on success, non zero on error
 */
static int ish_fw_xfer_dma(struct ishtp_cl_data *client_data,
			   const struct firmware *fw, size_t fw_size)
{
	int rv = 0;
	u32 fragment_offset, fragment_size;
	u32 payload_max_size;

	struct loader_xfer_dma_fragment ldr_xfer_dma_frag;
	struct ishtp_cl *loader_ishtp_cl = client_data->loader_ishtp_cl;
	struct device *dev = client_data->cl_device->ishtp_dev->devc;

	void *dma_buf;
	dma_addr_t dma_buf_phy;

	if (client_data->ldr_capability.max_dma_buf_size < fw_size)
		/* Require multiple DMA fragment transfer */
		payload_max_size =
			client_data->ldr_capability.max_dma_buf_size;
	else
		/* Transfer image in one go */
		payload_max_size = fw_size;

	dma_buf = dma_alloc_coherent(dev, payload_max_size,
				     &dma_buf_phy, GFP_KERNEL);
	if (!dma_buf) {
		dev_err(&client_data->cl_device->dev, "DMA alloc failed\n");
		goto end_error;
	}

	fragment_offset = 0;

	while (fragment_offset < fw_size) {
		client_data->flag_xfer_frag = false;

		memset(&ldr_xfer_dma_frag, 0,
		       sizeof(struct loader_xfer_dma_fragment));

		ldr_xfer_dma_frag.fragment.hdr.command =
				LOADER_CMD_XFER_FRAGMENT;
		ldr_xfer_dma_frag.fragment.offset = fragment_offset;
		ldr_xfer_dma_frag.fragment.xfer_mode = LOADER_XFER_MODE_DMA;

		if (fw_size - fragment_offset <= payload_max_size) {
			fragment_size = fw_size - fragment_offset;
			ldr_xfer_dma_frag.fragment.is_last = 1;
		} else {
			fragment_size = payload_max_size;
			ldr_xfer_dma_frag.fragment.is_last = 0;
		}

		ldr_xfer_dma_frag.fragment.size = fragment_size;

		memcpy(dma_buf, &fw->data[fragment_offset], fragment_size);

		ldr_xfer_dma_frag.ddr_phys_addr = (u64)dma_buf_phy;

		dev_dbg(&client_data->cl_device->dev,
			"ldr_xfer_dma_frag: xfer_mode=%d offset=0x%08x size=0x%08x is_last=%d ddr_phys_addr=0x%016llx\n",
			ldr_xfer_dma_frag.fragment.xfer_mode,
			ldr_xfer_dma_frag.fragment.offset,
			ldr_xfer_dma_frag.fragment.size,
			ldr_xfer_dma_frag.fragment.is_last,
			ldr_xfer_dma_frag.ddr_phys_addr);

		rv = ishtp_cl_send(loader_ishtp_cl,
				   (unsigned char *)&ldr_xfer_dma_frag,
				   sizeof(struct loader_xfer_dma_fragment));
		if (rv) {
			dev_err(&client_data->cl_device->dev,
				"ishtp_cl_send error %d\n", rv);
			goto end_err_dma_buf_release;
		}

		wait_event_interruptible_timeout(client_data->ldr_cmd_resp_wait,
						 client_data->flag_xfer_frag,
						 ISHTP_SEND_TIMEOUT);
		if (!client_data->flag_xfer_frag) {
			dev_err(&client_data->cl_device->dev,
				"Timed out for flag_xfer_frag\n");
			rv = -ETIMEDOUT;
			goto end_err_dma_buf_release;
		}

		fragment_offset += fragment_size;
	}

end_err_dma_buf_release:
	dma_alloc_coherent(dev, payload_max_size, dma_buf, dma_buf_phy);
end_error:
	return rv;
}

/**
 * ish_load_fw_from_host() - Loads ISH firmware from host
 * @client_data:	client data instance
 *
 * This function loads the ISH firmware from host system to ISH sram and
 * starts execution
 *
 * Return: 0 on success, non zero on error
 */
static int ish_load_fw_from_host(struct ishtp_cl_data *client_data)
{
	int rv;
	size_t fw_size;
	const struct firmware *fw = NULL;
	char filename[FILENAME_SIZE];

	struct ish_version version;
	struct loader_start ldr_start;
	struct loader_xfer_query ldr_xfer_query;
	struct ishtp_cl *loader_ishtp_cl = client_data->loader_ishtp_cl;

	/* Sanity checks */
	if (!client_data->init_done) {
		dev_err(&client_data->cl_device->dev,
			"Flag init_done is false\n");
		rv = -EBUSY;
		goto end_error;
	}

	/*
	 * Traditionally, ISH is used to offload sensor data processing.
	 * However new platforms are being designed with a variety of
	 * ISH offload use-cases (beyond sensing).
	 *
	 * ISH FW will be custom built for these platforms by OEMs & ODMs.
	 *
	 * In this context, the ISH FW image filename to be loaded is
	 * determined by the platform variant.
	 *
	 * Filename format  : ish_fw_<uuid>.bin
	 * Filename example : ish_fw_2cdda608-8dd1-4be3-a233-9f2692aa99cf.bin
	 */
	rv = get_ish_hw_version(client_data, &version);
	if (!rv) {
		rv = -EINVAL;
		goto end_error;
	}

	rv = get_platform_variant(client_data, &version);
	if (!rv) {
		rv = -EINVAL;
		goto end_error;
	}

	snprintf(filename, sizeof(filename), "intel/%s",
		 version.platform_variant);

	/* Direct load firmware */
	rv = request_firmware(&fw, filename, &client_data->cl_device->dev);
	if (rv < 0)
		goto end_error;

	/* Step 1: Send firmware module properties loader-firmware */
	fw_size = fw->size;
	client_data->flag_xfer_query = false;
	memset(&ldr_xfer_query, 0, sizeof(struct loader_xfer_query));
	ldr_xfer_query.hdr.command = LOADER_CMD_XFER_QUERY;
	ldr_xfer_query.image_size = fw_size;
	rv = ishtp_cl_send(loader_ishtp_cl,
			   (unsigned char *)&ldr_xfer_query,
			   sizeof(struct loader_xfer_query));
	if (rv) {
		dev_err(&client_data->cl_device->dev,
			"ishtp_cl_send error %d\n", rv);
		goto end_err_fw_release;
	}

	wait_event_interruptible_timeout(client_data->ldr_cmd_resp_wait,
					 client_data->flag_xfer_query,
					 ISHTP_SEND_TIMEOUT);
	if (!client_data->flag_xfer_query) {
		dev_err(&client_data->cl_device->dev,
			"Timed out for flag_xfer_query\n");
		rv = -ETIMEDOUT;
		goto end_err_fw_release;
	}

	/* Sanity checks */
	if (client_data->ldr_capability.max_fw_image_size < fw_size) {
		dev_err(&client_data->cl_device->dev,
			"FW size %zu is greater than Shim loader max supported %d\n",
			fw_size,
			client_data->ldr_capability.max_fw_image_size);
		rv = -EINVAL;
		goto end_err_fw_release;
	}

	/* Step 2: Send the firmware image to be loaded, to ISH sram */

	/* Use dma for FW loading if supported */
	if (client_data->ldr_capability.xfer_mode & LOADER_XFER_MODE_DMA) {
		rv = ish_fw_xfer_dma(client_data, fw, fw_size);
		if (rv)
			goto end_err_fw_release;

	/* else use ipc for FW loading if supported */
	} else if (client_data->ldr_capability.xfer_mode &
				LOADER_XFER_MODE_IPC) {
		rv = ish_fw_xfer_ipc(client_data, fw, fw_size);
		if (rv)
			goto end_err_fw_release;

	} else {
		dev_err(&client_data->cl_device->dev,
			"neither ipc nor dma mode of operation selected\n");
		rv = -EINVAL;
		goto end_err_fw_release;
	}

	/* Step 3: Send LOADER_CMD_START */

	client_data->flag_start = false;
	memset(&ldr_start, 0, sizeof(struct loader_start));
	ldr_start.hdr.command = LOADER_CMD_START;

	rv = ishtp_cl_send(loader_ishtp_cl,
			   (unsigned char *)&ldr_start,
			   sizeof(struct loader_start));
	if (rv) {
		dev_err(&client_data->cl_device->dev,
			"ishtp_cl_send error %d\n", rv);
		goto end_err_fw_release;
	}

	wait_event_interruptible_timeout(client_data->ldr_cmd_resp_wait,
					 client_data->flag_start,
					 ISHTP_SEND_TIMEOUT);
	if (!client_data->flag_start) {
		dev_err(&client_data->cl_device->dev,
			"Timed out for flag_start\n");
		rv = -ETIMEDOUT;
		goto end_err_fw_release;
	}

	release_firmware(fw);
	dev_info(&client_data->cl_device->dev, "ISH firmware loaded\n");
	return 0;

end_err_fw_release:
	release_firmware(fw);
end_error:
	dev_err(&client_data->cl_device->dev,
		"ISH host firmware load failed %d\n", rv);
	return rv;
}

static void ish_load_fw_from_host_handler(struct work_struct *work)
{
	struct ishtp_cl_data *client_data;

	client_data = container_of(work, struct ishtp_cl_data,
				   work_fw_load);
	ish_load_fw_from_host(client_data);
}

/**
 * loader_ishtp_cl_init() - Init function for ISHTP client
 * @loader_ishtp_cl:	ISHTP client instance
 * @reset:		true if called for init after reset
 *
 * This function complete the initializtion of the client.
 *
 * Return: 0 on success, non zero on error
 */
static int loader_ishtp_cl_init(struct ishtp_cl *loader_ishtp_cl, int reset)
{
	struct ishtp_device *dev;
	struct ishtp_cl_data *client_data = loader_ishtp_cl->client_data;
	struct ishtp_fw_client *fw_client;
	int rv;

	dev_dbg(&client_data->cl_device->dev, "reset flag: %d\n", reset);

	rv = ishtp_cl_link(loader_ishtp_cl, ISHTP_HOST_CLIENT_ID_ANY);
	if (rv) {
		dev_err(&client_data->cl_device->dev,
			"ishtp_cl_link failed\n");
		return	-ENOMEM;
	}

	client_data->init_done = 0;

	dev = loader_ishtp_cl->dev;

	/* Connect to FW client */
	loader_ishtp_cl->rx_ring_size = LOADER_CL_RX_RING_SIZE;
	loader_ishtp_cl->tx_ring_size = LOADER_CL_TX_RING_SIZE;

	fw_client = ishtp_fw_cl_get_client(dev, &loader_ishtp_guid);
	if (!fw_client) {
		dev_err(&client_data->cl_device->dev,
			"ish client uuid not found\n");
		return -ENOENT;
	}

	loader_ishtp_cl->fw_client_id = fw_client->client_id;
	loader_ishtp_cl->state = ISHTP_CL_CONNECTING;

	rv = ishtp_cl_connect(loader_ishtp_cl);
	if (rv) {
		dev_err(&client_data->cl_device->dev,
			"client connect fail\n");
		goto err_cl_unlink;
	}

	dev_dbg(&client_data->cl_device->dev, "client connected\n");

	/* Register read callback */
	ishtp_register_event_cb(loader_ishtp_cl->device,
				ish_loader_cl_event_cb);

	client_data->init_done = 1;
	client_data->suspended = false;
	dev_dbg(&client_data->cl_device->dev, "successful init\n");

	return 0;

err_cl_unlink:
	ishtp_cl_unlink(loader_ishtp_cl);
	return rv;
}

/**
 * loader_ishtp_cl_deinit() - Deinit function for ISHTP client
 * @loader_ishtp_cl:	ISHTP client instance
 *
 * Unlink and free loader client
 */
static void loader_ishtp_cl_deinit(struct ishtp_cl *loader_ishtp_cl)
{
	ishtp_cl_unlink(loader_ishtp_cl);
	ishtp_cl_flush_queues(loader_ishtp_cl);

	/* disband and free all Tx and Rx client-level rings */
	ishtp_cl_free(loader_ishtp_cl);
}

static void loader_ishtp_cl_reset_handler(struct work_struct *work)
{
	struct ishtp_cl_data *client_data;
	struct ishtp_cl *loader_ishtp_cl;
	struct ishtp_cl_device *cl_device;
	int rv;

	client_data = container_of(work, struct ishtp_cl_data,
				   work_ishtp_reset);

	loader_ishtp_cl = client_data->loader_ishtp_cl;
	cl_device = client_data->cl_device;

	dev_dbg(&cl_device->dev, "%s\n", __func__);

	loader_ishtp_cl_deinit(loader_ishtp_cl);

	loader_ishtp_cl = ishtp_cl_allocate(cl_device->ishtp_dev);
	if (!loader_ishtp_cl)
		return;

	ishtp_set_drvdata(cl_device, loader_ishtp_cl);
	loader_ishtp_cl->client_data = client_data;
	client_data->loader_ishtp_cl = loader_ishtp_cl;

	rv = loader_ishtp_cl_init(loader_ishtp_cl, 1);
	if (rv) {
		dev_err(&client_data->cl_device->dev, "Reset Failed\n");
		return;
	}

	/* ISH firmware loading from host */
	ish_load_fw_from_host(client_data);
}

/**
 * loader_ishtp_cl_probe() - ISHTP client driver probe
 * @cl_device:		ISHTP client device instance
 *
 * This function gets called on device create on ISHTP bus
 *
 * Return: 0 on success, non zero on error
 */
static int loader_ishtp_cl_probe(struct ishtp_cl_device *cl_device)
{
	struct ishtp_cl *loader_ishtp_cl;
	struct ishtp_cl_data *client_data;
	int rv;

	if (!cl_device)
		return	-ENODEV;

	if (uuid_le_cmp(loader_ishtp_guid,
			cl_device->fw_client->props.protocol_name) != 0)
		return	-ENODEV;

	client_data = devm_kzalloc(&cl_device->dev, sizeof(*client_data),
				   GFP_KERNEL);
	if (!client_data)
		return -ENOMEM;

	loader_ishtp_cl = ishtp_cl_allocate(cl_device->ishtp_dev);
	if (!loader_ishtp_cl)
		return -ENOMEM;

	ishtp_set_drvdata(cl_device, loader_ishtp_cl);
	loader_ishtp_cl->client_data = client_data;
	client_data->loader_ishtp_cl = loader_ishtp_cl;
	client_data->cl_device = cl_device;

	init_waitqueue_head(&client_data->ldr_cmd_resp_wait);

	INIT_WORK(&client_data->work_ishtp_reset,
		  loader_ishtp_cl_reset_handler);
	INIT_WORK(&client_data->work_fw_load,
		  ish_load_fw_from_host_handler);

	rv = loader_ishtp_cl_init(loader_ishtp_cl, 0);
	if (rv) {
		ishtp_cl_free(loader_ishtp_cl);
		return rv;
	}
	ishtp_get_device(cl_device);

	/* ISH firmware loading from host */
	schedule_work(&client_data->work_fw_load);

	return 0;
}

/**
 * loader_ishtp_cl_remove() - ISHTP client driver remove
 * @cl_device:		ISHTP client device instance
 *
 * This function gets called on device remove on ISHTP bus
 *
 * Return: 0
 */
static int loader_ishtp_cl_remove(struct ishtp_cl_device *cl_device)
{
	struct ishtp_cl	*loader_ishtp_cl = ishtp_get_drvdata(cl_device);

	loader_ishtp_cl->state = ISHTP_CL_DISCONNECTING;
	ishtp_cl_disconnect(loader_ishtp_cl);
	ishtp_put_device(cl_device);
	loader_ishtp_cl_deinit(loader_ishtp_cl);
	loader_ishtp_cl = NULL;

	return 0;
}

/**
 * loader_ishtp_cl_reset() - ISHTP client driver reset
 * @cl_device:		ISHTP client device instance
 *
 * This function gets called on device reset on ISHTP bus
 *
 * Return: 0
 */
static int loader_ishtp_cl_reset(struct ishtp_cl_device *cl_device)
{
	struct ishtp_cl_data *client_data;
	struct ishtp_cl	*loader_ishtp_cl = ishtp_get_drvdata(cl_device);

	client_data = loader_ishtp_cl->client_data;

	dev_dbg(&client_data->cl_device->dev, "%s\n", __func__);

	schedule_work(&client_data->work_ishtp_reset);

	return 0;
}

#define to_ishtp_cl_device(d) container_of(d, struct ishtp_cl_device, dev)

/**
 * loader_ishtp_cl_suspend() - ISHTP client driver suspend
 * @device:	device instance
 *
 * This function gets called on system suspend
 *
 * Return: 0
 */
static int __maybe_unused loader_ishtp_cl_suspend(struct device *device)
{
	struct ishtp_cl_data *client_data;
	struct ishtp_cl_device *cl_device = to_ishtp_cl_device(device);
	struct ishtp_cl	*loader_ishtp_cl = ishtp_get_drvdata(cl_device);

	client_data = loader_ishtp_cl->client_data;

	client_data->suspended = true;

	return 0;
}

/**
 * loader_ishtp_cl_resume() - ISHTP client driver resume
 * @device:	device instance
 *
 * This function gets called on system resume
 *
 * Return: 0
 */
static int __maybe_unused loader_ishtp_cl_resume(struct device *device)
{
	struct ishtp_cl_data *client_data;
	struct ishtp_cl_device *cl_device = to_ishtp_cl_device(device);
	struct ishtp_cl	*loader_ishtp_cl = ishtp_get_drvdata(cl_device);

	client_data = loader_ishtp_cl->client_data;

	client_data->suspended = false;

	return 0;
}

static SIMPLE_DEV_PM_OPS(loader_ishtp_pm_ops, loader_ishtp_cl_suspend,
			 loader_ishtp_cl_resume);

static struct ishtp_cl_driver	loader_ishtp_cl_driver = {
	.name = "ish-loader",
	.probe = loader_ishtp_cl_probe,
	.remove = loader_ishtp_cl_remove,
	.reset = loader_ishtp_cl_reset,
	.driver = {
		.pm = &loader_ishtp_pm_ops,
	},
};

static int __init ish_loader_init(void)
{
	/* Register ISHTP client device driver with ISHTP Bus */
	return ishtp_cl_driver_register(&loader_ishtp_cl_driver);
}

static void __exit ish_loader_exit(void)
{
	ishtp_cl_driver_unregister(&loader_ishtp_cl_driver);
}

late_initcall(ish_loader_init);
module_exit(ish_loader_exit);

MODULE_DESCRIPTION("ISH ISHTP Host FW Loader Client Driver");
MODULE_AUTHOR("Rushikesh S Kadam <rushikesh.s.kadam@intel.com>");

MODULE_LICENSE("GPL v2");
MODULE_ALIAS("ishtp:*");
