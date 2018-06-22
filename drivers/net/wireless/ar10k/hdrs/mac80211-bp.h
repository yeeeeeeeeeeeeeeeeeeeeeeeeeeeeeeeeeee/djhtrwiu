/*
 * ChromeOS backport definitions
 * Copyright (C) 2015-2017 Intel Deutschland GmbH
 * Copyright (C) 2018 Intel Corporation
 * Copyright (c) 2018, The Linux Foundation.
 */

#include <hdrs/mac80211-exp.h>
#include <hdrs/ath-exp.h>

#include <linux/types.h>
#include <linux/list.h>
#include <linux/skbuff.h>
#include <linux/spinlock_types.h>

#include <net/cfg80211.h>

#if LINUX_VERSION_CODE < KERNEL_VERSION(3,14,0)
#include "u64_stats_sync.h"

struct pcpu_sw_netstats {
	u64     rx_packets;
	u64     rx_bytes;
	u64     tx_packets;
	u64     tx_bytes;
	struct u64_stats_sync   syncp;
};

#define netdev_tstats(dev)	((struct pcpu_sw_netstats *)dev->ml_priv)
#define netdev_assign_tstats(dev, e)	dev->ml_priv = (e);
#else
#define netdev_tstats(dev)	dev->tstats
#define netdev_assign_tstats(dev, e)	dev->tstats = (e);
#endif /* LINUX_VERSION_CODE < KERNEL_VERSION(3,14,0) */

#if CFG80211_VERSION < KERNEL_VERSION(4,4,0)
struct cfg80211_scan_info {
	u64 scan_start_tsf;
	u8 tsf_bssid[ETH_ALEN] __aligned(2);
	bool aborted;
};

static inline void
backport_cfg80211_scan_done(struct cfg80211_scan_request *request,
			    struct cfg80211_scan_info *info)
{
	cfg80211_scan_done(request, info->aborted);
}
#define cfg80211_scan_done backport_cfg80211_scan_done
#endif

#if CFG80211_VERSION < KERNEL_VERSION(4,4,0)
struct cfg80211_inform_bss {
	struct ieee80211_channel *chan;
	enum nl80211_bss_scan_width scan_width;
	s32 signal;
	u64 boottime_ns;
};

static inline struct cfg80211_bss *
cfg80211_inform_bss_frame_data(struct wiphy *wiphy,
			       struct cfg80211_inform_bss *data,
			       struct ieee80211_mgmt *mgmt, size_t len,
			       gfp_t gfp)

{
	return cfg80211_inform_bss_width_frame(wiphy, data->chan,
					       data->scan_width, mgmt,
					       len, data->signal, gfp);
}
#endif

#if CFG80211_VERSION < KERNEL_VERSION(3,19,0)
#define NL80211_FEATURE_MAC_ON_CREATE 0 /* cannot be used */

struct ocb_setup {
	struct cfg80211_chan_def chandef;
};

static inline long ktime_get_seconds(void)
{
	struct timespec uptime;

	ktime_get_ts(&uptime);
	return uptime.tv_sec;
}

static inline bool ieee80211_viftype_ocb(unsigned int iftype)
{
	return false;
}

static inline struct wiphy *
wiphy_new_nm(const struct cfg80211_ops *ops, int sizeof_priv,
	     const char *requested_name)
{
	/* drop the requested name since it's not supported */
	return wiphy_new(ops, sizeof_priv);
}

static inline void
cfg80211_cqm_beacon_loss_notify(struct net_device *dev, gfp_t gfp)
{
	/* don't do anything - this event is unused by the supplicant here */
}

static inline void
cfg80211_ch_switch_started_notify(struct net_device *dev,
				  struct cfg80211_chan_def *chandef,
				  u8 count)
{
}
#else
static inline bool ieee80211_viftype_ocb(unsigned int iftype)
{
	return iftype == NL80211_IFTYPE_OCB;
}
#endif /* 3.19 */

