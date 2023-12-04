// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright 2023 Google LLC.
 * Author: Paweł Anikiel <panikiel@google.com>
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/interrupt.h>
#include <linux/delay.h>
#include <media/v4l2-dv-timings.h>
#include "intel-dprx.h"

#define DPRX_RX_CONTROL   0x000
#define DPRX_RX_STATUS    0x001
#define DPRX0_MSA         0x020
#define DPRX1_MSA         0x040
#define DPRX2_MSA         0x060
#define DPRX3_MSA         0x080
#define MSA_HTOTAL  0x002
#define MSA_VTOTAL  0x003
#define MSA_HSP     0x004
#define MSA_HSW     0x005
#define MSA_HSTART  0x006
#define MSA_VSTART  0x007
#define MSA_VSP     0x008
#define MSA_VSW     0x009
#define MSA_HWIDTH  0x00a
#define MSA_VHEIGHT 0x00b
#define MSA_VBID    0x00f
#define DPRX_MST_CONTROL1 0x0a0
#define DPRX_MST_STATUS1  0x0a1
#define DPRX_MST_VCPTAB0  0x0a2
#define DPRX_AUX_CONTROL  0x100
#define DPRX_AUX_STATUS   0x101
#define DPRX_AUX_COMMAND  0x102
#define DPRX_AUX_HPD      0x119

#define DPRX_IRQ_MASK	0x8
#define DPRX_IRQ_CLR	0xc
#define DPRX_IRQ_AUX	0x1

static void dprx_write(struct intel_dprx *dprx, int addr, u32 val)
{
	writel(val, dprx->iobase + (addr * 4));
}

static u32 dprx_read(struct intel_dprx *dprx, int addr)
{
	return readl(dprx->iobase + (addr * 4));
}

static void dprx_set_hpd(struct intel_dprx *dprx, int val)
{
	u32 reg;

	reg = dprx_read(dprx, DPRX_AUX_HPD);
	reg &= ~(1 << 11);
	reg |= (val & 1) << 11;
	dprx_write(dprx, DPRX_AUX_HPD, reg);
}

static void dprx_wait_rx_busy(struct intel_dprx *dprx)
{
	while ((dprx_read(dprx, DPRX_RX_STATUS) >> 17) & 0x1)
		;
}

static void dprx_pulse_hpd(void *priv)
{
	struct intel_dprx *dprx = priv;
	u32 reg;

	reg = dprx_read(dprx, DPRX_AUX_HPD);
	reg |= 1 << 12;
	dprx_write(dprx, DPRX_AUX_HPD, reg);
}

static void dprx_set_link_rate(void *priv, int val)
{
	struct intel_dprx *dprx = priv;
	u32 reg;

	reg = dprx_read(dprx, DPRX_RX_CONTROL);
	reg &= ~(0xff << 16);
	reg |= (val & 0xff) << 16;
	reg |= 1 << 13;
	dprx_write(dprx, DPRX_RX_CONTROL, reg);

	dprx_wait_rx_busy(dprx);
}

static void dprx_set_lane_count(void *priv, int val)
{
	struct intel_dprx *dprx = priv;
	u32 reg;

	reg = dprx_read(dprx, DPRX_RX_CONTROL);
	reg &= ~0x1f;
	reg |= (val & 0x1f);
	dprx_write(dprx, DPRX_RX_CONTROL, reg);

	dprx_wait_rx_busy(dprx);
}

static void dprx_set_training_pattern(void *priv, int val)
{
	struct intel_dprx *dprx = priv;
	u32 reg;

	reg = dprx_read(dprx, DPRX_RX_CONTROL);
	reg &= ~(0x7 << 8);
	reg |= (val & 0x7) << 8;
	dprx_write(dprx, DPRX_RX_CONTROL, reg);

	dprx_wait_rx_busy(dprx);
}

static void dprx_set_scrambler(void *priv, int val)
{
	struct intel_dprx *dprx = priv;
	u32 reg;

	reg = dprx_read(dprx, DPRX_RX_CONTROL);
	reg &= ~(1 << 7);
	reg |= (~val & 1) << 7;
	dprx_write(dprx, DPRX_RX_CONTROL, reg);

	dprx_wait_rx_busy(dprx);
}

static int dprx_get_cr_lock(void *priv)
{
	struct intel_dprx *dprx = priv;

	return dprx_read(dprx, DPRX_RX_STATUS) & 0xf;
}

static int dprx_get_sym_lock(void *priv)
{
	struct intel_dprx *dprx = priv;

	return (dprx_read(dprx, DPRX_RX_STATUS) >> 4) & 0xf;
}

static int dprx_get_interlane_align(void *priv)
{
	struct intel_dprx *dprx = priv;

	return (dprx_read(dprx, DPRX_RX_STATUS) >> 8) & 0x1;
}

static int dprx_get_sink_status(void *priv)
{
	struct intel_dprx *dprx = priv;

	return (dprx_read(dprx, DPRX0_MSA + MSA_VBID) >> 7) & 0x1;
}

