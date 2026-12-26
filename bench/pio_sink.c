// SPDX-License-Identifier: GPL-2.0-only
// RP1 DMA -> real PIO -> NULL. No GPIO mux, pin direction or pad writes.
// Two instructions per simulated SCLK period. No physical SPI output.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <time.h>
#include <piolib.h>
enum { BYTES = 480 * 320 * 2 };
static uint32_t packet[1 + BYTES / 4];
static double now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + 1e-9 * t.tv_nsec;
}
int main(int argc, char **argv)
{
	int lanes = argc > 1 ? atoi(argv[1]) : 1;
	int n = argc > 2 ? atoi(argv[2]) : 48;
	int chunk = argc > 3 ? atoi(argv[3]) : 32768;
	if ((lanes != 1 && lanes != 2) || n < 1 || n > 1000 ||
	    (chunk != 4096 && chunk != 32768 && chunk != BYTES + 4))
		return 2;
	// Autopull supplies a counter followed by exactly one RGB565-sized block.
	// The second instruction is the clock high phase. A FIFO token after the
	// final iteration prevents counting DMA enqueue as completion.
	PIO p = pio0;
	if (!p || PIO_IS_ERR(p))
		return 3;
	pio_select(p);
	uint16_t code[] = { pio_encode_out(pio_x, 32),
			    pio_encode_out(pio_null, lanes),
			    pio_encode_jmp_x_dec(1),
			    pio_encode_mov(pio_isr, pio_x),
			    pio_encode_push(false, false) };
	pio_program_t prog = { .instructions = code,
			       .length = 5,
			       .origin = -1 };
	int sm = pio_claim_unused_sm(p, false);
	if (sm < 0 || !pio_can_add_program(p, &prog)) {
		pio_close(p);
		return 4;
	}
	uint off = pio_add_program(p, &prog);
	if (off == PIO_ORIGIN_INVALID) {
		pio_close(p);
		return 5;
	}
	int rc = 1;
	if (pio_sm_config_xfer(p, sm, PIO_DIR_TO_SM, chunk,
			       chunk > 32768 ? 1 : 4)) {
		perror("DMA buffers");
		goto done;
	}
	pio_sm_config cfg = pio_get_default_sm_config_for_pio(p);
	sm_config_set_wrap(&cfg, off, off + 4);
	sm_config_set_clkdiv(&cfg, 1.0f);
	sm_config_set_out_shift(&cfg, false, true, 32);
	pio_sm_init(p, sm, off, &cfg);
	pio_sm_clear_fifos(p, sm);
	packet[0] = BYTES * 8 / lanes - 1;
	for (int i = 1; i <= BYTES / 4; i++)
		packet[i] = i * 2654435761u;
	pio_sm_set_enabled(p, sm, true);
	double start = now();
	for (int i = 0; i < n; i++) {
		packet[1] = i;
		if (pio_sm_xfer_data(p, sm, PIO_DIR_TO_SM, sizeof(packet),
				     packet)) {
			perror("DMA send");
			goto done;
		}
		double deadline = now() + 0.5;
		while (pio_sm_is_rx_fifo_empty(p, sm)) {
			if (now() > deadline) {
				fprintf(stderr, "No PIO acknowledgement\n");
				goto done;
			}
			usleep(100);
		}
		uint32_t token = pio_sm_get(p, sm);
		if (token != UINT32_MAX) {
			fprintf(stderr, "bad token %08x\n", token);
			goto done;
		}
	}
	double elapsed = now() - start;
	printf("PIO_NULL GPIO=none sm=%d bits_per_two_cycles=%d chunk=%d blocks=%d elapsed_s=%.6f Mbit_s=%.3f ms_per_block=%.3f\n",
	       sm, lanes, chunk, n, elapsed, BYTES * 8e-6 * n / elapsed,
	       elapsed * 1e3 / n);
	rc = 0;
done:
	pio_sm_set_enabled(p, sm, false);
	pio_sm_clear_fifos(p, sm);
	pio_remove_program(p, &prog, off);
	pio_sm_unclaim(p, sm);
	pio_close(p);
	return rc;
}
