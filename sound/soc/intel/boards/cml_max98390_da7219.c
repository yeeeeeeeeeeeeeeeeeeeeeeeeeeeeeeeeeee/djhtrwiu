// SPDX-License-Identifier: GPL-2.0
// Copyright(c) 2019 Intel Corporation.

/*
 * Intel Cometlake I2S Machine driver for MAX98390 + DA7219 codec
 */

#include <linux/acpi.h>
#include <linux/delay.h>
#include <linux/input.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <sound/core.h>
#include <sound/jack.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>
#include <sound/soc-acpi.h>
#include "../../codecs/hdac_hdmi.h"
#include "../../codecs/da7219.h"
#include "../../codecs/da7219-aad.h"
#include "../../codecs/max98390.h"

/* The platform clock outputs 24Mhz clock to codec as I2S MCLK */
#define CML_PLAT_CLK_FREQ	24000000
#define HP_DEV_NAME	"i2c-DLGS7219:00"
#define SPK_DEV0_NAME	"i2c-MX98390:00"
#define SPK_DEV1_NAME	"i2c-MX98390:01"
#define NAME_SIZE	32

struct cml_card_private {
	struct snd_soc_jack headset;
	struct list_head hdmi_pcm_list;
};

#if IS_ENABLED(CONFIG_SND_SOC_HDAC_HDMI)
struct cml_hdmi_pcm {
	struct list_head head;
	struct snd_soc_dai *codec_dai;
	int device;
};

static struct snd_soc_jack hdmi_jack[3];
#endif

static int cml_da7219_init(struct snd_soc_pcm_runtime *rtd)
{
	struct cml_card_private *ctx = snd_soc_card_get_drvdata(rtd->card);
	struct snd_soc_component *component = rtd->codec_dai->component;
	struct snd_soc_jack *jack;
	int ret;

	/*
	 * One-time headphone codec initialization code during sound card
	 * registration.
	 */

	/*
	 * Headset buttons map to the google Reference headset.
	 * These can be configured by userspace.
	 */
	ret = snd_soc_card_jack_new(rtd->card, "Headset Jack",
				    SND_JACK_HEADSET | SND_JACK_BTN_0 |
				    SND_JACK_BTN_1 | SND_JACK_BTN_2 |
				    SND_JACK_BTN_3,
				    &ctx->headset, NULL, 0);
	if (ret) {
		dev_err(rtd->dev, "Headset Jack creation failed: %d\n", ret);
		return ret;
	}

	jack = &ctx->headset;

	snd_jack_set_key(jack->jack, SND_JACK_BTN_0, KEY_PLAYPAUSE);
	snd_jack_set_key(jack->jack, SND_JACK_BTN_1, KEY_VOICECOMMAND);
	snd_jack_set_key(jack->jack, SND_JACK_BTN_2, KEY_VOLUMEUP);
	snd_jack_set_key(jack->jack, SND_JACK_BTN_3, KEY_VOLUMEDOWN);

	/* da7219 has it's own jack init funcion */
	da7219_aad_jack_det(component, jack);

#if 0
	ret = snd_soc_component_set_jack(component, jack, NULL);
	if (ret)
		dev_err(rtd->dev, "Headset Jack call-back failed: %d\n", ret);
#endif

	return ret;
}

static int cml_da7219_hw_params(struct snd_pcm_substream *substream,
				struct snd_pcm_hw_params *params)
{
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_dai *codec_dai = rtd->codec_dai;
	int ret;

	if (params_width(params) != 16) {
		dev_warn(codec_dai->dev, "tdm slot_width mismatch, param %d\n",
			 params_width(params));
	}

	/* Configure codec sysclk */
	ret = snd_soc_dai_set_sysclk(codec_dai,
				     DA7219_CLKSRC_MCLK, /* clk_id */
				     CML_PLAT_CLK_FREQ, /* freq */
				     SND_SOC_CLOCK_IN); /* dir */
	if (ret < 0) {
		dev_err(codec_dai->dev, "fail to set sysclk, ret %d\n", ret);
		return ret;
	}

	/* Configure codec pll */
	ret = snd_soc_dai_set_pll(codec_dai,
				  0, /* pll_id */
				  DA7219_SYSCLK_PLL_SRM, /* source */
				  0, /* freq_in */
				  DA7219_PLL_FREQ_OUT_98304); /* freq_out */
	if (ret < 0) {
		dev_err(codec_dai->dev, "fail to set pll, ret %d\n", ret);
		return ret;
	}

	/* Configure codec tdm slot */
	ret = snd_soc_dai_set_tdm_slot(codec_dai,
				       0x03, /* tx_mask */
				       0x03, /* rx_mask */
				       2, /* slots */
				       16); /* slot_width */
	if (ret < 0) {
		dev_err(codec_dai->dev, "fail to set tdm slot, ret %d\n", ret);
		return ret;
	}

