// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright 2023-2024 Google LLC.
 * Author: Paweł Anikiel <panikiel@google.com>
 */

#include <linux/crc-dp.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <media/v4l2-dv-timings.h>
#include <media/v4l2-subdev.h>
#include <drm/display/drm_dp.h>
#include <drm/display/drm_dp_mst.h>
#include "intel-dprx-nl.h"

#define DPRX_RX_CONTROL		0x000
#define DPRX_RX_STATUS		0x001
#define DPRX0_MSA		0x020
#define DPRX1_MSA		0x040
#define DPRX2_MSA		0x060
#define DPRX3_MSA		0x080
#define MSA_HTOTAL		0x2
#define MSA_VTOTAL		0x3
#define MSA_HSP			0x4
#define MSA_HSW			0x5
#define MSA_HSTART		0x6
#define MSA_VSTART		0x7
#define MSA_VSP			0x8
#define MSA_VSW			0x9
#define MSA_HWIDTH		0xa
#define MSA_VHEIGHT		0xb
#define MSA_VBID		0xf
#define DPRX_MST_CONTROL1	0x0a0
#define DPRX_MST_STATUS1	0x0a1
#define DPRX_MST_VCPTAB0	0x0a2
#define DPRX_AUX_CONTROL	0x100
#define DPRX_AUX_STATUS		0x101
#define DPRX_AUX_COMMAND	0x102
#define DPRX_AUX_HPD		0x119

#define DPRX_IRQ_MASK	0x8
#define DPRX_IRQ_CLR	0xc
#define DPRX_IRQ_AUX	0x1

#define INTEL_DPRX_MAX_EDID_BLOCKS 4

struct intel_dprx_training_control {
	u8 volt_swing;
	u8 pre_emph;
	bool max_swing;
	bool max_pre_emph;
};

struct intel_dprx_sink {
	u8 edid[128 * INTEL_DPRX_MAX_EDID_BLOCKS];
	int blocks;
	int offset;
	int segment;
};

struct msg_transaction_rxbuf {
	u8 buf[256];
	int len;
};

struct msg_transaction_txbuf {
	u8 buf[256];
	int len;
	int written;
};

struct msg_transaction_meta {
	u8 lct;
	u8 rad[8];
	bool seqno;
};

struct intel_dprx {
	struct device *dev;
	void __iomem *iobase;
	void __iomem *iobase_irq;

	struct v4l2_subdev subdev;
	struct media_pad pads[4];

	struct intel_dprx_sink sinks[4];

	u8 has_mst;
	u8 sink_count;

	u8 guid[16];

	struct intel_dprx_training_control training_control[4];

	u8 payload_allocate_set;
	u8 payload_allocate_start_time_slot;
	u8 payload_allocate_time_slot_count;
	u8 payload_table[64];
	u8 payload_table_updated;

	u8  payload_id[4];
	u32 payload_pbn[4];
	u32 payload_pbn_total;

	u8 irq_vector;

	u8 down_req_buf[48];
	u8 down_rep_buf[48];

	struct msg_transaction_rxbuf mt_rxbuf[2];
	struct msg_transaction_txbuf mt_txbuf[2];
	struct msg_transaction_meta mt_meta[2];
	bool mt_seqno;
	bool mt_pending;
	bool down_rep_pending;
};

struct aux_buf {
	u8 data[20];
	int len;
};

struct aux_msg {
	u8 cmd;
	u32 addr;
	u8 len;
	u8 data[16];
};

struct sideband_msg {
	u8 lct;
	u8 lcr;
	u8 rad[8];
	bool broadcast;
	bool path_msg;
	bool somt;
	bool eomt;
	bool seqno;

	u8 body[48];
	u8 body_len;
};

static void dprx_write(struct intel_dprx *dprx, int addr, u32 val)
{
	writel(val, dprx->iobase + (addr * 4));
}

static u32 dprx_read(struct intel_dprx *dprx, int addr)
{
	return readl(dprx->iobase + (addr * 4));
}

static void intel_dprx_set_hpd(struct intel_dprx *dprx, int val)
{
	u32 reg;

	reg = dprx_read(dprx, DPRX_AUX_HPD);
	reg &= ~(1 << 11);
	reg |= (val & 1) << 11;
	dprx_write(dprx, DPRX_AUX_HPD, reg);
}

static void intel_dprx_pulse_hpd(struct intel_dprx *dprx)
{
	u32 reg;

	reg = dprx_read(dprx, DPRX_AUX_HPD);
	reg |= 1 << 12;
	dprx_write(dprx, DPRX_AUX_HPD, reg);
}

void intel_dprx_clear_vc_payload_table(struct intel_dprx *dprx)
{
	u32 reg;
	int i;

	memset(dprx->payload_table, 0, 64);

	for (i = 0; i < 8; i++)
		dprx_write(dprx, DPRX_MST_VCPTAB0 + i, 0);

	/* set VCP_IDx and VCPTAB_UPD_FORCE */
	reg = dprx_read(dprx, DPRX_MST_CONTROL1);
	reg &= ~(0xffff << 4);
	reg |= 1 << 31;
	dprx_write(dprx, DPRX_MST_CONTROL1, reg);
}

void intel_dprx_set_vc_payload_table(struct intel_dprx *dprx)
{
	int i, j;
	u32 reg;
	u8 val;

	/*
	 * The IP core only accepts VC payload IDs of 1-4. Thus, we need to
	 * remap the 1-63 range allowed by DisplayPort into 1-4. However, some
	 * hosts first set the VC payload table and then allocate the VC
	 * payload IDs, which means we can't remap the range immediately.
	 *
	 * It is probably possible to force a VC payload table update (without
	 * waiting for a ACT trigger) when the IDs change, but for now we just
	 * ignore IDs higher than 4.
	 */

	for (i = 0; i < 8; i++) {
		reg = 0;
		for (j = 0; j < 8; j++) {
			val = dprx->payload_table[i*8+j];
			if (val <= 4)
				reg |= val << (j * 4);
		}
		dprx_write(dprx, DPRX_MST_VCPTAB0 + i, reg);
	}

	/* set VCPTAB_UPD_REQ */
	reg = dprx_read(dprx, DPRX_MST_CONTROL1);
	reg |= 1 << 30;
	dprx_write(dprx, DPRX_MST_CONTROL1, reg);
}

static void intel_dprx_set_vc_ids(struct intel_dprx *dprx)
{
	u32 reg;
	int i;

	reg = dprx_read(dprx, DPRX_MST_CONTROL1);
	reg &= ~(0xffff << 4);
	for (i = 0; i < 4; i++) {
		if (dprx->payload_id[i] <= 4)
			reg |= dprx->payload_id[i] << ((i + 1) * 4);
	}
	dprx_write(dprx, DPRX_MST_CONTROL1, reg);
}

static void intel_dprx_allocate_vc_payload(struct intel_dprx *dprx, u8 start, u8 count, u8 id)
{
	if (count > 64 - start)
		count = 64 - start;
	memset(dprx->payload_table + start, id, count);
}

static void intel_dprx_deallocate_vc_payload(struct intel_dprx *dprx, int start, u8 id)
{
	u8 to = start;
	u8 i;

	for (i = start; i < 64; i++) {
		if (dprx->payload_table[i] == id)
			dprx->payload_table[i] = 0;
		else
			dprx->payload_table[to++] = dprx->payload_table[i];
	}
}

static u32 intel_dprx_full_pbn(struct intel_dprx *dprx)
{
	u32 reg;
	u32 lane_count;
	u32 link_rate;

	reg = dprx_read(dprx, DPRX_RX_CONTROL);
	lane_count = reg & 0x1f;
	link_rate = (reg >> 16) & 0xff;

	return lane_count * link_rate * 32;
}

static int intel_dprx_port_number_to_sink_idx(struct intel_dprx *dprx, u8 port_number)
{
	if (port_number < 8 || port_number >= 8 + dprx->sink_count)
		return -1;

	return port_number - 8;
}

static void intel_dprx_wait_rx_busy(struct intel_dprx *dprx)
{
	while ((dprx_read(dprx, DPRX_RX_STATUS) >> 17) & 0x1)
		;
}

/* TODO: reference to table in spec */
static void intel_dprx_training_control_next(struct intel_dprx_training_control *ctl,
					     u8 *next_volt_swing, u8 *next_pre_emph)
{
	u8 volt_swing = ctl->volt_swing;
	u8 pre_emph = ctl->pre_emph;

	pre_emph++;
	if (pre_emph > 2) {
		volt_swing++;
		pre_emph = 0;
	}

	if (volt_swing > 2 || (volt_swing == 2 && pre_emph == 2)) {
		volt_swing = 0;
		pre_emph = 0;
	}

	*next_volt_swing = volt_swing;
	*next_pre_emph = pre_emph;
}





static int intel_dprx_i2c_read(struct intel_dprx_sink *sink, u8 addr, u8 *buf, int len)
{
	int offset;

	if (addr == 0x50) {
		offset = sink->offset + sink->segment * 256;
		if (len + offset > sink->blocks * 128)
			return -1;
		memcpy(buf, sink->edid + offset, len);
		sink->offset += len;
	} else if (addr == 0x30) {
		if (len == 1)
			buf[0] = sink->segment;
		else if (len > 1)
			return -1;
	}

	return 0;
}

static int intel_dprx_i2c_write(struct intel_dprx_sink *sink, u8 addr, u8 *buf, int len)
{
	if (addr == 0x50) {
		if (len == 1)
			sink->offset = buf[0];
		else if (len > 1)
			return -1;
	} else if (addr == 0x30) {
		if (len == 1)
			sink->segment = buf[0];
		else if (len > 1)
			return -1;
	} else {
		return -1;
	}

	return 0;
}







