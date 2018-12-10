// SPDX-License-Identifier: GPL-2.0
//
// mt8183-mt6358-max98357a.c  --  MT8183 MT6358 MAX98357a ALSA SoC machine driver
//
// Copyright (c) 2018 MediaTek Inc.
// Author: KaiChieh Chuang <kaichieh.chuang@mediatek.com>

#include <linux/module.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>
#include <sound/jack.h>
#include <linux/pinctrl/consumer.h>
#include <linux/of_platform.h>
#include <linux/input.h>
#include <sound/jack.h>
#include "../../codecs/ts3a227e.h"
#include "../../codecs/da7219.h"
#include "../../codecs/da7219-aad.h"

#include "mt8183-afe-common.h"

struct mt8183_mt6358_max98357a_priv {
	bool use_da7219;
	struct snd_soc_jack headset_jack;
};

static int mt8183_mt6358_i2s_hw_params(struct snd_pcm_substream *substream,
				       struct snd_pcm_hw_params *params)
{
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	unsigned int rate = params_rate(params);
	unsigned int mclk_fs_ratio = 128;
	unsigned int mclk_fs = rate * mclk_fs_ratio;

	return snd_soc_dai_set_sysclk(rtd->cpu_dai,
				      0, mclk_fs, SND_SOC_CLOCK_OUT);
}

static const struct snd_soc_ops mt8183_mt6358_i2s_ops = {
	.hw_params = mt8183_mt6358_i2s_hw_params,
};

static int mt8183_i2s_hw_params_fixup(struct snd_soc_pcm_runtime *rtd,
				      struct snd_pcm_hw_params *params)
{
	dev_dbg(rtd->dev, "%s(), fix format to 32bit\n", __func__);

	/* fix BE i2s format to 32bit, clean param mask first */
	snd_mask_reset_range(hw_param_mask(params, SNDRV_PCM_HW_PARAM_FORMAT),
			     0, SNDRV_PCM_FORMAT_LAST);

	params_set_format(params, SNDRV_PCM_FORMAT_S32_LE);
	return 0;
}

static const struct snd_soc_dapm_widget mt8183_mt6358_max98357a_widgets[] = {
	SND_SOC_DAPM_OUTPUT("IT6505_8CH"),
};

static const struct snd_soc_dapm_route mt8183_mt6358_max98357a_routes[] = {
	{"IT6505_CH", NULL, "TDM"},
};

static struct snd_soc_dai_link_component mt8183_mt6358_max98357a_ext_codecs[] = {
	{
		.name = "max98357a",
		.dai_name = "HiFi",
	},
	{
		.name = "snd-soc-dummy",
		.dai_name = "snd-soc-dummy-dai",
	},
};