static void dprx_set_mst(void *priv, int val)
{
	struct intel_dprx *dprx = priv;
	u32 reg;

	reg = dprx_read(dprx, DPRX_MST_CONTROL1);
	reg &= ~0x1;
	reg |= (val & 0x1);
	dprx_write(dprx, DPRX_MST_CONTROL1, reg);
}

static void dprx_clear_vc_payload_table(void *priv)
{
	struct intel_dprx *dprx = priv;
	u32 reg;
	int i;

	for (i = 0; i < 8; i++)
		dprx_write(dprx, DPRX_MST_VCPTAB0 + i, 0);

	reg = dprx_read(dprx, DPRX_MST_CONTROL1);
	reg &= ~(0xffff << 4);
	reg |= 1 << 31;
	dprx_write(dprx, DPRX_MST_CONTROL1, reg);
}

/*
 * The IP core only accepts VC payload IDs of 1-4. Thus, we need to remap
 * the 1-63 range allowed by DisplayPort into 1-4. However, some hosts
 * first set the VC payload table and then allocate the VC payload IDs,
 * which means we can't remap the range immediately.
 *
 * It is probably possible to force a VC payload table update (without
 * waiting for a ACT trigger) when the IDs change, but for now we just
 * ignore IDs higher than 4.
 */

static void dprx_set_vc_payload_table(void *priv, u8 *table)
{
	struct intel_dprx *dprx = priv;
	int i, j;
	u32 reg;
	u8 val;

	for (i = 0; i < 8; i++) {
		reg = 0;
		for (j = 0; j < 8; j++) {
			val = table[i*8+j];
			if (val <= 4)
				reg |= val << (j * 4);
		}
		dprx_write(dprx, DPRX_MST_VCPTAB0 + i, reg);
	}

	reg = dprx_read(dprx, DPRX_MST_CONTROL1);
	reg |= 1 << 30;
	dprx_write(dprx, DPRX_MST_CONTROL1, reg);
}

static void dprx_set_vc_ids(void *priv, u8 *ids)
{
	struct intel_dprx *dprx = priv;
	u32 reg;
	int i;

	reg = dprx_read(dprx, DPRX_MST_CONTROL1);
	reg &= ~(0xffff << 4);
	for (i = 0; i < 4; i++) {
		if (ids[i] <= 4)
			reg |= ids[i] << ((i + 1) * 4);
	}
	dprx_write(dprx, DPRX_MST_CONTROL1, reg);
}

static int dprx_get_act(void *priv)
{
	struct intel_dprx *dprx = priv;

	return (dprx_read(dprx, DPRX_MST_STATUS1) >> 30) & 1;
}

static void dprx_clear_act(void *priv)
{
	struct intel_dprx *dprx = priv;
	u32 reg;

	reg = dprx_read(dprx, DPRX_MST_CONTROL1);
	reg &= ~(1 << 30);
	dprx_write(dprx, DPRX_MST_CONTROL1, reg);
}

static struct dp_receiver_ops dprx_receiver_ops = {
	.pulse_hpd = dprx_pulse_hpd,
	.set_link_rate = dprx_set_link_rate,
	.set_lane_count = dprx_set_lane_count,
	.set_training_pattern = dprx_set_training_pattern,
	.set_scrambler = dprx_set_scrambler,
	.get_cr_lock = dprx_get_cr_lock,
	.get_sym_lock = dprx_get_sym_lock,
	.get_interlane_align = dprx_get_interlane_align,
	.get_sink_status = dprx_get_sink_status,
	.set_mst = dprx_set_mst,
	.clear_vc_payload_table = dprx_clear_vc_payload_table,
	.set_vc_payload_table = dprx_set_vc_payload_table,
	.set_vc_ids = dprx_set_vc_ids,
	.get_act = dprx_get_act,
	.clear_act = dprx_clear_act,
};

