// SPDX-License-Identifier: GPL-2.0-only
// Pi 5, SPI0.0, GPIO24 D/C, GPIO25 reset. Use before loading TurboSPI.
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdint.h>
#include <sys/ioctl.h>
#include <linux/gpio.h>
#include <linux/spi/spidev.h>
#include <time.h>
static int spi, gpio;
static uint16_t frame[320 * 480];
static void check(int rc, const char *what)
{
	if (rc < 0) {
		perror(what);
		exit(1);
	}
}
static void pins(int v)
{
	struct gpio_v2_line_values val = { .bits = v, .mask = 3 };
	check(ioctl(gpio, GPIO_V2_LINE_SET_VALUES_IOCTL, &val), "pins");
}
static void send16(uint16_t *p, int n, unsigned hz)
{
	struct spi_ioc_transfer t = { .tx_buf = (uintptr_t)p,
				      .len = 2 * n,
				      .speed_hz = hz,
				      .bits_per_word = 16 };
	int r = ioctl(spi, SPI_IOC_MESSAGE(1), &t);
	check(r, "SPI");
	if (r != 2 * n)
		exit(2);
}
static void reg16(uint16_t cmd, uint16_t *data, int count)
{
	pins(2);
	send16(&cmd, 1, 8000000);
	pins(3);
	if (count)
		send16(data, count, 8000000);
}
static double now(clockid_t id)
{
	struct timespec ts;
	clock_gettime(id, &ts);
	return ts.tv_sec + ts.tv_nsec * 1e-9;
}
int main(int argc, char **argv)
{
	int mhz = argc == 3 ? atoi(argv[1]) : 0,
	    n = argc == 3 ? atoi(argv[2]) : 0;
	if (mhz < 10 || mhz > 100 || n < 1 || n > 3000)
		return 2;
	spi = open("/dev/spidev0.0", O_RDWR);
	check(spi, "spi");
	int chip = open("/dev/gpiochip0", O_RDWR);
	check(chip, "gpiochip");
	struct gpio_v2_line_request req = { .offsets = { 24, 25 },
					    .consumer = "TurboSPI",
					    .num_lines = 2,
					    .config.flags =
						    GPIO_V2_LINE_FLAG_OUTPUT };
	check(ioctl(chip, GPIO_V2_GET_LINE_IOCTL, &req), "lines");
	gpio = req.fd;
	pins(0);
	usleep(20000);
	pins(2);
	usleep(150000);
	reg16(0x11, NULL, 0);
	usleep(150000);
	reg16(0x3a, (uint16_t[]){ 0x55 }, 1);
	reg16(0x36, (uint16_t[]){ 0x28 }, 1);
	reg16(0x29, NULL, 0);
	usleep(20000);
	const uint16_t bars[] = { 0xf800, 0x07e0, 0x001f, 0xffff, 0, 0xffe0 };
	for (int i = 0; i < 320 * 480; i++)
		frame[i] = bars[(i % 480) / 80];
	double start = now(CLOCK_MONOTONIC),
	       cpu = now(CLOCK_PROCESS_CPUTIME_ID);
	for (int f = 0; f < n; f++) {
		for (int y = 280; y < 320; y++)
			for (int x = 0; x < 480; x++)
				frame[y * 480 + x] = (x / 10 == f % 48 ||
						      ((f >> (x / 40)) & 1)) ?
							     0xffff :
							     0;
		frame[0] = f;
		reg16(0x2a, (uint16_t[]){ 0, 0, 1, 223 }, 4);
		reg16(0x2b, (uint16_t[]){ 0, 0, 1, 63 }, 4);
		reg16(0x2c, NULL, 0);
		for (int i = 0; i < 320 * 480; i += 2048)
			send16(frame + i, 2048, mhz * 1000000);
	}
	double elapsed = now(CLOCK_MONOTONIC) - start;
	printf("spidev requested_MHz=%d chunk=4096 complete=%d seconds=%.6f fps=%.3f task_cpu_pct=%.2f\n",
	       mhz, n, elapsed, n / elapsed,
	       100 * (now(CLOCK_PROCESS_CPUTIME_ID) - cpu) / elapsed);
}
