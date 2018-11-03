#include <assert.h>
#include <errno.h>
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

#define DEBUG 1
#ifdef DEBUG
#define HERE(...) fprintf(stderr, "%s:%s %d\n", __FILE__, __func__, __LINE__)
#define LOG(...) fprintf(stderr, __VA_ARGS__)
#else
#define HERE(...)
#define LOG(...)
#endif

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

unsigned char *ptr;
unsigned long size;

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

	void* mmap_data = NULL;
        ptr = gbm_bo_map(bo, 0, 0, w, h,
                         GBM_BO_TRANSFER_READ_WRITE, &stride, &mmap_data, 0);
	assert(ptr);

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

static void redraw()
{
	//BEEF!!!
	glClearColor(0, 0.745, 0.937, 0);
	glClear(GL_COLOR_BUFFER_BIT);
	glFinish();
}

int main()
{
	setenv("EGL_PLATFORM", "surfaceless", 1);
	setenv("MESA_LOADER_DRIVER_OVERRIDE", "i965", 1);
	if (!PrepareGLEnv(WINDOW_WIDTH, WINDOW_HEIGHT)) {
		HERE();
		exit(1);
	}

	redraw();
	unsigned long a = 0xBEEF;
	if (memcmp(ptr, &a, 4)) {
		fprintf(stderr, "We failed");
		fprintf(stderr, "it's %x %x %x %x\n", ptr[0], ptr[1], ptr[2], ptr[3]);
	}
	else
		printf("We got beef!!!\n");
}
