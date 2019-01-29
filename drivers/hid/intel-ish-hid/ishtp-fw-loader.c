// SPDX-License-Identifier: GPL-2.0
/*
 * ISHTP client driver for ISH firmware loading
 *
 * Copyright (c) 2018, Intel Corporation.
 */

//TODO: RSK
#define DEBUG					1

#include <linux/debugfs.h>	//TODO: RSK
#include <linux/delay.h>
#include <linux/dmi.h>
#include <linux/firmware.h>
#include <linux/module.h>
#include <linux/pci.h>
#include <linux/property.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <asm/cacheflush.h>

#include "ipc/hw-ish.h"
#include "ishtp/client.h"
#include "ishtp/ishtp-dev.h"

/* ISH TX/RX ring buffer pool size */
#define LOADER_CL_RX_RING_SIZE			32
#define LOADER_CL_TX_RING_SIZE			16

//TODO: RSK: debugfs
#define MY_ISH_DEBUG_FS				1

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

#define to_ishtp_cl_device(d) container_of(d, struct ishtp_cl_device, dev)

/**
 * struct loader_msg_hdr - Command header for ISH Loader commands.
 * @command:		One of the LOADER_CMD* commands. Bit 7 is the response.
 * @status:		Command response status. Non 0, is error condition.
 *
 * This structure is used as header for every command/data sent to ISH
 * Loader.
 */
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
	struct loader_msg_hdr hdr;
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

/**
 * struct ishtp_cl_data - Encapsulate per ISH TP Client
 * @init_done:		Init process completed successfully
 * @flag_xfer_query	LOADER_CMD_XFER_QUERY completed successfully
 * @flag_xfer_frag	LOADER_CMD_XFER_FRAGMENT completed successfully
 * @flag_start		LOADER_CMD_START command completed successfully
 * @suspended:		System is under suspend state or in progress
 * @cmd_resp_wait:	Wait queue for Host FW loading, where the
 *			client send message to ISH FW and wait for response
 * @work_ishtp_reset:	Work queue reset handling
 * @work_fw_load:	Work queue for host FW loading
 * @bad_recv_cnt:	Running count of packets received with error
 *
 * This structure is used to store data per client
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

	/* FW image filename */
	bool filename_set_flag;
	char filename[FILENAME_SIZE];

	/* FW loader properties */
	struct ish_fw_version ish_fw_version;
	u8 protocol_version;
	union loader_version ldr_version;
	struct loader_capability ldr_capability;

	/* Wait queue for ISHFW message event */
	wait_queue_head_t cmd_resp_wait;

	struct work_struct work_ishtp_reset;
	struct work_struct work_fw_load;

	/* Statistics */
	unsigned int bad_recv_cnt;
};

static int load_fw_from_host(struct ishtp_cl_data *client_data);

#if MY_ISH_DEBUG_FS
// Globals
static u32 ish_load_fw_flag = 0;
struct dentry *ish_dbg_fs_dir;
struct ishtp_cl_data *loader_cl_data;

static bool get_firmware_variant(struct ishtp_cl_data *client_data);

static void ish_load_fw_from_host_dbgfs(void)
{
	struct ishtp_cl_data *client_data = loader_cl_data;

	client_data->filename_set_flag = get_firmware_variant(client_data);

	load_fw_from_host(client_data);
}

static int ish_loader_cl_dbg_show(struct seq_file *s, void *unused)
{
        seq_printf(s, "ish_load_fw flag\t : %d\n", ish_load_fw_flag);
        return 0;
}

static ssize_t ish_loader_cl_dbg_write(struct file *file, const char __user
*userbuf, size_t count, loff_t *ppos)
{
	int err = 0;
        u32 val, buf_size;

        buf_size = count < 64 ? count : 64;

        if (kstrtou32_from_user(userbuf, buf_size, 10, &val)) {
                err = -EFAULT;
                goto out_unlock;
        }

        if (!(val == 0 || val == 1)) {
                err = -EINVAL;
                goto out_unlock;
        }

	// 0 -> 1 : Initiate host FW load
	if (ish_load_fw_flag == 0 && val == 1)
		ish_load_fw_from_host_dbgfs();

	ish_load_fw_flag = val;

out_unlock:
        return err == 0 ? count : err;
}

static int ish_loader_cl_dbg_open(struct inode *inode, struct file *file)
{
        return single_open(file, ish_loader_cl_dbg_show, inode->i_private);
}

static const struct file_operations ish_loader_cl_dbg_ops = {
        .open           = ish_loader_cl_dbg_open,
        .read           = seq_read,
	.write		= ish_loader_cl_dbg_write,
        .llseek         = seq_lseek,
        .release        = single_release,
};

