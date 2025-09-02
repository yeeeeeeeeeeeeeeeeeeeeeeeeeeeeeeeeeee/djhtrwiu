# SPDX-License-Identifier: GPL-2.0
# Makefile for Qualcomm Venus driver

venus-core-objs += core.o helpers.o firmware.o \
		   hfi_venus.o hfi_msgs.o hfi_cmds.o hfi.o \
		   hfi_parser.o pm_helpers.o dbgfs.o \
		   hfi_platform.o hfi_platform_v4.o \
<<<<<<< HEAD   (e78745698a7bf5d1ed62bc77c246f1c31dc5b950 Change to branch owners)
		   hfi_platform_v6.o hfi_plat_bufs_v6.o \
||||||| BASE   (7222a9d1c9246944d284902fb9aed25613dd0ece Linux 5.10.236)
=======
>>>>>>> BRANCH (024a4a45fdf87218e3c0925475b05a27bcea103f Linux 5.10.237)

venus-dec-objs += vdec.o vdec_ctrls.o
venus-enc-objs += venc.o venc_ctrls.o

obj-$(CONFIG_VIDEO_QCOM_VENUS) += venus-core.o
obj-$(CONFIG_VIDEO_QCOM_VENUS) += venus-dec.o
obj-$(CONFIG_VIDEO_QCOM_VENUS) += venus-enc.o
