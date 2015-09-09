ccflags-$(CONFIG_SLIMPORT_COLORADO3) := -Idrivers/gpu/drm/bridge

mediatek-drm-y := mtk_drm_drv.o \
                  mtk_drm_crtc.o \
                  mtk_drm_ddp.o \
                  mtk_drm_ddp_comp.o \
                  mtk_drm_dsi.o \
                  mtk_drm_fb.o \
                  mtk_drm_gem.o \
                  mtk_drm_plane.o
ifeq ($(CONFIG_DEBUG_FS),y)
mediatek-drm-y += mtk_drm_debugfs.o
endif

obj-$(CONFIG_DRM_MEDIATEK) += mediatek-drm.o

mediatek-drm-hdmi-objs := mtk_hdmi_display_core.o \
                  mtk_drm_hdmi_drv.o \
                  mtk_hdmi_ddc_drv.o \
                  mtk_hdmi_dpi_drv.o \
                  mtk_hdmi_dpi_ctrl.o \
                  mtk_hdmi_dpi_hw.o \
                  mtk_hdmi.o \
                  mtk_hdmi_hw.o
ifeq ($(CONFIG_DEBUG_FS),y)
mediatek-drm-hdmi-objs += mtk_hdmi_debugfs.o
endif

obj-$(CONFIG_DRM_MEDIATEK_HDMI) += mediatek-drm-hdmi.o
