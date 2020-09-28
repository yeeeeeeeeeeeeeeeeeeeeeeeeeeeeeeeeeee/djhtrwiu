// SPDX-License-Identifier: MIT
/*
 * Copyright (C) 2019 Google, Inc.
 *
 * Authors:
 * Sean Paul <seanpaul@chromium.org>
 */

#include "dp_display.h"
#include "dp_drm.h"
#include "dp_hdcp.h"
#include "dp_reg.h"

/* TODO: WIP */
#include "dp_hdcp_testkey.h"

#include <drm/drm_connector.h>
#include <drm/drm_device.h>
#include <drm/drm_dp_helper.h>
#include <drm/drm_hdcp.h>
#include <drm/drm_print.h>

#include <linux/bitfield.h>
#include <linux/bits.h>
#include <linux/iopoll.h>
#include <linux/random.h>
#include <linux/slab.h>

#define HDCP_KEY_LEN				7
#define HDCP_NUM_KEYS				40

/* Offsets based on hdcp_ksv mmio */
#define DP_HDCP_KSV_AN_LSB			0x0
#define DP_HDCP_KSV_AN_MSB			0x4
#define DP_HDCP_KSV_AKSV_MSB			0x1D8
#define DP_HDCP_KSV_AKSV_LSB			0x1DC

/* Key offsets based on hdcp_key mmio */
#define DP_HDCP_KEY_BASE			0x30
#define  DP_HDCP_KEY_MSB(x) 			(DP_HDCP_KEY_BASE + (x * 8))
#define  DP_HDCP_KEY_LSB(x) 			(DP_HDCP_KEY_MSB(x) + 4)
#define DP_HDCP_KEY_VALID			0x170
#define  DP_HDCP_SW_KEY_VALID			BIT(0)

/*
 * dp_hdcp_key - structure which contains an HDCP key set
 * @ksv: The key selection vector
 * @keys: Contains 40 keys
 */
struct dp_hdcp_key {
	struct drm_hdcp_ksv ksv;
	union {
		u32 words[2];
		u8 bytes[HDCP_KEY_LEN];
	} keys[HDCP_NUM_KEYS];
};

struct dp_hdcp {
	struct drm_device *dev;
	struct drm_connector *connector;

	struct drm_dp_aux *aux;
	struct dp_parser *parser;

	struct drm_hdcp_helper_data *helper_data;
};

static inline void dp_hdcp_write_dp(struct dp_hdcp *hdcp, u32 offset, u32 val)
{
	static u32 last_val = 0xFEEDFACE;
	if (val != last_val)
		drm_err(hdcp->dev, "sphdcp: write_dp[%08x]=%08lx\n", offset, val);
	last_val = val;

	writel(val, hdcp->parser->io.dp_controller.base + offset);
}

static inline u32 dp_hdcp_read_dp(struct dp_hdcp *hdcp, u32 offset)
{
	static u32 last_val = 0xFEEDFACE;
	u32 val = readl(hdcp->parser->io.dp_controller.base + offset);
	if (val != last_val)
		drm_err(hdcp->dev, "sphdcp: read_dp[%08x]=%08lx\n",
			offset, val);
	last_val = val;
	return val;
}

static inline void dp_hdcp_write_hdcp(struct dp_hdcp *hdcp, u32 offset, u32 val)
{
	static u32 last_val = 0xFEEDFACE;
	if (val != last_val)
		drm_err(hdcp->dev, "sphdcp: write_hdcp[%08x]=%08lx\n", offset, val);
	last_val = val;

	writel(val, hdcp->parser->io.hdcp_key.base + offset);
}

static inline u32 dp_hdcp_read_hdcp(struct dp_hdcp *hdcp, u32 offset)
{
	static u32 last_val = 0xFEEDFACE;
	u32 val = readl(hdcp->parser->io.hdcp_key.base + offset);
	if (val != last_val)
		drm_err(hdcp->dev, "sphdcp: read_hdcp[%08x]=%08lx\n", offset, val);
	last_val = val;
	return val;
}

static inline void dp_hdcp_write_tz(struct dp_hdcp *hdcp, u32 offset, u32 val)
{
	static u32 last_val = 0xFEEDFACE;
	if (val != last_val)
		drm_err(hdcp->dev, "sphdcp: write_tz[%08x]=%08lx\n", offset, val);
	last_val = val;
	writel(val, hdcp->parser->io.hdcp_tz.base + offset);
}

static inline u32 dp_hdcp_read_tz(struct dp_hdcp *hdcp, u32 offset)
{
	static u32 last_val = 0xFEEDFACE;
	u32 val = readl(hdcp->parser->io.hdcp_tz.base + offset);
	if (val != last_val)
		drm_err(hdcp->dev, "sphdcp: read_tz[%08x]=%08lx\n", offset, val);
	last_val = val;
	return val;
}

