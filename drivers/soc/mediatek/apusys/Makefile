# SPDX-License-Identifier: GPL-2.0
obj-$(CONFIG_MTK_APU_PM) += mtk-apu-pm.o

obj-$(CONFIG_MTK_APU) += apu.o
apu-objs += apu-core.o

apu-objs += apu-pwr.o
apu-objs += apu-pwr-ipi.o
apu-$(CONFIG_MTK_APU_DEBUG) += apu-pwr-dbg.o

apu-objs += apu-rproc.o
apu-objs += apu-ipi.o
apu-objs += apu-mbox.o
apu-objs += mt81xx-plat.o
apu-$(CONFIG_DEBUG_FS) += apu-sw-logger.o

apu-objs += mdw_drv.o
apu-objs += mdw_ioctl.o
apu-objs += mdw_mem.o
apu-objs += mdw_mem_dma.o
apu-objs += mdw_cmd.o
apu-objs += mdw_rv.o
apu-objs += mdw_rv_cmd.o
apu-objs += mdw_rv_dev.o
apu-$(CONFIG_DEBUG_FS) += mdw_sysfs.o
