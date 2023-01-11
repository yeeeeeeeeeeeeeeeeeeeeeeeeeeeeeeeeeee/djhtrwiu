#
# Copyright (C) 2019 MediaTek Inc.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License version 2 as
# published by the Free Software Foundation.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU General Public License for more details.
#

# target object
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += apusys.o

# common include path
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/include/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/geniezone/public/

# core makefile
apusys-objs += core/apusys_core.o

ccflags-y += -I$(srctree)/drivers/soc/mediatek/include/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/include/mt-plat/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/power/3.0/inc/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/power/3.0/inc/platform/
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += power/

# apusys rv
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/apusys_rv/
apusys-objs += apusys_rv/apu_config.o
apusys-objs += apusys_rv/apu_coredump.o
apusys-objs += apusys_rv/apu_excep.o
apusys-objs += apusys_rv/apu_ipi.o
apusys-objs += apusys_rv/apu_mem.o
apusys-objs += apusys_rv/apu_rproc.o
apusys-objs += apusys_rv/apu_procfs.o
apusys-objs += apusys_rv/apu_timesync.o
apusys-objs += apusys_rv/apu_deepidle.o
apusys-objs += apusys_rv/apu_regdump.o
apusys-objs += apusys_rv/apu_debug.o

ifneq ($(wildcard $(srctree)/drivers/soc/mediatek/apusys/apusys_rv/2.0/mt8188_plat.c),)
subdir-ccflags-y += -DMT8188_APUSYS_RV_PLAT_DATA
apusys-objs += apusys_rv/2.0/mt8188_plat.o
endif

# ipi
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/ipi/
ccflags-y += -I$(srctree)/drivers/rpmsg/
apusys-objs += ipi/mtk_apu_rpmsg.o

# hw logger
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/hw_logger/
apusys-objs += hw_logger/hw_logger.o