static void intel_dprx_write_nak(struct intel_dprx *dprx,
		struct drm_dp_sideband_msg_reply_body *rep,
		u8 req_type, u8 reason)
{
	rep->reply_type = DP_SIDEBAND_REPLY_NAK;
	rep->req_type = req_type;

	memcpy(rep->u.nak.guid, dprx->guid, 16);
	rep->u.nak.reason = reason;
	rep->u.nak.nak_data = 0;
}

static void intel_dprx_execute_link_address(struct intel_dprx *dprx,
					    struct drm_dp_sideband_msg_req_body *req,
					    struct drm_dp_sideband_msg_reply_body *rep)
{
	struct drm_dp_link_address_ack_reply *link_address = &rep->u.link_addr;
	struct drm_dp_link_addr_reply_port *port = link_address->ports;
	int i;

	rep->reply_type = DP_SIDEBAND_REPLY_ACK;
	rep->req_type = DP_LINK_ADDRESS;

	memcpy(link_address->guid, dprx->guid, 16);
	link_address->nports = dprx->sink_count + 1;

	port->input_port = true;
	port->peer_device_type = DP_PEER_DEVICE_SOURCE_OR_SST;
	port->port_number = 0;
	port->mcs = false;
	port->ddps = true;
	port++;

	for (i = 0; i < dprx->sink_count; i++) {
		port->input_port = false;
		port->port_number = i + 8;
		port->mcs = false;
		if (dprx->sinks[i].blocks > 0) {
			port->peer_device_type = DP_PEER_DEVICE_SST_SINK;
			port->ddps = true;
		} else {
			port->peer_device_type = DP_PEER_DEVICE_NONE;
			port->ddps = false;
		}
		port->legacy_device_plug_status = false;
		port->dpcd_revision = 0;
		memset(port->peer_guid, 0, 16);
		port->num_sdp_streams = 0;
		port->num_sdp_stream_sinks = 0;
		port++;
	}
}

static void intel_dprx_execute_connection_status_notify(struct intel_dprx *dprx,
							struct drm_dp_sideband_msg_req_body *req,
							struct drm_dp_sideband_msg_reply_body *rep)
{
	intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_BAD_PARAM);
}

static void intel_dprx_execute_enum_path_resources(struct intel_dprx *dprx,
						   struct drm_dp_sideband_msg_req_body *req,
						   struct drm_dp_sideband_msg_reply_body *rep)
{
	u32 full_pbn;
	int sink_idx;

	full_pbn = intel_dprx_full_pbn(dprx);
	sink_idx = intel_dprx_port_number_to_sink_idx(dprx, req->u.port_num.port_number);
	if (sink_idx == -1) {
		intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_BAD_PARAM);
		return;
	}

	rep->reply_type = DP_SIDEBAND_REPLY_ACK;
	rep->req_type = DP_ENUM_PATH_RESOURCES;

	rep->u.path_resources.port_number = req->u.port_num.port_number;
	rep->u.path_resources.fec_capable = false;
	rep->u.path_resources.full_payload_bw_number = full_pbn;
	if (dprx->payload_pbn_total > full_pbn)
		rep->u.path_resources.avail_payload_bw_number = 0;
	else
		rep->u.path_resources.avail_payload_bw_number = full_pbn - dprx->payload_pbn_total;
}

static void intel_dprx_execute_allocate_payload(struct intel_dprx *dprx,
						struct drm_dp_sideband_msg_req_body *req,
						struct drm_dp_sideband_msg_reply_body *rep)
{
	struct drm_dp_allocate_payload *a_req = &req->u.allocate_payload;
	struct drm_dp_allocate_payload_ack_reply *a_rep = &rep->u.allocate_payload;
	u32 full_pbn;
	int sink_idx;

	full_pbn = intel_dprx_full_pbn(dprx);
	sink_idx = intel_dprx_port_number_to_sink_idx(dprx, a_req->port_number);
	if (sink_idx == -1) {
		intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_BAD_PARAM);
		return;
	}

	if (a_req->vcpi == 0) {
		intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_BAD_PARAM);
		return;
	}

	if (a_req->pbn > 0) {
		if (dprx->payload_pbn[sink_idx] == 0) {
			/* New payload ID */
			dprx->payload_id[sink_idx] = a_req->vcpi;
		} else {
			/* At most one payload ID is allowed per sink */
			if (dprx->payload_id[sink_idx] != a_req->vcpi) {
				intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_ALLOCATE_FAIL);
				return;
			}
		}
	}
	dprx->payload_pbn_total -= dprx->payload_pbn[sink_idx];
	dprx->payload_pbn_total += a_req->pbn;
	dprx->payload_pbn[sink_idx] = a_req->pbn;

	intel_dprx_set_vc_ids(dprx);

	rep->reply_type = DP_SIDEBAND_REPLY_ACK;
	rep->req_type = DP_ALLOCATE_PAYLOAD;

	a_rep->port_number = a_req->port_number;
	a_rep->vcpi = a_req->vcpi;
	a_rep->allocated_pbn = a_req->pbn;
}

static void intel_dprx_execute_query_payload(struct intel_dprx *dprx,
					     struct drm_dp_sideband_msg_req_body *req,
					     struct drm_dp_sideband_msg_reply_body *rep)
{
	intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_BAD_PARAM);
}

static void intel_dprx_execute_resource_status_notify(struct intel_dprx *dprx,
						      struct drm_dp_sideband_msg_req_body *req,
						      struct drm_dp_sideband_msg_reply_body *rep)
{
	intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_BAD_PARAM);
}

static void intel_dprx_execute_clear_payload_id_table(struct intel_dprx *dprx,
						      struct drm_dp_sideband_msg_req_body *req,
						      struct drm_dp_sideband_msg_reply_body *rep)
{
	rep->reply_type = DP_SIDEBAND_REPLY_ACK;
	rep->req_type = DP_CLEAR_PAYLOAD_ID_TABLE;

	intel_dprx_clear_vc_payload_table(dprx);
}

static void intel_dprx_execute_remote_dpcd_read(struct intel_dprx *dprx,
						struct drm_dp_sideband_msg_req_body *req,
						struct drm_dp_sideband_msg_reply_body *rep)
{
	struct drm_dp_remote_dpcd_read *read_req = &req->u.dpcd_read;
	struct drm_dp_remote_dpcd_read_ack_reply *read_rep = &rep->u.remote_dpcd_read_ack;
	int sink_idx;

	sink_idx = intel_dprx_port_number_to_sink_idx(dprx, read_req->port_number);
	if (sink_idx == -1) {
		intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_BAD_PARAM);
		return;
	}

	rep->reply_type = DP_SIDEBAND_REPLY_ACK;
	rep->req_type = DP_REMOTE_DPCD_READ;

	read_rep->port_number = read_req->port_number;
	read_rep->num_bytes = read_req->num_bytes;
	memset(read_rep->bytes, 0, read_req->num_bytes);
}

static void intel_dprx_execute_remote_dpcd_write(struct intel_dprx *dprx,
						 struct drm_dp_sideband_msg_req_body *req,
						 struct drm_dp_sideband_msg_reply_body *rep)
{
	int sink_idx;

	sink_idx = intel_dprx_port_number_to_sink_idx(dprx, req->u.dpcd_write.port_number);
	if (sink_idx == -1) {
		intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_BAD_PARAM);
		return;
	}

	rep->reply_type = DP_SIDEBAND_REPLY_ACK;
	rep->req_type = DP_REMOTE_DPCD_WRITE;

	rep->u.remote_dpcd_write_ack.port_number = req->u.dpcd_write.port_number;
}

static void intel_dprx_execute_remote_i2c_read(struct intel_dprx *dprx,
					       struct drm_dp_sideband_msg_req_body *req,
					       struct drm_dp_sideband_msg_reply_body *rep)
{
	struct drm_dp_remote_i2c_read *read_req = &req->u.i2c_read;
	struct drm_dp_remote_i2c_read_ack_reply *read_rep = &rep->u.remote_i2c_read_ack;
	struct drm_dp_remote_i2c_read_tx *tx;
	struct intel_dprx_sink *sink;
	int sink_idx;
	int res;
	int i;

	sink_idx = intel_dprx_port_number_to_sink_idx(dprx, read_req->port_number);
	if (sink_idx == -1) {
		intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_BAD_PARAM);
		return;
	}
	sink = &dprx->sinks[sink_idx];

	for (i = 0; i < read_req->num_transactions; i++) {
		tx = &read_req->transactions[i];
		res = intel_dprx_i2c_write(sink, tx->i2c_dev_id, tx->bytes, tx->num_bytes);
		if (res) {
			intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_I2C_NAK);
			return;
		}
	}

	res = intel_dprx_i2c_read(sink, read_req->read_i2c_device_id, read_rep->bytes, read_req->num_bytes_read);
	if (res) {
		intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_I2C_NAK);
		return;
	}

	rep->reply_type = DP_SIDEBAND_REPLY_ACK;
	rep->req_type = DP_REMOTE_I2C_READ;

	read_rep->port_number = read_req->port_number;
	read_rep->num_bytes = read_req->num_bytes_read;
	/* read_rep->bytes already filled */
}

static void intel_dprx_execute_remote_i2c_write(struct intel_dprx *dprx,
						struct drm_dp_sideband_msg_req_body *req,
						struct drm_dp_sideband_msg_reply_body *rep)
{
	intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_BAD_PARAM);
}

