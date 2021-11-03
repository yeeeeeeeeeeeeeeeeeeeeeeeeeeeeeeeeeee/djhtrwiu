# SPDX-License-Identifier: GPL-2.0-only
# Arria10 Sound Driver
snd-chv3-pcm-objs := chv3.o chv3-pcm.o

ifdef CONFIG_SND_SOC_INTEL_ARRIA10_CHV3_DEBUG
  snd-chv3-pcm-objs += chv3-debug.o
endif

obj-$(CONFIG_SND_SOC_INTEL_ARRIA10_CHV3) += snd-chv3-pcm.o
