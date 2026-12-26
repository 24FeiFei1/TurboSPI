// SPDX-License-Identifier: GPL-2.0-only
// Offscreen V3D -> DMA -> PIO X -> DMA. No GPIO or display access.
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <piolib.h>

#include "scene.h"

enum { W = 480, H = 320, WORDS = W * H / 2 };
static uint32_t tx[2][W * H * 3 / 4], rx[W * H * 3 / 4];
static uint8_t rgba[W * H][4];
static unsigned depth = 16;
static size_t payload;
static int packed;
static int sparse, sink;
static uint32_t spread[2][1 + WORDS * 8], returned[WORDS * 8];
static double intervals[4096];
static uint16_t pixels[W * H];
#include "offscreen.h"

static double now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + 1e-9 * ts.tv_nsec;
}

static int compare(const void *left, const void *right)
{
	double a = *(const double *)left, b = *(const double *)right;
	return (a > b) - (a < b);
}

static double cpu_seconds(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
	return ts.tv_sec + 1e-9 * ts.tv_nsec;
}

static uint32_t rgb(unsigned i)
{
	const uint8_t *p = rgba[i];

	if (depth == 18)
		return (p[0] >> 2) << 12 | (p[1] >> 2) << 6 | (p[2] >> 2);
	return p[0] << 16 | p[1] << 8 | p[2];
}

// Dense RGB666 crosses word boundaries. Validate an entire stream before timing.
static void pack_rgb(unsigned id)
{
	uint32_t *p = tx[id & 1];
	uint64_t acc = 0;
	unsigned used = 0;

	for (int i = 0; i < W * H; i++) {
		acc = (acc << depth) | rgb(i);
		used += depth;
		if (used >= 32) {
			used -= 32;
			*p++ = acc >> used;
		}
	}
	MUST(!used && p == tx[id & 1] + payload / 4);
	if (!id) {
		for (int i = 0; i < W * H; i++) {
			uint32_t value = 0;
			for (unsigned j = 0; j < depth; j++) {
				unsigned n = i * depth + j;
				value = (value << 1) |
					((tx[0][n / 32] >> (31 - n % 32)) & 1);
			}
			MUST(value == rgb(i));
		}
	}
}

static int render(unsigned id)
{
	const unsigned rows[] = { 10, 80, 160, 240, 310 };
	uint32_t code = marker(id);

	glUniform1ui(uniform_id, code);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	if (depth != 16)
		glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	else
		glReadPixels(0, 0, W, H, GL_RGB, GL_UNSIGNED_SHORT_5_6_5,
			     packed ? (void *)tx[id & 1] : (void *)pixels);
	if (glGetError() != GL_NO_ERROR)
		return -1;
	for (unsigned row = 0; row < 5; row++)
		for (unsigned bit = 0; bit < 32; bit++) {
			unsigned pos = rows[row] * W + 15 * bit + 7;
			if (depth != 16) {
				if (rgb(pos) !=
				    ((code >> bit & 1) ? (1u << depth) - 1 : 0))
					return -1;
				continue;
			}
			uint16_t value = packed ? tx[id & 1][pos / 2] >>
							  (pos & 1 ? 0 : 16) :
						  pixels[pos];
			if (value != ((code >> bit & 1) ? 65535 : 0))
				return -1;
		}
	if (depth != 16)
		pack_rgb(id);
	else if (!packed)
		for (int i = 0; i < WORDS; i++)
			tx[id & 1][i] = (uint32_t)pixels[2 * i] << 16 |
					pixels[2 * i + 1];
	return 0;
}

// Sparse D0/D1 model: 14 positions between bit indices, never mapped to pads.
static void expand(unsigned id)
{
	uint32_t *out = spread[id & 1];
	if (sink)
		*out++ = WORDS * 16 - 1;

	for (int i = 0; i < WORDS; i++) {
		uint32_t word = tx[id & 1][i];

		for (int n = 28; n >= 0; n -= 4) {
			unsigned v = word >> n;
			*out++ = ((v & 8) << 13) | ((v & 4) << 28) |
				 ((v & 2) >> 1) | ((v & 1) << 14);
		}
	}
}