static void intel_dprx_execute_power_up_phy(struct intel_dprx *dprx,
					    struct drm_dp_sideband_msg_req_body *req,
					    struct drm_dp_sideband_msg_reply_body *rep)
{
	int sink_idx;

	sink_idx = intel_dprx_port_number_to_sink_idx(dprx, req->u.port_num.port_number);
	if (sink_idx == -1) {
		intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_BAD_PARAM);
		return;
	}

	rep->reply_type = DP_SIDEBAND_REPLY_ACK;
	rep->req_type = DP_POWER_UP_PHY;

	rep->u.port_number.port_number = req->u.port_num.port_number;
}

static void intel_dprx_execute_power_down_phy(struct intel_dprx *dprx,
					      struct drm_dp_sideband_msg_req_body *req,
					      struct drm_dp_sideband_msg_reply_body *rep)
{
	int sink_idx;

	sink_idx = intel_dprx_port_number_to_sink_idx(dprx, req->u.port_num.port_number);
	if (sink_idx == -1) {
		intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_BAD_PARAM);
		return;
	}

	rep->reply_type = DP_SIDEBAND_REPLY_ACK;
	rep->req_type = DP_POWER_DOWN_PHY;

	rep->u.port_number.port_number = req->u.port_num.port_number;
}

static void intel_dprx_execute_sink_event_notify(struct intel_dprx *dprx,
						 struct drm_dp_sideband_msg_req_body *req,
						 struct drm_dp_sideband_msg_reply_body *rep)
{
	intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_BAD_PARAM);
}

static void intel_dprx_execute_query_stream_enc_status(struct intel_dprx *dprx,
						       struct drm_dp_sideband_msg_req_body *req,
						       struct drm_dp_sideband_msg_reply_body *rep)
{
	intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_BAD_PARAM);
}






static int sideband_msg_max_body_len(u8 lct)
{
	int hdr_len = 3 + lct / 2;

	return 48 - 1 - hdr_len;
}

static void encode_sideband_msg(struct sideband_msg *msg, u8 *buf)
{
	int idx = 0;
	int i;
	u8 crc4;

	buf[idx++] = ((msg->lct & 0xf) << 4) | (msg->lcr & 0xf);
	for (i = 0; i < (msg->lct / 2); i++)
		buf[idx++] = msg->rad[i];
	buf[idx++] = (msg->broadcast << 7) | (msg->path_msg << 6) |
		((msg->body_len + 1) & 0x3f);
	buf[idx++] = (msg->somt << 7) | (msg->eomt << 6) | (msg->seqno << 4);

	crc4 = crc_dp_msg_header(buf, (idx * 2) - 1);
	buf[idx - 1] |= (crc4 & 0xf);

	memcpy(&buf[idx], msg->body, msg->body_len);
	idx += msg->body_len;
	buf[idx] = crc_dp_msg_data(msg->body, msg->body_len);
}

static bool decode_sideband_msg(struct sideband_msg *msg, u8 *buf, int buflen)
{
	u8 crc4;
	u8 hdr_len;
	int i;
	u8 idx;

	if (buf[0] == 0)
		return false;
	hdr_len = 3;
	hdr_len += ((buf[0] & 0xf0) >> 4) / 2;
	if (hdr_len > buflen)
		return false;
	crc4 = crc_dp_msg_header(buf, (hdr_len * 2) - 1);

	if ((crc4 & 0xf) != (buf[hdr_len - 1] & 0xf))
		return false;

	msg->lct = (buf[0] & 0xf0) >> 4;
	msg->lcr = (buf[0] & 0xf);
	idx = 1;
	for (i = 0; i < (msg->lct / 2); i++)
		msg->rad[i] = buf[idx++];
	msg->broadcast = (buf[idx] >> 7) & 0x1;
	msg->path_msg = (buf[idx] >> 6) & 0x1;
	msg->body_len = (buf[idx] & 0x3f) - 1;
	idx++;
	msg->somt = (buf[idx] >> 7) & 0x1;
	msg->eomt = (buf[idx] >> 6) & 0x1;
	msg->seqno = (buf[idx] >> 4) & 0x1;
	idx++;

	if (hdr_len + msg->body_len + 1 != buflen)
		return false;

	memcpy(msg->body, &buf[idx], msg->body_len);
	idx += msg->body_len;
	/* TODO: check body CRC */

	return true;
}

static bool decode_port_number_req(struct drm_dp_port_number_req *port_num, u8 *buf, int len)
{
	if (len != 1)
		return false;

	port_num->port_number = buf[0] >> 4;

	return true;
}

static bool decode_connection_status_notify_req(struct drm_dp_connection_status_notify *conn_stat,
						u8 *buf, int len)
{
	int idx = 0;

	if (len != 18)
		return false;

	conn_stat->port_number = buf[idx++];
	memcpy(conn_stat->guid, &buf[idx], 16);
	idx += 16;
	conn_stat->legacy_device_plug_status = (buf[idx] >> 6) & 1;
	conn_stat->displayport_device_plug_status = (buf[idx] >> 5) & 1;
	conn_stat->message_capability_status = (buf[idx] >> 4) & 1;
	conn_stat->input_port = (buf[idx] >> 3) & 1;
	conn_stat->peer_device_type = buf[idx] & 0x7;

	return true;
}

static bool decode_allocate_payload_req(struct drm_dp_allocate_payload *alloc_payload,
					u8 *buf, int len)
{
	int idx = 0;
	int i;

	if (len < 4)
		return false;

	alloc_payload->port_number = buf[idx] >> 4;
	alloc_payload->number_sdp_streams = buf[idx] & 0xf;
	idx++;
	alloc_payload->vcpi = buf[idx++] & 0x7f;
	alloc_payload->pbn = buf[idx] << 8 | buf[idx+1];
	idx += 2;

	if (len != idx + (alloc_payload->number_sdp_streams + 1) / 2)
		return false;

	for (i = 0; i < alloc_payload->number_sdp_streams; i++) {
		if ((i & 1) == 0) {
			alloc_payload->sdp_stream_sink[i] = buf[idx] >> 4;
		} else {
			alloc_payload->sdp_stream_sink[i] = buf[idx] & 0xf;
			idx++;
		}
	}

	return true;
}

static bool decode_query_payload_req(struct drm_dp_query_payload *query_payload,
				     u8 *buf, int len)
{
	if (len != 2)
		return false;

	query_payload->port_number = buf[0] >> 4;
	query_payload->vcpi = buf[1] & 0x7f;

	return true;
}

static bool decode_resource_status_notify_req(struct drm_dp_resource_status_notify *resource_stat,
					      u8 *buf, int len)
{
	int idx = 0;

	if (len != 19)
		return false;

	resource_stat->port_number = buf[idx++] >> 4;
	memcpy(resource_stat->guid, &buf[idx], 16);
	idx += 16;
	resource_stat->available_pbn = buf[idx] << 8 | buf[idx+1];

	return true;
}

static bool decode_remote_dpcd_read_req(struct drm_dp_remote_dpcd_read *dpcd_read, u8 *buf, int len)
{
	if (len != 4)
		return false;

	dpcd_read->port_number = buf[0] >> 4;
	dpcd_read->dpcd_address = (buf[0] & 0xf) << 16 | buf[1] << 8 | buf[2];
	dpcd_read->num_bytes = buf[3];

	return true;
}

static bool decode_remote_dpcd_write_req(struct drm_dp_remote_dpcd_write *dpcd_write,
					 u8 *buf, int len)
{
	int idx = 0;

	if (len < 4)
		return false;

	dpcd_write->port_number = buf[0] >> 4;
	dpcd_write->dpcd_address = (buf[0] & 0xf) << 16 | buf[1] << 8 | buf[2];
	dpcd_write->num_bytes = buf[3];
	idx += 4;

	if (len != idx + dpcd_write->num_bytes)
		return false;

	dpcd_write->bytes = &buf[idx];

	return true;
}

static bool decode_remote_i2c_read_req(struct drm_dp_remote_i2c_read *i2c_read, u8 *buf, int len)
{
	struct drm_dp_remote_i2c_read_tx *tx;
	int idx = 0;
	int i;

	if (len < 1)
		return false;

	i2c_read->port_number = buf[idx] >> 4;
	i2c_read->num_transactions = buf[idx] & 0x3;
	idx++;

	for (i = 0; i < i2c_read->num_transactions; i++) {
		tx = &i2c_read->transactions[i];
		if (len < idx + 2)
			return false;
		tx->i2c_dev_id = buf[idx++] & 0x7f;
		tx->num_bytes = buf[idx++];
		if (len < idx + tx->num_bytes + 1)
			return -1;
		tx->bytes = &buf[idx];
		idx += tx->num_bytes;
		tx->no_stop_bit = (buf[idx] >> 4) & 1;
		tx->i2c_transaction_delay = buf[idx] & 0xf;
		idx++;
	}

	if (len != idx + 2)
		return false;

	i2c_read->read_i2c_device_id = buf[idx++] & 0x7f;
	i2c_read->num_bytes_read = buf[idx++];

	return true;
}

static bool decode_remote_i2c_write_req(struct drm_dp_remote_i2c_write *i2c_write, u8 *buf, int len)
{
	int idx = 0;

	if (len < 3)
		return false;

	i2c_write->port_number = buf[idx++] >> 4;
	i2c_write->write_i2c_device_id = buf[idx++] & 0x7f;
	i2c_write->num_bytes = buf[idx++];

	if (len != idx + i2c_write->num_bytes)
		return false;

	i2c_write->bytes = &buf[idx];

	return true;
}

