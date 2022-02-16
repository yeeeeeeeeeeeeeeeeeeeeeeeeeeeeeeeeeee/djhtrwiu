// SPDX-License-Identifier: GPL-2.0
//
// mtk-dsp-sof-common.c  --  Mediatek dso sof common ctrl
//
// Copyright (c) 2022 MediaTek Inc.
// Author: Chunxu Li <chunxu.li@mediatek.com>

#include <mtk-dsp-sof-common.h>
#include <mtk-soc-card.h>

/* fixup the BE DAI link to match any values from topology */
static int mtk_sof_dai_link_fixup(struct snd_soc_pcm_runtime *rtd,
				  struct snd_pcm_hw_params *params)
{
	struct snd_soc_card *card = rtd->card;
	struct snd_soc_dai_link *sof_dai_link = NULL;
	struct mtk_soc_card_data *card_data =
		snd_soc_card_get_drvdata(card);
	struct mtk_sof_priv *sof_priv = card_data->sof_priv;
	struct snd_soc_pcm_runtime *runtime;
	struct snd_soc_dai *cpu_dai;
	int i, j, ret = 0;

	for (i = 0; i < sof_priv->num_streams; i++) {
		const struct sof_conn_stream *conn = &sof_priv->conn_streams[i];

		if (strcmp(rtd->dai_link->name, conn->normal_link))
			continue;

		for_each_card_rtds(card, runtime) {
			if (strcmp(runtime->dai_link->name, conn->sof_link))
				continue;

			for_each_rtd_cpu_dais(runtime, j, cpu_dai) {
				if (cpu_dai->stream_active[conn->stream_dir] > 0) {
					sof_dai_link = runtime->dai_link;
					break;
				}
			}
			break;
		}

		if (sof_dai_link && sof_dai_link->be_hw_params_fixup)
			ret = sof_dai_link->be_hw_params_fixup(runtime, params);

		break;
	}

	return ret;
}

int mtk_sof_card_late_probe(struct snd_soc_card *card)
{
	struct snd_soc_pcm_runtime *runtime;
	struct snd_soc_component *sof_comp;
	struct mtk_soc_card_data *card_data =
		snd_soc_card_get_drvdata(card);
	struct mtk_sof_priv *sof_priv = card_data->sof_priv;
	int i;

	/* 1. find sof component */
	for_each_card_rtds(card, runtime) {
		for (i = 0; i < runtime->num_components; i++) {
			if (!runtime->components[i]->driver->name)
				continue;
			if (!strcmp(runtime->components[i]->driver->name, "sof-audio-component")) {
				sof_comp = runtime->components[i];
				break;
			}
		}
	}

	if (!sof_comp) {
		dev_info(card->dev, " probe without sof-audio-component\n");
		return 0;
	}

	/* 2. add route path and fixup callback */
	for (i = 0; i < sof_priv->num_streams; i++) {
		const struct sof_conn_stream *conn = &sof_priv->conn_streams[i];
		struct snd_soc_pcm_runtime *sof_rtd = NULL;
		struct snd_soc_pcm_runtime *normal_rtd = NULL;
		struct snd_soc_pcm_runtime *rtd = NULL;

		for_each_card_rtds(card, rtd) {
			if (!strcmp(rtd->dai_link->name, conn->sof_link)) {
				sof_rtd = rtd;
				continue;
			}
			if (!strcmp(rtd->dai_link->name, conn->normal_link)) {
				normal_rtd = rtd;
				continue;
			}
			if (normal_rtd && sof_rtd)
				break;
		}
		if (normal_rtd && sof_rtd) {
			int j;
			struct snd_soc_dai *cpu_dai;

			for_each_rtd_cpu_dais(sof_rtd, j, cpu_dai) {
				struct snd_soc_dapm_route route;
				struct snd_soc_dapm_path *p = NULL;
				struct snd_soc_dapm_widget *play_widget =
					cpu_dai->playback_widget;
				struct snd_soc_dapm_widget *cap_widget =
					cpu_dai->capture_widget;
				memset(&route, 0, sizeof(route));
				if (conn->stream_dir == SNDRV_PCM_STREAM_CAPTURE &&
				    cap_widget) {
					snd_soc_dapm_widget_for_each_sink_path(cap_widget, p) {
						route.source = conn->sof_dma;
						route.sink = p->sink->name;
						snd_soc_dapm_add_routes(&card->dapm, &route, 1);
					}
				} else if (conn->stream_dir == SNDRV_PCM_STREAM_PLAYBACK &&
						play_widget){
					snd_soc_dapm_widget_for_each_source_path(play_widget, p) {
						route.source = p->source->name;
						route.sink = conn->sof_dma;
						snd_soc_dapm_add_routes(&card->dapm, &route, 1);
					}
				} else {
					dev_err(cpu_dai->dev, "stream dir and widget not pair\n");
				}
			}
			normal_rtd->dai_link->be_hw_params_fixup = mtk_sof_dai_link_fixup;
		}
	}

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_sof_card_late_probe);

int mtk_sof_dailink_parse_of(struct snd_soc_card *card, struct device_node *np,
			     const char *propname)
{
	struct device *dev = card->dev;
	struct snd_soc_dai_link *pre_dai_link = card->dai_link;
	int pre_num_links = card->num_links;
	struct snd_soc_dai_link *link;
	const char *dai_name = NULL;
	int i, j, ret, num_links;

	num_links = of_property_count_strings(np, "mediatek,dai-link");
	dev_info(dev, "%s(), num_links:%d\n", __func__, num_links);
	if (num_links < 0 || num_links > card->num_links) {
		dev_dbg(dev, "number of dai-link is invalid\n");
		return -EINVAL;
	}

	card->dai_link = devm_kcalloc(dev, num_links, sizeof(*link), GFP_KERNEL);
	if (!card->dai_link)
		return -ENOMEM;

	card->num_links = 0;
	link = card->dai_link;

	for (i = 0; i < num_links; i++) {
		ret = of_property_read_string_index(np, propname, i, &dai_name);
		if (ret) {
			dev_dbg(dev, "ASoC: Property '%s' index %d could not be read: %d\n",
				propname, i, ret);
			return -EINVAL;
		}
		dev_info(dev, "%s()  dai_name:%s\n", __func__, dai_name);
		for (j = 0; j < pre_num_links; j++) {
			if (!strcmp(dai_name, pre_dai_link[j].name)) {
				memcpy(link, &pre_dai_link[j],
				       sizeof(struct snd_soc_dai_link));
				link++;
				card->num_links++;
				break;
			}
		}
	}

	if (card->num_links != num_links)
		return -EINVAL;

	return 0;
}
EXPORT_SYMBOL_GPL(mtk_sof_dailink_parse_of);
