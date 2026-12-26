# Display-G receiver and transport limits

The tested board is marked **3.5 inch Display-G**, 480 × 320, with a claim of 180 MHz SPI support. It accepts the 16-bit command and RGB565 stream in [the driver](../driver/turbospi.c). No timing specification or alternate protocol for this PCB revision has been obtained. The label gives no setup or hold limits, voltage, error criterion, panel scan frequency or evidence of a working 180 MHz link.

## Component identification

| Location | Evidence | Implication |
| --- | --- | --- |
| U1 | Laser marking GW1NZ-LV1 and QN48C6/I5, 12 contacts per edge | GOWIN LittleBee GW1NZ-LV1QN48C6/I5. The package and part number match the [manufacturer directory](https://www.gowinsemi.com/en/product/littlebee_fpga/). Likely a display bridge. Its logic and pin assignments are unknown. |
| U3 | XPT2046, 16 leads | The [resistive touch controller](https://files.waveshare.com/upload/9/98/XPT2046-EN.pdf) has a serial data output. Keep that line as an input on the host. |
| U5 | Eight leads, no readable marking | Function unknown. Package shape alone cannot identify SPI flash, an EEPROM or a logic device. |
| Power and switching | Partial AMS marking, Q2 marked J3Y, Q1 unclear, FAN connector | The markings do not establish a voltage, part number or backlight control path. |
| Panel | 40-contact flex connector, no readable panel part number | Bus width, controller, tearing-effect output and display scan timing remain unknown. Neither IPS nor TN is clearly selected. |

A [different Display-G sample](https://github.com/MaxUint/chinese-3.5-tft-clone-display-g) uses the same FPGA family and an HR2046 touch IC. Its ILI9486-compatible command set does not establish the silicon under this panel. The [MHS3528](https://www.lcdwiki.com/MHS-3.5inch_RPi_Display) lists 125 MHz. Neither that rating nor the [Waveshare G schematic](https://files.waveshare.com/wiki/3.5inch%20RPi%20LCD%20%28G%29/3.5inch_RPi_LCD_%28G%29.pdf) identifies the wiring of this PCB.

## What U1 can do

The [GW1NZ datasheet DS841](https://cdn.gowinsemi.com.cn/DS841E.pdf) lists 1,152 LUT4s, 864 registers, one PLL and 72 Kibit of block SRAM. The 6 × 6 mm QN48 package has 41 user I/Os. At most 9,216 bytes of block RAM could hold nine complete 960-byte landscape rows, or 3% of a frame. A streaming FIFO is plausible. A 307,200-byte frame cannot fit in that RAM. The panel could have separate memory.

Table 3-16 gives a 400 Mbit/s maximum for the 1:2 IDDR input block with a core timing caveat. Table 3-20 specifies the PLL for the LV speed grade. Neither timing table rates this assembled board or enables a DDR input protocol. Multiplying the internal clock cannot recover pixel bits that the host never transmitted.

[UG842, QN48 column, pages 6–7](https://cdn.gowinsemi.com.cn/UG842E.pdf) identifies these **package functions**. Their board connections are unknown. Numbers are U1 pads, not header pins.

| Package function | U1 pads |
| --- | --- |
| Single-ended global clock inputs GCLKT_0, GCLKT_2, GCLKT_3 | 47, 33, 27 |
| Configuration TCK, TMS, TDI, TDO | 3, 4, 5, 7 |
| JTAGSEL_N, RECONFIG_N | 44, 48 |
| Configuration SCLK, SI, SO, SSPI_CS_N | 6, 22, 24, 27 |

Configuration SPI and the user logic that handles pixels serve different purposes. [UG290](https://cdn.gowinsemi.com.cn/UG290E.pdf) describes device configuration and embedded flash. The existence of JTAG functions does not establish accessible pads, readback permission or a restorable backup. No configuration port was accessed. A Linux driver backup cannot restore an FPGA. Require the exact PCB pin map, a verified recoverable factory image, a recovery procedure and explicit approval before any programming. Do not try undocumented mode commands.

## Candidate links

A full frame at 60 Hz needs **147.456 Mbit/s** before overhead. If the downstream bus writes one RGB565 word at a time, it must sustain at least 9.216 million writes/s. Panel scanning and synchronization remain independent limits.

The working signals are GPIO10 for MOSI, GPIO11 for clock, GPIO8 for CE0, GPIO24 for D/C and GPIO25 for reset. The [RP1 peripheral specification](https://datasheets.raspberrypi.com/rp1/rp1-peripherals.pdf) and `pinctrl funcs` agree on the SPI0 assignments. Section 3.6 lists quad capability for SPI0 and excludes DDR. This is a controller capability, independent of Linux transfer support and PCB wiring.

| Candidate | Payload budget | Requirement or blocker |
| --- | --- | --- |
| Existing single-line SDR | 100 Mbit/s, at most 40.69 full frames/s | [200 MHz source and minimum divider of two](clocks.md). A conventional PIO waveform also needs two phases. |
| Dual SDR at 80 MHz | 160 Mbit/s | SPI0 SIO1 is GPIO9, the expected touch return on header pin 21. No second LCD input or command enabling it is verified. Driving it risks contention. |
| Quad SDR at 40 MHz | 160 Mbit/s | SIO2 and SIO3 are GPIO1 and GPIO0, header pins 28 and 27. No routing to U1 is established. The complete board view confirms that the 26-pin connector omits both. |
| One data line, DDR at 80 MHz | 160 Mbit/s | Would need a receiver designed for both edges, verified SCLK routing, controlled sampling phase and stall handling. A PIO data transition coincident with the sampling edge gives no guaranteed setup time. No stock mode was found. |
| Removable adapter | Four lines at 40–50 MHz into a FIFO, then single-line SDR at 160 MHz | Can preserve factory firmware if the receiver accepts that clock. Needs clock generation, level and timing checks, touch isolation, D/C and CE framing, backpressure and a tested output path. A passive adapter cannot serialize the data. |

The [internal loop test](experiments.md#v3d-and-pio-loopback) exercises only the host. An adapter receiving a continuous 200 Mbit/s burst and draining at 160 Mbit/s would accumulate at least 61,440 bytes in one frame even with simultaneous start. Use flow control or size external buffering for the worst case. At 160 Mbit/s output only 1.307 ms remains per frame for commands and gaps.

The lowest-risk next evidence is a matching board schematic and timing sheet, a legible U5 marking and a panel flex code. Before altering hardware, establish whether the factory bridge supports a wider mode. Otherwise evaluate a removable adapter on a separate fixture or a documented native 480 × 320 panel interface. Verify both electrical timing and [displayed IDs](camera.md). The current connection has no demonstrated 60 Hz path.

## Complete PCB photograph

![Tested host signals, inferred paths and unassigned devices](../assets/graphics/board.svg)

Inspection used the 1200 × 1600 rear view rotated 180 degrees, with the KEY switch at upper left and fan socket at the top. Magnification, local contrast and sharpening were compared against the unmodified macros. There are two columns of thirteen openings. Across the LCD connector, five adjacent scan lines (y = 781–785, rotated image) each have 40 distinct bright contact runs from about x = 440 to 786. These are connector counts only. Perspective, black solder mask, vias, covered pads, the opposite face and possible inner layers prevent complete net tracing.

| Region | Visible evidence | Interpretation |
| --- | --- | --- |
| Header toward U1 | Several tracks break out diagonally toward the resistor group and U1 side. R1–R3 read 4701 and R8 appears to read 1002. | Likely bias components. Neither end of each resistor can be assigned to a particular signal. |
| U1 toward flex | A bundle of parallel tracks fans out below U1 toward the middle of the connector. | Consistent with parallel pixel data. Width, ordering, write strobes and actual endpoints unknown. |
| U3 toward flex | Several short traces run near the right end of the connector, turn toward vias and disappear near the mounting hole. C13 is adjacent to U3. | Consistent with a resistive touch path. No individual X/Y electrode assigned. |
| U4 | Three leads and a tab near C5–C10. Partial AMS marking in macro views. | Likely an AMS1117-family regulator. Voltage and destinations unconfirmed. |
| U5 | Eight leads with a pin-one dimple, near R9 and C12. Several short traces near the right edge of U1. | The marking remains illegible in both views. A serial memory, small logic IC or power component is possible. No continuous four-wire flash bus, inductor connection or unique supply topology can be established. |
| Q1, Q2 | Both three-lead devices, Q2 reads J3Y. R4 is near Q2. Q1 is near U4 and C9/C10. | Switching or bias roles plausible. No proven fan, backlight or GPIO assignments. |
| SW1, FAN | KEY switch and two-pole connector marked BLK and RED. | No confirmed signal to a host GPIO or U1. |

The [GOWIN schematic guide UG293](https://cdn.gowinsemi.com.cn/UG293.pdf) lists embedded autoboot and external configuration options for GW1NZ-1 QN48. External memory is optional. With the U1 dot at upper left, the expected counterclockwise pad groups are 1–12 on the left, 13–24 below, 25–36 on the right and 37–48 above. The JTAG functions listed above are on the header-facing edge. No connector or via is confirmed as JTAG. MSPI functions MI, MO, MCS_N and MCLK are package pads 31, 14, 30 and 15. The clock and data functions span two edges. Mere proximity to U5 does not establish a flash connection. No JTAG or configuration transactions were performed.

### Header inventory

Numbers refer to the first 26 physical positions of the [Raspberry Pi header](https://www.raspberrypi.com/documentation/computers/raspberry-pi.html). Host roles apply to this installation. The photo does not establish continuity from socket to package pad.

| Physical | Host | Evidence for this board |
| --- | --- | --- |
| 1, 17 | 3.3 V | Supply positions. Actual consumption unknown. |
| 2, 4 | 5 V | Supply positions. Regulator input routing unknown. |
| 6, 9, 14, 20, 25 | Ground | Host returns. Individual board connections untested. |
| 18, 19, 22, 23, 24 | GPIO24 D/C, GPIO10 MOSI, GPIO25 reset, GPIO11 SCLK, GPIO8 CE0 | Tested together with visible RGB565 output. |
| 11, 21, 26 | GPIO17, GPIO9, GPIO7 | Touch IRQ, DOUT and CS per supplied pinout and MHS3528. Continuity unverified. Do not repurpose. |
| 3, 5, 7, 8, 10, 12, 13, 15, 16 | GPIO2, 3, 4, 14, 15, 18, 27, 22, 23 | NC in the supplied pinout. No spare FPGA input established. |
| 27, 28 | GPIO0, GPIO1 | Outside the confirmed 2 × 13 socket. No direct SPI0 SIO3 or SIO2 route through this socket. |

### Timing and color limits

| Pixel stream | Bits on host wire per pixel | Mbit/s at 60 frames/s | Ideal ceiling at 100 Mbit/s |
| --- | ---: | ---: | ---: |
| RGB565 | 16 | 147.456 | 40.690 |
| RGB666, tightly packed | 18 | 165.888 | 36.169 |
| RGB666 in three bytes or RGB888 | 24 | 221.184 | 27.127 |
| Two 16-bit transfers per pixel | 32 | 294.912 | 20.345 |

The active driver sends COLMOD 0x55 and one 16-bit word per pixel. [ILI9486L sections 7.5.5.1–2](https://files.waveshare.com/upload/7/78/ILI9486_Datasheet.pdf) describe RGB565 and a two-write RGB666 mode on a 16-bit MCU interface. This is a candidate controller, not a positive identification. No corresponding Display-G bridge command is documented. XRGB8888 KMS buffers still become RGB565 before SPI. No new pixel-format commands were sent.

A symmetrical SDR clock at 100, 160 or 180 MHz has 5.000, 3.125 or 2.778 ns between opposite edges. For opposite-edge launch and capture, worst-case data propagation relative to clock, jitter, duty error and receiver setup must fit the available half-cycle. Earliest next data arrival must also meet hold after capture. The driver reports a calculated clock. Neither PCB skew nor the loaded receiver timing nor electrical error rate was measured. A zero error counter only establishes host completion.

The only established stock protocol transfers one pixel bit per clock period. Even zero software latency leaves 24.576 ms per frame, 7.909 ms over budget. PIO side-set and synchronized state machines cannot place two alternating edges faster than the 5 ns system grid. A separate clock would require a routed output, phase alignment, a way to stop clocks on FIFO stalls and a receiver timing specification. See the [clock analysis](clocks.md). No documented stock DDR, width switch, compressed stream or vendor framing was found for this assembly. Unknown proprietary modes cannot be ruled out. No hardware or programming changes are assumed.
