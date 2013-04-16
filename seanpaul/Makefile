CC=armv7a-cros-linux-gnueabi-gcc
OUT=out
BASE=/build/daisy
INCLUDE=$(BASE)/usr/include

all:
	mkdir -p $(OUT)
	$(CC) cp_desired.c -o $(OUT)/cp_desired -I $(INCLUDE)
