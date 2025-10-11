#
# Copyright (c) 2021 Microsoft Corporation
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of the GNU General Public License version 2 as published by
# the Free Software Foundation.
#
# Makefile for the HID over SPI transport driver
#
ccflags-y += -Wno-implicit-fallthrough

ccflags-y += -I$(srctree)/$(src)/include
CFLAGS_trace.o = -I$(src)

obj-$(CONFIG_SPI_HID) += spi-hid-ilitek.o

spi-hid-ilitek-y := \
    spi_hid_core.o \
    hid-ilitek.o