static void ish_loader_cl_dbgfs_unregister(void)
{
        debugfs_remove_recursive(ish_dbg_fs_dir);
}

static int ish_loader_cl_dbgfs_register(struct ishtp_cl_data *client_data)
{
        struct dentry *file;

        ish_dbg_fs_dir = debugfs_create_dir("intel_ish", NULL);
        if (IS_ERR_OR_NULL(ish_dbg_fs_dir))
                return -ENOMEM;

        file = debugfs_create_file("ish_load_fw",
                                   S_IFREG | S_IRUGO, ish_dbg_fs_dir,
				   client_data, &ish_loader_cl_dbg_ops);
        if (!file)
                goto err;

        return 0;
err:
	ish_loader_cl_dbgfs_unregister();
        return -ENODEV;
}

//RSK: end of debugfs
#endif

/*
 * Implement ish_fw_filename and ish_fw_load sysfs interfaces to allow for
 * userspace to kick the host FW loading
 */

static int ish_fw_load_via_sysfs;

static ssize_t ish_fw_filename_show(struct device *dev,
				    struct device_attribute *attr, char *buf)
{
	size_t count;
	char *filename;
	struct ishtp_cl_data *client_data;
	struct ishtp_cl_device *cl_device = to_ishtp_cl_device(dev);
	struct ishtp_cl	*loader_ishtp_cl = ishtp_get_drvdata(cl_device);

	client_data = loader_ishtp_cl->client_data;
	filename = client_data->filename;

	if (client_data->filename_set_flag)
		count = snprintf(buf, PAGE_SIZE, "%s\n", filename);
	else
		count = snprintf(buf, PAGE_SIZE, "filename not set\n");

	return count;
}

static ssize_t ish_fw_filename_store(struct device *dev,
				     struct device_attribute *attr,
				     const char *buf, size_t count)
{
	char *filename;
	struct ishtp_cl_data *client_data;
	struct ishtp_cl_device *cl_device = to_ishtp_cl_device(dev);
	struct ishtp_cl	*loader_ishtp_cl = ishtp_get_drvdata(cl_device);

	client_data = loader_ishtp_cl->client_data;
	filename = client_data->filename;

	/* Filename may be set on a previous call, Rewrite it */
	strncpy(filename, buf, count);

	if (filename[count - 1] == '\n')
		filename[count - 1] = '\0';

	client_data->filename_set_flag = true;

	return count;
}

static ssize_t ish_fw_load_store(struct device *dev,
				 struct device_attribute *attr,
				 const char *buf, size_t count)
{
	char *filename;
	char command[80];
	struct ishtp_cl_data *client_data;
	struct ishtp_cl_device *cl_device = to_ishtp_cl_device(dev);
	struct ishtp_cl	*loader_ishtp_cl = ishtp_get_drvdata(cl_device);

	client_data = loader_ishtp_cl->client_data;
	filename = client_data->filename;

	strncpy(command, buf, count);
	if (command[count - 1] == '\n')
		command[count - 1] = '\0';

	if (!strncmp(command, "start", count))
		load_fw_from_host(client_data);

	return count;
}

static DEVICE_ATTR_RW(ish_fw_filename);
static DEVICE_ATTR_WO(ish_fw_load);

/**
 * get_firmware_variant() - Determines the firmware to be loaded for
 *			the platform variant
 * @client_data		client data instance
 * @filename		Returns firmware filename
 *
 * Queries the firmware-name device property string
 *
 * Returns false if the firmware-name device property is
 * unavailable
 */
