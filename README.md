# TurboSPI

A Linux DRM/KMS driver for a 480 × 320 SPI display on Raspberry Pi 5. It registers a native display connector, accepts frames from the desktop or a direct KMS application, and sends RGB565 pixels through RP1 SPI0. Both HDMI ports were disconnected during testing.

**v0.2.0 · Early KMS and console support**

**v0.1.0 baseline · 39.964 full RGB565 transfers/s at 100 MHz**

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

Only the tested wiring and display protocol are known to work. The LCD controller and the safe input clock of other revisions are unverified. A similar product name does not establish compatibility. The overlay reserves SPI0 and disables both spidev nodes. Touch and backlight control are outside the driver.

## Installation

Run this in an interactive terminal on the Pi as a regular user with sudo access. The default profile requests **100 MHz** on the tested Display-G. Verify the pinout above with power disconnected. A similar 3.5-inch screen may use a different protocol.

```sh
curl -fsSL https://github.com/24FeiFei1/TurboSPI/releases/download/v0.2.0/install.sh | bash
```

- Use Raspberry Pi OS 64-bit Trixie on Pi 5 Model B with VC4 KMS, V3D, systemd, curl and SSH enabled and running. The installer accepts the Pi 2712 kernel series `6.18.y+rpt-rpi-2712`. The tested build is listed above.
- Leave SPI0 disabled and its pins free for a new installation. The installer checks the host, driver bindings and GPIO usage. The socket has no verified LCD identification channel. Type `MHS35` only after confirming the wiring and 16-bit command protocol. A healthy existing TurboSPI device is recognized automatically.
- The bootstrap verifies the release archive against its embedded SHA-256 digest. The installer backs up settings, installs missing build tools and matching headers with APT, then compiles the module as the calling user. It aborts on unavailable headers or a conflicting package plan.
- The running display and SSH session stay in place. **Reboot when ready** to activate the release. The service loads the runtime overlay after local filesystems are available and before the display manager starts. Upgrading from v0.1.0 removes the 30-second timer. A desktop requires a configured desktop session. Neither HDMI nor a framebuffer mirror is required.

To try a compatible panel at 20 MHz first, replace the final `bash` with `bash -s -- install 20000000`. Run the original command to stage 100 MHz later. Reinstall after a kernel change. For a source checkout use `bash scripts/install.sh` from the repository root.

```sh
systemctl status turbospi.service
cat /proc/fb
cat /sys/bus/spi/devices/spi0.0/metrics
```

## Boot and console

On one Pi 5 reboot, the kernel registered TurboSPI at 5.056 s. By 5.547 s the controller had completed two full transfers with zero reported SPI errors. The display manager started at 7.177 s. These are Linux monotonic timestamps. They exclude bootloader time and do not measure the first visible pixel.

The RGB565 framebuffer console stays available when the desktop releases DRM master. Switching between tty7 and tty2 was tested on the same display. The panel stays initialized across normal modesets. An explicit display disable clears the image for privacy. Shutdown and removal still turn the panel off. This driver cannot draw during firmware startup or override a desktop lock, blanking policy or power loss.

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

Remove from any directory, even without network access.

```sh
sudo /usr/local/sbin/turbospi-uninstall
```

Removal disables future starts and removes installed TurboSPI files. Save work and reboot when ready. The active display stays attached until shutdown. The next boot uses the original display configuration because the installer leaves firmware and desktop settings untouched. Private backups and APT dependencies are retained. The GitHub installer also accepts `bash -s -- uninstall` in place of `bash`.

A failed deployment restores the previous files and boot settings. A failed startup disarms the service for the next boot. See [recovery](docs/recovery.md) for backup locations, startup checks and limitations.

## Roadmap

- Capture SCLK, chip select and optical frame IDs on the same test run.
- Verify the bridge part number, supported input modes and scan timing on each panel revision.
- Investigate host stalls and test fault recovery under repeated modesets.
- Evaluate a documented higher-bandwidth transport for 60 complete, distinct frames per second. Partial updates and frame repetition do not count.

## License

[GPL-2.0-only](LICENSE). See [upstream notices](NOTICE.md), [contributing](CONTRIBUTING.md) and [security reporting](SECURITY.md).
