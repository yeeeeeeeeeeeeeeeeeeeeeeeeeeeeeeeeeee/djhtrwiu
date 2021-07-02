# SPDX-License-Identifier: GPL-2.0

APUSYS_VERSION_POWER = 3.0

ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/power/3.0/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/power/3.0/$(MTK_PLATFORM)/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/midware/2.0/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/include/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/mdla/rv/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/reviser/2.0/common
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/apusys_rv/

ccflags-y += -I$(srctree)/drivers/rpmsg/

obj-y += apu_ctrl_rpmsg.o
obj-y += apusys_core.o
obj-y += mtk_apu_rpmsg.o
obj-y += apu_systrace.o

