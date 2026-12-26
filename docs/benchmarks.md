# Measurement protocol

## What the counters mean

The test renders at 480 × 320. Each pixel occupies two bytes on the wire. A full payload contains 307,200 bytes. The original GPU shader encodes a 24-bit sequence number across the first and last 16 rows. A frame becomes eligible for the host count once the driver receives a successful SPI completion with the expected byte count. Distinct IDs originate at the renderer. There is no readback or checksum from the LCD.

`bench/flip` excludes the initial modeset, waits for KMS events and cross-checks the number and size of updates with driver counters. The outer profile includes setup and teardown, so its 1,201 full updates include one initial frame. Kernel flush time includes copying, window commands and pixel transfer. A host interval measures the elapsed time between observations in userspace. These durations overlap.

The [recorded run](../results/long-sample.txt) produced 1,200 completed transfers in 30.027130 seconds. The pixel transaction averaged 24.6309 ms, staging averaged 0.2567 ms and the entire driver flush averaged 24.9141 ms. The slowest 1% is the reciprocal of the mean of the longest 12 intervals. Outliers remain under investigation. The profile includes 1,201 DMA interrupts on the shared RP1 DMA controller. Shared interrupt counts alone cannot prove frame completion.

## Reproduce the workload

Build as described in the [README](../README.md). Save any open work. Direct KMS needs exclusive access to the display. On a Pi with LightDM, run the following from a remote shell as the desktop user.

```sh
sudo systemctl stop lightdm
trap 'sudo systemctl start lightdm' EXIT
./bench/profile.py ./bench/flip gpu 1200
./bench/flip gpu 320 xr24 serial
./bench/flip gpu 320 xr24
./bench/flip gpu 320 rg16
sudo systemctl start lightdm
trap - EXIT
```

Other workloads are `bars`, `noise`, `checker`, `gradient` and `motion`. The separate `patch` test writes a 64 × 64 rectangle. Exclude it from all full-frame claims. CPU time for the benchmark uses the process CPU clock. System CPU load and V3D render queue occupancy in the outer profile cover the entire machine, including background work. A render queue counter does not measure utilization of every GPU unit.

The [baseline](../results/baseline.txt) requires an unclaimed SPI0 bus with `spi0-1cs no_miso`, the original 4,096-byte spidev buffer and the same GPIO mapping. Do not run it with TurboSPI loaded. It uses 75 pixel transfers per frame. Its content and host code differ from the GPU benchmark.

## Observations

| Workload | Result | Boundary |
| --- | --- | --- |
| Random RGB565 | 39.613/s | 180 full SPI transfers |
| Moving checkerboard | 39.956/s | 180 full SPI transfers |
| Color gradient | 39.923/s | 180 full SPI transfers |
| Moving bars | 39.924/s | 180 full SPI transfers |
| kmscube | 39.08 FPS | Application report, V3D on the SPI KMS device |
| OpenGL ES shading | 193 full transfers | Wayland run with a five-second glmark2 scene |
| Vulkan cube | 184 full transfers | Wayland run with a five-second vkmark scene |
| OpenArena | 829 full and 3 partial updates | 24.19 seconds including startup, XWayland, V3D |
| RetroArch | 480 × 320 menu displayed | No emulator core or commercial game tested |

Reusing the address window reduced SPI transactions from 2,173 to 733 in two 360-frame runs including setup. Mean flush fell from 25.0110 to 24.9152 ms. Host throughput in those particular runs fell from 39.917 to 39.632/s. See [before](../results/before-cache.txt) and [after](../results/after-cache.txt). The shorter flush does not guarantee better tail latency.

## Optical verification
\nSee the [five-band CRC test](camera.md) for the experimental optical pattern. The procedure below applies to the original GPU scene.

Use footage captured at a known constant rate of at least 240 samples per second. Keep the panel upright, fill the crop with the lit area, and lock exposure and focus. During one direct GPU run, record both 24-cell ID bands. The leftmost cell is the least significant bit. Use the actual capture rate even if playback is slower.

```sh
python3 bench/optical.py --self-test
python3 bench/optical.py panel.mp4 --fps 240
```

The optional `--crop W H X Y` is applied before normalization. FFmpeg is required. A matched top and bottom ID is evidence for the sampled rows only. Report mixed IDs, ambiguous cells, gaps and duplicates. Rolling shutter can mimic tearing. The decoder has only passed synthetic unit tests. A photodiode and a time-correlated input trigger are needed for input-to-light latency.

## Optional endurance tests

After saving work, `sudo ./scripts/stress.sh 1800` runs a timed test as the repository owner and temporarily stops LightDM. Use an explicit duration in seconds. The runner checks temperature, throttling, SPI faults and counter progress. Inspect `./bench/report.py` and `systemctl status turbospi-stress`. To stop, use `sudo systemctl stop turbospi-stress` and ensure LightDM is running. No two-hour or 24-hour stability result is claimed.
