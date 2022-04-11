#include <linux/module.h>

#include <sound/soc.h>

static struct snd_soc_dai_driver it68051_dai = {
	.name = "it68051-hifi",
	.capture = {
		.stream_name = "Capture",
		.channels_min = 8,
		.channels_max = 8,
		.rates = SNDRV_PCM_RATE_48000,
		.formats = SNDRV_PCM_FMTBIT_S32_LE,
	},
};

static const struct snd_soc_component_driver soc_component_dev_it68051 = {
};

static int it68051_probe(struct platform_device *pdev)
{
	return devm_snd_soc_register_component(&pdev->dev,
		&soc_component_dev_it68051, &it68051_dai, 1);
}

static const struct of_device_id it68051_of_match[] = {
	{ .compatible = "ite,it68051", },
	{ }
};

static struct platform_driver it68051_platform_driver = {
	.driver = {
		.name = "it68051",
		.of_match_table = it68051_of_match,
	},
	.probe = it68051_probe,
};
module_platform_driver(it68051_platform_driver);

MODULE_DESCRIPTION("ASoC IT68051 driver");
MODULE_AUTHOR("Paweł Anikiel");
MODULE_LICENSE("GPL");