static bool decode_query_stream_enc_status_req(struct drm_dp_query_stream_enc_status *enc_status,
					       u8 *buf, int len)
{
	int idx = 0;

	if (len != 9)
		return false;

	enc_status->stream_id = buf[idx++];
	memcpy(enc_status->client_id, &buf[idx], 7);
	idx += 7;
	enc_status->stream_event = (buf[idx] >> 6) & 0x3;
	enc_status->valid_stream_event = (buf[idx] >> 5) & 1;
	enc_status->stream_behavior = (buf[idx] >> 3) & 0x3;
	enc_status->valid_stream_behavior = (buf[idx] >> 2) & 1;

	return true;
}

static bool decode_sideband_req(struct drm_dp_sideband_msg_req_body *req, u8 *buf, int len)
{
	if (len == 0)
		return false;

	req->req_type = buf[0] & 0x7f;
	buf++;
	len--;

	switch (req->req_type) {
	case DP_LINK_ADDRESS: /* no request data */
	case DP_CLEAR_PAYLOAD_ID_TABLE:
	case DP_SINK_EVENT_NOTIFY:
		return len == 0;
	case DP_ENUM_PATH_RESOURCES:
	case DP_POWER_UP_PHY:
	case DP_POWER_DOWN_PHY:
		return decode_port_number_req(&req->u.port_num, buf, len);
	case DP_CONNECTION_STATUS_NOTIFY:
		return decode_connection_status_notify_req(&req->u.conn_stat, buf, len);
	case DP_ALLOCATE_PAYLOAD:
		return decode_allocate_payload_req(&req->u.allocate_payload, buf, len);
	case DP_QUERY_PAYLOAD:
		return decode_query_payload_req(&req->u.query_payload, buf, len);
	case DP_RESOURCE_STATUS_NOTIFY:
		return decode_resource_status_notify_req(&req->u.resource_stat, buf, len);
	case DP_REMOTE_DPCD_READ:
		return decode_remote_dpcd_read_req(&req->u.dpcd_read, buf, len);
	case DP_REMOTE_DPCD_WRITE:
		return decode_remote_dpcd_write_req(&req->u.dpcd_write, buf, len);
	case DP_REMOTE_I2C_READ:
		return decode_remote_i2c_read_req(&req->u.i2c_read, buf, len);
	case DP_REMOTE_I2C_WRITE:
		return decode_remote_i2c_write_req(&req->u.i2c_write, buf, len);
	case DP_QUERY_STREAM_ENC_STATUS:
		return decode_query_stream_enc_status_req(&req->u.enc_status, buf, len);
	default:
		return false;
	}
}

static void encode_sideband_rep(const struct drm_dp_sideband_msg_reply_body *rep, u8 *buf, int *len)
{
	int idx = 0;
	int i;

	buf[idx++] = (rep->reply_type & 0x1) << 7 | (rep->req_type & 0x7f);

	if (rep->reply_type) {
		memcpy(&buf[idx], rep->u.nak.guid, 16);
		idx += 16;
		buf[idx++] = rep->u.nak.reason;
		buf[idx++] = rep->u.nak.nak_data;
		*len = idx;
		return;
	}

	switch (rep->req_type) {
	case DP_LINK_ADDRESS: {
		const struct drm_dp_link_address_ack_reply *link_addr = &rep->u.link_addr;
		const struct drm_dp_link_addr_reply_port *port;

		memcpy(&buf[idx], link_addr->guid, 16);
		idx += 16;
		buf[idx++] = link_addr->nports;
		for (i = 0; i < link_addr->nports; i++) {
			port = &link_addr->ports[i];
			buf[idx++] = port->input_port << 7 | port->peer_device_type << 4 | port->port_number;
			if (port->input_port == 0) {
				buf[idx++] = port->mcs << 7 | port->ddps << 6 | port->legacy_device_plug_status << 5;
				buf[idx++] = port->dpcd_revision;
				memcpy(&buf[idx], port->peer_guid, 16);
				idx += 16;
				buf[idx++] = port->num_sdp_streams << 4 | port->num_sdp_stream_sinks;
			} else {
				buf[idx++] = port->mcs << 7 | port->ddps << 6;
			}
		}
		break;
	}
	case DP_ENUM_PATH_RESOURCES: {
		const struct drm_dp_enum_path_resources_ack_reply *path_res = &rep->u.path_resources;

		buf[idx++] = path_res->port_number << 4 | path_res->fec_capable;
		buf[idx++] = path_res->full_payload_bw_number >> 8;
		buf[idx++] = path_res->full_payload_bw_number & 0xff;
		buf[idx++] = path_res->avail_payload_bw_number >> 8;
		buf[idx++] = path_res->avail_payload_bw_number & 0xff;
		break;
	}
	case DP_ALLOCATE_PAYLOAD: {
		const struct drm_dp_allocate_payload_ack_reply *alloc_payload = &rep->u.allocate_payload;

		buf[idx++] = alloc_payload->port_number << 4;
		buf[idx++] = alloc_payload->vcpi & 0x3f;
		buf[idx++] = alloc_payload->allocated_pbn >> 8;
		buf[idx++] = alloc_payload->allocated_pbn & 0xff;
		break;
	}
	case DP_QUERY_PAYLOAD:
		break;
	case DP_REMOTE_DPCD_READ: {
		const struct drm_dp_remote_dpcd_read_ack_reply *dpcd_read = &rep->u.remote_dpcd_read_ack;

		buf[idx++] = dpcd_read->port_number & 0xf;
		buf[idx++] = dpcd_read->num_bytes;
		memcpy(&buf[idx], dpcd_read->bytes, dpcd_read->num_bytes);
		idx += dpcd_read->num_bytes;
		break;
	}
	case DP_REMOTE_DPCD_WRITE:
		buf[idx++] = rep->u.remote_dpcd_write_ack.port_number & 0xf;
		break;
	case DP_REMOTE_I2C_READ: {
		const struct drm_dp_remote_i2c_read_ack_reply *i2c_read = &rep->u.remote_i2c_read_ack;

		buf[idx++] = i2c_read->port_number & 0xf;
		buf[idx++] = i2c_read->num_bytes;
		memcpy(&buf[idx], i2c_read->bytes, i2c_read->num_bytes);
		idx += i2c_read->num_bytes;
		break;
	}
	case DP_POWER_UP_PHY:
	case DP_POWER_DOWN_PHY:
		buf[idx++] = rep->u.port_number.port_number << 4;
		break;
	case DP_QUERY_STREAM_ENC_STATUS:
	}
	*len = idx;
}






static void intel_dprx_execute_msg_transaction(struct intel_dprx *dprx,
					       struct drm_dp_sideband_msg_req_body *req,
					       struct drm_dp_sideband_msg_reply_body *rep)
{
	switch (req->req_type) {
	case DP_LINK_ADDRESS:
		intel_dprx_execute_link_address(dprx, req, rep);
		break;
	case DP_CONNECTION_STATUS_NOTIFY:
		intel_dprx_execute_connection_status_notify(dprx, req, rep);
		break;
	case DP_ENUM_PATH_RESOURCES:
		intel_dprx_execute_enum_path_resources(dprx, req, rep);
		break;
	case DP_ALLOCATE_PAYLOAD:
		intel_dprx_execute_allocate_payload(dprx, req, rep);
		break;
	case DP_QUERY_PAYLOAD:
		intel_dprx_execute_query_payload(dprx, req, rep);
		break;
	case DP_RESOURCE_STATUS_NOTIFY:
		intel_dprx_execute_resource_status_notify(dprx, req, rep);
		break;
	case DP_CLEAR_PAYLOAD_ID_TABLE:
		intel_dprx_execute_clear_payload_id_table(dprx, req, rep);
		break;
	case DP_REMOTE_DPCD_READ:
		intel_dprx_execute_remote_dpcd_read(dprx, req, rep);
		break;
	case DP_REMOTE_DPCD_WRITE:
		intel_dprx_execute_remote_dpcd_write(dprx, req, rep);
		break;
	case DP_REMOTE_I2C_READ:
		intel_dprx_execute_remote_i2c_read(dprx, req, rep);
		break;
	case DP_REMOTE_I2C_WRITE:
		intel_dprx_execute_remote_i2c_write(dprx, req, rep);
		break;
	case DP_POWER_UP_PHY:
		intel_dprx_execute_power_up_phy(dprx, req, rep);
		break;
	case DP_POWER_DOWN_PHY:
		intel_dprx_execute_power_down_phy(dprx, req, rep);
		break;
	case DP_SINK_EVENT_NOTIFY:
		intel_dprx_execute_sink_event_notify(dprx, req, rep);
		break;
	case DP_QUERY_STREAM_ENC_STATUS:
		intel_dprx_execute_query_stream_enc_status(dprx, req, rep);
		break;
	default:
		intel_dprx_write_nak(dprx, rep, req->req_type, DP_NAK_BAD_PARAM);
		break;
	}
}

static void intel_dprx_handle_msg_transaction(struct intel_dprx *dprx,
					      struct msg_transaction_rxbuf *rxbuf,
					      struct msg_transaction_txbuf *txbuf)
{
	bool decoded;
	struct drm_dp_sideband_msg_req_body req;
	struct drm_dp_sideband_msg_reply_body rep;

	decoded = decode_sideband_req(&req, rxbuf->buf, rxbuf->len);
	if (decoded)
		intel_dprx_execute_msg_transaction(dprx, &req, &rep);
	else
		intel_dprx_write_nak(dprx, &rep, req.req_type, DP_NAK_BAD_PARAM);
	encode_sideband_rep(&rep, txbuf->buf, &txbuf->len);
	txbuf->written = 0;
}






