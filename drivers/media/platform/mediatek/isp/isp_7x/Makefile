# SPDX-License-Identifier: GPL-2.0

subdir-ccflags-y += -Werror

subdir-ccflags-$(CONFIG_VIDEO_MTK_ISP_70_CAMSYS) += -DISP7_0
subdir-ccflags-$(CONFIG_VIDEO_MTK_ISP_71_CAMSYS) += -DISP7_1

obj-$(CONFIG_VIDEO_MTK_ISP_70_CAMSYS) += camsys/
obj-$(CONFIG_VIDEO_MTK_ISP_71_CAMSYS) += camsys/

subdir-ccflags-$(CONFIG_VIDEO_MTK_ISP_71_IMGSYS) += -DIMGSYS_VER_ISP71
subdir-ccflags-$(CONFIG_VIDEO_MTK_ISP_71_IMGSYS) += -DIMGSYS_SCP_SUPPORT
#subdir-ccflags-$(CONFIG_VIDEO_MTK_ISP_71_IMGSYS) += -DIMGSYS_NDD_FROM_KERNEL
subdir-ccflags-$(CONFIG_VIDEO_MTK_ISP_71_IMGSYS) += -DIMGSYS_WPE_NUM=3
subdir-ccflags-$(CONFIG_VIDEO_MTK_ISP_71_IMGSYS) += -DIMGSYS_TRAW_NUM=3

obj-$(CONFIG_VIDEO_MTK_ISP_71_IMGSYS) += imgsys/
obj-$(CONFIG_VIDEO_MTK_ISP_71_IMGSYS) += mtk-hcp/
obj-$(CONFIG_VIDEO_MTK_ISP_71_IMGSYS) += mtk-ipesys-me/


