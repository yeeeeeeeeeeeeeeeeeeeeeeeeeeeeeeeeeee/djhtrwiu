# Copyright 2024 The ChromiumOS Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

CC=clang
CFLAGS=-Wall -I$(CROS_WORKON_SRCROOT)/src/third_party/kernel/upstream/nl_receiver/libnl/include/libnl3
LDFLAGS= -L$(CROS_WORKON_SRCROOT)/src/third_party/kernel/upstream/nl_receiver/libnl/lib -lnl-3 -lnl-genl-3

%.o: %.c
	$(CC) -c -o $@ $< $(CFLAGS)

nl_receiver: nl_receiver.o
	$(CC) -o $@ $^ $(CFLAGS) $(LDFLAGS)

.PHONY: clean

clean:
	rm -f *.o *.co nl_receiver
