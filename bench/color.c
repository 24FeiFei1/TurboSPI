// SPDX-License-Identifier: GPL-2.0-only
// Compare encoded RGB565 levels with four full-range, floating-point ramps.
#include <math.h>
#include <string.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include "scene.h"

enum { W = 480, H = 320 };
#include "offscreen.h"

static uint16_t pixels[W * H];

static double component(unsigned pixel, int channel)
{
	const int shifts[] = { 11, 5, 0 };
	unsigned max = channel == 1 ? 63 : 31;
	return (double)((pixel >> shifts[channel]) & max) / max;
}

static void compare(enum quantizer mode)
{
	gpu_init(mode, 1, GL_RGB565);
	glUniform1ui(uniform_id, marker(1));
	glDrawArrays(GL_TRIANGLES, 0, 3);
	glReadPixels(0, 0, W, H, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, pixels);
	MUST(glGetError() == GL_NO_ERROR);
	for (int band = 0; band < 4; band++) {
		double individual = 0, tile = 0, worst = 0;
		int count = 0;
		for (int y = band * 80; y < (band + 1) * 80; y += 4)
			for (int x = 0; x < W; x += 4)
				for (int ch = 0; ch < 3; ch++) {
					if (band != 3 && band != ch)
						continue;
					double error = 0;
					for (int j = 0; j < 4; j++)
						for (int i = 0; i < 4; i++) {
							double diff =
								255 *
								(component(
									 pixels[(y +
										 j) * W +
										x +
										i],
									 ch) -
								 (x + i) /
									 (W -
									  1.0));
							individual +=
								fabs(diff);
							error += diff;
						}
					tile += fabs(error / 16);
					worst = fmax(worst, fabs(error / 16));
					count++;
				}
		printf("mode=%s ramp=%s pixel_mae=%.6f tile4_mae=%.6f tile4_max=%.6f\n",
		       mode == BAYER ? "bayer" : "nearest",
		       ((const char *[]){ "red", "green", "blue",
					  "gray" })[band],
		       individual / (16 * count), tile / count, worst);
	}
	gpu_close();
}

int main(void)
{
	compare(NEAREST);
	compare(BAYER);
	return 0;
}
