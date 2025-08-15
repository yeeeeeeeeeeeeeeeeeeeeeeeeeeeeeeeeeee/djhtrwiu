# SPDX-License-Identifier: GPL-2.0
# Makefile for Qualcomm Venus driver

venus-core-objs += core.o helpers.o firmware.o \
		   hfi_venus.o hfi_msgs.o hfi_cmds.o hfi.o \
		   hfi_parser.o pm_helpers.o dbgfs.o \
		   hfi_platform.o hfi_platform_v4.o \
<<<<<<< HEAD   (1321df513506bb46b78ac42e6c99e566a8f3cc58 CHROMIUM: config: Disable CONFIG_DEBUG_SPINLOCK)
		   hfi_platform_v6.o hfi_plat_bufs_v6.o \
||||||| BASE   (7222a9d1c9246944d284902fb9aed25613dd0ece Linux 5.10.236)
=======
>>>>>>> BRANCH (d5eca7ebcf6f64c4aebf9684c365c130a3a069b3 Linux 5.10.240)

venus-dec-objs += vdec.o vdec_ctrls.o
venus-enc-objs += venc.o venc_ctrls.o

obj-$(CONFIG_VIDEO_QCOM_VENUS) += venus-core.o
obj-$(CONFIG_VIDEO_QCOM_VENUS) += venus-dec.o
obj-$(CONFIG_VIDEO_QCOM_VENUS) += venus-enc.o
