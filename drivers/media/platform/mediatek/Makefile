obj-$(CONFIG_VIDEO_MEDIATEK_VCODEC) += mtk_vcodec_dec_drv.o \
				       mtk_vcodec_dec.o \
				       mtk_vcodec_intr.o \
				       mtk_vcodec_dec_pm.o \
				       mtk_vcodec_util.o

ifeq ($(CONFIG_VIDEO_MEDIATEK_VCODEC),y)
    obj-$(CONFIG_MTK_IOMMU) += mtk_vcodec_iommu.o
endif


#obj-$(CONFIG_VIDEO_MEDIATEK_VCODEC) += vcodec/

ccflags-y += \
    -I$(srctree)/drivers/media/platform/mediatek/vcodec/include \
    -I$(srctree)/drivers/media/platform/mediatek/vcodec/h264_dec \
    -I$(srctree)/drivers/media/platform/mediatek/vcodec/include/kernel \
    -I$(srctree)/drivers/media/platform/mediatek/vcodec/include/hardware \


obj-$(CONFIG_MEDIATEK_VPU) += mtk_vpu_core.o

