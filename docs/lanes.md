# Alternate receiver study

## Connector comparison

The MHS reference photograph shows a rear-facing 2 × 13 socket, pin 1 at the right of the lower numbered row, an XPT2046 and markings for a 150 MHz SPI interface. The populated Display-G has a GOWIN device, U5, a fan connector, a different board layout and a 180 MHz claim. The [MHS3528 manual](https://www.lcdwiki.com/MHS-3.5inch_RPi_Display) lists 125 MHz and ILI9486 for its own product. These three frequencies refer to different evidence. None measures the input limit of the installed Display-G. The supplied header assignment agrees with the MHS table. Physical orientation should not be inferred from an independently rotated photograph.

See the [complete header inventory](display-g.md#header-inventory). Pin 18 (GPIO24) selects command or data, pin 19 (GPIO10) carries serial input, pin 23 (GPIO11) carries clock and pin 24 (GPIO8) selects the display. Pin 21 (GPIO9) is touch output. Pin 26 (GPIO7) selects touch. Pin 22 resets the display. The NC positions provide no documented routes into the FPGA. A free host GPIO function does not create copper on the receiver.

## Bandwidth before overhead

| Format | Payload per frame | Minimum link | Clock for two bits per cycle | Clock for four bits per cycle |
| --- | ---: | ---: | ---: | ---: |
| RGB888 | 460,800 bytes | 221.184 Mbit/s | 110.592 MHz | 55.296 MHz |
| Packed RGB666 | 345,600 bytes | 165.888 Mbit/s | 82.944 MHz | 41.472 MHz |
| RGB565 | 307,200 bytes | 147.456 Mbit/s | 73.728 MHz | 36.864 MHz |

These are minimum averages at 60 full frames/s. RGB666 padded to 24 bits costs as much as RGB888. Even an ideal 180 MHz single-data-rate input would top out at 48.828 frames/s for RGB888. The existing 100 MHz path cannot meet any row. No extra partial writes, frame synthesis or repetition are assumed.

## Topologies

| Concept | RP1 sender | Receiver and electrical requirements | Factory status |
| --- | --- | --- | --- |
| GPIO10 and GPIO24, clock on GPIO11 | Dual SDR, up to 200 Mbit/s in the ideal two-phase model. Nonadjacent output bits require special packing or coupled machines. | D/C must become data in a negotiated pixel phase. Requires an independent boundary, safe transition back to commands and alignment on stalls. | D/C currently remains high for pixel data. No documented role switch. |
| GPIO10 and GPIO9 | SPI0 SIO0 and SIO1 are available on the SoC. | TP_SO is an output from U3. Even if it releases the line, no second LCD receiver is identified on that net. | Excluded. GPIO9 stayed in SPI input mode. |
| MOSI and SCLK, one data line DDR | Native RP1 SPI excludes DDR. PIO could emit one bit per 5 ns tick only with data and clock edges nominally coincident. | Requires DDR input logic with a sampling phase inside the data eye, correct handling of both edges and stalls, and proof of a clock-capable route to U1. | Unverified receiver. No DDR output generated. |
| GPIO10 and GPIO11 as data, GPIO24 as strobe | Adjacent PIO bits permit a compact stream. Two bits per SDR cycle still cannot carry RGB888 at 60 Hz. | Requires reassigning the shared touch clock and D/C, a suitable clock input on U1 and isolation of touch. | Simulation concept only. No reassignment. |
| Four bits per clock | Two DDR lanes or four SDR lanes would exceed the RGB888 payload requirement at 60 MHz. | Requires a new receiver, deskew, flow control and a downstream 24-bit-capable controller. SPI0 SIO2/SIO3 are outside this socket. | No four-bit path established. |
| Other GPIOs | Multiple PIO state machines can start together. | Separate DMA streams can stall independently. Both lanes and the strobe need a common stall boundary. Reset, CE and touch signals cannot be assumed to be spare lanes. | No additional documented data input. |

At the 200 MHz PIO system clock, 80 MHz SDR would need 2.5 ticks per period. A fractional divider distributes integer ticks, so average frequency is insufficient to establish setup and hold. Even at an ideal 100 MHz DDR clock, the bit period is 5 ns and the centered sampling margin is only 2.5 ns before skew, jitter and receiver requirements. A stalled side-set instruction can change the strobe while waiting for FIFO data. No receiver delay, tolerance of stopped clocks or per-net propagation measurements are available.

## Nonadjacent data test

The [sliding window experiment](groups.md) reduces the expansion below from 8× to about 1.143× for the same payload. The older method remains as a baseline.

The [RP1 PIO API](https://github.com/raspberrypi/utils/blob/master/piolib/include/piolib.h) configures a base and count for OUT. GPIO10 and GPIO24 are 14 indices apart. A conventional two-bit OUT cannot select both. Side-set encodes immediate pin states in an instruction and cannot directly source a second arbitrary stream bit from the shift register.

One candidate layout places D0 at bit 0 and D1 at bit 14 of a 16-bit symbol. This models data spacing only. It does not assign pins or validate strobe generation on the intervening GPIO11. The representation expands each pair to 16 bits, taking 2,457,600 bytes per RGB565 frame. At 60 frames/s this requires 147.456 **MB/s** of TX traffic before commands. This is one implementation cost, not a bound on all possible programs.

The [raw measurements](../results/pio-sparse.txt) cover 240 V3D frames per mode. Before timing, eight CPU and GPU packed frames are compared and every expanded symbol is unpacked in software. The TX-only test discards symbols in PIO and returns an end token. It achieved 17.866 blocks/s. The separate RX loop returned every symbol for comparison at 18.725 blocks/s. Both missed all 240 deadlines. Token polling and bidirectional DMA are different workloads. Neither drives GPIO.

## Receiver simulation

[Verilog](../sim/receiver.v) models only grouping after a hypothetical synchronous input stage. Two-bit groups could follow a dual SDR sampler or a single-lane IDDR. Four-bit groups could follow a dual IDDR. The [testbench](../sim/check.sv) resets midway through a pixel, injects stalls and verifies every output word of a 153,600-pixel pattern. Icarus Verilog 12.0 passed the initial four configurations and two additional widths. [Yosys 0.52 estimates](../results/receiver.txt) using generic GW1N mapping range from 34 to 51 flip-flops and 6 to 7 LUTs, plus ALUs. The [GW1NZ-1](https://cdn.gowinsemi.com.cn/DS841E.pdf) has 864 registers, 1,152 LUT4s, one PLL and 72 Kibit block RAM.

These estimates omit actual I/O, IDDR, PLL, clock crossing, FIFO, commands, panel writes, timing closure and the unknown existing logic. The [placement study](groups.md#receiver-placement) uses automatic I/O assignment. There are no board pin constraints, programming files or board operations. Simulation time does not measure FPGA timing.

## Panel side

The 40-contact flex appears to carry multiple signal groups. No pin-one label, flex part number or verified pin table is visible. Supply, backlight, four touch electrodes, reset, bus-width straps, data, write strobe, read strobe and tearing-effect signal are candidate roles only. Every numerical pin assignment remains unknown. The 26-pin table describes a different connector.

The [ILI9486L candidate](https://files.waveshare.com/upload/7/78/ILI9486_Datasheet.pdf) supports RGB565 and RGB666. If the panel uses its 16-bit MCU bus, 60 Hz needs 9.216 million writes/s for RGB565 or 18.432 million for RGB666, before control overhead. RGB888 fidelity would require another verified panel path. Accepting an RGB888 texture or dropping bits in an FPGA does not establish it. No evidence identifies the factory panel as native RGB888.

## Reproduction

Run on the experimental worktree with the [loopback prerequisites](experiments.md#v3d-and-pio-loopback). Simulation requires Icarus Verilog. Yosys and ABC are optional for logic counts.

```sh
make bench/pio_loop
for mode in sparse-tx sparse; do timeout -k 2 24 ./bench/pio_loop "$mode" 240 || exit 1; done
for mode in rgb666 rgb888 rgb888x4; do timeout -k 2 40 ./bench/pio_loop "$mode" 1200 || exit 1; done
bash sim/test.sh
```

## Higher-depth internal measurements

[Three runs](../results/pio-color.txt) each rendered 1,200 unique 480 × 320 RGBA8 frames on V3D. The CPU discarded alpha, took six or eight bits per channel and packed consecutive RGB values into 32-bit words. A bit-by-bit reference verified the warm-up block. Every measured frame had its five markers checked and its full RX buffer compared to TX. Rendering overlapped the previous DMA transfer. Neither color mode was sent to the LCD.

| Internal payload | Bits per two PIO ticks | Mbit/s | Blocks/s | P99 ms | P99.9 ms | Max ms | Missed intervals |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| RGB666 packed | 2 | 192.754 | 69.717 | 14.426 | 14.650 | 16.491 | 0 |
| RGB888 | 2 | 192.616 | 52.250 | 19.305 | 19.530 | 21.334 | 1,200 |
| RGB888 | 4 | 284.454 | 77.163 | 12.985 | 13.026 | 14.916 | 0 |

For two bits per two ticks, the ideal limit is 200 Mbit/s. RGB888 already exceeds it. The four-bit case exercises shift registers, DMA and CPU packing at a nominal 400 Mbit/s. No physical four-bit interface was established. The results exclude receiver setup and hold, frame delimiters, re-synchronization, the panel bus and scanout. The nonadjacent and dense results cannot be interchanged.
