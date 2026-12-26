# RGB565 quality and timing

The experimental GLES scene quantizes color on V3D before presentation. The `nearest` and `bayer` paths both use 31, 63 and 31 as their maximum RGB codes. Bayer uses a fixed 4 × 4 rank matrix and a centered threshold in each cell. The pattern is independent of frame ID. Black and white markers are added after quantization. Neither temporal dithering nor extra pixel traffic is used. The shader applies to the test applications only. Existing desktop applications are unchanged.

![Gray ramp errors and measured host intervals](../assets/graphics/dither.svg)

## Readback

[GPU readback](../results/color.txt) compares red, green, blue and gray ramps with a floating-point reference. A 480 × 320 RGB565 renderbuffer contains four 80-row strips. Each column x targets x/479 on active channels. Values below use a 0–255 scale. Pixel MAE averages absolute channel differences. Tile MAE first averages signed errors within each non-overlapping 4 × 4 area and then takes the absolute value. The tile size matches the pattern, so the metric favors spatial averaging. It is not a perceptual or calibrated panel measurement.

| Gray ramp | Pixel MAE | Tile MAE | Worst tile |
| --- | ---: | ---: | ---: |
| Nearest | 1.705 | 1.239 | 3.254 |
| Bayer | 2.274 | 0.291 | 0.976 |

The mean error of local averages fell by 76.5%, while pixel error increased by 33.4%. Ordered texture may be visible on flat colors and fine details. The panel controller and actual color response remain unmeasured. Native RGB666 and RGB888 are outside the [verified wire protocol](display-g.md#timing-and-color-limits).

## Wayland runs

[Nearest counters](../results/nearest.csv) and [Bayer counters](../results/bayer.csv) come from the running desktop with its existing DRM master. The preview submitted 1,400 distinct images in each run. The observer recorded 1,399 full completions per process lifetime. It did not wait for a last outstanding display commit after process exit. The first and last ten observations are excluded by a fixed rule. Each remaining interval accounts for exactly one full completion and 307,200 pixel bytes. Zero partials and zero reported errors occurred in both recordings.

| Mode | Full transfers/s | P99 ms | P99.9 ms | Max ms | Preview CPU | Payload utilization |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| [Nearest](../results/nearest.txt) | 37.8962 | 26.530 | 27.159 | 27.325 | 0.505% | 93.134% |
| [Bayer](../results/bayer.txt) | 37.8346 | 26.566 | 29.104 | 30.954 | 0.535% | 92.982% |

Percentiles use nearest rank on 1,379 userspace observation intervals. P99.9 is the second-largest sample. Observer scheduling and contention for the metrics mutex affect elapsed time. The copy, pixel and total columns separately use kernel counter deltas. Utilization divides completed pixel bits by elapsed time and the nominal 100 Mbit/s link capacity. CPU covers the preview process, including its own threads, as a fraction of one core. It excludes the observer, compositor and work charged to other tasks.

An [earlier recording](../results/nearest-busy.csv) with concurrent video analysis and a 1 ms poll delay grouped two pairs of completions. Its [summary](../results/nearest-busy.txt) excludes per-frame percentiles. Both comparison runs used a 250 µs poll delay. These single runs cannot establish that the shader caused a particular stall. Bayer remains opt-in.

## Reproduction

Use the same Pi, SDL2, Mesa and Wayland setup as the [camera test](camera.md). Start with the display at 480 × 320. The CSV output paths must be new.

```sh
make bench/color bench/preview bench/flip
./bench/color
export XDG_RUNTIME_DIR=/run/user/$(id -u) WAYLAND_DISPLAY=wayland-0
python3 bench/observe.py run-nearest.csv --capture nearest
python3 bench/observe.py run-bayer.csv --capture bayer
python3 bench/observe.py results/bayer.csv
```

For an idle, exclusive DRM device, `./bench/flip bayer 1400 rg16` uses the same shader. That mode was built but not run during the desktop measurements. The installed driver, boot configuration and desktop session were preserved.
