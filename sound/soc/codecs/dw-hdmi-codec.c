/*
 * dw-hdmi-codec.c
 *
 * DesignerWare ALSA SoC DAI driver for DW HDMI audio.
 * Copyright (c) 2014,  CORPORATION. All rights reserved.
 * Authors: Yakir Yang <ykk@rock-chips.com>
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.*
 *
 */
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/device.h>
#include <linux/moduleparam.h>

#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>
#include <sound/initval.h>

#include <drm/bridge/dw_hdmi.h>

#define DRV_NAME "dw-hdmi-codec"

struct hdmi_codec_priv {
	unsigned int dai_fmt;
	unsigned int dai_rate;
	unsigned int dai_chan;
	unsigned int dai_width;
};

static int dw_hdmi_dai_startup(struct snd_pcm_substream *substream,
			       struct snd_soc_dai *codec_dai)
{
	dev_dbg(codec_dai->dev, "[codec_dai]: startup.\n");
	set_hdmi_audio_status(AUDIO_ENABLE);

	return 0;
}

static int dw_hdmi_dai_hw_params(struct snd_pcm_substream *substream,
				 struct snd_pcm_hw_params *params,
				 struct snd_soc_dai *codec_dai)
{
	struct hdmi_codec_priv *priv = snd_soc_dai_get_drvdata(codec_dai);
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct hdmi_audio_fmt hdmi_fmt;
	unsigned int fmt, rate, chan, width;
	int ret = 0;

	fmt = rtd->dai_link->dai_fmt & SND_SOC_DAIFMT_FORMAT_MASK;
	switch (fmt) {
	case SND_SOC_DAIFMT_I2S:
		hdmi_fmt.dai_fmt = AUDIO_DAIFMT_IIS;
		break;
	case SND_SOC_DAIFMT_LEFT_J:
		hdmi_fmt.dai_fmt = AUDIO_DAIFMT_LEFT_J;
		break;
	case SND_SOC_DAIFMT_RIGHT_J:
		hdmi_fmt.dai_fmt = AUDIO_DAIFMT_RIGHT_J;
		break;
	default:
		dev_err(codec_dai->dev, "DAI format unsupported");
		return -EINVAL;
	}
	dev_dbg(codec_dai->dev, "[codec_dai]: dai_fmt = %d.\n", fmt);

	width = params_width(params);
	switch (width) {
	case 16:
		hdmi_fmt.word_length = AUDIO_WORDLENGTH_16BIT;
		break;
	case 24:
		hdmi_fmt.word_length = AUDIO_WORDLENGTH_24BIT;
		break;
	default:
		dev_err(codec_dai->dev, "width[%d] not support!\n", width);
		return -EINVAL;
	}
	dev_dbg(codec_dai->dev, "[codec_dai]: word_length = %d.\n", width);

	chan = params_channels(params);
	switch (chan) {
	case 2:
		hdmi_fmt.chan_num = AUDIO_CHANNELNUM_2;
		break;
	case 4:
		hdmi_fmt.chan_num = AUDIO_CHANNELNUM_4;
		break;
	case 6:
		hdmi_fmt.chan_num = AUDIO_CHANNELNUM_6;
		break;
	case 8:
		hdmi_fmt.chan_num = AUDIO_CHANNELNUM_8;
		break;
	default:
		dev_err(codec_dai->dev, "channel[%d] not support!\n", chan);
		return -EINVAL;
	}
	dev_dbg(codec_dai->dev, "[codec_dai]: chan_num = %d.\n", chan);

	rate = params_rate(params);
	switch (rate) {
	case 32000:
		hdmi_fmt.sample_rate = AUDIO_SAMPLERATE_32K;
		break;
	case 44100:
		hdmi_fmt.sample_rate = AUDIO_SAMPLERATE_44K1;
		break;
	case 48000:
		hdmi_fmt.sample_rate = AUDIO_SAMPLERATE_48K;
		break;
	case 88200:
		hdmi_fmt.sample_rate = AUDIO_SAMPLERATE_88K2;
		break;
	case 96000:
		hdmi_fmt.sample_rate = AUDIO_SAMPLERATE_96K;
		break;
	case 176400:
		hdmi_fmt.sample_rate = AUDIO_SAMPLERATE_176K4;
		break;
	case 192000:
		hdmi_fmt.sample_rate = AUDIO_SAMPLERATE_192K;
		break;
	default:
		dev_err(codec_dai->dev, "rate[%d] not support!\n", rate);
		return -EINVAL;
	}
	dev_dbg(codec_dai->dev, "[codec_dai]: sample_rate = %d.\n", rate);

	/* check that audio params have been set */
	if ((fmt == priv->dai_fmt) && (rate == priv->dai_rate) &&
	    (chan == priv->dai_chan) && (width == priv->dai_width))
		return 0;

	priv->dai_fmt = fmt;
	priv->dai_chan = chan;
	priv->dai_rate = rate;
	priv->dai_width = width;

	hdmi_fmt.input_type = AUDIO_INPUTTYPE_IIS;

	ret = set_hdmi_audio_format(&hdmi_fmt);
	if (ret) {
		dev_err(codec_dai->dev, "set audio format failed.\n");
		return -EINVAL;
	}

