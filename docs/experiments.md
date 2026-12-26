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

Do not repeat high-rate requests on other boards. The recorded sweep used a temporary spidev diagnostic on the verified Pi 5 controller. The distributed baseline keeps the 100 MHz cap. No optical or scope data was collected.

The two-bit sink consumed more than 160 Mbit/s inside RP1. A single data pin would still need a complete 160 MHz clock waveform. A DMA buffer alone cannot create the missing clock edges.

## Next hardware gate

An alternate solution needs documented LCD pins and clock limits, a receiver mode with sufficient bandwidth, and a host capable of producing the required edges. Verify these before designing an output program. For every candidate, require 60 distinct full-frame IDs per second at native RGB565, plus independent measurements of SCLK and displayed IDs. Do not count subframes or repeated IDs.