static struct snd_soc_dai_link mt8183_mt6358_max98357a_dais[] = {
	/* FE */
	{
		.name = "Playback_1",
		.stream_name = "Playback_1",
		.cpu_dai_name = "DL1",
		.codec_name = "snd-soc-dummy",
		.codec_dai_name = "snd-soc-dummy-dai",
		.trigger = {SND_SOC_DPCM_TRIGGER_PRE,
			    SND_SOC_DPCM_TRIGGER_PRE},
		.dynamic = 1,
		.dpcm_playback = 1,
	},
	{
		.name = "Playback_2",
		.stream_name = "Playback_2",
		.cpu_dai_name = "DL2",
		.codec_name = "snd-soc-dummy",
		.codec_dai_name = "snd-soc-dummy-dai",
		.trigger = {SND_SOC_DPCM_TRIGGER_PRE,
			    SND_SOC_DPCM_TRIGGER_PRE},
		.dynamic = 1,
		.dpcm_playback = 1,
	},
	{
		.name = "Playback_3",
		.stream_name = "Playback_3",
		.cpu_dai_name = "DL3",
		.codec_name = "snd-soc-dummy",
		.codec_dai_name = "snd-soc-dummy-dai",
		.trigger = {SND_SOC_DPCM_TRIGGER_PRE,
			    SND_SOC_DPCM_TRIGGER_PRE},
		.dynamic = 1,
		.dpcm_playback = 1,
	},
	{
		.name = "Capture_1",
		.stream_name = "Capture_1",
		.cpu_dai_name = "UL1",
		.codec_name = "snd-soc-dummy",
		.codec_dai_name = "snd-soc-dummy-dai",
		.trigger = {SND_SOC_DPCM_TRIGGER_PRE,
			    SND_SOC_DPCM_TRIGGER_PRE},
		.dynamic = 1,
		.dpcm_capture = 1,
	},
	{
		.name = "Capture_2",
		.stream_name = "Capture_2",
		.cpu_dai_name = "UL2",
		.codec_name = "snd-soc-dummy",
		.codec_dai_name = "snd-soc-dummy-dai",
		.trigger = {SND_SOC_DPCM_TRIGGER_PRE,
			    SND_SOC_DPCM_TRIGGER_PRE},
		.dynamic = 1,
		.dpcm_capture = 1,
	},
	{
		.name = "Capture_3",
		.stream_name = "Capture_3",
		.cpu_dai_name = "UL3",
		.codec_name = "snd-soc-dummy",
		.codec_dai_name = "snd-soc-dummy-dai",
		.trigger = {SND_SOC_DPCM_TRIGGER_PRE,
			    SND_SOC_DPCM_TRIGGER_PRE},
		.dynamic = 1,
		.dpcm_capture = 1,
	},
	{
		.name = "Capture_Mono_1",
		.stream_name = "Capture_Mono_1",
		.cpu_dai_name = "UL_MONO_1",
		.codec_name = "snd-soc-dummy",
		.codec_dai_name = "snd-soc-dummy-dai",
		.trigger = {SND_SOC_DPCM_TRIGGER_PRE,
			    SND_SOC_DPCM_TRIGGER_PRE},
		.dynamic = 1,
		.dpcm_capture = 1,
	},
	{
		.name = "Playback_HDMI",
		.stream_name = "Playback_HDMI",
		.cpu_dai_name = "HDMI",
		.codec_name = "snd-soc-dummy",
		.codec_dai_name = "snd-soc-dummy-dai",
		.trigger = {SND_SOC_DPCM_TRIGGER_PRE,
			    SND_SOC_DPCM_TRIGGER_PRE},
		.dynamic = 1,
		.dpcm_playback = 1,
	},
/* BE */
	{
		.name = "Primary Codec",
		.cpu_dai_name = "ADDA",
		.codec_dai_name = "mt6358-snd-codec-aif1",
		.codec_name = "mt6358-sound",
		.no_pcm = 1,
		.dpcm_playback = 1,
		.dpcm_capture = 1,
		.ignore_suspend = 1,
	},
	{
		.name = "PCM 1",
		.cpu_dai_name = "PCM 1",
		.codec_name = "snd-soc-dummy",
		.codec_dai_name = "snd-soc-dummy-dai",
		.no_pcm = 1,
		.dpcm_playback = 1,
		.dpcm_capture = 1,
		.ignore_suspend = 1,
	},
	{
		.name = "PCM 2",
		.cpu_dai_name = "PCM 2",
		.codec_name = "snd-soc-dummy",
		.codec_dai_name = "snd-soc-dummy-dai",
		.no_pcm = 1,
		.dpcm_playback = 1,
		.dpcm_capture = 1,
		.ignore_suspend = 1,
	},
	{
		.name = "I2S0",
		.cpu_dai_name = "I2S0",
		.codec_dai_name = "bt-sco-pcm",
		.codec_name = "bt-sco",
		.no_pcm = 1,
		.dpcm_capture = 1,
		.ignore_suspend = 1,
		.be_hw_params_fixup = mt8183_i2s_hw_params_fixup,
		.ops = &mt8183_mt6358_i2s_ops,
	},
	{
		.name = "I2S1",
		.cpu_dai_name = "I2S1",
		.codec_dai_name = "snd-soc-dummy-dai",
		.codec_name = "snd-soc-dummy",
		.no_pcm = 1,
		.dpcm_playback = 1,
		.ignore_suspend = 1,
		.be_hw_params_fixup = mt8183_i2s_hw_params_fixup,
		.ops = &mt8183_mt6358_i2s_ops,
	},
	{
		.name = "I2S2",
		.cpu_dai_name = "I2S2",
		.codec_dai_name = "snd-soc-dummy-dai",
		.codec_name = "snd-soc-dummy",
		.no_pcm = 1,
		.dpcm_capture = 1,
		.ignore_suspend = 1,
		.be_hw_params_fixup = mt8183_i2s_hw_params_fixup,
		.ops = &mt8183_mt6358_i2s_ops,
	},
	{
		.name = "I2S3",
		.cpu_dai_name = "I2S3",
		.codecs = mt8183_mt6358_max98357a_ext_codecs,
		.num_codecs = ARRAY_SIZE(mt8183_mt6358_max98357a_ext_codecs),
		.no_pcm = 1,
		.dpcm_playback = 1,
		.ignore_suspend = 1,
		.be_hw_params_fixup = mt8183_i2s_hw_params_fixup,
		.ops = &mt8183_mt6358_i2s_ops,
	},
	{
		.name = "I2S5",
		.cpu_dai_name = "I2S5",
		.codec_dai_name = "bt-sco-pcm",
		.codec_name = "bt-sco",
		.no_pcm = 1,
		.dpcm_playback = 1,
		.ignore_suspend = 1,
		.be_hw_params_fixup = mt8183_i2s_hw_params_fixup,
		.ops = &mt8183_mt6358_i2s_ops,
	},
	{
		.name = "TDM",
		.cpu_dai_name = "TDM",
		.codec_name = "snd-soc-dummy",
		.codec_dai_name = "snd-soc-dummy-dai",
		.no_pcm = 1,
		.dpcm_playback = 1,
		.ignore_suspend = 1,
	},
};