#if CFG80211_VERSION < KERNEL_VERSION(4,0,0)
struct cfg80211_tid_stats {
	u32 filled;
	u64 rx_msdu;
	u64 tx_msdu;
	u64 tx_msdu_retries;
	u64 tx_msdu_failed;
};

static inline void
cfg80211_del_sta_sinfo(struct net_device *dev, const u8 *mac_addr,
		       struct station_info *sinfo, gfp_t gfp)
{
	cfg80211_del_sta(dev, mac_addr, gfp);
}

enum rate_info_bw {
	RATE_INFO_BW_20 = 0,
	RATE_INFO_BW_5,
	RATE_INFO_BW_10,
	RATE_INFO_BW_40,
	RATE_INFO_BW_80,
	RATE_INFO_BW_160,
};

enum ieee80211_bss_type {
	IEEE80211_BSS_TYPE_ESS,
	IEEE80211_BSS_TYPE_PBSS,
	IEEE80211_BSS_TYPE_IBSS,
	IEEE80211_BSS_TYPE_MBSS,
	IEEE80211_BSS_TYPE_ANY
};

enum ieee80211_privacy {
	IEEE80211_PRIVACY_ON,
	IEEE80211_PRIVACY_OFF,
	IEEE80211_PRIVACY_ANY
};

#define IEEE80211_PRIVACY(x)	\
	((x) ? IEEE80211_PRIVACY_ON : IEEE80211_PRIVACY_OFF)

static inline struct cfg80211_bss *
ar10k_cfg80211_get_bss(struct wiphy *wiphy,
			 struct ieee80211_channel *channel,
			 const u8 *bssid,
			 const u8 *ssid, size_t ssid_len,
			 enum ieee80211_bss_type bss_type,
			 enum ieee80211_privacy privacy)
{
	u16 capa_val = 0;
	u16 capa_msk = 0;

	switch (bss_type) {
	case IEEE80211_BSS_TYPE_ESS:
		capa_val |= WLAN_CAPABILITY_ESS;
		capa_msk |= WLAN_CAPABILITY_ESS;
		break;
	case IEEE80211_BSS_TYPE_PBSS:
	case IEEE80211_BSS_TYPE_MBSS:
		WARN_ON(1);
		break;
	case IEEE80211_BSS_TYPE_IBSS:
		capa_val |= WLAN_CAPABILITY_IBSS;
		capa_msk |= WLAN_CAPABILITY_IBSS;
		break;
	case IEEE80211_BSS_TYPE_ANY:
		break;
	}

	switch (privacy) {
	case IEEE80211_PRIVACY_ON:
		capa_val |= WLAN_CAPABILITY_PRIVACY;
		capa_msk |= WLAN_CAPABILITY_PRIVACY;
		break;
	case IEEE80211_PRIVACY_OFF:
		capa_msk |= WLAN_CAPABILITY_PRIVACY;
		break;
	case IEEE80211_PRIVACY_ANY:
		break;
	}

	return cfg80211_get_bss(wiphy, channel, bssid, ssid, ssid_len,
				capa_msk, capa_val);
}
#define cfg80211_get_bss ar10k_cfg80211_get_bss