static void msg_transaction_append(struct msg_transaction_rxbuf *rxbuf,
				   struct msg_transaction_meta *meta,
				   struct sideband_msg *msg)
{
	int append_len;

	append_len = min(msg->body_len, sizeof(rxbuf->buf) - rxbuf->len);
	memcpy(rxbuf->buf + rxbuf->len, msg->body, append_len);
	rxbuf->len += append_len;

	if (msg->somt) {
		meta->lct = msg->lct;
		memcpy(meta->rad, msg->rad, msg->lct / 2);
		meta->seqno = msg->seqno;
	}
}

static void msg_transaction_extract(struct msg_transaction_txbuf *txbuf,
				    struct msg_transaction_meta *meta,
				    struct sideband_msg *msg)
{
	int body_len;
	bool somt;
	bool eomt;

	body_len = sideband_msg_max_body_len(meta->lct);
	body_len = min(body_len, txbuf->len - txbuf->written);

	somt = (txbuf->written == 0);
	eomt = (txbuf->written + body_len == txbuf->len);

	msg->lct = meta->lct;
	msg->lcr = meta->lct - 1;
	memcpy(msg->rad, meta->rad, meta->lct / 2);
	msg->broadcast = false;
	msg->path_msg = false;
	msg->somt = somt;
	msg->eomt = eomt;
	msg->seqno = meta->seqno;

	memcpy(msg->body, txbuf->buf + txbuf->written, body_len);
	msg->body_len = body_len;

	txbuf->written += body_len;
}

static void msg_transaction_clear_rxbuf(struct msg_transaction_rxbuf *rxbuf)
{
	rxbuf->len = 0;
}

static bool msg_transaction_txbuf_empty(struct msg_transaction_txbuf *txbuf)
{
	return txbuf->written == txbuf->len;
}






static void intel_dprx_write_pending_sideband_msg(struct intel_dprx *dprx)
{
	struct msg_transaction_txbuf *txbuf;
	struct msg_transaction_meta *meta;
	struct sideband_msg msg;

	BUG_ON(!dprx->mt_pending);

	txbuf = &dprx->mt_txbuf[dprx->mt_seqno];
	meta = &dprx->mt_meta[dprx->mt_seqno];

	msg_transaction_extract(txbuf, meta, &msg);
	if (msg_transaction_txbuf_empty(txbuf)) {
		dprx->mt_seqno = !dprx->mt_seqno;
		txbuf = &dprx->mt_txbuf[dprx->mt_seqno];
		if (msg_transaction_txbuf_empty(txbuf))
			dprx->mt_pending = false;
	}

	encode_sideband_msg(&msg, dprx->down_rep_buf);
}

static void intel_dprx_signal_irq(struct intel_dprx *dprx, int bit)
{
	dprx->irq_vector |= 1 << bit;
	intel_dprx_pulse_hpd(dprx);
}

static void intel_dprx_handle_sideband_msg(struct intel_dprx *dprx, struct sideband_msg *msg)
{
	struct msg_transaction_rxbuf *rxbuf = &dprx->mt_rxbuf[msg->seqno];
	struct msg_transaction_txbuf *txbuf = &dprx->mt_txbuf[msg->seqno];
	struct msg_transaction_meta *meta = &dprx->mt_meta[msg->seqno];

	if (msg->somt)
		msg_transaction_clear_rxbuf(rxbuf);
	msg_transaction_append(rxbuf, meta, msg);

	if (msg->eomt) {
		/* drop the message if txbuf isn't empty */
		if (!msg_transaction_txbuf_empty(txbuf))
			return;
		intel_dprx_handle_msg_transaction(dprx, rxbuf, txbuf);

		if (!dprx->mt_pending) {
			dprx->mt_pending = true;
			dprx->mt_seqno = msg->seqno;
			if (!dprx->down_rep_pending) {
				intel_dprx_write_pending_sideband_msg(dprx);
				intel_dprx_signal_irq(dprx, 4);
				dprx->down_rep_pending = true;
			}
		}
	}
}






static u8 intel_dprx_caps[16] = {
	0x14, /* DPCD 1.4 */
	0x1e, /* Max link rate 8.1Gbps */
	0xc4, /* Max lane count 4, TPS3, Enhanced frame cap */
	0x81, /* Down-spread, TPS4 */
	0x01, /* 2 Receiver ports for SST (video & audio) */
	0x00, /* no downstream ports */
	0x01, /* 8b/10b support */
	0x80, /* no downstream ports, OUI present */
	0x02, /* has local EDID */
	0x00, /* buffer size? */
	0x06,
	0x00,
	0x00, // no physical i2c bus
	0x00, // reserved for eDP
	0x00, // no extended receiver capability present
	0x00, // no legacy adaptor caps
};

u8 intel_dprx_read_caps(struct intel_dprx *dprx, u32 offset)
{
	return intel_dprx_caps[offset];
}

u8 intel_dprx_read_mstm_cap(struct intel_dprx *dprx)
{
	return dprx->has_mst;
}

u8 intel_dprx_read_guid(struct intel_dprx *dprx, u32 offset)
{
	return dprx->guid[offset];
}

void intel_dprx_write_guid(struct intel_dprx *dprx, u32 offset, u8 val)
{
	dprx->guid[offset] = val;
}

u8 intel_dprx_read_link_bw(struct intel_dprx *dprx)
{
	return (dprx_read(dprx, DPRX_RX_CONTROL) >> 16) & 0xff;
}

void intel_dprx_write_link_bw(struct intel_dprx *dprx, u8 val)
{
	u32 reg;

	if (val != 0x06 && val != 0x0a && val != 0x14 && val != 0x1e)
		return;

	/* set RX_LINK_RATE and RECONFIG_LINKRATE */
	reg = dprx_read(dprx, DPRX_RX_CONTROL);
	reg &= ~(0xff << 16);
	reg |= val << 16;
	reg |= 1 << 13;
	dprx_write(dprx, DPRX_RX_CONTROL, reg);

	intel_dprx_wait_rx_busy(dprx);
}

u8 intel_dprx_read_lane_count(struct intel_dprx *dprx)
{
	return dprx_read(dprx, DPRX_RX_CONTROL) & 0x1f;
}

void intel_dprx_write_lane_count(struct intel_dprx *dprx, u8 val)
{
	u32 reg;
	u8 lane_count;

	lane_count = val & 0x1f;

	if (lane_count != 1 && lane_count != 2 && lane_count != 4)
		return;

	/* set LANE_COUNT */
	reg = dprx_read(dprx, DPRX_RX_CONTROL);
	reg &= ~0x1f;
	reg |= lane_count;
	dprx_write(dprx, DPRX_RX_CONTROL, reg);

	intel_dprx_wait_rx_busy(dprx);
}

u8 intel_dprx_read_training_pattern(struct intel_dprx *dprx)
{
	u32 reg;
	u8 pattern;
	u8 scrambler;

	/* get TP and SCRAMBLER_DISABLE */
	reg = dprx_read(dprx, DPRX_RX_CONTROL);
	pattern = (reg >> 8) & 0x7;
	scrambler = (reg >> 7) & 0x1;

	return scrambler << 5 | pattern;
}

void intel_dprx_write_training_pattern(struct intel_dprx *dprx, u8 val)
{
	u32 reg;
	u8 pattern;
	u8 scrambler;

	pattern = val & 0xf;
	scrambler = (val >> 5) & 0x1;

	/* set TP and SCRAMBLER_DISABLE */
	reg = dprx_read(dprx, DPRX_RX_CONTROL);
	reg &= ~(0x7 << 8);
	reg |= pattern << 8;
	reg &= ~(1 << 7);
	reg |= scrambler << 7;
	dprx_write(dprx, DPRX_RX_CONTROL, reg);

	intel_dprx_wait_rx_busy(dprx);
}

u8 intel_dprx_read_training_lane(struct intel_dprx *dprx, u32 offset)
{
	struct intel_dprx_training_control *ctl = &dprx->training_control[offset];

	return ctl->max_pre_emph << 5 | ctl->pre_emph << 3 | ctl->max_swing << 2 | ctl->volt_swing;
}

void intel_dprx_write_training_lane(struct intel_dprx *dprx, u32 offset, u8 val)
{
	struct intel_dprx_training_control *ctl = &dprx->training_control[offset];

	ctl->volt_swing   = (val >> 0) & 0x3;
	ctl->max_swing    = (val >> 2) & 0x1;
	ctl->pre_emph     = (val >> 3) & 0x3;
	ctl->max_pre_emph = (val >> 5) & 0x1;
}

u8 intel_dprx_read_mstm_ctrl(struct intel_dprx *dprx)
{
	return dprx_read(dprx, DPRX_MST_CONTROL1) & 0x1;
}

void intel_dprx_write_mstm_ctrl(struct intel_dprx *dprx, u8 val)
{
	u32 reg;

	reg = dprx_read(dprx, DPRX_MST_CONTROL1);
	reg &= ~0x1;
	reg |= (val & 0x1);
	dprx_write(dprx, DPRX_MST_CONTROL1, reg);
}

void intel_dprx_handle_payload_allocate(struct intel_dprx *dprx)
{
	u8 id = dprx->payload_allocate_set;
	u8 start = dprx->payload_allocate_start_time_slot;
	u8 count = dprx->payload_allocate_time_slot_count;

	if (id == 0 && start == 0 && count == 0x3f) {
		intel_dprx_clear_vc_payload_table(dprx);
	} else {
		if (count == 0)
			intel_dprx_deallocate_vc_payload(dprx, start, id);
		else
			intel_dprx_allocate_vc_payload(dprx, start, count, id);
		intel_dprx_set_vc_payload_table(dprx);
	}
	dprx->payload_table_updated = 1;
}

