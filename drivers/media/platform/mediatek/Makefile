obj-$(CONFIG_VIDEO_MEDIATEK_VCODEC) += mtk_vcodec_dec_drv.o \
				       mtk_vcodec_dec.o \
				       mtk_vcodec_intr.o \
				       mtk_vcodec_dec_pm.o \
				       mtk_vcodec_util.o \
				       mtk_vcodec_enc_drv.o\
				       mtk_vcodec_enc.o\
				       mtk_vcodec_enc_pm.o

ccflags-$(CONFIG_VIDEO_MEDIATEK_VCODEC) += -Werror

obj-$(CONFIG_VIDEO_MEDIATEK_VCODEC) += common/ h264_dec/ vp8_dec/ vp8_enc/
ccflags-y += -I$(srctree)/drivers/media/platform/mediatek/include

obj-$(CONFIG_MEDIATEK_VPU) += mtk_vpu_core.o

