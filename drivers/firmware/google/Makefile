memc-of-y := memconsole-of.o memconsole.o coreboot_table.o
memc-x86-y := memconsole-x86.o memconsole.o
vpd-helper-y := vpd_decode.o coreboot_table.o

obj-$(CONFIG_GOOGLE_SMI)		+= gsmi.o
obj-$(CONFIG_GOOGLE_MEMCONSOLE_OF)	+= memc-of.o
obj-$(CONFIG_GOOGLE_MEMCONSOLE_X86)	+= memc-x86.o
obj-$(CONFIG_GOOGLE_VPD)	+= vpd.o vpd-helper.o
