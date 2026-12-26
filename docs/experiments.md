# Transport experiments

This branch leaves the production display path and its clock limit unchanged. See the [clock analysis](clocks.md) for the electrical constraints.

| Evidence | Result |
| --- | --- |
| [Clock tree and read-only register snapshot](../results/live-clocks.txt) | 50 MHz reference, 1 GHz PLL output, 200 MHz system clock, SPI divider 2 |
| [Linux clock provider query](../results/clk-round-rate.txt) | 300, 320 and 360 MHz all rejected with -EINVAL |
| [SPI request sweep](../results/spidev-requests.txt) | Requests from 100 through 180 MHz all selected the same divider |
| [PIO DMA sink](../results/pio-dma.txt) | 99.353 Mbit/s for one bit every two cycles, 195.762 Mbit/s for two bits every two cycles |
| [Clock model](../results/clock-model.txt) | A 160 MHz single-lane link would have a 65.10 FPS payload ceiling |

## Reproducing the PIO measurement

Use the Raspberry Pi `libpio-dev` package and a kernel exposing `/dev/pio0`. The calling user needs access to the gpio group. Leave at least one state machine and one DMA channel available.

```sh
make bench/pio_sink
timeout -k 2 9 ./bench/pio_sink 1 60 307204
timeout -k 2 9 ./bench/pio_sink 2 60 307204
python3 bench/limits.py
```

Each packet begins with a four-byte loop count followed by 307,200 data bytes. The program uses the official [PIO library](https://github.com/raspberrypi/utils/tree/c766eb31efe79da8ad9043ca058351f3811f0382/piolib) and [kernel DMA interface](https://github.com/raspberrypi/linux/blob/rpi-6.18.y/drivers/misc/rp1-pio.c). It shifts the selected number of bits to NULL, decrements a counter, and returns a token via RX FIFO. The test does not route pins, clock the panel or reconfigure the desktop. The two-bit mode isolates feed capacity. It cannot establish a two-lane interface on the LCD.

## Kernel clock query

Review `bench/clock_query/turbospi_clock_query.c` before loading it. Like any external module, it runs in kernel context. It only calls the clock provider's get and round operations. It does not request a clock change, remap registers, or drive pins.

```sh
make clock-query
sudo insmod bench/clock_query/turbospi_clock_query.ko
sudo rmmod turbospi_clock_query
sudo dmesg | grep TurboSPI-query
```

Do not repeat high-rate requests on other boards. The recorded sweep used a temporary spidev diagnostic on the verified Pi 5 controller. The distributed baseline keeps the 100 MHz cap. No optical or scope data was collected during that sweep.

The two-bit sink consumed more than 160 Mbit/s inside RP1. A single data pin would still need a complete 160 MHz clock waveform. A DMA buffer alone cannot create the missing clock edges.

## Next hardware gate

An alternate solution needs documented LCD pins and clock limits, a receiver mode with sufficient bandwidth, and a host capable of producing the required edges. Verify these before designing an output program. For every candidate, require 60 distinct full-frame IDs per second at native RGB565, plus independent measurements of SCLK and displayed IDs. Do not count subframes or repeated IDs.

## V3D and PIO loopback

The [receiver inspection](display-g.md) identifies U1 and separates chip features from verified board features. The following experiment uses offscreen V3D, CPU readback and packing, two DMA directions and one RP1 state machine. It does not use KMS scanout, SPI pins or a panel.

```sh
make bench/pio_loop
for mode in 1 2 4 4x5 4x5p; do
    timeout -k 2 32 ./bench/pio_loop "$mode" 600 || exit 1
done
```

Use the same Pi and libpio prerequisites as the sink, with two free DMA channels and a kernel supporting prequeued RX. The [loop](../bench/pio_loop.c) draws the [five-band scene](camera.md) into a native RGB565 renderbuffer. It verifies all marker centers for each ID, then packs two pixels per 32-bit word in display order. PIO shifts bits through X with OUT and IN instructions, most significant group first. The CPU checks every returned byte against the packed source. A readback failure or any mismatch aborts the run. Each row below covers 600 unique 307,200-byte blocks. A warm-up render of ID zero is excluded.

| Mode | Internal grouping | Verified payload, Mbit/s | Blocks/s | Worst interval, ms | Intervals over 1/60 s |
| --- | --- | ---: | ---: | ---: | ---: |
| 1 | 1 bit per 2 system cycles | 95.084 | 38.690 | 25.947 | 600 |
| 2 | 2 bits per 2 cycles | 180.773 | 73.557 | 14.060 | 0 |
| 4 | 4 bits per 4 cycles | 183.073 | 74.492 | 13.994 | 0 |
| 4x5 | 4 bits per 5 cycles | 147.823 | 60.149 | 16.738 | 6 |
| 4x5p | 4 bits per 5 cycles, render ahead | 156.038 | 63.492 | 16.890 | 1 |

[Raw measurements](../results/pio-loop.txt) include rendering, packing, RX submission, TX, RX completion and comparison. The nominal 160 Mbit/s modes use three extra delay cycles across two instructions at 200 MHz. In `4x5p` the next frame is rendered after TX submission and before waiting for RX. The first interval includes pipeline startup. No mismatches occurred. One interval still exceeded the budget in the pipelined run.

Groups correspond to internal shifts only. There is no output clock, and the test does not include a hardware receiver, setup and hold, downstream pixel writes or scanout. Do not compare these figures directly with physical frame rates. For camera preparation see [the optical procedure](camera.md).

## Packing two pixels per PIO word on V3D

In mode `4x5g` the shader exchanges adjacent x coordinates before drawing into an offscreen RGB565 buffer. This puts the first pixel into the high half of each little-endian 32-bit word. Readback goes directly into alternating TX arrays. The normal CPU packing pass is skipped. The program compares eight complete warm-up frames against CPU packing before claiming PIO. Rendering overlaps the previous DMA transaction. All returned data is still compared byte for byte.

```sh
make bench/pio_loop
timeout -k 2 40 ./bench/pio_loop 4x5p 1500
timeout -k 2 40 ./bench/pio_loop 4x5g 1500
```

[Results](../results/pio-pack.txt) include the first interval and exclude warm-up. Both modes use a nominal internal rate of 160 Mbit/s with no pin output.

| Packing | Blocks/s | P99 ms | P99.9 ms | Max ms | Over 1/60 s | Process CPU |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| CPU | 63.494 | 15.795 | 16.040 | 16.784 | 1 | 5.540% |
| V3D | 63.565 | 15.829 | 15.945 | 16.641 | 0 | 5.048% |

These are isolated short runs. GPU packing removes a CPU pass but retains GPU readback, kernel DMA buffer copies and RX verification. The 16.641 ms maximum leaves only about 26 µs before the budget. None of these numbers includes a physical LCD. The active SPI driver still requires staging for potentially imported DRM buffers, format conversion and DMA mapping. No unsafe direct DMA mapping or early completion was introduced.
