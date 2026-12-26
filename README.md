# TurboSPI

> Experimental branch · [Clock and PIO evidence](docs/experiments.md) · [Camera test](docs/camera.md) · [Main branch](https://github.com/24FeiFei1/TurboSPI/tree/main)

An experimental Linux DRM/KMS driver for a 480 × 320 SPI display on Raspberry Pi 5. It registers a native display connector, accepts frames from the desktop or a direct KMS application, and sends RGB565 pixels through RP1 SPI0. Both HDMI ports were disconnected during testing.

**v0.1.0-alpha · 39.964 completed full frames/s · 60 FPS target open**

The [1,200-frame run](results/long-sample.txt) transferred 368,640,000 pixel bytes in 30.027 seconds with zero reported SPI errors. Each rendered frame carried a different sequence number. The counters stop at the SPI controller. Physical refresh, tearing and input-to-light latency still need external measurement.

[Setup](#installation) · [Measurements](#measured-performance) · [Clock limits](#the-60-fps-target) · [Recovery](#recovery-and-removal) · [Roadmap](#roadmap)

![V3D renders a GBM buffer. DRM passes it to TurboSPI, which stages RGB565 pixels for RP1 DMA and the LCD.](assets/graphics/pipeline.svg)

## Hardware and software

| Component | Tested configuration |
| --- | --- |
| Board | Raspberry Pi 5 Model B Rev 1.1, 8 GB, stock 2.4 GHz CPU limit |
| Operating system | 64-bit Debian Trixie with Raspberry Pi kernel `6.18.65+rpt-rpi-2712` |
| Display | One Display-G board with MHS35-compatible 16-bit command framing, 480 × 320 landscape |
| Graphics | Mesa 26.2.8, V3D 7.1.10.2, OpenGL ES 3.1, GBM/EGL, V3DV |
| Desktop | labwc on Wayland, XWayland applications, no HDMI sink |
| SPI0 | CE0 on GPIO8, MOSI on GPIO10, SCLK on GPIO11, D/C on GPIO24, active-low reset on GPIO25 |

Only the tested wiring and display protocol are known to work. [Board inspection](docs/display-g.md) identifies a GOWIN GW1NZ-LV1QN48C6/I5 FPGA and XPT2046 touch controller. The LCD controller, FPGA firmware and rated input clock remain unverified. A similar product name does not establish compatibility. The overlay reserves SPI0 and disables both spidev nodes. Touch and backlight control are outside the driver.

## Installation

Use a Pi 5 with matching kernel headers, enabled SSH, systemd, `dtoverlay` and `vcgencmd`. Verify the wiring with power disconnected. Leave SPI0 disabled in the boot configuration and remove conflicting overlays before using this driver. Back up the boot volume and verify SSH access first. The installer leaves firmware, kernel images and boot configuration files unchanged.

```sh
git clone --branch v0.1.0-alpha https://github.com/24FeiFei1/TurboSPI.git
cd TurboSPI
sudo apt-get update
sudo apt-get install build-essential device-tree-compiler pkg-config \
  "linux-headers-$(uname -r)" libdrm-dev libgbm-dev libegl-dev libgles-dev
make -j4
sudo ./scripts/install.sh
```

The first installation requests **20 MHz**. Save work and reboot. A systemd timer starts the module and runtime overlay about 30 seconds after boot, once SSH is active. Check the device from a second session.

```sh
systemctl status turbospi.timer turbospi.service
cat /sys/bus/spi/devices/spi0.0/metrics
cat /sys/bus/spi/devices/spi0.0/statistics/{errors,timedout}
```

After confirming panel compatibility, use `sudo ./scripts/install.sh 100000000` and reboot to reproduce the tested high-speed configuration. Start lower if the display shows artifacts. A zero error count cannot detect a panel-side sampling error. Rebuild and reinstall after a kernel update.

## Measured performance

![Full-frame transfers measured on SPI0. The 1,200-frame RGB565 run reached 39.964 frames per second.](assets/graphics/measured.svg)

The [spidev baseline](results/baseline.txt) used 75 writes of 4 KiB per frame. TurboSPI submits one 307,200-byte pixel transfer. The [320-frame GPU tests](results/flip.txt) compare the same shader with different buffer formats and scheduling. Direct RGB565 rendering reduced mean staging time from 0.868 ms to 0.233 ms in the pipelined runs.

| Direct KMS, 1,200 frames | Result |
| --- | ---: |
| Full / partial transfers | 1,200 / 0 |
| Pixel throughput | 98.215 Mbit/s |
| P95 / P99 host interval | 24.941 / 24.997 ms |
| Slowest 1% of intervals, reciprocal mean | 29.531 FPS |
| Driver errors / SPI timeouts | 0 / 0 |

![Mean host interval for the baseline, serial and pipelined runs against the 16.67 ms budget.](assets/graphics/interval.svg)

![Driver and application timings for the 1,200-frame run.](assets/graphics/timing.svg)

The display path includes one staging copy. DMA handles the large SPI transfer. Rendering overlaps the previous transfer through KMS page flips. The driver waits for SPI completion before reusing its buffer. See [measurement methods and limitations](docs/benchmarks.md) for the counter boundaries and the observed long-tail stalls.

## Experimental measurements

![V3D gray ramp errors and Wayland update intervals](assets/graphics/dither.svg)

[Spatial dithering](docs/color.md) reduced the error of 4 × 4 area averages while increasing individual pixel error. The opt-in shader uses the same 307,200-byte RGB565 payload. The [camera recording](docs/camera.md#handheld-recording-of-the-100-mhz-path) yielded 759 distinct IDs on at least one band. No camera sample showed five valid matching bands. A calibrated full-frame optical rate remains open.

![Display-G header and probable signal paths](assets/graphics/board.svg)

The [PCB inspection](docs/display-g.md#complete-pcb-photograph) shows a 26-position socket and 40 flex contacts. The [GPU packing test](docs/experiments.md#packing-two-pixels-per-pio-word-on-v3d) returned 1,500 correct blocks through RP1 PIO. It drove no display pins.

The [alternate receiver study](docs/lanes.md) compares the supplied MHS pinout, nonadjacent GPIO10/GPIO24 packing, single-lane DDR and dense RGB666/RGB888 transfers. Its [simulated receiver](sim/receiver.v) has no hardware pin assignments. Dithering is off by default.

[Grouped DMA and placement results](docs/groups.md) cover GPU packing, controlled FIFO stalls and six receiver configurations. These experiments stop before the display connector.

## The 60 FPS target

At 480 × 320 × 16 bits, 60 full frames require **147.456 Mbit/s** before commands and idle time. A 100 MHz single-data-line link takes at least 24.576 ms per frame. The target allows 16.667 ms.

![Theoretical payload limits at 100, 125, 150, 160 and 180 MHz. Only 100 MHz was attainable on the tested Pi.](assets/graphics/ceiling.svg)

The tested RP1 clock tree supplies 200 MHz to SPI0. The smallest divider is two. Requests for 125, 160 and 180 MHz all left BAUDR at two. No external probe was available to measure SCLK. The [clock investigation](docs/clocks.md) explains the source, divider and alternative paths. Diagnostic tools live on [experimental/60hz](https://github.com/24FeiFei1/TurboSPI/tree/experimental/60hz).

## Architecture

![fbcp-ili9341 captures a display snapshot. TurboSPI consumes a DRM plane through a kernel driver.](assets/graphics/architecture.svg)

The [fbcp-ili9341 comparison](https://github.com/juj/fbcp-ili9341) describes its source architecture. No comparative fbcp performance was measured. TurboSPI uses the Linux DRM and SPI subsystems and leaves RP1 clocks and voltages unchanged.

```mermaid
flowchart TD
    G["V3D · GBM / EGL"] --> K["DRM atomic commit"]
    W["Wayland compositor"] --> K
    K --> F{"Plane format"}
    F -->|RGB565| C["Copy to staging buffer"]
    F -->|XRGB8888| X["Convert to RGB565"]
    C --> S["Linux SPI · RP1 DMA"]
    X --> S
    S --> L["LCD module"]
    S -->|Successful transfer| M["Driver counters"]
    classDef gpu fill:#342051,stroke:#b78cff,color:#ffffff
    classDef bus fill:#231d35,stroke:#9982cd,color:#ffffff
    class G,K,F,W gpu
    class C,X,S,L,M bus
```

## Recovery and removal

If the display fails, connect by SSH and disable activation for the next boot.

```sh
sudo systemctl disable --now turbospi.timer
```

Reboot after saving work. The runtime overlay disappears on reboot. To detach immediately, close display clients first, then run `sudo ./scripts/rollback.sh`. Never force a busy module to unload. If another overlay sits above TurboSPI, reboot with the timer disabled.

To remove the installed module, overlay and service files, run `sudo ./scripts/uninstall.sh` from the repository. [Recovery details](docs/recovery.md) cover the startup marker and known device-tree warnings.

## Roadmap

- Capture SCLK, chip select and optical frame IDs on the same test run.
- Verify the bridge part number, supported input modes and scan timing on each panel revision.
- Investigate host stalls and test fault recovery under repeated modesets.
- Evaluate a documented higher-bandwidth transport for 60 complete, distinct frames per second. Partial updates and frame repetition do not count.

## License

[GPL-2.0-only](LICENSE). See [upstream notices](NOTICE.md), [contributing](CONTRIBUTING.md) and [security reporting](SECURITY.md).