static int prepare(unsigned id)
{
	if (render(id))
		return -1;
	if (sparse)
		expand(id);
	return 0;
}

static int run(PIO p, unsigned bits, int paced, int overlap, int count,
	       FILE *dump)
{
	size_t size = sparse ? sizeof(returned) : payload;
	if (sink)
		size += sizeof(uint32_t);
	uint32_t *reply = sparse ? returned : rx;
	// Split a word MSB first and rebuild it in the input shift register.
	uint16_t code[] = {
		pio_encode_out(pio_x, bits) | pio_encode_delay(paced ? 2 : 0),
		pio_encode_in(pio_x, bits) | pio_encode_delay(paced ? 1 : 0)
	};
	uint16_t drop[] = { pio_encode_out(pio_x, 32),
			    pio_encode_out(pio_null, 16),
			    pio_encode_jmp_x_dec(1),
			    pio_encode_mov(pio_isr, pio_x),
			    pio_encode_push(false, false) };
	pio_program_t prog = { .instructions = code,
			       .length = 2,
			       .origin = -1 };
	pio_sm_config cfg = pio_get_default_sm_config_for_pio(p);
	int sm = pio_claim_unused_sm(p, false);
	int rc = 1;
	uint off;
	double start, elapsed, worst = 0;
	int late = 0;
	if (sink) {
		prog.instructions = drop;
		prog.length = 5;
	}

	if (sm < 0)
		return 1;
	if (!pio_can_add_program(p, &prog))
		goto release;
	off = pio_add_program(p, &prog);
	if (off == PIO_ORIGIN_INVALID)
		goto release;
	if (pio_sm_config_xfer(p, sm, PIO_DIR_TO_SM, size, 1) ||
	    (!sink && pio_sm_config_xfer(p, sm, PIO_DIR_FROM_SM, size, 1))) {
		perror("PIO DMA buffers");
		goto remove;
	}
	sm_config_set_wrap(&cfg, off, off + prog.length - 1);
	sm_config_set_clkdiv(&cfg,
			     bits == 4 && !paced && depth == 16 ? 2.0f : 1.0f);
	sm_config_set_out_shift(&cfg, false, true, 32);
	sm_config_set_in_shift(&cfg, false, true, 32);
	pio_sm_init(p, sm, off, &cfg);
	pio_sm_clear_fifos(p, sm);
	pio_sm_set_enabled(p, sm, true);
	double cpu = cpu_seconds();
	start = now();
	double last = start;
	if (overlap && prepare(1))
		goto stop;
	for (int id = 1; id <= count; id++) {
		uint32_t *block = sparse ? spread[id & 1] : tx[id & 1];

		if (!overlap && prepare(id)) {
			fprintf(stderr, "GPU marker/readback failure at %d\n",
				id);
			goto stop;
		}
		if ((!sink &&
		     pio_sm_xfer_data(p, sm, PIO_DIR_FROM_SM, size, NULL)) ||
		    pio_sm_xfer_data(p, sm, PIO_DIR_TO_SM, size, block)) {
			perror("PIO DMA submit");
			goto stop;
		}
		// The kernel copies TX on submission. Keep this block for verification.
		if (overlap && id < count && prepare(id + 1)) {
			fprintf(stderr, "GPU readback failed\n");
			goto stop;
		}
		if (sink) {
			while (pio_sm_is_rx_fifo_empty(p, sm)) {
				if (now() - last > 0.5)
					goto stop;
				usleep(50);
			}
			if (pio_sm_get(p, sm) != UINT32_MAX)
				goto stop;
		} else if (pio_sm_xfer_data(p, sm, PIO_DIR_FROM_SM, size,
					    reply)) {
			perror("PIO DMA transfer");
			goto stop;
		}
		if (!sink && memcmp(block, reply, size)) {
			fprintf(stderr, "PIO mismatch at %d\n", id);
			goto stop;
		}
		if (dump && fwrite(pixels, sizeof(pixels), 1, dump) != 1)
			goto stop;
		double end = now();
		double dt = end - last;
		last = end;
		intervals[id - 1] = dt;
		if (dt > worst)
			worst = dt;
		late += dt > 1.0 / 60;
	}
	elapsed = now() - start;
	cpu = cpu_seconds() - cpu;
	qsort(intervals, count, sizeof(*intervals), compare);
	printf("sparse=%d gpu_pack=%d p99_ms=%.6f p999_ms=%.6f task_cpu_pct=%.4f\n",
	       sparse, packed, intervals[(99 * count + 99) / 100 - 1] * 1000,
	       intervals[(999 * count + 999) / 1000 - 1] * 1000,
	       cpu * 100 / elapsed);
	printf("PIO_X GPIO=none bits=%u clkdiv=%u extra_cycles=%d overlap=%d blocks=%d bytes_each=%zu elapsed_s=%.6f Mbit_s=%.3f blocks_s=%.3f max_ms=%.3f over_16.667ms=%d verification=%s dump=%d\n",
	       bits, bits == 4 && !paced && depth == 16 ? 2 : 1, paced ? 3 : 0,
	       overlap, count, size, elapsed, payload * 8e-6 * count / elapsed,
	       count / elapsed, worst * 1000, late,
	       sink ? "token_only" : "memcmp_pass", dump != NULL);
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
	int quad = !strcmp(argv[1], "rgb888x4");
	if (quad || !strcmp(argv[1], "rgb888"))
		depth = 24;
	else if (!strcmp(argv[1], "rgb666"))
		depth = 18;
	payload = W * H * depth / 8;
	sink = !strcmp(argv[1], "sparse-tx");
	sparse = sink || !strcmp(argv[1], "sparse");
	int fast = sparse || !strcmp(argv[1], "4x5g");
	int overlap = depth != 16 || fast || !strcmp(argv[1], "4x5p");
	int paced = (depth == 16 && overlap && !sparse) ||
		    !strcmp(argv[1], "4x5");
	if ((depth == 16 && !sparse && !paced &&
	     (strlen(argv[1]) != 1 || !strchr("124", argv[1][0]))) ||
	    (overlap && argc == 4))
		return 2;
	count = strtol(argv[2], &end, 10);
	if (*end || count < 1 || count > 4096)
		return 2;
	if (argc == 4) {
		dump = fopen(argv[3], "wbx");
		MUST(dump);
	}
	gpu_init(NATIVE, 0, depth == 16 ? GL_RGB565 : GL_RGBA8);
	MUST(!render(0));
	if (fast) {
		// Two little-endian RGB565 pixels form one MSB-first PIO word.
		// Validate the shader's lane order against the CPU reference.
		MUST(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__);
		GLint swap = glGetUniformLocation(program, "swapPair");
		MUST(swap >= 0);
		for (int i = 0; i < 8; i++) {
			packed = 0;
			glUniform1i(swap, 0);
			MUST(!render(i));
			memcpy(rx, tx[i & 1], payload);
			packed = 1;
			glUniform1i(swap, 1);
			MUST(!render(i));
			MUST(!memcmp(rx, tx[i & 1], payload));
			if (sparse) {
				expand(i);
				for (int j = 0; j < WORDS; j++) {
					uint32_t word = 0;
					for (int k = 0; k < 16; k++) {
						unsigned pair =
							spread[i & 1]
							      [sink + j * 8 +
							       k / 2] >>
							(k % 2 ? 0 : 16);
						word = (word << 2) |
						       ((pair & 1) << 1) |
						       ((pair >> 14) & 1);
					}
					MUST(word == rx[j]);
				}
			}
		}
	}
	p = pio0;
	MUST(p && !PIO_IS_ERR(p));
	pio_select(p);
	unsigned bits = depth != 16 ? (quad ? 4 : 2) :
				      (sparse ? 16 : argv[1][0] - '0');
	printf("mode=%s payload_bytes=%zu\n", argv[1], payload);
	rc = run(p, bits, paced, overlap, count, dump);
	pio_close(p);
	if (dump && fclose(dump))
		rc = 1;
	gpu_close();
	return rc;
}
