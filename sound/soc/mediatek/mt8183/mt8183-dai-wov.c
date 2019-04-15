/*
 * SPDX-License-Identifier: GPL-2.0
 *
 * Copyright 2019 Google, Inc.
 *
 * MediaTek ALSA SoC Audio DAI Wake-on-Voice Control
 */
#include "mt8183-afe-common.h"

static const struct snd_pcm_hardware wov_hardware = {
	.info = SNDRV_PCM_INFO_MMAP |
		SNDRV_PCM_INFO_INTERLEAVED |
		SNDRV_PCM_INFO_MMAP_VALID,
	.formats = SNDRV_PCM_FMTBIT_S16_LE,
	.rates = SNDRV_PCM_RATE_16000,
	.channels_min = 1,
	.channels_max = 1,
	.period_bytes_min = PAGE_SIZE,
	.period_bytes_max = 0x20000 / 8,
	.periods_min = 8,
	.periods_max = 8,
	.buffer_bytes_max = 0x20000,
};

static int mtk_dai_wov_startup(struct snd_pcm_substream *substream,
		struct snd_soc_dai *dai)
{
	printk(KERN_ERR "TB: %s\n", __func__);

	return snd_soc_set_runtime_hwparams(substream, &wov_hardware);
}

static int mtk_dai_wov_hw_params(struct snd_pcm_substream *substream,
				 struct snd_pcm_hw_params *params,
				 struct snd_soc_dai *dai)
{
	printk(KERN_ERR "TB: %s\n", __func__);

	return 0;
}

static const struct snd_soc_dai_ops mtk_dai_wov_ops = {
	.startup = mtk_dai_wov_startup,
	.hw_params = mtk_dai_wov_hw_params,
};

static struct snd_soc_dai_driver mtk_dai_wov_driver[] = {
	{
		.name = "WoV Mono",
		.id = MT8183_DAI_WOV,
		.capture = {
			.stream_name = "WoV Mono Capture",
			.channels_min = 1,
			.channels_max = 1,
			.rates = SNDRV_PCM_RATE_16000,
			.formats = SNDRV_PCM_FMTBIT_S16_LE,
		},
		.ops = &mtk_dai_wov_ops,
	},
	{
		.name = "WoV Dual",
		.id = MT8183_DAI_WOV_DUAL,
		.capture = {
			.stream_name = "WoV Dual Capture",
			.channels_min = 2,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_48000,
			.formats = SNDRV_PCM_FMTBIT_S16_LE,
		},
		.ops = &mtk_dai_wov_ops,
	},
};

int mt8183_dai_wov_register(struct mtk_base_afe *afe)
{
	struct mtk_base_afe_dai *dai;

	dai = devm_kzalloc(afe->dev, sizeof(*dai), GFP_KERNEL);
	if (!dai)
		return -ENOMEM;

	list_add(&dai->list, &afe->sub_dais);

	dai->dai_drivers = mtk_dai_wov_driver;
	dai->num_dai_drivers = ARRAY_SIZE(mtk_dai_wov_driver);

	return 0;
}
