#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>

#include <sound/soc.h>

static int chv3_ssm2603_hw_params(struct snd_pcm_substream *substream,
			  struct snd_pcm_hw_params *params)
{
	struct snd_soc_pcm_runtime *rtd = asoc_substream_to_rtd(substream);
	struct snd_soc_dai *dai = asoc_rtd_to_codec(rtd, 0);

	return snd_soc_dai_set_sysclk(dai, 0, 11289600, SND_SOC_CLOCK_IN);
}

static const struct snd_soc_ops chv3_ssm2603_ops = {
	.hw_params = chv3_ssm2603_hw_params,
};

SND_SOC_DAILINK_DEFS(ssm2603,
	DAILINK_COMP_ARRAY(COMP_CPU("chv3-i2s")),
	DAILINK_COMP_ARRAY(COMP_CODEC(NULL, "ssm2602-hifi")), /* 2602 - not a typo */
	DAILINK_COMP_ARRAY(COMP_EMPTY()));

SND_SOC_DAILINK_DEFS(it68051,
	DAILINK_COMP_ARRAY(COMP_CPU("chv3-i2s")),
	DAILINK_COMP_ARRAY(COMP_CODEC(NULL, "it68051-hifi")),
	DAILINK_COMP_ARRAY(COMP_EMPTY()));

static struct snd_soc_dai_link chv3_audio_dais[] = {
{
	.name = "ssm2603",
	.stream_name = "ssm2603 PCM",
	.dai_fmt = SND_SOC_DAIFMT_I2S | SND_SOC_DAIFMT_CBM_CFM,
	.ops = &chv3_ssm2603_ops,
	SND_SOC_DAILINK_REG(ssm2603),
},
{
	.name = "it68051",
	.stream_name = "it68051 PCM",
	.dai_fmt = SND_SOC_DAIFMT_I2S | SND_SOC_DAIFMT_CBM_CFM,
	SND_SOC_DAILINK_REG(it68051),
},
};

static struct snd_soc_card chv3_audio_card = {
	.name = "chv3-audio",
	.owner = THIS_MODULE,
	.dai_link = chv3_audio_dais,
	.num_links = 2,
};

static int chv3_audio_probe(struct platform_device *pdev)
{
	struct snd_soc_card *card = &chv3_audio_card;
	struct device_node *np;

	card->dev = &pdev->dev;

	np = of_parse_phandle(pdev->dev.of_node,
			      "google,audio-cpu0", 0);
	if (!np) {
		dev_err(&pdev->dev, "no google,audio-cpu0 property\n");
		return -EINVAL;
	}
	chv3_audio_dais[0].cpus->of_node = np;
	chv3_audio_dais[0].platforms->of_node = np;

	np = of_parse_phandle(pdev->dev.of_node,
			      "google,audio-codec0", 0);
	if (!np) {
		dev_err(&pdev->dev, "no google,audio-codec0 property\n");
		return -EINVAL;
	}
	chv3_audio_dais[0].codecs->of_node = np;

	np = of_parse_phandle(pdev->dev.of_node,
			      "google,audio-cpu1", 0);
	if (!np) {
		dev_err(&pdev->dev, "no google,audio-cpu1 property\n");
		return -EINVAL;
	}
	chv3_audio_dais[1].cpus->of_node = np;
	chv3_audio_dais[1].platforms->of_node = np;

	np = of_parse_phandle(pdev->dev.of_node,
			      "google,audio-codec1", 0);
	if (!np) {
		dev_err(&pdev->dev, "no google,audio-codec1 property\n");
		return -EINVAL;
	}
	chv3_audio_dais[1].codecs->of_node = np;

	return devm_snd_soc_register_card(card->dev, card);
}

static const struct of_device_id chv3_audio_dt_ids[] = {
	{ .compatible = "google,chv3-audio" },
	{ },
};

static struct platform_driver chv3_audio_driver = {
	.driver = {
		.name = "chv3-audio",
		.of_match_table = of_match_ptr(chv3_audio_dt_ids),
	},
	.probe = chv3_audio_probe,
};

module_platform_driver(chv3_audio_driver);

MODULE_AUTHOR("Paweł Anikiel <pan@semihalf.com>");
MODULE_DESCRIPTION("ALSA SoC Chameleon v3 audio driver");
MODULE_LICENSE("GPL");