static bool get_firmware_variant(struct ishtp_cl_data *client_data)
{
//TODO: RSK: Use platform name from smbios for now
#if 0
	int rv;
	const char *val;
	char *filename = client_data->filename;

	struct ishtp_cl_device *cl_device = client_data->cl_device;
	struct device *dev = cl_device->ishtp_dev->devc;

	rv = device_property_read_string(dev, "firmware-name", &val);
	if (rv < 0) {
		dev_err(&cl_device->dev,
			"Require ISH firmware-name device property\n");
		return false;
	}
	snprintf(filename, FILENAME_SIZE, "intel/%s", val);
#else
	char *filename = client_data->filename;
	const char *ish_ip = NULL, *board_name = NULL, *board_version = NULL;
	struct ishtp_cl_device *cl_device = client_data->cl_device;
	unsigned short pci_devid = cl_device->ishtp_dev->pdev->device;

	switch (pci_devid) {
	case SPT_Ax_DEVICE_ID:
		/* Sunrispoint PCH (Skylake & Kabylake SoCs) */
		ish_ip = "3.0";
		break;
	case APL_Ax_DEVICE_ID:
	case GLK_Ax_DEVICE_ID:
		/* Apollolake & Geminilake PCH */
		ish_ip = "4.0";
		break;
	case CNL_Ax_DEVICE_ID:
		/* Canonlake PCH */
		ish_ip = "5.0";
		break;
	default:
		/* Not all SoCs support host FW load for ISH */
		dev_err(&cl_device->dev, "Unsupported SoC PCH devid %04x\n",
			pci_devid);
		return false;
	}

	/* Read Baseboard name & version */
	board_name = dmi_get_system_info(DMI_BOARD_NAME);
	board_version = dmi_get_system_info(DMI_BOARD_VERSION);

	if (board_name && board_version)
		snprintf(filename, FILENAME_SIZE, "intel/ish%s-%s%s-fw.bin",
			 ish_ip, board_name, board_version);
	else
		/* If no Baseboard info available, load "generic" FW */
		snprintf(filename, FILENAME_SIZE, "intel/ish%s-generic-fw.bin",
			 ish_ip);
#endif

	return true;
}

/**
 * report_bad_packets() Report bad packets
 * @loader_ishtp_cl:	Client instance to get stats
 * @recv_buf:		Raw received host interface message
 *
 * Dumps error in case bad packet is received
 */
static void report_bad_packet(struct ishtp_cl *loader_ishtp_cl,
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

static void loader_bad_packet_reset(struct ishtp_cl *loader_ishtp_cl,
				    void *recv_buf)
{
	struct loader_msg_hdr *hdr = recv_buf;
	struct ishtp_cl_data *client_data = loader_ishtp_cl->client_data;

	dev_err(&client_data->cl_device->dev, "BAD packet: Reset ISH\n");
	client_data->bad_recv_cnt++;
	report_bad_packet(loader_ishtp_cl, hdr);
	ish_hw_reset(loader_ishtp_cl->dev);
}

/**
 * process_recv()	Received and parse incoming packet
 * @loader_ishtp_cl:	Client instance to get stats
 * @recv_buf:		Raw received host interface message
 * @data_len:		length of the message
 *
 * Parse the incoming packet. If it is a response packet then it will update
 * per instance flags and wake up the caller waiting to for the response.
 */
static void process_recv(struct ishtp_cl *loader_ishtp_cl,
			 void *recv_buf, size_t data_len)
{
	struct loader_msg_hdr *hdr = recv_buf;
	struct loader_xfer_query_ack *ldr_xfer_query_ack;
	struct ishtp_cl_data *client_data = loader_ishtp_cl->client_data;

	dev_dbg(&client_data->cl_device->dev,
		"%s: command=%02lx is_response=%u status=%02x\n",
		__func__,
		hdr->command & CMD_MASK,
		hdr->command & IS_RESPONSE ? 1 : 0,
		hdr->status);

	/* Sanity checks */
	if (data_len < sizeof(struct loader_msg_hdr)) {
		dev_err(&client_data->cl_device->dev,
			"data size %zu is less than header %zu\n",
			data_len,
			sizeof(struct loader_msg_hdr));
		loader_bad_packet_reset(loader_ishtp_cl, hdr);
		return;
	}

	/* We expect only "response" messages */
	if (!(hdr->command & IS_RESPONSE)) {
		dev_err(&client_data->cl_device->dev,
			"Invalid response to command\n");
		loader_bad_packet_reset(loader_ishtp_cl, hdr);
		return;
	}

	/* Check for error */
	if (hdr->status) {
		dev_err(&client_data->cl_device->dev,
			"Loader returned status %d\n",
			hdr->status);
		loader_bad_packet_reset(loader_ishtp_cl, hdr);
		return;
	}

	switch (hdr->command & CMD_MASK) {
	case LOADER_CMD_XFER_QUERY:
		/* Copy loader properties */
		ldr_xfer_query_ack = recv_buf;
		client_data->ish_fw_version =
				ldr_xfer_query_ack->ish_fw_version;
		client_data->protocol_version =
				ldr_xfer_query_ack->protocol_version;
		client_data->ldr_version =
				ldr_xfer_query_ack->ldr_version;
		client_data->ldr_capability =
				ldr_xfer_query_ack->ldr_capability;

		client_data->flag_xfer_query = true;
		wake_up_interruptible(&client_data->cmd_resp_wait);
		break;

	case LOADER_CMD_XFER_FRAGMENT:
		client_data->flag_xfer_frag = true;
		wake_up_interruptible(&client_data->cmd_resp_wait);
		break;

	case LOADER_CMD_START:
		client_data->flag_start = true;
		wake_up_interruptible(&client_data->cmd_resp_wait);
		break;

	default:
		dev_err(&client_data->cl_device->dev,
			"Invalid command=%02lx\n",
			hdr->command & CMD_MASK);
		loader_bad_packet_reset(loader_ishtp_cl, hdr);
		break;
	}
}

/**
 * loader_cl_event_cb() - bus driver callback for incoming message
 * @device:	Pointer to the the ishtp client device for which this
 *		message is targeted
 *
 * Remove the packet from the list and process the message by calling
 * process_recv
 */
static void loader_cl_event_cb(struct ishtp_cl_device *cl_device)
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
		process_recv(loader_ishtp_cl,
			     rb_in_proc->buffer.data,
			     r_length);

		ishtp_cl_io_rb_recycle(rb_in_proc);
	}
}

