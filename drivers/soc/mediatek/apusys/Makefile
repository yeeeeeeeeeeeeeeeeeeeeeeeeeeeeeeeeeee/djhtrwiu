# SPDX-License-Identifier: GPL-2.0
obj-$(CONFIG_MTK_APU_PM) += mtk-apu-pm.o

obj-$(CONFIG_MTK_APU) += apu.o
apu-objs += apu-core.o

apu-objs += apu-pwr.o
apu-objs += apu-pwr-ipi.o
apu-$(CONFIG_MTK_APU_DEBUG) += apu-pwr-dbg.o

apu-objs += apu-rproc.o
apu-objs += apu-ipi.o
apu-objs += mt81xx-plat.o
apu-$(CONFIG_DEBUG_FS) += apu-sw-logger.o
apu-$(CONFIG_MTK_APU_DEBUG) += apu-excep.o
apu-$(CONFIG_MTK_APU_DEBUG) += apu-procfs.o

apu-objs += mdw-drv.o
apu-objs += mdw-ioctl.o
apu-objs += mdw-mem.o
apu-objs += mdw-cmd.o
apu-objs += mdw-rv.o
apu-objs += mdw-rv-cmd.o
apu-objs += mdw-rv-dev.o
apu-$(CONFIG_DEBUG_FS) += mdw-sysfs.o

obj-$(CONFIG_MTK_APU_VPU) += vpu.o
vpu-objs += vpu/5.0/vpu_debug.o
vpu-objs += vpu/5.0/vpu_main.o
vpu-objs += vpu/5.0/vpu_mem.o
vpu-objs += vpu/5.0/vpu_cfg.o
vpu-objs += vpu/5.0/vpu_algo.o
vpu-objs += vpu/5.0/vpu_hw.o
vpu-objs += vpu/5.0/vpu_loadimage.o