u8 intel_dprx_read_payload_allocate_set(struct intel_dprx *dprx)
{
	return dprx->payload_allocate_set;
}

void intel_dprx_write_payload_allocate_set(struct intel_dprx *dprx, u8 val)
{
	dprx->payload_allocate_set = val & 0x7f;
}

u8 intel_dprx_read_payload_allocate_start_time_slot(struct intel_dprx *dprx)
{
	return dprx->payload_allocate_start_time_slot;
}

void intel_dprx_write_payload_allocate_start_time_slot(struct intel_dprx *dprx, u8 val)
{
	dprx->payload_allocate_start_time_slot = val & 0x3f;
}

u8 intel_dprx_read_payload_allocate_time_slot_count(struct intel_dprx *dprx)
{
	return dprx->payload_allocate_time_slot_count;
}

void intel_dprx_write_payload_allocate_time_slot_count(struct intel_dprx *dprx, u8 val)
{
	dprx->payload_allocate_time_slot_count = val & 0x3f;
	intel_dprx_handle_payload_allocate(dprx);
}

u8 intel_dprx_read_sink_count(struct intel_dprx *dprx)
{
	return dprx->sink_count;
}

u8 intel_dprx_read_device_service_irq_vector(struct intel_dprx *dprx)
{
	return dprx->irq_vector;
}

void intel_dprx_write_device_service_irq_vector(struct intel_dprx *dprx, u8 val)
{
	dprx->irq_vector &= ~val;

	if (val & (1 << 4)) {
		if (dprx->mt_pending) {
			intel_dprx_write_pending_sideband_msg(dprx);
			intel_dprx_signal_irq(dprx, 4);
		} else {
			dprx->down_rep_pending = false;
		}
	}
}

u8 intel_dprx_read_lane0_1_status(struct intel_dprx *dprx)
{
	u32 reg;
	u8 res = 0;

	reg = dprx_read(dprx, DPRX_RX_STATUS);
	if (reg & (1 << 0))
		res |= 0x1;
	if (reg & (1 << 1))
		res |= 0x10;
	if (reg & (1 << 4))
		res |= 0x6;
	if (reg & (1 << 5))
		res |= 0x60;

	return res;
}

u8 intel_dprx_read_lane2_3_status(struct intel_dprx *dprx)
{
	u32 reg;
	u8 res = 0;

	reg = dprx_read(dprx, DPRX_RX_STATUS);
	if (reg & (1 << 2))
		res |= 0x1;
	if (reg & (1 << 3))
		res |= 0x10;
	if (reg & (1 << 6))
		res |= 0x6;
	if (reg & (1 << 7))
		res |= 0x60;

	return res;
}

u8 intel_dprx_read_lane_align_status(struct intel_dprx *dprx)
{
	return (dprx_read(dprx, DPRX_RX_STATUS) >> 8) & 0x1;
}

u8 intel_dprx_read_sink_status(struct intel_dprx *dprx)
{
	return (dprx_read(dprx, DPRX0_MSA + MSA_VBID) >> 7) & 0x1;
}

u8 intel_dprx_read_adjust_request_lane0_1(struct intel_dprx *dprx)
{
	u8 next_volt_swing0;
	u8 next_pre_emph0;
	u8 next_volt_swing1;
	u8 next_pre_emph1;

	intel_dprx_training_control_next(&dprx->training_control[0],
					 &next_volt_swing0, &next_pre_emph0);
	intel_dprx_training_control_next(&dprx->training_control[1],
					 &next_volt_swing1, &next_pre_emph1);

	return next_pre_emph1 << 6 | next_volt_swing1 << 4 | next_pre_emph0 << 2 | next_volt_swing0;
}

u8 intel_dprx_read_adjust_request_lane2_3(struct intel_dprx *dprx)
{
	u8 next_volt_swing2;
	u8 next_pre_emph2;
	u8 next_volt_swing3;
	u8 next_pre_emph3;

	intel_dprx_training_control_next(&dprx->training_control[2],
					 &next_volt_swing2, &next_pre_emph2);
	intel_dprx_training_control_next(&dprx->training_control[3],
					 &next_volt_swing3, &next_pre_emph3);

	return next_pre_emph3 << 6 | next_volt_swing3 << 4 | next_pre_emph2 << 2 | next_volt_swing2;
}

u8 intel_dprx_read_payload_table_update_status(struct intel_dprx *dprx)
{
	u8 act_handled = (dprx_read(dprx, DPRX_MST_STATUS1) >> 30) & 0x1;

	return dprx->payload_table_updated | (act_handled << 1);
}

void intel_dprx_write_payload_table_update_status(struct intel_dprx *dprx, u8 val)
{
	u32 reg;

	if (val & 0x1) {
		dprx->payload_table_updated = 0;
		/* set VCPTAB_UPD_REQ to 0 */
		reg = dprx_read(dprx, DPRX_MST_CONTROL1);
		reg &= ~(1 << 30);
		dprx_write(dprx, DPRX_MST_CONTROL1, reg);
	}
}

u8 intel_dprx_read_vc_payload_id_slot(struct intel_dprx *dprx, u32 offset)
{
	return dprx->payload_table[offset + 1];
}

u8 intel_dprx_sink_spec[12] = {
	0x12, /* OUI byte 0 */
	0x34, /* OUI byte 1 */
	0x56, /* OUI byte 2 */
	'I',  /* Device identification string */
	'N',
	'T',
	'E',
	'L',
	'\0',
	0x30, /* HW revision */
	0x00, /* SW revision major */
	0x00, /* SW revision minor */
};

u8 intel_dprx_read_sink_spec(struct intel_dprx *dprx, u32 offset)
{
	return intel_dprx_sink_spec[offset];
}

u8 intel_dprx_read_down_req(struct intel_dprx *dprx, u32 offset)
{
	return dprx->down_req_buf[offset];
}

void intel_dprx_write_down_req(struct intel_dprx *dprx, u32 offset, u8 val)
{
	struct sideband_msg msg;

	dprx->down_req_buf[offset] = val;
	if (decode_sideband_msg(&msg, dprx->down_req_buf, offset + 1))
		intel_dprx_handle_sideband_msg(dprx, &msg);
}

u8 intel_dprx_read_down_rep(struct intel_dprx *dprx, u32 offset)
{
	return dprx->down_rep_buf[offset];
}








struct intel_dprx_dpcd_handler {
	u32 addr;
	u32 range_len;
	union {
		u8 (*point)(struct intel_dprx *dprx);
		u8 (*range)(struct intel_dprx *dprx, u32 offset);
	} read;
	union {
		void (*point)(struct intel_dprx *dprx, u8 val);
		void (*range)(struct intel_dprx *dprx, u32 offset, u8 val);
	} write;
};

struct intel_dprx_dpcd_handler intel_dprx_dpcd_handlers[] = {
	{ 0x00000, 16,	{ .range = intel_dprx_read_caps },
			{ .range = NULL } },
	{ 0x00021, 0,	{ .point = intel_dprx_read_mstm_cap },
			{ .point = NULL } },
	{ 0x00030, 16,	{ .range = intel_dprx_read_guid },
			{ .range = intel_dprx_write_guid } },
	{ 0x00100, 0,	{ .point = intel_dprx_read_link_bw },
			{ .point = intel_dprx_write_link_bw } },
	{ 0x00101, 0,	{ .point = intel_dprx_read_lane_count },
			{ .point = intel_dprx_write_lane_count } },
	{ 0x00102, 0,	{ .point = intel_dprx_read_training_pattern },
			{ .point = intel_dprx_write_training_pattern } },
	{ 0x00103, 4,	{ .range = intel_dprx_read_training_lane },
			{ .range = intel_dprx_write_training_lane } },
	{ 0x00111, 0,	{ .point = intel_dprx_read_mstm_ctrl },
			{ .point = intel_dprx_write_mstm_ctrl } },
	{ 0x001c0, 0,	{ .point = intel_dprx_read_payload_allocate_set },
			{ .point = intel_dprx_write_payload_allocate_set } },
	{ 0x001c1, 0,	{ .point = intel_dprx_read_payload_allocate_start_time_slot },
			{ .point = intel_dprx_write_payload_allocate_start_time_slot } },
	{ 0x001c2, 0,	{ .point = intel_dprx_read_payload_allocate_time_slot_count },
			{ .point = intel_dprx_write_payload_allocate_time_slot_count } },
	{ 0x00200, 0,	{ .point = intel_dprx_read_sink_count },
			{ .point = NULL } },
	{ 0x00201, 0,	{ .point = intel_dprx_read_device_service_irq_vector },
			{ .point = intel_dprx_write_device_service_irq_vector } },
	{ 0x00202, 0,	{ .point = intel_dprx_read_lane0_1_status },
			{ .point = NULL } },
	{ 0x00203, 0,	{ .point = intel_dprx_read_lane2_3_status },
			{ .point = NULL } },
	{ 0x00204, 0,	{ .point = intel_dprx_read_lane_align_status },
			{ .point = NULL } },
	{ 0x00205, 0,	{ .point = intel_dprx_read_sink_status },
			{ .point = NULL } },
	{ 0x00206, 0,	{ .point = intel_dprx_read_adjust_request_lane0_1 },
			{ .point = NULL } },
	{ 0x00207, 0,	{ .point = intel_dprx_read_adjust_request_lane2_3 },
			{ .point = NULL } },
	{ 0x002c0, 0,	{ .point = intel_dprx_read_payload_table_update_status },
			{ .point = intel_dprx_write_payload_table_update_status } },
	{ 0x002c1, 63,	{ .range = intel_dprx_read_vc_payload_id_slot },
			{ .range = NULL } },
	{ 0x00400, 12,	{ .range = intel_dprx_read_sink_spec },
			{ .range = NULL } },
	{ 0x01000, 48,	{ .range = intel_dprx_read_down_req },
			{ .range = intel_dprx_write_down_req } },
	{ 0x01400, 48,	{ .range = intel_dprx_read_down_rep },
			{ .range = NULL } },
	/* Event Status Indicator is a copy of 200h - 205h */
	{ 0x02002, 0,	{ .point = intel_dprx_read_sink_count },
			{ .point = NULL } },
	{ 0x02003, 0,	{ .point = intel_dprx_read_device_service_irq_vector },
			{ .point = intel_dprx_write_device_service_irq_vector } },
	{ 0x0200c, 0,	{ .point = intel_dprx_read_lane0_1_status },
			{ .point = NULL } },
	{ 0x0200d, 0,	{ .point = intel_dprx_read_lane2_3_status },
			{ .point = NULL } },
	{ 0x0200e, 0,	{ .point = intel_dprx_read_lane_align_status },
			{ .point = NULL } },
	{ 0x0200f, 0,	{ .point = intel_dprx_read_sink_status },
			{ .point = NULL } },
	/* Extended Receiver Capability is a copy of 0h - 0fh */
	{ 0x02200, 16,	{ .range = intel_dprx_read_caps },
			{ .range = NULL } },
};