/**
 * ish_fw_xfer_ipc()	Loads ISH firmware using ipc-ishtp interface
 * @client_data:	client data instance
 * @fw:			poiner to fw data struct in host memory
 *
 * This function loads the ISH firmware from host to ISH SRAM over the
 * IPC-ISHTP interface
 *
 * Return: 0 on success, non zero on error
 */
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

	/* Break the firmware image into fragments and send as ISHTP payload */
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
			"%s: xfer_mode=%d offset=0x%08x size=0x%08x is_last=%d\n",
			__func__,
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

		wait_event_interruptible_timeout(client_data->cmd_resp_wait,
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
 * ish_fw_xfer_dma()	Loads ISH firmware using dma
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

	if (client_data->ldr_capability.max_dma_buf_size < fw_size) {
		/* Require multiple DMA fragment transfer */
		payload_max_size =
			client_data->ldr_capability.max_dma_buf_size;
	} else {
		/* Transfer image in one go */
		payload_max_size = fw_size;
		/*
		 * Buffer size should be multiple of cacheline size
		 * if it's not, round off to next cacheline boundary
		 */
		if (payload_max_size & (L1_CACHE_BYTES - 1)) {
			payload_max_size &= (L1_CACHE_BYTES - 1);
			payload_max_size += L1_CACHE_BYTES;
		}
	}

	dma_buf = kmalloc(payload_max_size, GFP_DMA32);
	if (!dma_buf) {
		rv = -ENOMEM;
		goto end_error;
	}

	dma_buf_phy = dma_map_single(dev, dma_buf, payload_max_size,
				     DMA_TO_DEVICE);
	if (dma_mapping_error(dev, dma_buf_phy)) {
		dev_err(&client_data->cl_device->dev, "DMA map failed\n");
		rv = -ENOMEM;
		goto end_err_dma_buf_release;
	}

	/* Break the firmware image into fragments */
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

		dma_sync_single_for_device(dev, dma_buf_phy, payload_max_size,
					   DMA_TO_DEVICE);

		/*
		 * FIXIT: Flush cache because the dma_sync_single_for_device()
		 * doesn't seem to do it.
		 */
		clflush_cache_range(dma_buf, payload_max_size);

		ldr_xfer_dma_frag.ddr_phys_addr = (u64)dma_buf_phy;

		dev_dbg(&client_data->cl_device->dev,
			"%s: xfer_mode=%d offset=0x%08x size=0x%08x is_last=%d ddr_phys_addr=0x%016llx\n",
			__func__,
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
			rv = -ECOMM;
			goto end_err_dma_buf_unmap;
		}

		wait_event_interruptible_timeout(client_data->cmd_resp_wait,
						 client_data->flag_xfer_frag,
						 ISHTP_SEND_TIMEOUT);
		if (!client_data->flag_xfer_frag) {
			dev_err(&client_data->cl_device->dev,
				"Timed out for flag_xfer_frag\n");
			rv = -ETIMEDOUT;
			goto end_err_dma_buf_unmap;
		}

		fragment_offset += fragment_size;
	}

end_err_dma_buf_unmap:
	dma_unmap_single(dev, dma_buf_phy, payload_max_size,
			 DMA_TO_DEVICE);
end_err_dma_buf_release:
	kfree(dma_buf);
end_error:
	return rv;
}

/**
 * load_fw_from_host()	Loads ISH firmware from host
 * @client_data:	client data instance
 *
 * This function loads the ISH firmware from host system to ISH sram and
 * starts execution
 *
 * Return: 0 on success, non zero on error
 */
