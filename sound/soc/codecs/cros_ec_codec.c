/*
 * cros_ec_codec - Driver for Chrome OS Embedded Controller codec.
 *
 * Copyright 2018 Google, Inc
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * This driver uses the cros-ec interface to communicate with the Chrome OS
 * EC about audio data.
 */

#define DEBUG

#include <linux/delay.h>
#include <linux/device.h>
#include <linux/kernel.h>
#include <linux/mfd/cros_ec.h>
#include <linux/mfd/cros_ec_commands.h>
#include <linux/module.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <linux/platform_device.h>
#include <sound/soc.h>

#include "cros_ec_codec.h"

#define DRV_NAME "cros-ec-codec"

/*
 * TODO: Set format through EC command.
 */
static int cros_ec_i2s_set_dai_fmt(struct snd_soc_dai *dai, unsigned int fmt)
{
	struct snd_soc_codec *codec = dai->codec;

	dev_dbg(codec->dev, "%s enter\n", __func__);

	switch (fmt & SND_SOC_DAIFMT_MASTER_MASK) {
	case SND_SOC_DAIFMT_CBS_CFS:
		break;
	default:
		return -EINVAL;
	}

	switch (fmt & SND_SOC_DAIFMT_INV_MASK) {
	case SND_SOC_DAIFMT_NB_NF:
		break;
	default:
		return -EINVAL;
	}

	switch (fmt & SND_SOC_DAIFMT_CLOCK_MASK) {
	case SND_SOC_DAIFMT_CONT:
		break;
	default:
		return -EINVAL;
	}

	switch (fmt & SND_SOC_DAIFMT_FORMAT_MASK) {
	case SND_SOC_DAIFMT_I2S:
		break;

	case SND_SOC_DAIFMT_RIGHT_J:
		break;

	case SND_SOC_DAIFMT_LEFT_J:
		break;

	case SND_SOC_DAIFMT_DSP_A:
		break;

	case SND_SOC_DAIFMT_DSP_B:
		break;

	default:
		return -EINVAL;
	}

	dev_dbg(codec->dev, "%s should set I2S DAI format\n", __func__);
        // TODO: set the config using ec command.

	return 0;
}

/*
 *  Channel, sample format and rate have been specified in snd_soc_dai_driver
 *  already. The check in this function might be redundant.
 */
static int cros_ec_i2s_hw_params(struct snd_pcm_substream *substream,
	struct snd_pcm_hw_params *params, struct snd_soc_dai *dai)
{
	struct snd_soc_codec *codec = dai->codec;
	int frame_size;
	unsigned int rate;

	frame_size = snd_soc_params_to_frame_size(params);
	if (frame_size != 16) {
		dev_err(codec->dev, "Unsupported frame size: %d\n", frame_size);
		return -EINVAL;
	}

	rate = params_rate(params);
	if (rate != 48000) {
		dev_err(codec->dev, "Unsupported rate\n");
		return -EINVAL;
	}

