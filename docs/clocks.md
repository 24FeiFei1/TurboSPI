# RP1 clock investigation

The measured board has an RP1 clock controller at the address reported by Linux. The following values were read without changing PLLs, pad settings or divider registers. The [RP1 peripheral document](https://datasheets.raspberrypi.com/rp1/rp1-peripherals.pdf) describes a typical 200 MHz system clock in sections 2.5.2 and 2.5.5. Section 3.6 describes the SPI instances and explicitly rules out DDR.

| Stage | Observation | Interpretation |
| --- | --- | --- |
| xosc | 50 MHz | Reference reported by the clock tree |
| PLL_SYS_CS | `0x80000001` | Locked, reference divider 1 |
| PLL_SYS_FBDIV_INT / FRAC | `0x14` / `0` | Linux reports a 1 GHz pll_sys_core |
| PLL_SYS_PRIM | `0x00051010` | Primary divisors 5 and 1, producing 200 MHz |
| CLK_SYS_CTRL / DIV_INT / SEL | `2` / `1` / `4` | pll_sys selected, no additional division |
| SPI0 BAUDR | `2` | 100 MHz calculated serial clock |

The document's nominal VCO and Linux's exposed PLL output describe different stages. Neither provides a free high-speed SPI parent. The [RP1 device tree](https://github.com/raspberrypi/linux/blob/rpi-6.18.y/arch/arm64/boot/dts/broadcom/rp1.dtsi) assigns RP1_CLK_SYS to SPI0. The [clock provider](https://github.com/raspberrypi/linux/blob/rpi-6.18.y/drivers/clk/clk-rp1.c) marks clk_sys critical and sets its maximum to 200 MHz. The running kernel returned -EINVAL for read-only clk_round_rate queries at 250, 294.912, 300, 320 and 360 MHz. The clock stayed at 200 MHz. Ethernet and DMA configuration also consume this clock.

The [DesignWare driver](https://github.com/raspberrypi/linux/blob/rpi-6.18.y/drivers/spi/spi-dw-core.c) rounds the divider up to an even integer. With one bit per clock the smallest usable divider of two limits this path to 100 Mbit/s. Four 90-frame spidev tests requested 100, 125, 160 and 180 MHz. Each returned BAUDR 2 and 36.29–36.38 transfers/s with 4 KiB writes. Those requests do not validate the panel at higher clocks.

Full frames contain 2,457,600 bits. With repeated RAMWR commands the minimum for 60/s is 147.45696 Mbit/s. With a window change each time it is 147.46656 Mbit/s, before gaps or slower command clocks. Holding the measured non-payload cost constant gives an estimated 150.51 MHz requirement. A 160 MHz data clock would allow 15.36 ms of pixel time. No such physical signal has been demonstrated on this setup.

All nine RP1 SSI device-tree nodes reference the same clock. Changing master instances cannot increase it. SPI4 and SPI7 are slave instances. The disabled BCM2712 SPI10 alias is outside the RP1 header path. Generic dual or quad capability does not establish support at the receiving end. Only the single MOSI input is verified on this board. The [MHS3528 specification](https://www.lcdwiki.com/MHS-3.5inch_RPi_Display) lists 125 MHz for that product. It cannot establish the meaning of the 180 MHz label on this Display-G variant. [U1 is a GOWIN GW1NZ-1](display-g.md). No alternate bus mode or lossless compression command has been verified.

The [experimental branch](https://github.com/24FeiFei1/TurboSPI/tree/experimental/60hz) contains the read-only query, DMA measurements and remaining hardware questions.

## Independent clocks and PIO

GPIO11 carries SCLK on the fixed header. The RP1 pin table gives that pad SPI0_SCLK, DPI_D7, a slave clock input for SPI4, and programmable GPIO functions. It does not provide GPCLK, PWM or DPI_PCLK. DPI_PCLK is on GPIO0. A data waveform on DPI_D7 at the driver's 200 MHz DPI limit can alternate high and low at most 100 million times per second. Linux also caps the general-purpose clocks at 100 MHz and PWM0/1 at 76.8 MHz. None supplies a supported 160 MHz source at the LCD clock pin.

The [RP1 PIO library](https://github.com/raspberrypi/utils/blob/c766eb31efe79da8ad9043ca058351f3811f0382/piolib/pio_rp1.c) uses a minimum divider of one. At 200 MHz a conventional SPI program needs at least one step per high and low phase. Multiple state machines share the same 5 ns clock grid. Synchronizing the FIFO or adding another machine cannot create the 3.125 ns half-period of a 160 MHz clock. DMA can feed data ahead of time, but it cannot change that grid.

We sent 60 blocks of 307,200 bytes through each PIO test configuration. A completion token came from the state machine after each loop. With one bit consumed per two cycles, the fastest internal sink processed 99.353 Mbit/s. With two bits it processed 195.762 Mbit/s. **The sink discarded the data internally.** No GPIO, serial clock or panel was driven by this experiment. A real dual-lane implementation needs a second verified receiver input and a documented mode. Never drive the touch controller's output as a second LCD lane.

A [field report for another Display-G variant](https://github.com/MaxUint/chinese-3.5-tft-clone-display-g) describes a Gowin bridge. It cannot identify the tested unit's firmware. No documented mode switch was found for this panel. Even if a receiver supported compression, a lossless code cannot guarantee a 1.475× reduction for arbitrary RGB565 frames. A verified 60 Hz native panel on a wider bus or a documented external bridge would change the hardware assumptions.