static int load_fw_from_host(struct ishtp_cl_data *client_data)
{
	int rv;
	size_t fw_size;
	const struct firmware *fw = NULL;
	char *filename = client_data->filename;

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

	if (!client_data->filename_set_flag) {
		rv = -EINVAL;
		goto end_error;
	}

	/* Direct load firmware */
	rv = request_firmware(&fw, filename, &client_data->cl_device->dev);
	if (rv < 0)
		goto end_error;

	/* Step 1: Send firmware module properties to loader firmware */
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

	wait_event_interruptible_timeout(client_data->cmd_resp_wait,
					 client_data->flag_xfer_query,
					 ISHTP_SEND_TIMEOUT);
	if (!client_data->flag_xfer_query) {
		dev_err(&client_data->cl_device->dev,
			"Timed out for flag_xfer_query\n");
		rv = -ETIMEDOUT;
		goto end_err_fw_release;
	}

	/* Loader firmware properties */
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

	/* Sanity checks */
	if (client_data->ldr_capability.max_fw_image_size < fw_size) {
		dev_err(&client_data->cl_device->dev,
			"ISH firmware size %zu is greater than Shim loader max supported %d\n",
			fw_size,
			client_data->ldr_capability.max_fw_image_size);
		rv = -EINVAL;
		goto end_err_fw_release;
	}

	/* Buffer size should be multiple of cacheline size */
	if (client_data->ldr_capability.max_dma_buf_size %
			L1_CACHE_BYTES != 0) {
		dev_err(&client_data->cl_device->dev,
			"Shim loader buffer size %d should be multipe of cacheline\n",
			client_data->ldr_capability.max_dma_buf_size);
		rv = -EINVAL;
		goto end_err_fw_release;
	}

	/* Step 2: Send the firmware image to be loaded, to ISH sram */

	/* Use dma mode of transfer if supported */
	if (client_data->ldr_capability.xfer_mode & LOADER_XFER_MODE_DMA) {
		rv = ish_fw_xfer_dma(client_data, fw, fw_size);
		if (rv)
			goto end_err_fw_release;

	/* else use ipc for transfer if supported */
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

	wait_event_interruptible_timeout(client_data->cmd_resp_wait,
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

static int load_fw_from_host_at_boot(struct ishtp_cl_data *client_data)
{
	client_data->filename_set_flag = get_firmware_variant(client_data);

	return load_fw_from_host(client_data);
}

static void load_fw_from_host_handler(struct work_struct *work)
{
	struct ishtp_cl_data *client_data;

	client_data = container_of(work, struct ishtp_cl_data,
				   work_fw_load);
	load_fw_from_host_at_boot(client_data);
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
				loader_cl_event_cb);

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
#if !MY_ISH_DEBUG_FS
	load_fw_from_host(client_data);
#endif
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

	init_waitqueue_head(&client_data->cmd_resp_wait);

	INIT_WORK(&client_data->work_ishtp_reset,
		  loader_ishtp_cl_reset_handler);
	INIT_WORK(&client_data->work_fw_load,
		  load_fw_from_host_handler);

	rv = loader_ishtp_cl_init(loader_ishtp_cl, 0);
	if (rv) {
		ishtp_cl_free(loader_ishtp_cl);
		return rv;
	}
	ishtp_get_device(cl_device);

	client_data->filename_set_flag = false;

	if (ish_fw_load_via_sysfs) {
		/* Register sysfs for loading ISH firmware */
		rv = device_create_file(&client_data->cl_device->dev,
					&dev_attr_ish_fw_filename);
		if (rv) {
			dev_err(&client_data->cl_device->dev,
				"Fail to register ish_fw_filename sysfs\n");
			//TODO goto
			return rv;
		}
		rv = device_create_file(&client_data->cl_device->dev,
					&dev_attr_ish_fw_load);
		if (rv) {
			dev_err(&client_data->cl_device->dev,
				"Fail to register ish_fw_load sysfs\n");
			//TODO goto
			return rv;
		}
	} else {
		/* Schedule workqueue for loading ISH firmware at bootup*/
#if !MY_ISH_DEBUG_FS
		schedule_work(&client_data->work_fw_load);
#endif
	}

#if MY_ISH_DEBUG_FS
	//TODO: RSK: (3) Call via debugfs
	loader_cl_data = client_data;
	rv = ish_loader_cl_dbgfs_register(client_data);
	if (rv < 0)
		return rv;
#endif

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

module_param(ish_fw_load_via_sysfs, int, 0644);
MODULE_PARM_DESC(accel, "1= ISH firwmare is load via sysfs");

MODULE_DESCRIPTION("ISH ISHTP Host FW Loader Client Driver");
MODULE_AUTHOR("Rushikesh S Kadam <rushikesh.s.kadam@intel.com>");

MODULE_LICENSE("GPL v2");
MODULE_ALIAS("ishtp:*");