static void dp_hdcp_ingest_key(const u8 *raw, struct dp_hdcp_key *key)
{
	int i;
	const u8 *ptr = raw;

	memcpy(key->ksv.bytes, ptr, DRM_HDCP_KSV_LEN);
	ptr += DRM_HDCP_KSV_LEN;
	for (i = 0; i < HDCP_NUM_KEYS; i++) {
		memcpy(key->keys[i].bytes, ptr, HDCP_KEY_LEN);
		ptr += HDCP_KEY_LEN;
	}
}

static bool dp_hdcp_are_keys_valid(struct drm_connector *connector)
{
	struct dp_hdcp *hdcp = dp_display_connector_to_hdcp(connector);
	u32 val;

	val = dp_hdcp_read_dp(hdcp, DP_HDCP_STATUS);
	return FIELD_GET(DP_HDCP_KEY_STATUS, val) == DP_HDCP_KEY_STATUS_VALID;
}

static int dp_hdcp_load_keys(struct drm_connector *connector)
{
	struct dp_hdcp *hdcp = dp_display_connector_to_hdcp(connector);
	struct dp_hdcp_key *key;
	int i;

	key = kzalloc(sizeof(*key), GFP_KERNEL);
	if (!key)
		return -ENOMEM;

	dp_hdcp_ingest_key(test_key, key);

	dp_hdcp_write_dp(hdcp, 0x200 + DP_HDCP_SW_LOWER_AKSV, key->ksv.words[0]);
	dp_hdcp_write_dp(hdcp, 0x200 + DP_HDCP_SW_UPPER_AKSV, key->ksv.words[1]);

	for (i = 0; i < HDCP_NUM_KEYS; i++) {
		drm_err(hdcp->dev, "sphdcp: key[%d]=%x%x @ %lx/%lx\n",
			i, key->keys[i].words[1], key->keys[i].words[0],
			DP_HDCP_KEY_MSB(i), DP_HDCP_KEY_LSB(i));

		dp_hdcp_write_hdcp(hdcp, DP_HDCP_KEY_LSB(i), key->keys[i].words[0]);
		dp_hdcp_write_hdcp(hdcp, DP_HDCP_KEY_MSB(i), key->keys[i].words[1]);
	}

	dp_hdcp_write_hdcp(hdcp, DP_HDCP_KEY_VALID, DP_HDCP_SW_KEY_VALID);
	wmb();

	/* TODO: What's the offset here? */
	dp_hdcp_write_dp(hdcp, 0x400 + DP_HDCP_ENTROPY_CTRL0, get_random_u32());
	dp_hdcp_write_dp(hdcp, 0x400 + DP_HDCP_ENTROPY_CTRL1, get_random_u32());
	wmb();

	kfree(key);
	return 0;
}

static int dp_hdcp_hdcp2_capable(struct drm_connector *connector, bool *capable)
{
	*capable = false;
	return 0;
}

static int dp_hdcp_hdcp1_read_an_aksv(struct drm_connector *connector,
				      u32 *an, u32 *aksv)
{
	struct dp_hdcp *hdcp = dp_display_connector_to_hdcp(connector);
	bool keys_valid;
	int ret;
	u32 val;

	dp_hdcp_write_dp(hdcp, DP_HDCP_CTRL, 1);

	ret = read_poll_timeout(dp_hdcp_are_keys_valid, keys_valid, keys_valid,
				20 * 1000, 10 * 1000, false, connector);
	if (ret) {
		drm_err(hdcp->dev, "HDCP keys invalid %d\n", ret);
		return ret;
	}

	/* Clear AInfo */
	dp_hdcp_write_dp(hdcp, 0x200 + DP_HDCP_RCVPORT_DATA4, 0);

	aksv[0] = dp_hdcp_read_dp(hdcp, 0x200 + DP_HDCP_RCVPORT_DATA3);
	aksv[1] = GENMASK(7, 0) & dp_hdcp_read_dp(hdcp, 0x200 + DP_HDCP_RCVPORT_DATA4);

	ret = read_poll_timeout(dp_hdcp_read_dp, val,
				(val & DP_HDCP_AN_READY_MASK) == DP_HDCP_AN_READY_MASK,
				100, 10 * 1000, false, hdcp, DP_HDCP_STATUS);
	if (ret) {
		drm_err(hdcp->dev, "AN failed to become ready %x/%d\n", val, ret);
		return ret;
	}

	/*
	 * Get An from hardware, for unknown reasons we need to read the reg
	 * twice to get valid data.
	 */
	dp_hdcp_read_dp(hdcp, DP_HDCP_RCVPORT_DATA5);
	an[0] = dp_hdcp_read_dp(hdcp, DP_HDCP_RCVPORT_DATA5);

	dp_hdcp_read_dp(hdcp, DP_HDCP_RCVPORT_DATA6);
	an[1] = dp_hdcp_read_dp(hdcp, DP_HDCP_RCVPORT_DATA6);

	drm_err(hdcp->dev, "READBACK AKSV %08lx %08lx %*ph\n",
		aksv[0], aksv[1], 5, aksv);
	drm_err(hdcp->dev, "sphdcp: read An_lsb=%08x\n", an[0]);
	drm_err(hdcp->dev, "sphdcp: read An_msb=%08x\n", an[1]);

	return 0;
}

