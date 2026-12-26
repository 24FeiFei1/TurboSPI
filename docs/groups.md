# Grouped DMA and receiver placement

The display still uses the released single-data-rate SPI protocol. All experiments on this page used offscreen V3D rendering and internal RP1 transfers or software models. No GPIO directions, muxes, hardware clocks, FPGA configuration or display settings changed.

## Measured on Raspberry Pi 5

Each run covered 1,200 different 480 × 320 frames. The [V3D packing pass](../bench/group.h) reads RGBA8 texels and writes one DMA word per output texel. The RGB565 and RGB666 paths take the high bits of each component. RGB888 preserves all three bytes. Dithering stays off. A CPU reference checks every pixel of four warm-up frames and the zero-filled end of the payload. Five bands of sequence markers are checked in the GPU output on each measured frame.

The [DMA loop](../bench/pio_loop.c) prepares the next frame in a second buffer while the prior transfer runs. It reads packed bytes back into the existing staging buffers. There is no extra CPU packing pass. GL readback, kernel staging, DMA and validation still cost time. The first render is measured separately before starting the transfer clock. The interval files record the one-based block index and completion interval in milliseconds. Nearest-rank percentiles include all transfers. CPU is process CPU time as a percentage of one core. Sub-millisecond differences should be interpreted in light of system load and short sample duration.

| Mode and raw intervals | TX bytes | Blocks/s | P99 ms | P99.9 ms | Max ms | Above 1/60 s | CPU % |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| [window565](../results/window565.csv) | 351,088 | 72.028 | 14.170 | 14.264 | 14.450 | 0 | 7.58 |
| [window666](../results/window666.csv) | 394,972 | 64.034 | 15.862 | 15.998 | 15.998 | 0 | 7.69 |
| [window888](../results/window888.csv) | 526,632 | 48.278 | 20.948 | 21.043 | 21.053 | 1200 | 6.75 |
| [burst888](../results/burst888.csv) | 460,800 | 71.632 | 14.156 | 14.253 | 14.323 | 0 | 8.81 |
| [gap888](../results/gap888.csv) | 614,400 | 53.639 | 18.860 | 18.973 | 18.978 | 1200 | 8.80 |
| [three888](../results/three888.csv) | 491,520 | 60.458 | 16.753 | 16.896 | 16.931 | 87 | 7.94 |
| [quad888](../results/quad888.csv) | 460,800 | 71.778 | 14.191 | 14.332 | 14.485 | 0 | 8.51 |
| [gapfast888](../results/gapfast888.csv) | 614,400 | 55.980 | 17.998 | 18.206 | 18.214 | 1200 | 9.28 |
| [threefast888](../results/threefast888.csv) | 491,520 | 63.948 | 15.720 | 15.872 | 15.956 | 0 | 8.82 |
| [gaptx888](../results/gaptx888.csv) | 614,404 | 46.856 | 21.493 | 21.500 | 21.505 | 1200 | 10.95 |

Raw summaries cover [window and burst](../results/pio-group.txt), [SDR](../results/pio-sdr.txt), [symbol echo](../results/pio-shift.txt) and [TX only](../results/pio-tx.txt). A 1,200-block run cannot establish long-term stability. Clock edges, receiver timing, panel transfer and visible FPS are outside the measurement.

## Shift schedule and stalls