	return ret;
}

static const struct snd_soc_ops cml_da7219_ops = {
	.hw_params = cml_da7219_hw_params,
};

static int cml_max98390_init(struct snd_soc_pcm_runtime *rtd)
{
	int ret = 0;

	/*
	 * One-time speaker amplifier initialization code during sound card
	 * registration.
	 */

	return ret;
}

static int cml_max98390_hw_params(struct snd_pcm_substream *substream,
				struct snd_pcm_hw_params *params)
{
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_dai *codec_dai;
	int i, ret = 0;

	for_each_rtd_codec_dai(rtd, i, codec_dai) {
		if (params_width(params) != 24) {
			dev_warn(codec_dai->dev, "tdm slot_width mismatch, param %d\n",
				 params_width(params));
		}

		/* Configure speaker amplifier sysclk */
		ret = snd_soc_dai_set_sysclk(codec_dai,
					     0, /* clk_id */
					     CML_PLAT_CLK_FREQ, /* freq */
					     SND_SOC_CLOCK_IN); /* dir */
		if (ret < 0) {
			dev_err(codec_dai->dev, "fail to set sysclk, ret %d\n",
				ret);
			return ret;
		}

		if (!strcmp(codec_dai->component->name, SPK_DEV0_NAME)) {
			/* Configure "Left" speaker amplifier tdm slot */
			ret = snd_soc_dai_set_tdm_slot(codec_dai,
						       0x01, /* tx_mask */
						       0x01, /* rx_mask */
						       2, /* slots */
						       24); /* slot_width */
			if (ret < 0) {
				dev_err(codec_dai->dev, "fail to set tdm slot, ret %d\n",
					ret);
				return ret;
			}
		} else if (!strcmp(codec_dai->component->name, SPK_DEV1_NAME)) {
			/* Configure "Right" speaker amplifier tdm slot */
			ret = snd_soc_dai_set_tdm_slot(codec_dai,
						       0x01, /* tx_mask */
						       0x01, /* rx_mask */
						       2, /* slots */
						       24); /* slot_width */
			if (ret < 0) {
				dev_err(codec_dai->dev, "fail to set tdm slot, ret %d\n",
					ret);
				return ret;
			}
		}
	}

	return ret;
}

static const struct snd_soc_ops cml_max98390_ops = {
	.hw_params = cml_max98390_hw_params,
};

#if IS_ENABLED(CONFIG_SND_SOC_HDAC_HDMI)
static int cml_hdmi_init(struct snd_soc_pcm_runtime *rtd)
{
	struct cml_card_private *ctx = snd_soc_card_get_drvdata(rtd->card);
	struct snd_soc_dai *dai = rtd->codec_dai;
	struct cml_hdmi_pcm *pcm;

	pcm = devm_kzalloc(rtd->card->dev, sizeof(*pcm), GFP_KERNEL);
	if (!pcm)
		return -ENOMEM;

	pcm->device = dai->id;
	pcm->codec_dai = dai;

	list_add_tail(&pcm->head, &ctx->hdmi_pcm_list);

	return 0;
}
#endif

static int cml_card_probe(struct snd_soc_card *card)
{
	return 0;
}

static int cml_card_late_probe(struct snd_soc_card *card)
{
#if IS_ENABLED(CONFIG_SND_SOC_HDAC_HDMI)
	struct cml_card_private *ctx = snd_soc_card_get_drvdata(card);
	struct cml_hdmi_pcm *pcm;
	struct snd_soc_component *component = NULL;
	char jack_name[NAME_SIZE];
	int ret, i = 0;

	list_for_each_entry(pcm, &ctx->hdmi_pcm_list, head) {
		component = pcm->codec_dai->component;
		snprintf(jack_name, sizeof(jack_name),
			 "HDMI/DP, pcm=%d Jack", pcm->device);
		ret = snd_soc_card_jack_new(card, jack_name,
					    SND_JACK_AVOUT, &hdmi_jack[i],
					    NULL, 0);
		if (ret)
			return ret;

		ret = hdac_hdmi_jack_init(pcm->codec_dai, pcm->device,
					  &hdmi_jack[i]);
		if (ret < 0)
			return ret;

		i++;
	}

	if (!component)
		return -EINVAL;

	return hdac_hdmi_jack_port_init(component, &card->dapm);
#else
	return 0;
#endif
}

SND_SOC_DAILINK_DEF(ssp0_pin,
	DAILINK_COMP_ARRAY(COMP_CPU("SSP0 Pin")));
SND_SOC_DAILINK_DEF(ssp0_codec,
	DAILINK_COMP_ARRAY(COMP_CODEC(HP_DEV_NAME, "da7219-hifi")));

