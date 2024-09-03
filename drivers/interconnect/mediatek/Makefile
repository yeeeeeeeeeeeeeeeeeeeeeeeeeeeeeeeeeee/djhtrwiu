# SPDX-License-Identifier: GPL-2.0

ccflags-y += -I$(srctree)/$(src)
ccflags-y += -I$(srctree)/drivers/interconnect
ccflags-y += -I$(srctree)/drivers/iommu
ccflags-y += -I$(srctree)/drivers/misc/mediatek/mtk-interconnect
ccflags-y += -I$(srctree)/drivers/misc/mediatek/qos
ccflags-y += -I$(srctree)/drivers/remoteproc/vcp/include
ccflags-y += -I$(srctree)/drivers/remoteproc/vcp
ccflags-y += -I$(srctree)/drivers/misc/mediatek/include
obj-$(CONFIG_INTERCONNECT_MTK_EMI) += mtk-emi.o
obj-$(CONFIG_INTERCONNECT_MTK_EMI) += mtk-emibus-icc.o
obj-$(CONFIG_INTERCONNECT_MTK_MMQOS_COMMON) += mmqos-common.o
ccflags-y += -I$(srctree)/drivers/misc/mediatek/mmdvfs
mmqos-common-objs += mmqos-mtk.o mmqos-hrt.o mmqos-vcp.o mmqos-test.o
ifneq ($(wildcard $(srctree)/$(src)/mmqos-mt8196.c),)
obj-$(CONFIG_INTERCONNECT_MTK_MMQOS_MT8196) += mmqos-mt6991.o
endif
