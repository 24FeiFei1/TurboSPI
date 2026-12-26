# Source and licensing notes

TurboSPI is distributed under GPL-2.0-only. See [LICENSE](LICENSE).

The DRM driver structure follows [Linux tiny/ili9486.c](https://github.com/raspberrypi/linux/blob/rpi-6.18.y/drivers/gpu/drm/tiny/ili9486.c), copyright 2020 Kamlesh Gurudasani, originally GPL-2.0-or-later. This project uses the GPL version 2 option. The module calls [Linux DRM MIPI DBI helpers](https://github.com/raspberrypi/linux/blob/rpi-6.18.y/drivers/gpu/drm/drm_mipi_dbi.c) by Noralf Trønnes and contributors.

The [MHS35 installer](https://github.com/goodtft/LCD-show/blob/master/MHS35-show) and its device tree were examined for wiring and bus format. No vendor script, opaque initialization table or precompiled overlay is distributed. [fbcp-ili9341](https://github.com/juj/fbcp-ili9341) and [Ghee](https://github.com/holofermes/ghee) were references for architecture and optimization. Neither project's code is included.

Linux, Mesa, libdrm, Raspberry Pi utilities and benchmark applications remain separate system dependencies. No firmware, commercial game content, fonts or third-party images are bundled.