static int dp_hdcp_hdcp1_store_receiver_info(struct drm_connector *connector,
					     u32 *ksv, u32 status, u8 bcaps)
{
	struct dp_hdcp *hdcp = dp_display_connector_to_hdcp(connector);
	u32 val;

	dp_hdcp_write_tz(hdcp, HDCP_SEC_DP_TZ_HV_HLOS_HDCP_RCVPORT_DATA0,
			 ksv[0]);
	dp_hdcp_write_tz(hdcp, HDCP_SEC_DP_TZ_HV_HLOS_HDCP_RCVPORT_DATA1,
			 ksv[1]);

	val = ((status & GENMASK(15, 0)) << 8) | (bcaps & GENMASK(7, 0));

	dp_hdcp_write_tz(hdcp, HDCP_SEC_DP_TZ_HV_HLOS_HDCP_RCVPORT_DATA12, val);


	drm_err(hdcp->dev, "sphdcp: data0=%08x\n", ksv[0]);
	drm_err(hdcp->dev, "sphdcp: data1=%08x\n", ksv[1]);
	drm_err(hdcp->dev, "sphdcp: data12=%08x\n", val);
	return 0;
}

static int dp_hdcp_hdcp1_enable_encryption(struct drm_connector *connector)
{
	return 0;
}

static int dp_hdcp_hdcp1_wait_for_r0(struct drm_connector *connector)
{
	struct dp_hdcp *hdcp = dp_display_connector_to_hdcp(connector);
	int ret;
	u32 val;

	ret = read_poll_timeout(dp_hdcp_read_dp, val, (val & DP_HDCP_R0_READY),
				100, 1000, false, hdcp,
				DP_HDCP_STATUS);
	if (ret) {
		drm_err(hdcp->dev, "HDCP R0 not ready %x/%d\n", val, ret);
		return ret;
	}

	return 0;
}

static int dp_hdcp_hdcp1_match_ri(struct drm_connector *connector, u32 ri_prime)
{
	struct dp_hdcp *hdcp = dp_display_connector_to_hdcp(connector);
	int ret;
	u32 val;

	drm_err(hdcp->dev, "Ri' word=%08x\n", ri_prime);
	dp_hdcp_write_dp(hdcp, DP_HDCP_RCVPORT_DATA2_0, ri_prime);

	ret = read_poll_timeout(dp_hdcp_read_dp, val, (val & DP_HDCP_RI_MATCH),
				20 * 1000, 100 * 1000, false, hdcp,
				DP_HDCP_STATUS);
	if (ret) {
		drm_err(hdcp->dev, "Failed to match Ri and Ri` (%08x) %08x/%d\n",
			ri_prime, val, ret);
		return ret;
	}
	return 0;
}

static int dp_hdcp_hdcp1_store_ksv_fifo(struct drm_connector *connector,
					u8 *ksv_fifo, u8 num_downstream,
					u8 *bstatus)
{
	struct dp_hdcp *hdcp = dp_display_connector_to_hdcp(connector);
	int num_bytes = (num_downstream * DRM_HDCP_KSV_LEN);
	int ret, i;
	u32 val;

	/* Reset the SHA computation block */
	dp_hdcp_write_tz(hdcp, HDCP_SEC_DP_TZ_HV_HLOS_HDCP_SHA_CTRL,
			 DP_HDCP_SHA_CTRL_RESET);
	dp_hdcp_write_tz(hdcp, HDCP_SEC_DP_TZ_HV_HLOS_HDCP_SHA_CTRL, 0);

	/*
	 * KSV info gets written a byte at a time in the same order it was
	 * received. Every 64 bytes, we need to wait for the SHA_BLOCK_DONE
	 * bit to be set in SHA_CTRL.
	 */
	for (i = 0; i < num_bytes; i++) {
		val = FIELD_PREP(DP_HDCP_SHA_DATA_MASK, ksv_fifo[i]);

		if (i == (num_bytes - 1))
			val |= DP_HDCP_SHA_DATA_DONE;

		dp_hdcp_write_tz(hdcp, HDCP_SEC_DP_TZ_HV_HLOS_HDCP_SHA_DATA,
				 val);

		if (((i + 1) % 64) != 0)
			continue;

		ret = read_poll_timeout(dp_hdcp_read_dp, val,
					(val & DP_HDCP_SHA_DONE), 100,
					100 * 1000, false, hdcp,
					DP_HDCP_SHA_STATUS);
		if (ret) {
			drm_err(hdcp->dev, "SHA block incomplete %d\n", ret);
			return ret;
		}
	}

	ret = read_poll_timeout(dp_hdcp_read_dp, val,
				(val & DP_HDCP_SHA_COMP_DONE), 100, 100 * 1000,
				false, hdcp, DP_HDCP_SHA_STATUS);
	if (ret) {
		drm_err(hdcp->dev, "SHA computation incomplete %d\n", ret);
		return ret;
	}

	return 0;
}

