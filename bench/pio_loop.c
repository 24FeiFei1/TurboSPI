// SPDX-License-Identifier: GPL-2.0-only
// Offscreen V3D -> DMA -> PIO X -> DMA. No GPIO or display access.
#include <string.h>
#include <time.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <piolib.h>

#include "scene.h"

enum { W = 480, H = 320, WORDS = W * H / 2 };
static uint32_t tx[2][WORDS], rx[WORDS];
static uint16_t pixels[W * H];
static EGLDisplay display;
static EGLContext ctx;
static GLuint fb, rb;

static double now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + 1e-9 * ts.tv_nsec;
}

static void gpu_init(void)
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
	printf("renderer=%s format=RGB565\n", renderer);
	glGenFramebuffers(1, &fb);
	glBindFramebuffer(GL_FRAMEBUFFER, fb);
	glGenRenderbuffers(1, &rb);
	glBindRenderbuffer(GL_RENDERBUFFER, rb);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_RGB565, W, H);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
				  GL_RENDERBUFFER, rb);
	MUST(glCheckFramebufferStatus(GL_FRAMEBUFFER) ==
	     GL_FRAMEBUFFER_COMPLETE);
	glViewport(0, 0, W, H);
	scene_init(1);
}

static int render(unsigned id)
{
	const unsigned rows[] = { 10, 80, 160, 240, 310 };
	uint32_t code = marker(id);

	glUniform1ui(uniform_id, code);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	glReadPixels(0, 0, W, H, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, pixels);
	if (glGetError() != GL_NO_ERROR)
		return -1;
	for (unsigned row = 0; row < 5; row++)
		for (unsigned bit = 0; bit < 32; bit++) {
			unsigned pos = rows[row] * W + 15 * bit + 7;
			if (pixels[pos] != ((code >> bit & 1) ? 65535 : 0))
				return -1;
		}
	for (int i = 0; i < WORDS; i++)
		tx[id & 1][i] = (uint32_t)pixels[2 * i] << 16 |
				pixels[2 * i + 1];
	return 0;
}

static int run(PIO p, unsigned bits, int paced, int overlap, int count,
	       FILE *dump)
{
	// Split a word MSB first and rebuild it in the input shift register.
	uint16_t code[] = {
		pio_encode_out(pio_x, bits) | pio_encode_delay(paced ? 2 : 0),
		pio_encode_in(pio_x, bits) | pio_encode_delay(paced ? 1 : 0)
	};
	pio_program_t prog = { .instructions = code,
			       .length = 2,
			       .origin = -1 };
	pio_sm_config cfg = pio_get_default_sm_config_for_pio(p);
	int sm = pio_claim_unused_sm(p, false);
	int rc = 1;
	uint off;
	double start, elapsed, worst = 0;
	int late = 0;

	if (sm < 0)
		return 1;
	if (!pio_can_add_program(p, &prog))
		goto release;
	off = pio_add_program(p, &prog);
	if (off == PIO_ORIGIN_INVALID)
		goto release;
	if (pio_sm_config_xfer(p, sm, PIO_DIR_TO_SM, sizeof(rx), 1) ||
	    pio_sm_config_xfer(p, sm, PIO_DIR_FROM_SM, sizeof(rx), 1)) {
		perror("PIO DMA buffers");
		goto remove;
	}
	sm_config_set_wrap(&cfg, off, off + 1);
	sm_config_set_clkdiv(&cfg, bits == 4 && !paced ? 2.0f : 1.0f);
	sm_config_set_out_shift(&cfg, false, true, 32);
	sm_config_set_in_shift(&cfg, false, true, 32);
	pio_sm_init(p, sm, off, &cfg);
	pio_sm_clear_fifos(p, sm);
	pio_sm_set_enabled(p, sm, true);
	start = now();
	double last = start;
	if (overlap && render(1))
		goto stop;
	for (int id = 1; id <= count; id++) {
		uint32_t *block = tx[id & 1];

		if (!overlap && render(id)) {
			fprintf(stderr, "GPU marker/readback failure at %d\n",
				id);
			goto stop;
		}
		if (pio_sm_xfer_data(p, sm, PIO_DIR_FROM_SM, sizeof(rx),
				     NULL) ||
		    pio_sm_xfer_data(p, sm, PIO_DIR_TO_SM, sizeof(rx), block)) {
			perror("PIO DMA submit");
			goto stop;
		}
		// The kernel copies TX on submission. Keep this block for verification.
		if (overlap && id < count && render(id + 1)) {
			fprintf(stderr, "GPU readback failed\n");
			goto stop;
		}
		if (pio_sm_xfer_data(p, sm, PIO_DIR_FROM_SM, sizeof(rx), rx)) {
			perror("PIO DMA transfer");
			goto stop;
		}
		if (memcmp(block, rx, sizeof(rx))) {
			fprintf(stderr, "PIO mismatch at %d\n", id);
			goto stop;
		}
		if (dump && fwrite(pixels, sizeof(pixels), 1, dump) != 1)
			goto stop;
		double end = now();
		double dt = end - last;
		last = end;
		if (dt > worst)
			worst = dt;
		late += dt > 1.0 / 60;
	}
	elapsed = now() - start;
	printf("PIO_X GPIO=none bits=%u clkdiv=%u extra_cycles=%d overlap=%d blocks=%d bytes_each=%zu elapsed_s=%.6f Mbit_s=%.3f blocks_s=%.3f max_ms=%.3f over_16.667ms=%d mismatches=0 dump=%d\n",
	       bits, bits == 4 && !paced ? 2 : 1, paced ? 3 : 0, overlap, count,
	       sizeof(rx), elapsed, sizeof(rx) * 8e-6 * count / elapsed,
	       count / elapsed, worst * 1000, late, dump != NULL);
	rc = 0;
stop:
	pio_sm_set_enabled(p, sm, false);
	pio_sm_clear_fifos(p, sm);
remove:
	pio_remove_program(p, &prog, off);
release:
	pio_sm_unclaim(p, sm);
	return rc;
}

int main(int argc, char **argv)
{
	FILE *dump = NULL;
	char *end;
	long count;
	PIO p;
	int rc;

	if (argc < 3 || argc > 4)
		return 2;
	int overlap = !strcmp(argv[1], "4x5p");
	int paced = overlap || !strcmp(argv[1], "4x5");
	if ((!paced && (strlen(argv[1]) != 1 || !strchr("124", argv[1][0]))) ||
	    (overlap && argc == 4))
		return 2;
	count = strtol(argv[2], &end, 10);
	if (*end || count < 1 || count > 4096)
		return 2;
	if (argc == 4) {
		dump = fopen(argv[3], "wbx");
		MUST(dump);
	}
	gpu_init();
	MUST(!render(0));
	p = pio0;
	MUST(p && !PIO_IS_ERR(p));
	pio_select(p);
	rc = run(p, argv[1][0] - '0', paced, overlap, count, dump);
	pio_close(p);
	if (dump && fclose(dump))
		rc = 1;
	glDeleteProgram(program);
	glDeleteRenderbuffers(1, &rb);
	glDeleteFramebuffers(1, &fb);
	eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	eglDestroyContext(display, ctx);
	eglTerminate(display);
	return rc;
}
