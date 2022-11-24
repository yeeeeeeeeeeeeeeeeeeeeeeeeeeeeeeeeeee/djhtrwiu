# SPDX-License-Identifier: GPL-2.0
userprogs-always-y += i2c-adapter-example

userccflags += -I usr/include

.PHONY: all clean

all:
	$(MAKE) -C ../.. samples/i2c-pseudo/

clean:
	$(MAKE) -C ../.. M=samples/i2c-pseudo/ clean
