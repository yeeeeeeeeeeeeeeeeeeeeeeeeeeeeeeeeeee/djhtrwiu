# SPDX-License-Identifier: GPL-2.0-only

APUSYS_VERSION_MIDWARE = 2.0

UTIL_DIR = ../util

ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/ipi/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/include/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/midware/$(APUSYS_VERSION_MIDWARE)/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/midware/$(APUSYS_VERSION_MIDWARE)/rv
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/mem_alloc/

obj-y := apu_mdw.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_drv.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_ctx.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_dev.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_ioctl.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_mem.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_mem_dma.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_cmd.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_cmn.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_hs.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_sysfs.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_dbg.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_import.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_util.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_mem_drv.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/mdw_mem_rsc.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/rv/mdw_rv.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/rv/mdw_rv_cmd.o
apu_mdw-y += $(APUSYS_VERSION_MIDWARE)/rv/mdw_rv_dev.o