static bool intel_dprx_dpcd_handler_match(struct intel_dprx_dpcd_handler *handler, u32 addr)
{
	if (handler->range_len == 0)
		return addr == handler->addr;
	else
		return addr >= handler->addr && addr < handler->addr + handler->range_len;
}

static void intel_dprx_dpcd_handler_run(struct intel_dprx_dpcd_handler *handler, struct intel_dprx *dprx, u32 addr, u8 *val, bool read)
{
	if (read) {
		if (handler->range_len == 0)
			*val = handler->read.point(dprx);
		else
			*val = handler->read.range(dprx, addr - handler->addr);
	} else {
		if (handler->range_len == 0)
			handler->write.point(dprx, *val);
		else
			handler->write.range(dprx, addr - handler->addr, *val);
	}
}

static void intel_dprx_dpcd_access(struct intel_dprx *dprx, u32 addr, u8 *val, bool read)
{
	struct intel_dprx_dpcd_handler *handler;
	int i;

	for (i = 0; i < ARRAY_SIZE(intel_dprx_dpcd_handlers); i++) {
		handler = &intel_dprx_dpcd_handlers[i];
		if (intel_dprx_dpcd_handler_match(handler, addr)) {
			intel_dprx_dpcd_handler_run(handler, dprx, addr, val, read);
			return;
		}
	}

	/* for unhandled registers, writes are ignored and reads return 0 */
	if (read)
		*val = 0;
}

static void intel_dprx_handle_native_aux(struct intel_dprx *dprx, struct aux_msg *req, struct aux_msg *rep)
{
	bool read = req->cmd & 1;
	u8 *data;
	int i;

	rep->cmd = DP_AUX_NATIVE_REPLY_ACK;
	if (read) {
		rep->len = req->len;
		data = rep->data;
	} else {
		rep->len = 0;
		data = req->data;
	}

	for (i = 0; i < req->len; i++)
		intel_dprx_dpcd_access(dprx, req->addr + i, data + i, read);
}

static void intel_dprx_handle_i2c_read(struct intel_dprx *dprx, struct aux_msg *req, struct aux_msg *rep)
{
	int res;

	res = intel_dprx_i2c_read(&dprx->sinks[0], req->addr, rep->data, req->len);
	if (!res) {
		rep->cmd = DP_AUX_I2C_REPLY_ACK;
		rep->len = req->len;
	} else {
		rep->cmd = DP_AUX_I2C_REPLY_NACK;
		rep->len = 0;
	}
}

static void intel_dprx_handle_i2c_write(struct intel_dprx *dprx, struct aux_msg *req, struct aux_msg *rep)
{
	int res;

	res = intel_dprx_i2c_write(&dprx->sinks[0], req->addr, req->data, req->len);
	if (!res)
		rep->cmd = DP_AUX_I2C_REPLY_ACK;
	else
		rep->cmd = DP_AUX_I2C_REPLY_NACK;
	rep->len = 0;
}

static void decode_aux_request(struct aux_msg *req, struct aux_buf *buf)
{
	req->cmd = buf->data[0] >> 4;
	req->addr = (buf->data[0] & 0xf) << 16 | buf->data[1] << 8 | buf->data[2];
	if (buf->len < 4) {
		req->len = 0;
	} else {
		req->len = buf->data[3] + 1;
		memcpy(req->data, &buf->data[4], req->len);
	}
}

static void encode_aux_reply(struct aux_msg *rep, struct aux_buf *buf)
{
	buf->data[0] = rep->cmd << 4;
	memcpy(&buf->data[1], rep->data, rep->len);
	buf->len = rep->len + 1;
}

void intel_dprx_handle_aux(struct intel_dprx *dprx,
			   struct aux_buf *req_buf,
			   struct aux_buf *rep_buf)
{
	struct aux_msg req;
	struct aux_msg rep;

	decode_aux_request(&req, req_buf);

	if (req.cmd & 8) {
		intel_dprx_handle_native_aux(dprx, &req, &rep);
	} else {
		if (req.cmd & 1)
			intel_dprx_handle_i2c_read(dprx, &req, &rep);
		else
			intel_dprx_handle_i2c_write(dprx, &req, &rep);
		if (!(req.cmd & 4))
			dprx->sinks[0].segment = 0;
	}

	encode_aux_reply(&rep, rep_buf);
}










static int intel_dprx_read_aux(struct intel_dprx *dprx, struct aux_buf *buf)
{
	int i;

	/* check MSG_READY */
	if (!(dprx_read(dprx, DPRX_AUX_STATUS) & (1 << 31)))
		return -1;

	/* read LENGTH */
	buf->len = dprx_read(dprx, DPRX_AUX_CONTROL) & 0x1f;
	if (buf->len > 20)
		buf->len = 20;

	/* read request */
	for (i = 0; i < buf->len; i++)
		buf->data[i] = dprx_read(dprx, DPRX_AUX_COMMAND + i);

	return 0;
}

static void intel_dprx_write_aux(struct intel_dprx *dprx, struct aux_buf *buf)
{
	u32 reg;
	int i;

	/* check READY_TO_TX */
	reg = dprx_read(dprx, DPRX_AUX_STATUS);
	if (!(reg & (1 << 30)))
		return;

	/* write request */
	if (buf->len > 17)
		buf->len = 17;
	for (i = 0; i < buf->len; i++)
		dprx_write(dprx, DPRX_AUX_COMMAND + i, buf->data[i]);

	/* write LENGTH and TX_STROBE */
	reg = dprx_read(dprx, DPRX_AUX_CONTROL);
	reg &= ~0x1f;
	reg |= buf->len | (1 << 7);
	dprx_write(dprx, DPRX_AUX_CONTROL, reg);
}

static irqreturn_t intel_dprx_isr(int irq, void *data)
{
	struct intel_dprx *dprx = data;
	struct aux_buf request;
	struct aux_buf reply;
	unsigned int reg;

	reg = readl(dprx->iobase_irq + DPRX_IRQ_CLR);
	if (!reg)
		return IRQ_NONE;

	if (!intel_dprx_read_aux(dprx, &request)) {
		intel_dprx_handle_aux(dprx, &request, &reply);
		intel_dprx_write_aux(dprx, &reply);
		intel_dprx_nl_send(request.data, request.len, 1);
		intel_dprx_nl_send(reply.data, reply.len, 0);
	}

	writel(reg, dprx->iobase_irq + DPRX_IRQ_CLR);

	return IRQ_HANDLED;
}

static void intel_dprx_init(struct intel_dprx *dprx)
{
	u32 reg;

	/* Enable AUX_IRQ_EN */
	reg = dprx_read(dprx, DPRX_AUX_CONTROL);
	reg |= 1 << 8;
	dprx_write(dprx, DPRX_AUX_CONTROL, reg);

	/* Set CHANNEL_CODING_SET to 8b/10b */
	reg = dprx_read(dprx, DPRX_RX_CONTROL);
	reg |= 0x01 << 0;
	reg |= 1 << 5;
	reg |= 1 << 13;
	reg |= 0x06 << 16;
	dprx_write(dprx, DPRX_RX_CONTROL, reg);
}














#define to_intel_dprx(sd) container_of(sd, struct intel_dprx, subdev)

static int intel_dprx_get_edid(struct v4l2_subdev *sd, struct v4l2_edid *edid)
{
	struct intel_dprx *dprx = to_intel_dprx(sd);
	struct intel_dprx_sink *sink;
	u32 end_block = edid->start_block + edid->blocks;

	memset(edid->reserved, 0, sizeof(edid->reserved));

	if (edid->pad >= dprx->sink_count)
		return -EINVAL;
	sink = &dprx->sinks[edid->pad];

	if (edid->start_block == 0 && edid->blocks == 0) {
		edid->blocks = sink->blocks;
		return 0;
	}
	if (sink->blocks == 0)
		return -ENODATA;
	if (edid->start_block >= sink->blocks)
		return -EINVAL;
	if (end_block > sink->blocks) {
		end_block = sink->blocks;
		edid->blocks = end_block - edid->start_block;
	}

	memcpy(edid->edid, sink->edid + edid->start_block * 128, edid->blocks * 128);

	return 0;
}