SND_SOC_DAILINK_DEF(ssp1_pin,
	DAILINK_COMP_ARRAY(COMP_CPU("SSP1 Pin")));
SND_SOC_DAILINK_DEF(ssp1_codec,
	DAILINK_COMP_ARRAY(
	/* Left */	COMP_CODEC(SPK_DEV0_NAME, "max98390-aif1"),
	/* Right */	COMP_CODEC(SPK_DEV1_NAME, "max98390-aif1")));

SND_SOC_DAILINK_DEF(dmic_pin,
	DAILINK_COMP_ARRAY(COMP_CPU("DMIC01 Pin")));
SND_SOC_DAILINK_DEF(dmic16k_pin,
	DAILINK_COMP_ARRAY(COMP_CPU("DMIC16k Pin")));
SND_SOC_DAILINK_DEF(dmic_codec,
	DAILINK_COMP_ARRAY(COMP_CODEC("dmic-codec", "dmic-hifi")));

#if IS_ENABLED(CONFIG_SND_SOC_HDAC_HDMI)
SND_SOC_DAILINK_DEF(idisp1_pin,
	DAILINK_COMP_ARRAY(COMP_CPU("iDisp1 Pin")));
SND_SOC_DAILINK_DEF(idisp1_codec,
	DAILINK_COMP_ARRAY(COMP_CODEC("ehdaudio0D2", "intel-hdmi-hifi1")));

SND_SOC_DAILINK_DEF(idisp2_pin,
	DAILINK_COMP_ARRAY(COMP_CPU("iDisp2 Pin")));
SND_SOC_DAILINK_DEF(idisp2_codec,
	DAILINK_COMP_ARRAY(COMP_CODEC("ehdaudio0D2", "intel-hdmi-hifi2")));

SND_SOC_DAILINK_DEF(idisp3_pin,
	DAILINK_COMP_ARRAY(COMP_CPU("iDisp3 Pin")));
SND_SOC_DAILINK_DEF(idisp3_codec,
	DAILINK_COMP_ARRAY(COMP_CODEC("ehdaudio0D2", "intel-hdmi-hifi3")));
#endif

SND_SOC_DAILINK_DEF(platform,
	DAILINK_COMP_ARRAY(COMP_PLATFORM("0000:00:1f.3")));

static struct snd_soc_dai_link cml_max98390_da7219_dailinks[] = {
	/* Back End DAI links */
	{
		/* SSP0 - Headphone Codec */
		.name = "SSP0-Codec",
		.id = 1,
		.dai_fmt = SND_SOC_DAIFMT_I2S | SND_SOC_DAIFMT_NB_NF |
			SND_SOC_DAIFMT_CBS_CFS,
		.init = cml_da7219_init,
		.ops = &cml_da7219_ops,
		.no_pcm = 1,
		.dpcm_capture = 1,
		.dpcm_playback = 1,
		.ignore_pmdown_time = 1,
		SND_SOC_DAILINK_REG(ssp0_pin, ssp0_codec, platform),
	},
	{
		/* SSP1 - Speaker Amplifier */
		.name = "SSP1-Codec",
		.id = 0,
		.dai_fmt = SND_SOC_DAIFMT_I2S | SND_SOC_DAIFMT_NB_NF |
			SND_SOC_DAIFMT_CBS_CFS,
		.init = cml_max98390_init,
		.ops = &cml_max98390_ops,
		.no_pcm = 1,
		.dpcm_capture = 1, /* Capture stream provides Feedback */
		.dpcm_playback = 1,
		SND_SOC_DAILINK_REG(ssp1_pin, ssp1_codec, platform),
	},
	{
		.name = "dmic01",
		.id = 2,
		.ignore_suspend = 1,
		.no_pcm = 1,
		.dpcm_capture = 1,
		SND_SOC_DAILINK_REG(dmic_pin, dmic_codec, platform),
	},
	{
		.name = "dmic16k",
		.id = 6,
		.ignore_suspend = 1,
		.no_pcm = 1,
		.dpcm_capture = 1,
		SND_SOC_DAILINK_REG(dmic16k_pin, dmic_codec, platform),
	},
#if IS_ENABLED(CONFIG_SND_SOC_HDAC_HDMI)
	{
		.name = "iDisp1",
		.id = 3,
		.init = cml_hdmi_init,
		.no_pcm = 1,
		.dpcm_playback = 1,
		SND_SOC_DAILINK_REG(idisp1_pin, idisp1_codec, platform),
	},
	{
		.name = "iDisp2",
		.id = 4,
		.init = cml_hdmi_init,
		.no_pcm = 1,
		.dpcm_playback = 1,
		SND_SOC_DAILINK_REG(idisp2_pin, idisp2_codec, platform),
	},
	{
		.name = "iDisp3",
		.id = 5,
		.init = cml_hdmi_init,
		.no_pcm = 1,
		.dpcm_playback = 1,
		SND_SOC_DAILINK_REG(idisp3_pin, idisp3_codec, platform),
	},
#endif
};