static inline bool
ieee80211_chandef_to_operating_class(struct cfg80211_chan_def *chandef,
				     u8 *op_class)
{
	u8 vht_opclass;
	u16 freq = chandef->center_freq1;

	if (freq >= 2412 && freq <= 2472) {
		if (chandef->width > NL80211_CHAN_WIDTH_40)
			return false;

		/* 2.407 GHz, channels 1..13 */
		if (chandef->width == NL80211_CHAN_WIDTH_40) {
			if (freq > chandef->chan->center_freq)
				*op_class = 83; /* HT40+ */
			else
				*op_class = 84; /* HT40- */
		} else {
			*op_class = 81;
		}

		return true;
	}

	if (freq == 2484) {
		if (chandef->width > NL80211_CHAN_WIDTH_40)
			return false;

		*op_class = 82; /* channel 14 */
		return true;
	}

	switch (chandef->width) {
	case NL80211_CHAN_WIDTH_80:
		vht_opclass = 128;
		break;
	case NL80211_CHAN_WIDTH_160:
		vht_opclass = 129;
		break;
	case NL80211_CHAN_WIDTH_80P80:
		vht_opclass = 130;
		break;
	case NL80211_CHAN_WIDTH_10:
	case NL80211_CHAN_WIDTH_5:
		return false; /* unsupported for now */
	default:
		vht_opclass = 0;
		break;
	}

	/* 5 GHz, channels 36..48 */
	if (freq >= 5180 && freq <= 5240) {
		if (vht_opclass) {
			*op_class = vht_opclass;
		} else if (chandef->width == NL80211_CHAN_WIDTH_40) {
			if (freq > chandef->chan->center_freq)
				*op_class = 116;
			else
				*op_class = 117;
		} else {
			*op_class = 115;
		}

		return true;
	}

	/* 5 GHz, channels 52..64 */
	if (freq >= 5260 && freq <= 5320) {
		if (vht_opclass) {
			*op_class = vht_opclass;
		} else if (chandef->width == NL80211_CHAN_WIDTH_40) {
			if (freq > chandef->chan->center_freq)
				*op_class = 119;
			else
				*op_class = 120;
		} else {
			*op_class = 118;
		}

		return true;
	}

	/* 5 GHz, channels 100..144 */
	if (freq >= 5500 && freq <= 5720) {
		if (vht_opclass) {
			*op_class = vht_opclass;
		} else if (chandef->width == NL80211_CHAN_WIDTH_40) {
			if (freq > chandef->chan->center_freq)
				*op_class = 122;
			else
				*op_class = 123;
		} else {
			*op_class = 121;
		}

		return true;
	}

	/* 5 GHz, channels 149..169 */
	if (freq >= 5745 && freq <= 5845) {
		if (vht_opclass) {
			*op_class = vht_opclass;
		} else if (chandef->width == NL80211_CHAN_WIDTH_40) {
			if (freq > chandef->chan->center_freq)
				*op_class = 126;
			else
				*op_class = 127;
		} else if (freq <= 5805) {
			*op_class = 124;
		} else {
			*op_class = 125;
		}

		return true;
	}

	/* 56.16 GHz, channel 1..4 */
	if (freq >= 56160 + 2160 * 1 && freq <= 56160 + 2160 * 4) {
		if (chandef->width >= NL80211_CHAN_WIDTH_40)
			return false;

		*op_class = 180;
		return true;
	}

	/* not supported yet */
	return false;
}

#ifndef U16_MAX
#define U16_MAX         ((u16)~0U)
#endif
#endif

typedef struct survey_info cfg_survey_info_t;
#if CFG80211_VERSION < KERNEL_VERSION(4,0,0)
#define survey_info bp_survey_info
struct survey_info {
	struct ieee80211_channel *channel;
	u64 time;
	u64 time_busy;
	u64 time_ext_busy;
	u64 time_rx;
	u64 time_tx;
	u64 time_scan;
	u32 filled;
	s8 noise;
};
#define SURVEY_INFO_TIME SURVEY_INFO_CHANNEL_TIME
#define SURVEY_INFO_TIME_BUSY SURVEY_INFO_CHANNEL_TIME_BUSY
#define SURVEY_INFO_TIME_EXT_BUSY SURVEY_INFO_CHANNEL_TIME_EXT_BUSY
#define SURVEY_INFO_TIME_RX SURVEY_INFO_CHANNEL_TIME_RX
#define SURVEY_INFO_TIME_TX SURVEY_INFO_CHANNEL_TIME_TX
#define SURVEY_INFO_TIME_SCAN 0
static inline void ar10k_convert_survey_info(struct survey_info *survey,
					       cfg_survey_info_t *cfg)
{
	cfg->channel = survey->channel;
	cfg->channel_time = survey->time;
	cfg->channel_time_busy = survey->time_busy;
	cfg->channel_time_ext_busy = survey->time_ext_busy;
	cfg->channel_time_rx = survey->time_rx;
	cfg->channel_time_tx = survey->time_tx;
	cfg->noise = survey->noise;
	cfg->filled = survey->filled;
}
#else
static inline void ar10k_convert_survey_info(struct survey_info *survey,
					       cfg_survey_info_t *cfg)
{
	memcpy(cfg, survey, sizeof(*cfg));
}
#endif