	ret = set_hdmi_audio_status(AUDIO_ENABLE);
	if (ret) {
		dev_err(codec_dai->dev, "set audio enable failed.\n");
		return -EINVAL;
	}

	return 0;
}

static int dw_hdmi_dai_trigger(struct snd_pcm_substream *substream,
			       int cmd, struct snd_soc_dai *codec_dai)
{
	int ret;

	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_RESUME:
	case SNDRV_PCM_TRIGGER_PAUSE_RELEASE:
		ret = set_hdmi_audio_status(AUDIO_ENABLE);
		dev_dbg(codec_dai->dev, "[codec_dai]: trigger enable.\n");
		break;
	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
	case SNDRV_PCM_TRIGGER_PAUSE_PUSH:
		ret = set_hdmi_audio_status(AUDIO_DISABLE);
		dev_dbg(codec_dai->dev, "[codec_dai]: trigger disable.\n");
		break;
	default:
		ret = -EINVAL;
	}

	return ret;
}

static void dw_hdmi_dai_shutdown(struct snd_pcm_substream *substream,
				 struct snd_soc_dai *codec_dai)
{
	dev_dbg(codec_dai->dev, "[codec_dai]: shutdown.\n");
	set_hdmi_audio_status(AUDIO_DISABLE);
}

#define hdmi_codec_RATES SNDRV_PCM_RATE_8000_96000
#define hdmi_codec_FORMATS (SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_S24_LE)

static const struct snd_soc_dapm_widget dw_hdmi_widgets[] = {
	SND_SOC_DAPM_INPUT("RX"),
	SND_SOC_DAPM_OUTPUT("TX"),
};

static const struct snd_soc_dapm_route dw_hdmi_routes[] = {
	{ "Capture", NULL, "RX" },
	{ "TX", NULL, "Playback" },
};

static const struct snd_soc_dai_ops dw_hdmi_dai_ops = {
	.startup = dw_hdmi_dai_startup,
	.hw_params = dw_hdmi_dai_hw_params,
	.trigger = dw_hdmi_dai_trigger,
	.shutdown = dw_hdmi_dai_shutdown,
};

static struct snd_soc_dai_driver dw_hdmi_codec_dai[] = {
{
	.name = "dw-hdmi-hifi",
	.playback = {
		.stream_name = "Playback",
		.channels_min = 2,
		.channels_max = 8,
		.rates = SNDRV_PCM_RATE_32000 |
			 SNDRV_PCM_RATE_44100 | SNDRV_PCM_RATE_48000 |
			 SNDRV_PCM_RATE_88200 | SNDRV_PCM_RATE_96000 |
			 SNDRV_PCM_RATE_176400 | SNDRV_PCM_RATE_192000,
		.formats = SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_S24_LE |
			   SNDRV_PCM_FMTBIT_S32_LE,
	},
	.capture = {
		.stream_name = "Capture",
		.channels_min = 2,
		.channels_max = 2,
		.rates = SNDRV_PCM_RATE_32000 |
			 SNDRV_PCM_RATE_44100 | SNDRV_PCM_RATE_48000 |
			 SNDRV_PCM_RATE_88200 | SNDRV_PCM_RATE_96000 |
			 SNDRV_PCM_RATE_176400 | SNDRV_PCM_RATE_192000,
		.formats = SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_S24_LE |
			   SNDRV_PCM_FMTBIT_S32_LE,
	},
	.ops = &dw_hdmi_dai_ops,
}
};

static struct snd_soc_codec_driver dw_hdmi_codec = {
	.dapm_widgets = dw_hdmi_widgets,
	.num_dapm_widgets = ARRAY_SIZE(dw_hdmi_widgets),
	.dapm_routes = dw_hdmi_routes,
	.num_dapm_routes = ARRAY_SIZE(dw_hdmi_routes),
};

static int dw_hdmi_codec_probe(struct platform_device *pdev)
{
	struct hdmi_codec_priv *priv;
	int ret;

	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	platform_set_drvdata(pdev, &priv);

	ret = snd_soc_register_codec(&pdev->dev, &dw_hdmi_codec,
				     dw_hdmi_codec_dai,
				     ARRAY_SIZE(dw_hdmi_codec_dai));

	dev_info(&pdev->dev, "hdmi codec init success.\n");

	return ret;
}


static int dw_hdmi_codec_remove(struct platform_device *pdev)
{
	struct hdmi_codec_priv *priv = platform_get_drvdata(pdev);

	snd_soc_unregister_codec(&pdev->dev);

	devm_kfree(&pdev->dev, priv);

	return 0;
}

static const struct of_device_id dw_hdmi_codec_ids[] = {
	{ .compatible = "DesignWare,hdmi-codec", },
	{ }
};

static struct platform_driver dw_hdmi_codec_driver = {
	.driver = {
		.name = DRV_NAME,
		.owner = THIS_MODULE,
		.of_match_table = of_match_ptr(dw_hdmi_codec_ids),
	},
	.probe = dw_hdmi_codec_probe,
	.remove = dw_hdmi_codec_remove,
};
module_platform_driver(dw_hdmi_codec_driver);

MODULE_AUTHOR("Yakir Yang <ykk@rock-chips.com>");
MODULE_DESCRIPTION("DW HDMI Audio ASoC Interface");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:" DRV_NAME);
MODULE_DEVICE_TABLE(of, dw_hdmi_codec_ids);
