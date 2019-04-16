# SPDX-License-Identifier: GPL-2.0
mtk-mdp3-y += mtk-mdp3-core.o mtk-mdp3-vpu.o mtk-mdp3-regs.o
mtk-mdp3-y += mtk-mdp3-m2m.o
mtk-mdp3-y += mtk-mdp3-comp.o mtk-mdp3-cmdq.o

ccflags-y += -DMDP_DEBUG
mtk-mdp3-y += mtk-mdp3-debug.o

ccflags-y += -DMDP_UT
mtk-mdp3-y += mtk-mdp3-ut.o

obj-$(CONFIG_VIDEO_MEDIATEK_MDP3) += mtk-mdp3.o

ccflags-y += -I$(srctree)/drivers/media/platform/mtk-vpu
ccflags-y += -I$(srctree)/drivers/mailbox