#if CFG80211_VERSION < KERNEL_VERSION(4,3,0)
#define cfg80211_reg_can_beacon_relax(wiphy, chandef, iftype) \
	cfg80211_reg_can_beacon(wiphy, chandef, iftype)
#endif


#if CFG80211_VERSION < KERNEL_VERSION(4,4,0)
#define CFG80211_STA_AP_CLIENT_UNASSOC CFG80211_STA_AP_CLIENT
#endif

#if CFG80211_VERSION < KERNEL_VERSION(4,1,0)
size_t ieee80211_ie_split_ric(const u8 *ies, size_t ielen,
			      const u8 *ids, int n_ids,
			      const u8 *after_ric, int n_after_ric,
			      size_t offset);
size_t ieee80211_ie_split(const u8 *ies, size_t ielen,
			  const u8 *ids, int n_ids, size_t offset);
#endif

#if CFG80211_VERSION < KERNEL_VERSION(4,4,0)
struct iface_combination_params {
	int num_different_channels;
	u8 radar_detect;
	int iftype_num[NUM_NL80211_IFTYPES];
	u32 new_beacon_int;
};

static inline
int ar10k_check_combinations(struct wiphy *wiphy,
			       struct iface_combination_params *params)
{
	return cfg80211_check_combinations(wiphy,
					   params->num_different_channels,
					   params->radar_detect,
					   params->iftype_num);
}

#define cfg80211_check_combinations ar10k_check_combinations


static inline
int ar10k_iter_combinations(struct wiphy *wiphy,
			      struct iface_combination_params *params,
			      void (*iter)(const struct ieee80211_iface_combination *c,
					   void *data),
			      void *data)
{
	return cfg80211_iter_combinations(wiphy, params->num_different_channels,
					  params->radar_detect,
					  params->iftype_num,
					  iter, data);
}

#define cfg80211_iter_combinations ar10k_iter_combinations
#endif


#if CFG80211_VERSION < KERNEL_VERSION(4,0,0)
/* must be after the (potential) definition of RATE_INFO_BW_HE_RU */
static inline void set_rate_info_bw(struct rate_info *ri, int bw)
{
	switch (bw) {
	case RATE_INFO_BW_20:
		break;
	case RATE_INFO_BW_5:
	case RATE_INFO_BW_10:
		break;
	case RATE_INFO_BW_40:
		ri->flags |= RATE_INFO_FLAGS_40_MHZ_WIDTH;
		break;
	case RATE_INFO_BW_80:
		ri->flags |= RATE_INFO_FLAGS_80_MHZ_WIDTH;
		break;
	case RATE_INFO_BW_160:
		ri->flags |= RATE_INFO_FLAGS_160_MHZ_WIDTH;
		break;
	}
}
#else
static inline void set_rate_info_bw(struct rate_info *ri, int bw)
{
	ri->bw = bw;
}
#endif /* CFG80211_VERSION < KERNEL_VERSION(4,0,0) */

#if CFG80211_VERSION < KERNEL_VERSION(4,0,0)
static inline void wiphy_ext_feature_set(struct wiphy *wiphy, int ftidx)
{
}
#endif