static int intel_dprx_set_edid(struct v4l2_subdev *sd, struct v4l2_edid *edid)
{
	struct intel_dprx *dprx = to_intel_dprx(sd);
	struct intel_dprx_sink *sink;

	memset(edid->reserved, 0, sizeof(edid->reserved));

	if (edid->pad >= dprx->sink_count)
		return -EINVAL;
	sink = &dprx->sinks[edid->pad];

	if (edid->start_block != 0)
		return -EINVAL;
	if (edid->blocks > INTEL_DPRX_MAX_EDID_BLOCKS) {
		edid->blocks = INTEL_DPRX_MAX_EDID_BLOCKS;
		return -E2BIG;
	}

	sink->blocks = edid->blocks;
	memcpy(sink->edid, edid->edid, edid->blocks * 128);

	/*
	 * This is an MST DisplayPort device, which means that one HPD
	 * line controls all the video streams. The way this is handled
	 * in s_edid is that the HPD line is controlled by the presence
	 * of only the first stream's EDID. This allows, for example, to
	 * first set the second streams's EDID and then the first one in
	 * order to reduce the amount of AUX communication.
	 */

	if (dprx->sinks[0].blocks == 0) {
		intel_dprx_set_hpd(dprx, 0);
	} else {
		/*
		 * DisplayPort specifies that a HPD pulse is anything
		 * longer than 2ms
		 */
		intel_dprx_set_hpd(dprx, 0);
		usleep_range(2500, 5000);
		/* TODO: reset device */
		intel_dprx_set_hpd(dprx, 1);
	}

	return 0;
}

struct dprx_msa {
	u32 htotal, vtotal;
	u32 hsp, hsw;
	u32 hstart, vstart;
	u32 vsp, vsw;
	u32 hwidth, vheight;
};

static int dprx_read_msa(struct intel_dprx *dprx, int index, struct dprx_msa *msa)
{
	u32 msa_base;

	switch (index) {
	case 0:
		msa_base = DPRX0_MSA;
		break;
	case 1:
		msa_base = DPRX1_MSA;
		break;
	case 2:
		msa_base = DPRX2_MSA;
		break;
	case 3:
		msa_base = DPRX3_MSA;
		break;
	default:
		return -EINVAL;
	}

	if (!(dprx_read(dprx, msa_base + MSA_VBID) & 0x80))
		return -ENOLINK;

	msa->htotal  = dprx_read(dprx, msa_base + MSA_HTOTAL);
	msa->vtotal  = dprx_read(dprx, msa_base + MSA_VTOTAL);
	msa->hsp     = dprx_read(dprx, msa_base + MSA_HSP);
	msa->hsw     = dprx_read(dprx, msa_base + MSA_HSW);
	msa->hstart  = dprx_read(dprx, msa_base + MSA_HSTART);
	msa->vstart  = dprx_read(dprx, msa_base + MSA_VSTART);
	msa->vsp     = dprx_read(dprx, msa_base + MSA_VSP);
	msa->vsw     = dprx_read(dprx, msa_base + MSA_VSW);
	msa->hwidth  = dprx_read(dprx, msa_base + MSA_HWIDTH);
	msa->vheight = dprx_read(dprx, msa_base + MSA_VHEIGHT);

	return 0;
}

static int intel_dprx_query_dv_timings(struct v4l2_subdev *sd, unsigned int pad,
				       struct v4l2_dv_timings *timings)
{
	struct intel_dprx *dprx = to_intel_dprx(sd);
	struct dprx_msa msa;
	int res;

	res = dprx_read_msa(dprx, pad, &msa);
	if (res)
		return res;

	memset(timings, 0, sizeof(*timings));
	timings->type = V4L2_DV_BT_656_1120;
	timings->bt.width = msa.hwidth;
	timings->bt.height = msa.vheight;
	timings->bt.polarities = (!msa.vsp) | (!msa.hsp) << 1;
	timings->bt.hfrontporch = msa.htotal - msa.hstart - msa.hwidth;
	timings->bt.hsync = msa.hsw;
	timings->bt.hbackporch = msa.hstart - msa.hsw;
	timings->bt.vfrontporch = msa.vtotal - msa.vstart - msa.vheight;
	timings->bt.vsync = msa.vsw;
	timings->bt.vbackporch = msa.vstart - msa.vsw;

	return 0;
}

/* DisplayPort 1.4 capabilities */

static const struct v4l2_dv_timings_cap dprx_dv_timings_cap = {
	.type = V4L2_DV_BT_656_1120,
	.bt = {
		.min_width = 0,
		.max_width = 7680,
		.min_height = 0,
		.max_height = 4320,
		.min_pixelclock = 0,
		.max_pixelclock = 1350000000, /* 8.1Gbps * 4lanes / 24bpp */
		.standards = V4L2_DV_BT_STD_CEA861 | V4L2_DV_BT_STD_DMT |
			V4L2_DV_BT_STD_CVT | V4L2_DV_BT_STD_GTF,
		.capabilities = V4L2_DV_BT_CAP_PROGRESSIVE |
			V4L2_DV_BT_CAP_REDUCED_BLANKING |
			V4L2_DV_BT_CAP_CUSTOM,
	},
};

static int intel_dprx_enum_dv_timings(struct v4l2_subdev *sd,
				      struct v4l2_enum_dv_timings *timings)
{
	return v4l2_enum_dv_timings_cap(timings, &dprx_dv_timings_cap,
					NULL, NULL);
}

static int intel_dprx_dv_timings_cap(struct v4l2_subdev *sd,
				     struct v4l2_dv_timings_cap *cap)
{
	*cap = dprx_dv_timings_cap;

	return 0;
}

static const struct v4l2_subdev_pad_ops intel_dprx_pad_ops = {
	.get_edid = intel_dprx_get_edid,
	.set_edid = intel_dprx_set_edid,
	.dv_timings_cap = intel_dprx_dv_timings_cap,
	.enum_dv_timings = intel_dprx_enum_dv_timings,
	.query_dv_timings = intel_dprx_query_dv_timings,
};

static const struct v4l2_subdev_ops intel_dprx_subdev_ops = {
	.pad = &intel_dprx_pad_ops,
};

static const struct media_entity_operations intel_dprx_entity_ops = {
	.link_validate = v4l2_subdev_link_validate,
	.get_fwnode_pad = v4l2_subdev_get_fwnode_pad_1_to_1,
};

static int intel_dprx_init_pads(struct intel_dprx *dprx)
{
	int i;

	for (i = 0; i < dprx->sink_count; i++)
		dprx->pads[i].flags = MEDIA_PAD_FL_SOURCE;

	return media_entity_pads_init(&dprx->subdev.entity,
				      dprx->sink_count, dprx->pads);
}

int intel_dprx_probe(struct platform_device *pdev)
{
	struct intel_dprx *dprx;
	int has_mst;
	int irq;
	int res;

	dprx = devm_kzalloc(&pdev->dev, sizeof(*dprx), GFP_KERNEL);
	if (!dprx)
		return -ENOMEM;
	dprx->dev = &pdev->dev;

	dprx->iobase = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(dprx->iobase))
		return PTR_ERR(dprx->iobase);

	dprx->iobase_irq = devm_platform_ioremap_resource(pdev, 1);
	if (IS_ERR(dprx->iobase_irq))
		return PTR_ERR(dprx->iobase_irq);

	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return irq;

	res = devm_request_irq(dprx->dev, irq, intel_dprx_isr, 0, "intel-dprx", dprx);
	if (res)
		return res;

	has_mst = of_property_read_bool(pdev->dev.of_node, "intel,has-mst");
	dprx->has_mst = has_mst;
	dprx->sink_count = has_mst ? 4 : 1;

	dprx->subdev.owner = THIS_MODULE;
	dprx->subdev.dev = &pdev->dev;
	v4l2_subdev_init(&dprx->subdev, &intel_dprx_subdev_ops);
	v4l2_set_subdevdata(&dprx->subdev, &pdev->dev);
	snprintf(dprx->subdev.name, sizeof(dprx->subdev.name), "%s %s",
	         KBUILD_MODNAME, dev_name(&pdev->dev));
	dprx->subdev.flags = V4L2_SUBDEV_FL_HAS_DEVNODE;

	dprx->subdev.entity.function = MEDIA_ENT_F_PROC_VIDEO_PIXEL_FORMATTER;
	dprx->subdev.entity.ops = &intel_dprx_entity_ops;

	res = intel_dprx_init_pads(dprx);
	if (res)
		return res;

	res = v4l2_async_register_subdev(&dprx->subdev);
	if (res)
		return res;

	intel_dprx_init(dprx);
	intel_dprx_nl_init();

	writel(DPRX_IRQ_AUX, dprx->iobase_irq + DPRX_IRQ_MASK);

	return 0;
}

static const struct of_device_id intel_dprx_match_table[] = {
	{ .compatible = "intel,dprx" },
	{ },
};

static struct platform_driver intel_dprx_platform_driver = {
	.probe = intel_dprx_probe,
	.driver = {
		.name = "intel-dprx",
		.of_match_table = intel_dprx_match_table,
	},
};

module_platform_driver(intel_dprx_platform_driver);

MODULE_AUTHOR("Paweł Anikiel <panikiel@google.com>");
MODULE_DESCRIPTION("Intel DisplayPort RX IP core driver");
MODULE_LICENSE("GPL");
