# SPDX-License-Identifier: GPL-2.0-only

APUSYS_VERSION_MIDWARE = 2.0

# target object
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += apusys.o

# midware include path
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/midware/2.0/

apusys-objs += mem_alloc/mem_alloc_driver.o
apusys-objs += mem_alloc/mem_alloc_dbgfs.o
apusys-objs += mem_alloc/mem_alloc_ioctl.o
apusys-objs += mem_alloc/vpubuf-core.o
apusys-objs += mem_alloc/vpubuf-dma-contig.o
apusys-objs += mem_alloc/vpubuf-memops.o

# common include path
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/include/

# common include path
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/mem_alloc/

obj-$(CONFIG_MTK_APUSYS_SUPPORT) += apu_top/
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += power/
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += sw_logger/
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += apusys_rv/
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += ipi/
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += midware/
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += reviser/
obj-$(CONFIG_MTK_APUSYS_SUPPORT) += vpu/

