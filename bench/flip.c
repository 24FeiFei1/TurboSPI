// SPDX-License-Identifier: GPL-2.0-only
// Direct KMS microbenchmark. Run with TurboSPI free of other DRM masters.
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_fourcc.h>
#include <gbm.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>

#define W 480
#define H 320
#define METRICS "/sys/bus/spi/devices/spi0.0/metrics"
#define MUST(x)                                                                \
	do {                                                                   \
		if (!(x)) {                                                    \
			fprintf(stderr, "failed line %d: %s\n", __LINE__, #x); \
			perror("system");                                      \
			exit(1);                                               \
		}                                                              \
	} while (0)
typedef unsigned long long U;
struct stats {
	U full, part, bytes, errors, hz, copy, pixels, total;
};
static struct stats read_stats(void)
{
	struct stats m;
	FILE *f = fopen(METRICS, "r");
	MUST(f);
	MUST(fscanf(f,
		    "full=%llu partial=%llu bytes=%llu errors=%llu effective_hz=%llu copy_ns=%llu pixel_ns=%llu total_ns=%llu",
		    &m.full, &m.part, &m.bytes, &m.errors, &m.hz, &m.copy,
		    &m.pixels, &m.total) == 8);
	fclose(f);
	return m;
}
static double seconds(clockid_t id)
{
	struct timespec t;
	clock_gettime(id, &t);
	return t.tv_sec + t.tv_nsec * 1e-9;
}
#define now() seconds(CLOCK_MONOTONIC)
static int cmp(const void *a, const void *b)
{
	double x = *(const double *)a, y = *(const double *)b;
	return (x > y) - (x < y);
}
static int fd;
struct buffer {
	uint32_t fb, handle, pitch;
	uint16_t *data;
	size_t size;
};
static void create(struct buffer *b)
{
	struct drm_mode_create_dumb create = { .width = W,
					       .height = H,
					       .bpp = 16 };
	MUST(!drmIoctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &create));
	b->handle = create.handle;
	b->pitch = create.pitch;
	b->size = create.size;
	struct drm_mode_map_dumb map = { .handle = b->handle };
	MUST(!drmIoctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &map));
	b->data = mmap(NULL, b->size, PROT_READ | PROT_WRITE, MAP_SHARED, fd,
		       map.offset);
	MUST(b->data != MAP_FAILED);
	MUST(!drmModeAddFB(fd, W, H, 16, 16, b->pitch, b->handle, &b->fb));
}
static void destroy(struct buffer *b)
{
	drmModeRmFB(fd, b->fb);
	munmap(b->data, b->size);
	struct drm_mode_destroy_dumb drop = { .handle = b->handle };
	drmIoctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &drop);
}
enum test { BARS, NOISE, CHECKER, GRADIENT, MOTION, PATCH, GPU };
static const char *names[] = { "bars",	 "noise", "checker", "gradient",
			       "motion", "patch", "gpu" };
