#include <wayland-client.h>

#include <assert.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

#include "gbm.h"
#include "drm-client-protocol.h"
#include "linux-dmabuf-unstable-v1-client-protocol.h"

#define DEBUG 1
#ifdef DEBUG
#define HERE(...) fprintf(stderr, "%s:%s %d\n", __FILE__, __func__, __LINE__)
#define LOG(...) fprintf(stderr, __VA_ARGS__)
#else
#define HERE(...)
#define LOG(...)
#endif

struct wl_display *display;
struct wl_compositor *compositor;
struct wl_surface *surface;
struct wl_region *region;
struct wl_shell *shell;
struct wl_shell_surface *shell_surface;
struct wl_drm *drm;
struct zwp_linux_dmabuf_v1 *dmabuf;
struct wl_buffer *buffer;
struct wl_callback *frame_callback;

#define WINDOW_WIDTH 1024
#define WINDOW_HEIGHT 512

bool PrepareDraw(EGLImageKHR image)
{
	GLuint fbo = 0;
	glGenFramebuffers(1, &fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	GLuint color_rb;
	/* Set up render buffer... */
	glGenRenderbuffers(1, &color_rb);
	glBindRenderbuffer(GL_RENDERBUFFER, color_rb);

	PFNGLEGLIMAGETARGETRENDERBUFFERSTORAGEOESPROC storage =
	    (PFNGLEGLIMAGETARGETRENDERBUFFERSTORAGEOESPROC) eglGetProcAddress
	    ("glEGLImageTargetRenderbufferStorageOES");

	if (storage == NULL) {
		LOG("no glEGLImageTargetRenderbufferStorageOES");
		return false;
	}
	storage(GL_RENDERBUFFER, image);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
				  GL_RENDERBUFFER, color_rb);
	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
		LOG("GL %x\n", glGetError());
		return false;
	}
	return !glGetError();
}

bool PrepareGLEnv(int width, int height)
{
	int res;
	int fd = open("/dev/dri/renderD128", O_RDWR);
	assert(fd > 0);

	struct gbm_device *gbm = gbm_create_device(fd);
	assert(gbm != NULL);

	struct gbm_bo *bo =
	    gbm_bo_create(gbm, width, height, GBM_FORMAT_XRGB8888,
			  GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);

	assert(bo != NULL);

	uint32_t w = gbm_bo_get_width(bo);
	uint32_t h = gbm_bo_get_height(bo);
	uint32_t stride = gbm_bo_get_stride(bo);
	LOG("w:%d h:%d stride:%d\n", w, h, stride);

	if (dmabuf) {
	struct zwp_linux_buffer_params_v1 *params =
	    zwp_linux_dmabuf_v1_create_params(dmabuf);
	assert(params != NULL);
	zwp_linux_buffer_params_v1_add(params, gbm_bo_get_fd(bo), 0, 0, stride,
				       gbm_bo_get_modifier(bo) >> 32,
				       gbm_bo_get_modifier(bo) & 0xffffffff);

	buffer = zwp_linux_buffer_params_v1_create_immed(params, w, h,
							 WL_DRM_FORMAT_XRGB8888, 0);
	} else if (drm) {
		buffer =  wl_drm_create_prime_buffer(drm,
						     gbm_bo_get_fd(bo),
						     w, h,
						     WL_DRM_FORMAT_XRGB8888,
						     0, stride, 0, 0, 0, 0);

	} else {
		LOG("no wl_drm or dmabuf");
		return false;
	}
	assert(buffer);

	EGLDisplay egl_display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
	assert(egl_display != EGL_NO_DISPLAY);

	EGLint major, minor;
	// Initialize EGL
	if (!eglInitialize(egl_display, &major, &minor)) {
		LOG("No Initialisation...\n");
		return false;
	}

	if (!eglBindAPI(EGL_OPENGL_ES_API)) {
		LOG("eglBindAPI() failed\n");
		return false;
	}

	static const EGLint config_attribs[] = {
		EGL_SURFACE_TYPE, EGL_DONT_CARE,
		EGL_BUFFER_SIZE, 32,
		EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
		EGL_NONE
	};
	EGLConfig cfg;
	EGLint count;

	res = eglChooseConfig(egl_display, config_attribs, &cfg, 1, &count);
	assert(res);

	static const EGLint attribs[] = {
		EGL_CONTEXT_CLIENT_VERSION, 2,
		EGL_NONE
	};
	EGLContext context = eglCreateContext(egl_display,
					      cfg,
					      EGL_NO_CONTEXT,
					      attribs);

	assert(context != EGL_NO_CONTEXT);

	assert(eglMakeCurrent(egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE,
			      context));

	EGLint khr_image_attrs[] = { EGL_DMA_BUF_PLANE0_FD_EXT,
		gbm_bo_get_fd(bo),
		EGL_WIDTH,
		w,
		EGL_HEIGHT,
		h,
		EGL_LINUX_DRM_FOURCC_EXT,
		0x34325258,
		EGL_DMA_BUF_PLANE0_PITCH_EXT,
		stride,
		EGL_DMA_BUF_PLANE0_OFFSET_EXT,
		0,
		EGL_NONE
	};

	PFNEGLCREATEIMAGEKHRPROC create_image =
	    (PFNEGLCREATEIMAGEKHRPROC) eglGetProcAddress("eglCreateImageKHR");
	if (create_image == NULL) {
		LOG("can't find eglCreateImageKHR");
		return false;
	}

	EGLImageKHR image =
	    create_image(egl_display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT,
			 NULL, khr_image_attrs);
	if (image == EGL_NO_IMAGE) {
		LOG("can't create EGLImage from dma buf");
		return false;
	}
	return PrepareDraw(image);
}

