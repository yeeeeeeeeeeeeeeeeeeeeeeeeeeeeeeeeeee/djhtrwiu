# SPDX-License-Identifier: GPL-2.0

ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/ipi
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/sw_logger
ccflags-y += -I$(srctree)/drivers/iommu/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/include


obj-m := apu.o
apu-y := apu_rproc.o apu_sysfs.o apu_mem.o apu_hw.o apu_coredump.o apu_excep.o apu_config.o apu_ipi.o apu_mbox.o
apu-y += apu_timesync.o

