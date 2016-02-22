mtk_mdp-y += mtk_mdp_core.o
mtk_mdp-y += mtk_mdp_m2m.o
mtk_mdp-y += mtk_mdp_regs.o
mtk_mdp-y += mtk_mdp_vpu.o

obj-$(CONFIG_VIDEO_MEDIATEK_MDP) += mtk_mdp.o

ccflags-y += \
    -I$(srctree)/drivers \
    -I$(srctree)/include \
    -I$(srctree)/drivers/media/platform/mtk-vcodec \
    -I$(srctree)/drivers/media/platform/mtk-vpu