static void global_registry_handler(void *data, struct wl_registry *registry,
				    uint32_t id, const char *interface,
				    uint32_t version)
{
	LOG("Got a registry event for %s id %d version %d\n", interface, id,
	    version);
	if (strcmp(interface, "wl_compositor") == 0)
		compositor =
		    wl_registry_bind(registry, id, &wl_compositor_interface, 1);

	else if (strcmp(interface, "wl_shell") == 0)
		shell = wl_registry_bind(registry, id, &wl_shell_interface, 1);

	else if (strcmp(interface, "zwp_linux_dmabuf_v1") == 0) {
		dmabuf =
		    wl_registry_bind(registry, id,
				     &zwp_linux_dmabuf_v1_interface, version);
	} else if (strcmp(interface, "wl_drm") == 0) {
		drm =
		    wl_registry_bind(registry, id,
				     &wl_drm_interface, version);
	}

}

static void global_registry_remover
    (void *data, struct wl_registry *registry, uint32_t id) {
	LOG("Got a registry losing event for %d\n", id);
}

const struct wl_registry_listener listener = {
	global_registry_handler,
	global_registry_remover
};

static void get_server_references()
{

	display = wl_display_connect(NULL);
	if (display == NULL) {
		LOG("Can't connect to wayland display !?\n");
		exit(1);
	}
	LOG("Got a display !");

	struct wl_registry *wl_registry = wl_display_get_registry(display);
	wl_registry_add_listener(wl_registry, &listener, NULL);

	// This call the attached listener global_registry_handler
	wl_display_dispatch(display);
	wl_display_roundtrip(display);

	// If at this point, global_registry_handler didn't set the 
	// compositor, nor the shell, bailout !
	if (compositor == NULL || shell == NULL) {
		LOG("No compositor !? No Shell !! There's NOTHING in here !\n");
		exit(1);
	} else {
		LOG("Okay, we got a compositor and a shell... That's something !\n");
	}
}

static const struct wl_callback_listener frame_listener;

static void redraw(void *data, struct wl_callback *callback, uint32_t time)
{
	static int i;
	if (frame_callback)
		wl_callback_destroy(frame_callback);
	glClearColor(0.0, 0.0, abs(i++ % 200 - 100) * 0.01, 1.0);
	glClear(GL_COLOR_BUFFER_BIT);
	frame_callback = wl_surface_frame(surface);
	wl_callback_add_listener(frame_callback, &frame_listener, NULL);
	wl_surface_damage(surface, 0, 0, WINDOW_WIDTH, WINDOW_HEIGHT);
	wl_surface_attach(surface, buffer, 0, 0);
	glFinish();
	wl_surface_commit(surface);
}

static const struct wl_callback_listener frame_listener = {
	redraw
};

int main()
{
	char *a = getenv("XDG_RUNTIME_DIR");
	if (a == NULL) {
		LOG("no XDG_RUNTIME_DIR");
		exit(1);
	}
	if (!memcmp(a, "/run", 4)) {
		LOG("Warning, I guess no wayland-proxy running\n");
	}
	setenv("EGL_PLATFORM", "surfaceless", 1);
	setenv("MESA_LOADER_DRIVER_OVERRIDE", "i965", 1);
	get_server_references();

	surface = wl_compositor_create_surface(compositor);
	if (surface == NULL) {
		LOG("No Compositor surface ! Yay....\n");
		exit(1);
	} else
		LOG("Got a compositor surface !\n");

	shell_surface = wl_shell_get_shell_surface(shell, surface);
	wl_shell_surface_set_toplevel(shell_surface);

	if (!PrepareGLEnv(WINDOW_WIDTH, WINDOW_HEIGHT)) {
		HERE();
		exit(1);
	}
	HERE();

	redraw(NULL, NULL, 0);
	while (wl_display_dispatch(display) != -1) {
		sleep(600);
	}
	LOG("last error:%d\n",	wl_display_get_error(display));

	wl_display_disconnect(display);
	LOG("Display disconnected !\n");

	exit(0);
}
