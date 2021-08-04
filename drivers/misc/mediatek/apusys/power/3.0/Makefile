# SPDX-License-Identifier: GPL-2.0-only

PDIR = mt8195

ccflags-y += -I$(srctree)/include
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/power/3.0/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/power/3.0/$(PDIR)
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/ipi/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/include/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/apusys_rv/

obj-y := apusys_power.o
apusys_power-y += apusys_power_driver.o \
		apusys_power_table.o \
		apu_combo_iommu.o \
		$(PDIR)/apusys_platform_driver.o \
		$(PDIR)/apusys_dvfs_table.o \
		$(PDIR)/apu_power_table.o \
		$(PDIR)/apusys_power_clock.o \
		$(PDIR)/apusys_power_regulator.o \
		$(PDIR)/apusys_power_remote_ex.o \
		$(PDIR)/apusys_power_debug.o