static int mt8183_mt6358_max98357a_headset_init(struct snd_soc_component *cmpt)
{
	/* Headset jack detection DAPM pins */
	static struct snd_soc_jack_pin jack_pins[] = {
		{
			.pin = "Headphone",
			.mask = SND_JACK_HEADPHONE,
		},
		{
			.pin = "Headset Mic",
			.mask = SND_JACK_MICROPHONE,
		},
	};
	int ret;
	struct mt8183_mt6358_max98357a_priv *priv =
		snd_soc_card_get_drvdata(cmpt->card);

	/* Enable Headset and 4 Buttons Jack detection */
	ret = snd_soc_card_jack_new(cmpt->card, "Headset Jack",
				    SND_JACK_HEADSET |
				    SND_JACK_BTN_0 | SND_JACK_BTN_1 |
				    SND_JACK_BTN_2 | SND_JACK_BTN_3,
				    &priv->headset_jack,
				    jack_pins,
				    ARRAY_SIZE(jack_pins));
	if (ret) {
		dev_err(cmpt->dev,
			"snd_soc_card_jack_new failed: %d\n", ret);
		goto err;
	}

	if (!priv->use_da7219) {
		ret = ts3a227e_enable_jack_detect(cmpt, &priv->headset_jack);
		if (ret) {
			dev_err(cmpt->dev,
				"enable jack detect failed: %d\n", ret);
			goto err;
		}
	} else {
		snd_jack_set_key(priv->headset_jack.jack,
				 SND_JACK_BTN_0, KEY_PLAYPAUSE);
		snd_jack_set_key(priv->headset_jack.jack,
				 SND_JACK_BTN_1, KEY_VOICECOMMAND);
		snd_jack_set_key(priv->headset_jack.jack,
				 SND_JACK_BTN_2, KEY_VOLUMEUP);
		snd_jack_set_key(priv->headset_jack.jack,
				 SND_JACK_BTN_3, KEY_VOLUMEDOWN);
		da7219_aad_jack_det(cmpt, &priv->headset_jack);
	}

	ret = 0;
err:
	return ret;
}

static struct snd_soc_aux_dev mt8183_mt6358_max98357a_headset_dev = {
	.name = "Headset Chip",
	.init = mt8183_mt6358_max98357a_headset_init,
};

static struct snd_soc_card mt8183_mt6358_ts3a227e_max98357a_card = {
	.name = "mt8183_mt6358_ts3a227e_max98357a",
	.owner = THIS_MODULE,
	.dai_link = mt8183_mt6358_max98357a_dais,
	.num_links = ARRAY_SIZE(mt8183_mt6358_max98357a_dais),
	.aux_dev = &mt8183_mt6358_max98357a_headset_dev,
	.num_aux_devs = 1,
#if 0
	.dapm_widgets = mt8183_mt6358_max98357a_widgets,
	.num_dapm_widgets = ARRAY_SIZE(mt8183_mt6358_max98357a_widgets),
	.dapm_routes = mt8183_mt6358_max98357a_routes,
	.num_dapm_routes = ARRAY_SIZE(mt8183_mt6358_max98357a_routes),
#endif
};