int intel_dprx_g_edid(void *priv, int index, struct v4l2_edid *edid)
{
	struct intel_dprx *dprx = priv;
	struct dp_sink *sink;
	u32 end_block = edid->start_block + edid->blocks;

	memset(edid->reserved, 0, sizeof(edid->reserved));

	if (edid->pad != 0)
		return -EINVAL;

	if (index >= dprx->sink_dev.sink_count)
		return -EINVAL;
	sink = &dprx->sink_dev.sinks[index];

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

void chv3_video_reset_fbs(struct chv3_video *video, struct intel_dprx *dprx);

int intel_dprx_s_edid(void *priv, int index, struct v4l2_edid *edid)
{
	struct intel_dprx *dprx = priv;
	struct dp_sink *sink;

	memset(edid->reserved, 0, sizeof(edid->reserved));

	if (edid->pad != 0)
		return -EINVAL;

	if (index >= dprx->sink_dev.sink_count)
		return -EINVAL;
	sink = &dprx->sink_dev.sinks[index];

	if (edid->start_block != 0)
		return -EINVAL;
	if (edid->blocks > DP_SINK_MAX_EDID_BLOCKS) {
		edid->blocks = DP_SINK_MAX_EDID_BLOCKS;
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

	if (dprx->sink_dev.sinks[0].blocks == 0) {
		dprx_set_hpd(dprx, 0);
	} else {
		/*
		 * DisplayPort specifies that a HPD pulse is anything
		 * longer than 2ms
		 */
		dprx_set_hpd(dprx, 0);
		usleep_range(2500, 5000);
		chv3_video_reset_fbs(dprx->chv3_video, dprx);
		dp_sink_device_reset(&dprx->sink_dev);
		dprx_set_hpd(dprx, 1);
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

int intel_dprx_query_dv_timings(void *priv, int index,
				struct v4l2_dv_timings *timings)
{
	struct intel_dprx *dprx = priv;
	struct dprx_msa msa;
	int res;

	res = dprx_read_msa(dprx, index, &msa);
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

int intel_dprx_enum_dv_timings(void *priv, struct v4l2_enum_dv_timings *timings)
{
	return v4l2_enum_dv_timings_cap(timings, &dprx_dv_timings_cap,
					NULL, NULL);
}

int intel_dprx_dv_timings_cap(void *priv, struct v4l2_dv_timings_cap *cap)
{
	*cap = dprx_dv_timings_cap;

	return 0;
}

static int dprx_read_aux(struct intel_dprx *dprx, struct dp_aux_buf *buf)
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

static void dprx_write_aux(struct intel_dprx *dprx, struct dp_aux_buf *buf)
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

static irqreturn_t dprx_isr(int irq, void *data)
{
	struct intel_dprx *dprx = data;
	struct dp_aux_buf request;
	struct dp_aux_buf reply;
	unsigned int reg;

	reg = readl(dprx->iobase_irq + DPRX_IRQ_CLR);
	if (!reg)
		return IRQ_NONE;

	if (!dprx_read_aux(dprx, &request)) {
		dp_sink_device_handle_request(&dprx->sink_dev, &request, &reply);
		dprx_write_aux(dprx, &reply);
	}

	writel(reg, dprx->iobase_irq + DPRX_IRQ_CLR);

	return IRQ_HANDLED;
}

static void dprx_init(struct intel_dprx *dprx)
{
	u32 reg;

	/* Enable AUX_IRQ_EN */
	reg = dprx_read(dprx, DPRX_AUX_CONTROL);
	reg |= 1 << 8;
	dprx_write(dprx, DPRX_AUX_CONTROL, reg);

	/* Set CHANNEL_CODING_SET to 8b/10b */
	reg = dprx_read(dprx, DPRX_RX_CONTROL);
	reg |= 1 << 5;
	dprx_write(dprx, DPRX_RX_CONTROL, reg);
}

static u8 dpcd_caps[16] = {
	0x14, // DPCD 1.4
	0x1e, // Max link rate 8.1Gbps
	0xc4, // Max lane count 4, TPS3, Enhanced frame cap
	0x81, // Down-spread, TPS4
	0x01, // 2 Receiver ports for SST (video & audio)
	0x00, // no downstream ports
	0x01, // 8b/10b support
	0x80, // no downstream ports, OUI present
	0x02, // has local EDID
	0x00, // buffer size?
	0x06,
	0x00,
	0x00, // no physical i2c bus
	0x00, // reserved for eDP
	0x00, // no extended receiver capability present
	0x00, // no legacy adaptor caps
};

static u8 dpcd_sink_spec[12] = {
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

int intel_dprx_register(struct intel_dprx *dprx,
			struct intel_dprx_config *config,
			struct platform_device *pdev)
{
	struct dp_receiver receiver;
	struct dp_sink_device_config sink_dev_config;
	int irq;
	int res;

	dprx->dev = &pdev->dev;

	dprx->iobase = devm_platform_ioremap_resource_byname(pdev, config->reg_core_name);
	if (IS_ERR(dprx->iobase))
		return PTR_ERR(dprx->iobase);

	dprx->iobase_irq = devm_platform_ioremap_resource_byname(pdev, config->reg_irq_name);
	if (IS_ERR(dprx->iobase_irq))
		return PTR_ERR(dprx->iobase_irq);

	irq = platform_get_irq_byname(pdev, config->irq_name);
	if (irq < 0)
		return irq;

	res = devm_request_irq(dprx->dev, irq, dprx_isr, 0, config->irq_name, dprx);
	if (res)
		return res;

	dprx_init(dprx);

	receiver.priv = dprx;
	receiver.ops = &dprx_receiver_ops;
	sink_dev_config.dpcd_caps = dpcd_caps;
	sink_dev_config.sink_spec = dpcd_sink_spec;
	sink_dev_config.mst_count = config->mst_count;
	dp_sink_device_init(&dprx->sink_dev, &sink_dev_config, &receiver);

	writel(DPRX_IRQ_AUX, dprx->iobase_irq + DPRX_IRQ_MASK);

	return 0;
}
