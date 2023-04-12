# SPDX-License-Identifier: GPL-2.0
obj-$(CONFIG_MTK_APUSYS_PM) += mtk_apu_pm.o

obj-$(CONFIG_MTK_APUSYS_SUPPORT) += mtk_apu_pwr.o
mtk_apu_pwr-objs += apu-pwr.o
mtk_apu_pwr-objs += apu-pwr-ipi.o
mtk_apu_pwr-$(CONFIG_MTK_APUSYS_DEBUG) += apu-pwr-dbg.o

obj-$(CONFIG_MTK_APUSYS_DEBUG) += mtk_apu_hw_logger.o
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += mtk_apu_mdw.o

# assign value
UTIL_DIR = util

# declare apusys version
APUSYS_VERSION_DEBUG = 1.0
APUSYS_VERSION_MIDWARE = 2.0

# middleware makefile
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/midware/$(APUSYS_VERSION_MIDWARE)/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/midware/$(APUSYS_VERSION_MIDWARE)/rv/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/$(UTIL_DIR)/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/debug/

# debug makefile
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/debug/$(APUSYS_VERSION_DEBUG)/common/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/debug/$(APUSYS_VERSION_DEBUG)/interface/
ccflags-y += -I$(srctree)/drivers/soc/mediatek/apusys/debug/$(APUSYS_VERSION_DEBUG)/platform/

mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_mem_drv.o
mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_mem_rsc.o
mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_mem.o
mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_mem_dma.o
mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_mem_pool.o
mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_drv.o
mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_dev.o
mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_ioctl.o
mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_cmd.o
mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_hs.o
mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_sysfs.o
mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_dbg.o
mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/mdw_util.o
mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/rv/mdw_rv.o
mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/rv/mdw_rv_cmd.o
mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/rv/mdw_rv_cmd_v3.o
mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/rv/mdw_rv_dev.o
mtk_apu_mdw-objs += midware/$(APUSYS_VERSION_MIDWARE)/rv/mdw_rv_tag.o

mtk_apu_mdw-$(CONFIG_MTK_APUSYS_DEBUG) += debug/apu_tags.o
mtk_apu_mdw-$(CONFIG_MTK_APUSYS_DEBUG) += debug/apu_tp.o
mtk_apu_mdw-$(CONFIG_MTK_APUSYS_DEBUG) += debug/$(APUSYS_VERSION_DEBUG)/common/debug_drv.o
mtk_apu_mdw-$(CONFIG_MTK_APUSYS_DEBUG) += debug/$(APUSYS_VERSION_DEBUG)/platform/debug_plat_device.o
mtk_apu_mdw-$(CONFIG_MTK_APUSYS_DEBUG) += debug/$(APUSYS_VERSION_DEBUG)/platform/debug_platform.o

mtk_apu_mdw-$(CONFIG_FTRACE) += $(UTIL_DIR)/apusys_trace.o