The [RP1 program](../results/group-ops.txt) starts each group with a blocking PULL. Autopull is disabled. Data-dependent work begins after the word arrives. An empty TX FIFO can stretch the idle phase between words. The modeled clock rests low on PULL. A stalled instruction can apply side-set immediately, so the first sampling edge must occur on a later instruction. See the [PIO instruction reference, sections 3.4 and 3.5](https://datasheets.raspberrypi.com/rp2040/rp2040-datasheet.pdf) and the [RP1 library](https://github.com/raspberrypi/utils/tree/master/piolib). The former describes the reference architecture. No RP1 pad behavior is inferred from an internal echo.

* **Window** packs 14 successive pairs into bits 0–13 and 14–27 of one 32-bit word. Read the OSR and shift it right by one bit, 14 times. The two desired bits always appear at offsets 0 and 14. This yields 28 payload bits in 30 instructions including the test echo. Discard padding after the exact frame length. RGB565 TX traffic falls from [2,457,600 bytes](../results/pio-sparse.txt) to 351,088 bytes per frame, down 85.71%. A 200 MHz instruction clock gives an ideal internal ceiling of 186.67 Mbit/s. The GPU packs the two lanes directly.
* **Burst** consumes 16 consecutive pairs, one per tick. A hypothetical dual DDR launch starts with a rising edge and finishes low. With 5 ns data slots a centered sample has only 2.5 ns per side before skew, jitter and setup/hold. A receiver would need a validated phase reference across clock stops. One DDR data lane has a 200 Mbit/s raw ceiling, below RGB888 requirements.
* **Gap** models data at offsets 0, 2 and 3. The unused position costs one bit per three useful bits. **Three** consumes ten adjacent three-bit symbols per word. **Quad** consumes eight adjacent four-bit symbols. Each SDR symbol gets two ticks. The baseline returns a saved copy of the original word after the group. This tests DMA word integrity only.
* **Fast** replaces the saved copy and idle instructions with alternating OUT X and IN X. The RX stream is reconstructed from every shifted symbol. The 30-bit case is right-shifted into the ISR, leaving two low zeros. The final IN can stall on a full RX FIFO with the modeled strobe high. The next PULL returns low. The three-lane schedule drops from 23 to 21 ticks per word. The **TX-only** variant consumes a frame count and returns a single completion token. It ran slower and provides no RX payload comparison.

Before each run the Pi inserted 32 pauses of 125–4,000 microseconds between input words and checked that each produced exactly one reply. The [schedule test](../sim/groups.py) checks the pre-relocation instruction words against the expected operations and models 512 groups per layout with randomized FIFO waits. It checks symbol order and sampling edges. The tests exercise real PIO registers, then simulate the proposed clock separately. No clock output or electrical waveform was measured.

## Feasibility at the connector

The [header inventory](display-g.md#header-inventory) and [RP1 pin function table](https://datasheets.raspberrypi.com/rp1/rp1-peripherals.pdf) constrain the options.

| Candidate | Required conditions | Decision |
| --- | --- | --- |
| GPIO10 and GPIO24 dual SDR with GPIO11 clock | A new pixel phase must repurpose D/C. A wide MOV bus would overlap the strobe and unrelated pins. The strobe needs tested priority on GPIO11 and only authorized data pads may be enabled. | Best internal two-lane result for RGB666 without changing the socket. No evidence for this mode in the factory receiver. |
| GPIO10 and GPIO11 dual DDR with GPIO24 strobe | The touch clock would become data. U3 must remain deselected. D/C would need a clock-capable route and the receiver would need double-edge capture. | Internal RGB888 capacity only. Phase margin and stopped-clock behavior remain unknown. |
| GPIO8, GPIO10 and GPIO11 SDR with GPIO24 strobe | CE would become data, requiring independent framing. GPIO9 must remain isolated from all writes because U3 drives TP_SO. | The gap schedule missed every RGB888 deadline, even with symbol echo. |
| One additional jumper, conceptual only | A spare adjacent host output such as GPIO12 could in principle reach the LCD CS net with the original GPIO8 guaranteed high impedance across boot, runtime and recovery. This would place three streams at GPIO10–12, with a separate GPIO24 strobe. | The 26-pin socket does not expose GPIO12. No safe accessible endpoint or isolation is established. This would also require a different receiver, touch isolation and replacement framing. A wire alone cannot enable this mode. |
| Quad SDR | Four independent data inputs plus a clock and framing. The two extra native SPI0 lanes are absent at the 26-pin socket. Neither reset nor the touch outputs are spare inputs. | A single extra connection does not supply the missing native lanes. |
| Single-line SDR with external clock | An independent clock must stop at a word boundary and maintain a fixed phase relative to every bit, including DMA stalls. | A free-running clock jumper cannot satisfy those conditions. The 200 MHz PIO clock cannot generate two distinct phases at 160 MHz. |

No wiring change was made or recommended. No stock receiver protocol was found that could carry the required 221.184, 165.888 or 147.456 Mbit/s for RGB888, packed RGB666 or RGB565 respectively. A new FPGA design would still need a verified panel bus, a supported color format, a full-frame boundary and scanout synchronization.

## Receiver placement

[Yosys and nextpnr script](../sim/timing.py) · [All 30 routes](../results/timing.csv) · [RTL tests](../results/receiver.txt)

Yosys 0.52 mapped the [synchronous receiver](../sim/receiver.v) to the GW1N family. Debian nextpnr-gowin 0.7 selected GW1NZ-LV1QN48C6/I5, QFN48, seeds 1–5, with automatic pin placement. The reported delays span the five post-route rising-edge register paths for each configuration. The clock targets are stress constraints. The 200 MHz two-bit row models processing each input pair on a separate tick. A four-bit stage at 100 MHz could instead follow two IDDR blocks.

| Pixel bits / group | Target MHz | FF | LUT | ALU | Slices | Core ns | Minimum modeled slack ns |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 16 / 1 | 160 | 36 | 7 | 4 | 45 | 2.773–3.271 | 2.979 |
| 16 / 2 | 100 | 34 | 6 | 3 | 40 | 2.380–2.773 | 7.227 |
| 18 / 2 | 100 | 39 | 7 | 4 | 48 | 2.773–3.338 | 6.662 |
| 24 / 2 | 200 | 51 | 7 | 4 | 60 | 2.859–3.338 | 1.662 |
| 24 / 4 | 100 | 48 | 6 | 3 | 54 | 2.380–2.773 | 7.227 |
| 24 / 3 | 100 | 49 | 6 | 3 | 55 | 2.380–2.514 | 7.486 |

The largest case uses 51 of 864 registers and seven LUTs plus four ALUs. Compare the [GW1NZ data sheet](https://cdn.gowinsemi.com.cn/DS841E.pdf). The RTL does not include a board-specific input stage, IDDR, PLL, command decoder, FIFO, clock crossing or panel interface. All six simulations checked 153,600 pixels each with stalls and an interrupted pixel.

**Timing limits.** The tool reported zero setup contribution on all 30 critical paths. In 26 runs the log included a skipped non-clock source during global routing. Pin placement was unconstrained. Asynchronous delays in the CSV refer to those artificial assignments. Neither real clock skew nor board setup/hold closure can be established. No bitstream was generated. These figures only estimate the cost of grouping already sampled symbols.

## Reproduction

Use the [Pi build dependencies](experiments.md), Icarus Verilog, Yosys with ABC, nextpnr-gowin and its chip database. Store fresh intervals outside the versioned results. The benchmark refuses to overwrite an existing interval file.

```sh
make CFLAGS="-std=gnu11 -Wall -Wextra -Werror -O3" bench/pio_loop
out=$(mktemp -d)
for m in window565 window666 window888 burst888 gap888 three888 quad888 gapfast888 threefast888 gaptx888
do
    TURBOSPI_SHOW_PIO=1 timeout -k 2 40 ./bench/pio_loop "$m" 1200 "$out/$m.csv" || exit 1
done
bash sim/test.sh
python3 sim/timing.py > "$out/timing.csv"
python3 sim/groups.py
```