static int dp_hdcp_hdcp1_disable(struct drm_connector *connector)
{
	struct dp_hdcp *hdcp = dp_display_connector_to_hdcp(connector);
	u32 val;

	val = dp_hdcp_read_dp(hdcp, REG_DP_SW_RESET);
	dp_hdcp_write_dp(hdcp, REG_DP_SW_RESET, val | DP_HDCP_SW_RESET);

	/* Disable encryption and disable the HDCP block */
	dp_hdcp_write_dp(hdcp, DP_HDCP_CTRL, 0);

	dp_hdcp_write_dp(hdcp, REG_DP_SW_RESET, val);

	return 0;
}

int dp_hdcp_enable(struct dp_hdcp *hdcp, unsigned int content_type)
{
	drm_err(hdcp->dev, "sphdcp: hdcp=%p\n", hdcp);
	drm_err(hdcp->dev, "sphdcp: %s:%d\n", hdcp->connector->name,
		hdcp->connector->base.id);

	return drm_hdcp_helper_enable_hdcp(hdcp->helper_data, content_type);
}

int dp_hdcp_disable(struct dp_hdcp *hdcp)
{
	drm_err(hdcp->dev, "sphdcp: hdcp=%p\n", hdcp);
	drm_err(hdcp->dev, "sphdcp: %s:%d\n", hdcp->connector->name,
		hdcp->connector->base.id);

	return drm_hdcp_helper_disable_hdcp(hdcp->helper_data);
}

static const struct drm_hdcp_helper_funcs dp_hdcp_funcs = {
	.are_keys_valid = dp_hdcp_are_keys_valid,
	.load_keys = dp_hdcp_load_keys,
	.hdcp2_capable = dp_hdcp_hdcp2_capable,
	.hdcp1_read_an_aksv = dp_hdcp_hdcp1_read_an_aksv,
	.hdcp1_store_receiver_info = dp_hdcp_hdcp1_store_receiver_info,
	.hdcp1_enable_encryption = dp_hdcp_hdcp1_enable_encryption,
	.hdcp1_wait_for_r0 = dp_hdcp_hdcp1_wait_for_r0,
	.hdcp1_match_ri = dp_hdcp_hdcp1_match_ri,
	.hdcp1_store_ksv_fifo = dp_hdcp_hdcp1_store_ksv_fifo,
	.hdcp1_disable = dp_hdcp_hdcp1_disable,
};

int dp_hdcp_attach(struct dp_hdcp *hdcp, struct drm_connector *connector)
{
	struct drm_device *dev = connector->dev;
	struct drm_hdcp_helper_data *helper_data;
	int ret;

	/* HDCP is not configured for this device */
	if (!hdcp || !hdcp->parser || hdcp->parser->io.hdcp_key.len == 0) {
		drm_err(dev, "sphdcp: hdcp_key len zero\n");
		return 0;
	}

	helper_data = drm_hdcp_helper_initialize_dp(connector, hdcp->aux,
						    &dp_hdcp_funcs);
	if (IS_ERR_OR_NULL(helper_data))
		return PTR_ERR(helper_data);

	ret = drm_connector_attach_content_protection_property(connector, false);
	if (ret) {
		drm_hdcp_helper_destroy(helper_data);
		drm_err(dev, "Failed to attach content protection prop %d\n", ret);
		return ret;
	}

	drm_err(connector->dev, "sphdcp: hdcp_attach %s:%d hdcp=%p\n",
		connector->name, connector->base.id, hdcp);

	hdcp->dev = connector->dev;
	hdcp->connector = connector;
	hdcp->helper_data = helper_data;

	return 0;
}

struct dp_hdcp *dp_hdcp_get(struct dp_parser *parser, struct drm_dp_aux *aux)
{
	struct dp_hdcp *hdcp;

	hdcp = devm_kzalloc(&parser->pdev->dev, sizeof(*hdcp), GFP_KERNEL);
	if (!hdcp)
		return ERR_PTR(-ENOMEM);

	hdcp->parser = parser;
	hdcp->aux = aux;

	return hdcp;
}

void dp_hdcp_put(struct dp_hdcp *hdcp)
{
	//drm_hdcp_helper_destroy(hdcp->helper_data);
}