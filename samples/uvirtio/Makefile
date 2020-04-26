uvirtio-vga: uvirtio-vga.c uapi/linux/uvirtio.h linux/uvirtio.h
	$(CC) -o $@ $^ -I.
uapi/linux/uvirtio.h:
	mkdir -p uapi/linux && ln ../../../../include/uapi/linux/uvirtio.h uapi/linux -sf
linux/uvirtio.h:
	mkdir -p linux && ln ../../../include/linux/uvirtio.h linux -sf
.PHONY: clean
clean:
	rm -f uvirtio-vga
