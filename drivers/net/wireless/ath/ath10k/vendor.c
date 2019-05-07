// SPDX-License-Identifier: ISC
/*
 * Copyright (c) 2019, The Linux Foundation. All rights reserved.
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#include <net/netlink.h>
#include <linux/bitfield.h>

#include "core.h"
#include "debug.h"

#define SAR_LIMITS_SAR_ENABLE QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SAR_ENABLE
#define SAR_LIMITS_NUM_SPECS QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_NUM_SPECS
#define SAR_LIMITS_SPEC QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SPEC
#define SAR_LIMITS_SPEC_BAND QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SPEC_BAND
#define SAR_LIMITS_SPEC_CHAIN QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SPEC_CHAIN
#define SAR_LIMITS_SPEC_MODULATION \
	QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SPEC_MODULATION
#define SAR_LIMITS_SPEC_POWER_LIMIT \
	QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SPEC_POWER_LIMIT
#define SAR_LIMITS_SPEC_POWER_LIMIT_INDEX \
	QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_SPEC_POWER_LIMIT_INDEX
#define SAR_LIMITS_MAX QCA_WLAN_VENDOR_ATTR_SAR_LIMITS_MAX

static const struct nla_policy
sar_limits_policy[SAR_LIMITS_MAX + 1] = {
	[SAR_LIMITS_SAR_ENABLE] = {.type = NLA_U32},
	[SAR_LIMITS_NUM_SPECS] = {.type = NLA_U32},
	[SAR_LIMITS_SPEC_BAND] = {.type = NLA_U32},
	[SAR_LIMITS_SPEC_CHAIN] = {.type = NLA_U32},
	[SAR_LIMITS_SPEC_MODULATION] = {.type = NLA_U32},
	[SAR_LIMITS_SPEC_POWER_LIMIT] = {.type = NLA_U32},
	[SAR_LIMITS_SPEC_POWER_LIMIT_INDEX] = {.type = NLA_U32},
};

static int ath10k_vendor_set_dynamic_sar_power_limits(struct wiphy *wiphy,
						      struct wireless_dev *wdev,
						      const void *data,
						      int data_len)
{
	int ret = 0, rem;
	struct ieee80211_hw *hw = wiphy_to_ieee80211_hw(wiphy);
	struct ath10k *ar = hw->priv;
	struct nlattr *spec[SAR_LIMITS_MAX + 1];
	struct nlattr *tb[SAR_LIMITS_MAX + 1];
	struct nlattr *spec_list;
	u32 limit;
	enum nl80211_band band;

	if (nla_parse(tb, SAR_LIMITS_MAX, data, data_len,
		      sar_limits_policy, NULL)) {
		ath10k_warn(ar, "invalid SAR attr\n");
		return -EINVAL;
	}

	if (!tb[SAR_LIMITS_SPEC]) {
		ath10k_warn(ar, "invalid SAR specification list\n");
		return -EINVAL;
	}

	nla_for_each_nested(spec_list, tb[SAR_LIMITS_SPEC], rem) {
		if (nla_parse(spec,
			      SAR_LIMITS_MAX,
			      nla_data(spec_list),
			      nla_len(spec_list),
			      sar_limits_policy,
			      NULL)) {
			ath10k_warn(ar, "nla_parse failed for SAR Spec list\n");
			return -EINVAL;
		}

		if (spec[SAR_LIMITS_SPEC_POWER_LIMIT])
			limit = nla_get_u32(spec[SAR_LIMITS_SPEC_POWER_LIMIT]);
		else
			limit = 0;

		if (spec[SAR_LIMITS_SPEC_BAND])
			band = nla_get_u32(spec[SAR_LIMITS_SPEC_BAND]);
		else
			band = NUM_NL80211_BANDS;

		if (band == NL80211_BAND_2GHZ && limit <= ar->hw_max_tx_power) {
			ar->tx_power_2g_limit = limit;
		} else if (band == NL80211_BAND_5GHZ) {
			if (FIELD_GET(ATH10K_SAR_5G_0_MASK,
				      limit) <= ar->hw_max_tx_power)
				ar->tx_power_5g_limit[0] =
					FIELD_GET(ATH10K_SAR_5G_0_MASK, limit);
			if (FIELD_GET(ATH10K_SAR_5G_1_MASK,
				      limit) <= ar->hw_max_tx_power)
				ar->tx_power_5g_limit[1] =
					FIELD_GET(ATH10K_SAR_5G_1_MASK, limit);
			if (FIELD_GET(ATH10K_SAR_5G_2_MASK,
				      limit) <= ar->hw_max_tx_power)
				ar->tx_power_5g_limit[2] =
					FIELD_GET(ATH10K_SAR_5G_2_MASK, limit);
			if (FIELD_GET(ATH10K_SAR_5G_3_MASK,
				      limit) <= ar->hw_max_tx_power)
				ar->tx_power_5g_limit[3] =
					FIELD_GET(ATH10K_SAR_5G_3_MASK, limit);
			}
	}

	ar->tx_power_valid = true;
	ath10k_core_set_sar_power_limit(ar);

	ath10k_dbg(ar, ATH10K_DBG_BOOT, "vendor sar power: max: %d, 2.4G: %d, 5G_1: %d, 5G_2: %d, 5G_3: %d, 5G_4: %d\n",
		   ar->hw_max_tx_power,
		   ar->tx_power_2g_limit,
		   ar->tx_power_5g_limit[0],
		   ar->tx_power_5g_limit[1],
		   ar->tx_power_5g_limit[2],
		   ar->tx_power_5g_limit[3]);

	return ret;
}

static const struct wiphy_vendor_command ath10k_vendor_commands[] = {
	{
		.info = {
			.vendor_id = QCA_NL80211_VENDOR_ID,
			.subcmd = QCA_NL80211_VENDOR_SUBCMD_SET_SAR_LIMITS,
		},
		.flags = WIPHY_VENDOR_CMD_NEED_WDEV |
			 WIPHY_VENDOR_CMD_NEED_RUNNING,
		.doit = ath10k_vendor_set_dynamic_sar_power_limits,
	}
};

void ath10k_vendor_register(struct ath10k *ar)
{
	ar->hw->wiphy->vendor_commands = ath10k_vendor_commands;
	ar->hw->wiphy->n_vendor_commands = ARRAY_SIZE(ath10k_vendor_commands);
}