static uint32_t seed = 12345;
static void paint(struct buffer *b, enum test test, unsigned id)
{
	static const uint16_t bars[] = { 0xf800, 0x07e0, 0x001f,
					 0xffff, 0,	 0xffe0 };
	unsigned w = test == PATCH ? 64 : W, h = test == PATCH ? 64 : H;
	for (unsigned y = 0; y < h; y++) {
		uint16_t *line = b->data + y * b->pitch / 2;
		for (unsigned x = 0; x < w; x++) {
			uint16_t c;
			switch (test) {
			case BARS:
				c = bars[x / 80];
				break;
			case NOISE:
				seed ^= seed << 13;
				seed ^= seed >> 17;
				seed ^= seed << 5;
				c = seed;
				break;
			case CHECKER:
				c = ((((x + id) / 8) ^ (y / 8)) & 1) ? 65535 :
								       0;
				break;
			case GRADIENT:
				c = ((x + id) % W * 31 / (W - 1) << 11) |
				    (y * 63 / (H - 1) << 5) |
				    (x * 31 / (W - 1));
				break;
			default:
				c = (x + id * 7) % w < w / 4 ? 0xffe0 : 0x0118;
			}
			// 24 large bits, frame ID, LSB left, redundant at both ends.
			if ((y < 16 || y >= h - 16) && x < 24 * (w / 24))
				c = (id >> (x / (w / 24))) & 1 ? 65535 : 0;
			line[x] = c;
		}
	}
}
static EGLDisplay display;
static EGLSurface surface;
static EGLContext ctx;
static struct gbm_device *gbm;
static struct gbm_surface *window;
static GLuint program;
static GLint uniform_id;
static void shader(GLenum type, const char *source)
{
	GLuint s = glCreateShader(type);
	glShaderSource(s, 1, &source, NULL);
	glCompileShader(s);
	GLint ok;
	glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
	if (!ok) {
		char log[2048];
		glGetShaderInfoLog(s, sizeof log, NULL, log);
		fprintf(stderr, "%s\n", log);
	}
	MUST(ok);
	glAttachShader(program, s);
	glDeleteShader(s);
}
static void gpu_init(uint32_t format)
{
	gbm = gbm_create_device(fd);
	MUST(gbm);
	display = eglGetPlatformDisplay(EGL_PLATFORM_GBM_KHR, gbm, NULL);
	MUST(eglInitialize(display, NULL, NULL));
	EGLint attrs[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
			   EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE };
	EGLConfig configs[256], cfg = NULL;
	EGLint n;
	MUST(eglChooseConfig(display, attrs, configs, 256, &n));
	for (int i = 0; i < n; i++) {
		EGLint v;
		eglGetConfigAttrib(display, configs[i], EGL_NATIVE_VISUAL_ID,
				   &v);
		if ((uint32_t)v == format) {
			cfg = configs[i];
			break;
		}
	}
	MUST(cfg);
	uint64_t linear = DRM_FORMAT_MOD_LINEAR;
	window = gbm_surface_create_with_modifiers(gbm, W, H, format, &linear,
						   1);
	MUST(window);
	surface = eglCreateWindowSurface(display, cfg,
					 (EGLNativeWindowType)window, NULL);
	MUST(surface != EGL_NO_SURFACE);
	EGLint opts[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
	ctx = eglCreateContext(display, cfg, EGL_NO_CONTEXT, opts);
	MUST(ctx != EGL_NO_CONTEXT);
	MUST(eglMakeCurrent(display, surface, surface, ctx));
	printf("renderer=%s format=%.4s\n", glGetString(GL_RENDERER),
	       (char *)&format);
	MUST(strstr((const char *)glGetString(GL_RENDERER), "V3D"));
	glDisable(GL_DITHER);
	program = glCreateProgram();
	shader(GL_VERTEX_SHADER,
	       "#version 300 es\nvoid main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.-1.,0.,1.);}");
	shader(GL_FRAGMENT_SHADER,
	       "#version 300 es\nprecision highp float;precision highp int;uniform uint frame;out vec4 color;"
	       "void main(){vec2 p=gl_FragCoord.xy;float t=float(frame%4096u)*.041;"
	       "vec2 q=(p-vec2(240.,160.))/160.;float r=length(q-.35*vec2(sin(t),cos(t)));"
	       "vec3 rgb=.5+.5*cos(vec3(1.,3.,5.)+r*18.-3.*t+sin(q.x*7.+t)*2.);"
	       "if(p.y<16.||p.y>304.)rgb=vec3(float((frame>>uint(p.x/20.))&1u));color=vec4(rgb,1.);}");
	glLinkProgram(program);
	GLint ok;
	glGetProgramiv(program, GL_LINK_STATUS, &ok);
	MUST(ok);
	glUseProgram(program);
	uniform_id = glGetUniformLocation(program, "frame");
	MUST(uniform_id >= 0);
}
static void release_fb(struct gbm_bo *bo, void *user)
{
	(void)bo;
	drmModeRmFB(fd, (uintptr_t)user);
}
static uint32_t draw(unsigned id, struct gbm_bo **out)
{
	glUniform1ui(uniform_id, id);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	MUST(eglSwapBuffers(display, surface));
	struct gbm_bo *bo = gbm_surface_lock_front_buffer(window);
	MUST(bo);
	uint32_t fb = (uintptr_t)gbm_bo_get_user_data(bo);
	if (!fb) {
		uint32_t handles[4] = { gbm_bo_get_handle(bo).u32 },
			 pitch[4] = { gbm_bo_get_stride(bo) },
			 offset[4] = { 0 };
		MUST(!drmModeAddFB2(fd, W, H, gbm_bo_get_format(bo), handles,
				    pitch, offset, &fb, 0));
		gbm_bo_set_user_data(bo, (void *)(uintptr_t)fb, release_fb);
	}
	*out = bo;
	return fb;
}
static void event(int f, unsigned seq, unsigned s, unsigned us, void *data)
{
	(void)f;
	(void)seq;
	(void)s;
	(void)us;
	*(int *)data = 1;
}
static void wait_event(int *complete)
{
	drmEventContext ev = { .version = 2, .page_flip_handler = event };
	while (!*complete) {
		struct pollfd p = { .fd = fd, .events = POLLIN };
		MUST(poll(&p, 1, 3000) > 0 && (p.revents & POLLIN));
		MUST(!drmHandleEvent(fd, &ev));
	}
}
int main(int argc, char **argv)
{
	setlinebuf(stdout);
	int test = 0, n, duration = 0;
	char *end;
	long count;
	if (argc < 3 || argc > 5)
		return 2;
	while (test <= GPU && strcmp(names[test], argv[1]))
		test++;
	count = strtol(argv[2], &end, 10);
	if (test > GPU || count < 1 || count > 16000000 ||
	    (*end && (strcmp(end, "s") || test != GPU || count > 86400)) ||
	    (argc > 3 && strcmp(argv[3], "rg16") && strcmp(argv[3], "xr24")) ||
	    (argc > 4 && strcmp(argv[4], "serial"))) {
		fprintf(stderr,
			"flip bars|noise|checker|gradient|motion|patch|gpu frames [rg16|xr24] [serial]\n");
		return 2;
	}
	if (*end)
		duration = count;
	n = duration ? duration * 45 + 8 : count;
	int serial = argc > 4 && !strcmp(argv[4], "serial");
	uint32_t format = argc > 3 && !strcmp(argv[3], "xr24") ?
				  GBM_FORMAT_XRGB8888 :
				  GBM_FORMAT_RGB565;
	double *dt = calloc(n, sizeof *dt);
	MUST(dt);
	fd = drmOpen("turbospi", NULL);
	MUST(fd >= 0);
	MUST(drmIsMaster(fd));
	drmModeRes *res = drmModeGetResources(fd);
	MUST(res && res->count_connectors == 1 && res->count_crtcs == 1);
	drmModeConnector *conn = drmModeGetConnector(fd, res->connectors[0]);
	MUST(conn && conn->count_modes);
	MUST(conn->modes[0].hdisplay == W && conn->modes[0].vdisplay == H);
	uint32_t crtc = res->crtcs[0], fb;
	struct buffer buf[3] = { 0 };
	struct gbm_bo *front = NULL, *next = NULL, *pending = NULL;
	if (test == GPU) {
		gpu_init(format);
		fb = draw(0, &front);
	} else {
		for (int i = 0; i < 3; i++)
			create(buf + i);
		paint(buf, BARS, 0);
		fb = buf[0].fb;
	}
	MUST(!drmModeSetCrtc(fd, crtc, fb, 0, 0, &conn->connector_id, 1,
			     conn->modes));
	struct stats before = read_stats();
	double cpu = seconds(CLOCK_PROCESS_CPUTIME_ID), start = now(),
	       last = start, prod = 0;
	int complete = 0, waiting = 0, finished = 0;
	for (int id = 1; id <= n; id++) {
		double t = now();
		if (test == GPU)
			fb = draw(id, &next);
		else {
			struct buffer *b = buf + (test == PATCH ? 0 : id % 3);
			paint(b, test, id);
			fb = b->fb;
		}
		prod += now() - t;
		if (waiting) {
			wait_event(&complete);
			double stamp = now();
			dt[finished++] = stamp - last;
			last = stamp;
			if (front)
				gbm_surface_release_buffer(window, front);
			front = pending;
			waiting = 0;
		}
		if (test == PATCH) {
			drmModeClip clip = { 0, 0, 64, 64 };
			MUST(!drmModeDirtyFB(fd, fb, &clip, 1));
		} else {
			complete = 0;
			MUST(!drmModePageFlip(fd, crtc, fb,
					      DRM_MODE_PAGE_FLIP_EVENT,
					      &complete));
			waiting = 1;
			pending = next;
			if (duration && last - start >= duration)
				n = id;
			if (!serial && id < n)
				continue;
			wait_event(&complete);
			if (front)
				gbm_surface_release_buffer(window, front);
			front = pending;
			waiting = 0;
		}
		double stamp = now();
		dt[finished++] = stamp - last;
		last = stamp;
	}
	double elapsed = last - start;
	cpu = seconds(CLOCK_PROCESS_CPUTIME_ID) - cpu;
	struct stats after = read_stats();
	U full = after.full - before.full, part = after.part - before.part,
	  err = after.errors - before.errors;
	U bytes = after.bytes - before.bytes;
	double scale = 1e-6 / n;
	MUST(finished == n && elapsed >= duration);
	qsort(dt, n, sizeof *dt, cmp);
	int low_n = (n + 99) / 100;
	double slow = 0;
	for (int i = n - low_n; i < n; i++)
		slow += dt[i];
	printf("test=%s serial=%d n=%d seconds=%.6f full=%llu partial=%llu errors=%llu effective_Hz=%llu payload_bytes=%llu "
	       "updates_s=%.3f Mbit_s=%.3f p95_ms=%.3f p99_ms=%.3f low1_fps=%.3f max_ms=%.3f task_cpu_pct=%.3f produce_ms=%.4f copy_ms=%.4f pixel_ms=%.4f flush_ms=%.4f\n",
	       names[test], serial, n, elapsed, full, part, err, after.hz,
	       bytes, (full + part) / elapsed, 8e-6 * bytes / elapsed,
	       dt[(95LL * n + 99) / 100 - 1] * 1000,
	       dt[(99LL * n + 99) / 100 - 1] * 1000, low_n / slow,
	       dt[n - 1] * 1000, 100 * cpu / elapsed, prod * 1000 / n,
	       (after.copy - before.copy) * scale,
	       (after.pixels - before.pixels) * scale,
	       (after.total - before.total) * scale);
	MUST(!drmModeSetCrtc(fd, crtc, 0, 0, 0, NULL, 0, NULL));
	if (test == GPU) {
		gbm_surface_release_buffer(window, front);
		glDeleteProgram(program);
		eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE,
			       EGL_NO_CONTEXT);
		eglDestroySurface(display, surface);
		eglDestroyContext(display, ctx);
		eglTerminate(display);
		gbm_surface_destroy(window);
		gbm_device_destroy(gbm);
	} else
		for (int i = 0; i < 3; i++)
			destroy(buf + i);
	drmModeFreeConnector(conn);
	drmModeFreeResources(res);
	close(fd);
	free(dt);
	if (err || bytes != (U)n * (test == PATCH ? 8192 : 307200))
		return 3;
	if (test == PATCH)
		return part != (U)n || full ? 3 : 0;
	return full != (U)n || part ? 3 : 0;
}
