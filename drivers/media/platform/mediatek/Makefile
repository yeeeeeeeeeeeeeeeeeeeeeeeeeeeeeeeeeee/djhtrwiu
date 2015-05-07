obj-$(CONFIG_VIDEO_MEDIATEK_VCODEC) += mtk_vcodec_dec_drv.o \
				       mtk_vcodec_dec.o \
				       mtk_vcodec_intr.o \
				       mtk_vcodec_dec_pm.o \
				       mtk_vcodec_util.o

ifeq ($(CONFIG_VIDEO_MEDIATEK_VCODEC),y)
    obj-$(CONFIG_MTK_IOMMU) += mtk_vcodec_iommu.o
endif

#ccflags-$(CONFIG_VIDEO_MEDIATEK_VCODEC) += -DDEBUG
ccflags-$(CONFIG_VIDEO_MEDIATEK_VCODEC) += -Werror

obj-$(CONFIG_VIDEO_MEDIATEK_VCODEC) += common/ h264_dec/
ccflags-y += \
    -I$(srctree)/drivers/media/platform/mediatek \
    -I$(srctree)/drivers/media/platform/mediatek/include \
    -I$(srctree)/drivers/media/platform/mediatek/vpu/include \

obj-$(CONFIG_MEDIATEK_VPU) += mtk_vpu_core.o