	switch (params_format(params)) {
	case SNDRV_PCM_FORMAT_S16_LE:
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static const struct snd_soc_dai_ops cros_ec_i2s_dai_ops = {
	.hw_params = cros_ec_i2s_hw_params,
	.set_fmt = cros_ec_i2s_set_dai_fmt, // Pending on the supported format.
};

/* Add DAI driver for WoV recording. */
struct snd_soc_dai_driver cros_ec_dai[] = {
	{
		.name = "cros_ec_codec I2S",
		.id = 0,
		.capture = {
			.stream_name = "I2S Capture",
			.channels_min = 1,
			.channels_max = 1,
			.rates = SNDRV_PCM_RATE_48000,
			.formats = SNDRV_PCM_FMTBIT_S16_LE,
		},
		.ops = &cros_ec_i2s_dai_ops,
	}
};

/* Probe of codec driver. */
static int cros_ec_codec_probe(struct snd_soc_codec *codec)
{
	struct cros_ec_codec_data *codec_data = snd_soc_codec_get_drvdata(codec);

	dev_dbg(codec->dev, "%s enter\n", __func__);

	codec_data->codec = codec;

	return 0;
}

/* TODO: add control for gain. */
static const struct snd_kcontrol_new cros_ec_snd_controls[] = {
};

/* TODO: add EC command to enable/disable I2S. */
static int cros_ec_i2s_event(struct snd_soc_dapm_widget *w,
			     struct snd_kcontrol *kcontrol, int event)
{
	struct snd_soc_codec *codec = snd_soc_dapm_to_codec(w->dapm);

	dev_dbg(codec->dev, "%s enter\n", __func__);

	if (event & SND_SOC_DAPM_PRE_PMU)
		dev_dbg(codec->dev, "%s got SND_SOC_DAPM_PRE_PMU event\n", __func__);

	return 0;

}

/* TODO: add event handler to control EC. */
static const struct snd_soc_dapm_widget cros_ec_dapm_widgets[] = {
	/* Input Lines */
	SND_SOC_DAPM_INPUT("DMIC"),

        /* Control EC to enable/disable I2S. */
	SND_SOC_DAPM_SUPPLY("I2S Enable", SND_SOC_NOPM,
		 0, 0, cros_ec_i2s_event, SND_SOC_DAPM_PRE_PMU),

	/* Audio Interface */
	SND_SOC_DAPM_AIF_OUT("AIF", "I2S Capture", 0, SND_SOC_NOPM, 0, 0),
};

static const struct snd_soc_dapm_route cros_ec_dapm_routes[] = {
	{ "DMIC", NULL, "I2S Enable" },
	{ "AIF1", NULL, "DMIC"},
};


/*
 * TODO: add controls, dapm widgets, dapm route.
 * Control: set gain.
 * DAPM: start/stop I2S recording following stream start/stop.
 */
static struct snd_soc_codec_driver soc_codec_dev_cros_ec = {
	.probe = cros_ec_codec_probe,
	.component_driver = {
		.controls		= cros_ec_snd_controls,
		.num_controls		= ARRAY_SIZE(cros_ec_snd_controls),
		.dapm_widgets		= cros_ec_dapm_widgets,
		.num_dapm_widgets	= ARRAY_SIZE(cros_ec_dapm_widgets),
		.dapm_routes		= cros_ec_dapm_routes,
		.num_dapm_routes	= ARRAY_SIZE(cros_ec_dapm_routes),
	},
};

/*
 * Platform device and platform driver fro cros-ec-codec.
 */
static int cros_ec_codec_platform_probe(struct platform_device *pd)
{
	struct device *dev = &pd->dev;
	struct cros_ec_dev *ec_dev = dev_get_drvdata(pd->dev.parent);
	struct cros_ec_device *ec_device;
	struct cros_ec_codec_data *codec_data;
        int rc;

	dev_dbg(dev, "%s start\n", __func__);
	if (!ec_dev) {
		dev_err(dev, "No EC dev found\n");
		return -EINVAL;
	}

	ec_device = ec_dev->ec_dev;
	if (!ec_device) {
		dev_err(dev, "No EC device found.\n");
		return -EINVAL;
	}

	codec_data = devm_kzalloc(dev, sizeof(struct cros_ec_codec_data),
				  GFP_KERNEL);
	if (!codec_data)
		return -ENOMEM;

	codec_data->dev = dev;
	codec_data->ec_dev = ec_dev;
	codec_data->ec_device = ec_device;

	platform_set_drvdata(pd, codec_data);

	rc = snd_soc_register_codec(dev, &soc_codec_dev_cros_ec,
				    cros_ec_dai, ARRAY_SIZE(cros_ec_dai));

	dev_dbg(dev, "%s done\n", __func__);

	return 0;
}

static int cros_ec_codec_platform_remove(struct platform_device *pd)
{
	struct device *dev = &pd->dev;
	dev_dbg(dev, "%s\n", __func__);
	return 0;
}

#ifdef CONFIG_PM_SLEEP
static int cros_ec_codec_platform_resume(struct device *dev)
{
	struct cros_ec_codec_data *codec_data = dev_get_drvdata(dev);

	dev_dbg(dev, "%s start\n", __func__);

	if (!codec_data)
		return 0;

	codec_data->suspended = false;

	dev_dbg(dev, "%s done\n", __func__);
	return 0;
}

static int cros_ec_codec_platform_suspend(struct device *dev)
{
	struct cros_ec_codec_data *codec_data = dev_get_drvdata(dev);

	dev_dbg(dev, "%s start\n", __func__);

	codec_data->suspended = true;

	dev_dbg(dev, "%s done\n", __func__);
	return 0;
}
#endif

static SIMPLE_DEV_PM_OPS(cros_ec_codec_platform_pm_ops,
	cros_ec_codec_platform_suspend,
	cros_ec_codec_platform_resume);

static struct platform_driver cros_ec_codec_platform_driver = {
	.driver = {
		.name = DRV_NAME,
		.owner = THIS_MODULE,
		.pm = &cros_ec_codec_platform_pm_ops,
	},
	.probe = cros_ec_codec_platform_probe,
	.remove = cros_ec_codec_platform_remove,
};

module_platform_driver(cros_ec_codec_platform_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Chrome EC codec driver");
MODULE_ALIAS("platform:" DRV_NAME);
