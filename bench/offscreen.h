// SPDX-License-Identifier: GPL-2.0-only
#ifndef TURBOSPI_OFFSCREEN_H
#define TURBOSPI_OFFSCREEN_H

static EGLDisplay display;
static EGLContext ctx;
static GLuint fb, rb;

static void gpu_init(enum quantizer mode, int ramp, GLenum format)
{
	EGLint attr[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
			  EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE };
	EGLint opts[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
	EGLConfig cfg;
	EGLint n;

	display = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA,
					EGL_DEFAULT_DISPLAY, NULL);
	MUST(eglInitialize(display, NULL, NULL));
	MUST(eglChooseConfig(display, attr, &cfg, 1, &n) && n);
	ctx = eglCreateContext(display, cfg, EGL_NO_CONTEXT, opts);
	MUST(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx));
	const char *renderer = (const char *)glGetString(GL_RENDERER);
	MUST(renderer && strstr(renderer, "V3D"));
	printf("renderer=%s format=%s\n", renderer,
	       format == GL_RGB565 ? "RGB565" : "RGBA8");
	glGenFramebuffers(1, &fb);
	glBindFramebuffer(GL_FRAMEBUFFER, fb);
	glGenRenderbuffers(1, &rb);
	glBindRenderbuffer(GL_RENDERBUFFER, rb);
	glRenderbufferStorage(GL_RENDERBUFFER, format, W, H);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
				  GL_RENDERBUFFER, rb);
	MUST(glCheckFramebufferStatus(GL_FRAMEBUFFER) ==
	     GL_FRAMEBUFFER_COMPLETE);
	glViewport(0, 0, W, H);
	scene_init(1, mode, ramp);
}

static void gpu_close(void)
{
	glDeleteProgram(program);
	glDeleteRenderbuffers(1, &rb);
	glDeleteFramebuffers(1, &fb);
	eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	eglDestroyContext(display, ctx);
	eglTerminate(display);
}

#endif
