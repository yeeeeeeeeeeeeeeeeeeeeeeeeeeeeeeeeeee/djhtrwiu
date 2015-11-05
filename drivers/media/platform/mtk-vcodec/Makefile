obj-$(CONFIG_VIDEO_MEDIATEK_VCODEC) += mtk_vcodec_intr.o \
				       mtk_vcodec_util.o \
				       mtk_vcodec_enc_drv.o \
				       mtk_vcodec_enc.o \
				       mtk_vcodec_enc_pm.o \
				       mtk_vcodec_dec_drv.o \
				       mtk_vcodec_dec.o \
				       mtk_vcodec_dec_pm.o

obj-$(CONFIG_VIDEO_MEDIATEK_VCODEC) += common/ vp8_enc/ h264_enc/ h264_dec/ vp8_dec/ vp9_dec/

ccflags-y += -I$(srctree)/drivers/media/platform/mtk-vcodec/include \
	     -I$(srctree)/drivers/media/platform/mtk-vcodec

obj-$(CONFIG_MEDIATEK_VPU) += mtk_vpu_core.o
