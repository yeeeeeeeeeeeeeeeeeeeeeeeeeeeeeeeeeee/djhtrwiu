// SPDX-License-Identifier: GPL-2.0
/*
 * soc-apci-intel-jsl-match.c - tables and support for JSL ACPI enumeration.
 *
 * Copyright (c) 2019, Intel Corporation.
 *
 */

#include <sound/soc-acpi.h>

struct snd_soc_acpi_mach snd_soc_acpi_intel_jsl_machines[] = {
	{
		.id = "MX98373",
		.drv_name = "sof_da7219_max98373",
		.machine_quirk = snd_soc_acpi_codec_list,
		.sof_fw_filename = "sof-jsl.ri",
		.sof_tplg_filename = "sof-jsl-da7219.tplg",
	},
	{
		.id = "DLGS7219",
		.drv_name = "sof_da7219_max98360a",
		.machine_quirk = snd_soc_acpi_codec_list,
		.sof_fw_filename = "sof-jsl.ri",
		.sof_tplg_filename = "sof-jsl-da7219-mx98360a.tplg",
	},
	{
		.id = "10EC1015",
		.drv_name = "sof_rt1015_rt5682",
		.machine_quirk = snd_soc_acpi_codec_list,
		.sof_fw_filename = "sof-jsl.ri",
		.sof_tplg_filename = "sof-jsl-rt1015-rt5682.tplg",
	},
	{},
};
EXPORT_SYMBOL_GPL(snd_soc_acpi_intel_jsl_machines);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("Intel Common ACPI Match module");
