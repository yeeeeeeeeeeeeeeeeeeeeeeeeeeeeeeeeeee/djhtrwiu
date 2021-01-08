REVISER_PLAT=platform
REVISER_COMN=common



ccflags-y += -I$(srctree)/drivers/misc/mediatek/m4u/$(MTK_PLATFORM)
ccflags-y += -I$(srctree)/drivers/iommu/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/include
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/power/3.0/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/power/3.0/mar/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/include/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/ipi
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/apusys_rv/

ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/reviser/2.0/$(REVISER_COMN)
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/reviser/2.0/$(REVISER_PLAT)/v_1_0/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/apusys/reviser/2.0/$(REVISER_PLAT)

obj-y += reviser.o

reviser-objs += $(REVISER_COMN)/reviser_drv.o
reviser-objs += $(REVISER_COMN)/reviser_dbg.o
reviser-objs += $(REVISER_COMN)/reviser_export.o
reviser-objs += $(REVISER_COMN)/reviser_hw_mgt.o
reviser-objs += $(REVISER_COMN)/reviser_mem.o
reviser-objs += $(REVISER_COMN)/reviser_power.o
reviser-objs += $(REVISER_COMN)/reviser_table_mgt.o
reviser-objs += $(REVISER_COMN)/reviser_remote.o
reviser-objs += $(REVISER_COMN)/reviser_remote_cmd.o

reviser-objs += $(REVISER_PLAT)/reviser_device.o
reviser-objs += $(REVISER_PLAT)/reviser_plat.o

reviser-objs += $(REVISER_PLAT)/v_1_5/reviser_hw_v1_5.o
reviser-objs += $(REVISER_PLAT)/v_1_5/reviser_plat_v1_5.o
#reviser-objs += $(REVISER_PLAT)/v_1_5/reviser_reg_v1_5.o

