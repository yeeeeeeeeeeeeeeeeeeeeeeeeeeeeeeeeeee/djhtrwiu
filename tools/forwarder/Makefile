all: test wayland-proxy test-wl wl
test: simple-gl.c
	gcc -Wall -o $@ $^ -I. -lgbm -lEGL -lGLESv2
test-wl: simple-wl-gl.c linux-dmabuf-unstable-v1-protocol.c drm-protocol.c
	gcc -Wall -o $@ $^ -I. -lgbm -lwayland-client -lEGL -lGLESv2
wl: simple-wl.c linux-dmabuf-unstable-v1-protocol.c drm-protocol.c remote-shell.c
	gcc -Wall -o $@ $^ -I. -lwayland-client
wayland-proxy: wayland-proxy.c wayland-proxy-main.c
	gcc -g -Wall -o $@ $^ -lpthread