static struct snd_soc_card mt8183_da7219_max98357a_card = {
	.name = "mt8183_da7219_max98357a",
	.owner = THIS_MODULE,
	.dai_link = mt8183_mt6358_max98357a_dais,
	.num_links = ARRAY_SIZE(mt8183_mt6358_max98357a_dais),
	.aux_dev = &mt8183_mt6358_max98357a_headset_dev,
	.num_aux_devs = 1,
#if 0
	.dapm_widgets = mt8183_mt6358_max98357a_widgets,
	.num_dapm_widgets = ARRAY_SIZE(mt8183_mt6358_max98357a_widgets),
	.dapm_routes = mt8183_mt6358_max98357a_routes,
	.num_dapm_routes = ARRAY_SIZE(mt8183_mt6358_max98357a_routes),
#endif
};

static int mt8183_mt6358_max98357a_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mt8183_mt6358_max98357a_priv *priv;
	struct snd_soc_card *card;
	const struct of_device_id *match;
	struct device_node *platform_node;
	struct pinctrl *default_pins;
	int ret, i;

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	match = of_match_device(dev->driver->of_match_table, dev);
	if (!match || !match->data)
		return -EINVAL;

	if (strcmp(match->compatible, "mediatek,mt8183_da7219_max98357a") == 0)
		priv->use_da7219 = true;

	card = (struct snd_soc_card *)match->data;
	card->dev = dev;
	snd_soc_card_set_drvdata(card, priv);

	platform_node = of_parse_phandle(pdev->dev.of_node,
					 "mediatek,platform", 0);
	if (!platform_node) {
		dev_err(dev, "Property 'platform' missing or invalid\n");
		ret = -EINVAL;
		goto err;
	}

	mt8183_mt6358_max98357a_headset_dev.codec_of_node =
		of_parse_phandle(dev->of_node, "mediatek,headset-codec", 0);
	if (!mt8183_mt6358_max98357a_headset_dev.codec_of_node) {
		dev_err(dev, "Property 'headset-codec' missing or invalid\n");
		ret = -EINVAL;
		goto err;
	}

	for (i = 0; i < card->num_links; ++i) {
		struct snd_soc_dai_link *dais = mt8183_mt6358_max98357a_dais;

		if (!dais[i].platform_name)
			dais[i].platform_of_node = platform_node;

		if (priv->use_da7219) {
			if (strcmp(dais[i].name, "I2S2") == 0) {
				dais[i].codec_dai_name = "da7219-hifi";
				dais[i].codec_name = NULL;
				dais[i].codec_of_node =
					mt8183_mt6358_max98357a_headset_dev.codec_of_node;
			} else if (strcmp(dais[i].name, "I2S3") == 0) {
				dais[i].codecs[1].dai_name = "da7219-hifi";
				dais[i].codecs[1].name = NULL;
				dais[i].codecs[1].of_node =
					mt8183_mt6358_max98357a_headset_dev.codec_of_node;
			}
		}
	}

	ret = devm_snd_soc_register_card(dev, card);
	if (ret) {
		dev_err(dev, "snd_soc_register_card failed: %d\n", ret);
		goto err;
	}
	
	default_pins = devm_pinctrl_get_select(dev, PINCTRL_STATE_DEFAULT);
	if (IS_ERR(default_pins)) {
		ret = PTR_ERR(default_pins);
		dev_err(dev, "set pins failed: %d\n", ret);
		goto err;
	}

	ret = 0;
err:
	return ret;
}

static const struct of_device_id mt8183_mt6358_max98357a_match[] = {
	{
		.compatible = "mediatek,mt8183_mt6358_ts3a227e_max98357a",
		.data = &mt8183_mt6358_ts3a227e_max98357a_card,
	},
	{
		.compatible = "mediatek,mt8183_da7219_max98357a",
		.data = &mt8183_da7219_max98357a_card,
	},
	{}
};

static struct platform_driver mt8183_mt6358_max98357a_driver = {
	.driver = {
		.name = "mt8183_mt6358_max98357a",
		.owner = THIS_MODULE,
		.of_match_table = of_match_ptr(mt8183_mt6358_max98357a_match),
	},
	.probe = mt8183_mt6358_max98357a_probe,
};

module_platform_driver(mt8183_mt6358_max98357a_driver);

/* Module information */
MODULE_DESCRIPTION("KUKUI ALSA SoC machine driver");
MODULE_AUTHOR("Shunli Wang <shunli.wang@mediatek.com>");
MODULE_LICENSE("GPL v2");