static struct snd_soc_codec_conf max98390_codec_confs[] = {
	{
		.dev_name = SPK_DEV0_NAME,
		.name_prefix = "Left",
	},
	{
		.dev_name = SPK_DEV1_NAME,
		.name_prefix = "Right",
	},
};

static const struct snd_kcontrol_new cml_max98390_da7219_controls[] = {
	SOC_DAPM_PIN_SWITCH("Headphone Jack"),
	SOC_DAPM_PIN_SWITCH("Headset Mic"),
	SOC_DAPM_PIN_SWITCH("Left Spk"),
	SOC_DAPM_PIN_SWITCH("Right Spk"),
};

static const struct snd_soc_dapm_widget cml_max98390_da7219_widgets[] = {
	SND_SOC_DAPM_HP("Headphone Jack", NULL),
	SND_SOC_DAPM_MIC("Headset Mic", NULL),
	SND_SOC_DAPM_SPK("Left Spk", NULL),
	SND_SOC_DAPM_SPK("Right Spk", NULL),
	SND_SOC_DAPM_MIC("SoC DMIC", NULL),
};

static const struct snd_soc_dapm_route cml_max98390_da7219_routes[] = {
	/* Headphone Jack */
	{"Headphone Jack", NULL, "HPL"},
	{"Headphone Jack", NULL, "HPR"},

	/* Headphone Microphone */
	{"MIC", NULL, "Headset Mic"},

	/* Speaker */
	{"Left Spk", NULL, "Left MAX98390_OUT"},
	{"Right Spk", NULL, "Right MAX98390_OUT"},

	/* Board DMIC */
	{"DMic", NULL, "SoC DMIC"},
};

static struct snd_soc_card cml_max98390_da7219_card = {
	.name = "cml_max98390_da7219",
	.owner = THIS_MODULE,
	.probe = cml_card_probe,
	.late_probe = cml_card_late_probe,
	.dai_link = cml_max98390_da7219_dailinks,
	.num_links = ARRAY_SIZE(cml_max98390_da7219_dailinks),
	.codec_conf = max98390_codec_confs,
	.num_configs = ARRAY_SIZE(max98390_codec_confs),
	.controls = cml_max98390_da7219_controls,
	.num_controls = ARRAY_SIZE(cml_max98390_da7219_controls),
	.dapm_widgets = cml_max98390_da7219_widgets,
	.num_dapm_widgets = ARRAY_SIZE(cml_max98390_da7219_widgets),
	.dapm_routes = cml_max98390_da7219_routes,
	.num_dapm_routes = ARRAY_SIZE(cml_max98390_da7219_routes),
	.fully_routed = true,
};

static int cml_max98390_da7219_probe(struct platform_device *pdev)
{
	struct cml_card_private *ctx;
	struct snd_soc_acpi_mach *mach;
	struct snd_soc_card *card;
	const char *platform_name;
	int ret;

	ctx = devm_kzalloc(&pdev->dev, sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;

	if (IS_ENABLED(CONFIG_SND_SOC_HDAC_HDMI))
		INIT_LIST_HEAD(&ctx->hdmi_pcm_list);

	mach = (&pdev->dev)->platform_data;
	card = &cml_max98390_da7219_card;
	platform_name = mach->mach_params.platform;

	card->dev = &pdev->dev;

	/* set platform name for each dailink */
	ret = snd_soc_fixup_dai_links_platform_name(card, platform_name);
	if (ret)
		return ret;

	snd_soc_card_set_drvdata(card, ctx);

	return devm_snd_soc_register_card(&pdev->dev, card);
}

static int cml_max98390_da7219_remove(struct platform_device *pdev)
{
	return snd_soc_unregister_card(&cml_max98390_da7219_card);
}

static struct platform_driver snd_cml_max98390_da7219_driver = {
	.probe = cml_max98390_da7219_probe,
	.remove = cml_max98390_da7219_remove,
	.driver = {
		.name = "cml_max98390_da7219",
		.owner = THIS_MODULE,
		.pm = &snd_soc_pm_ops,
	},
};

module_platform_driver(snd_cml_max98390_da7219_driver);

/* Module information */
MODULE_DESCRIPTION("Cometlake Audio Machine driver - MAX98390 and DA7219 in I2S mode");
MODULE_LICENSE("GPL v2");
MODULE_ALIAS("platform:cml_max98390_da7219");

