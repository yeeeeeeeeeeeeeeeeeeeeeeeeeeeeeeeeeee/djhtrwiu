# SPDX-License-Identifier: GPL-2.0

# platform driver
snd-soc-mt8195-afe-objs := \
	mt8195-audsys-clk.o \
	mt8195-afe-clk.o \
	mt8195-afe-pcm.o \
	mt8195-dai-adda.o \
	mt8195-dai-etdm.o \
	mt8195-dai-pcm.o

obj-$(CONFIG_SND_SOC_MT8195) += snd-soc-mt8195-afe.o

# machine driver
snd-soc-mt8195-rt-common-objs := mt8195-common.o mt8195-realtek-common.o

ifneq ($(CONFIG_SND_SOC_SOF_MT8195),)
obj-$(CONFIG_SND_SOC_MT8195_MT6359_RT1019_RT5682) += \
	snd-soc-mt8195-rt-common.o \
	mt8195-mt6359-rt1019-rt5682-sof.o
else
obj-$(CONFIG_SND_SOC_MT8195_MT6359_RT1019_RT5682) += \
	snd-soc-mt8195-rt-common.o \
	mt8195-mt6359-rt1019-rt5682.o
endif
obj-$(CONFIG_SND_SOC_MT8195_MT6359_RT1011_RT5682) += \
	snd-soc-mt8195-rt-common.o \
	mt8195-mt6359-rt1011-rt5682.o
