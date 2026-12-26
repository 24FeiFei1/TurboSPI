# Measuring displayed frame IDs

Use an original constant-rate recording with a verified capture rate of 240 frames/s or higher. A phone may save high-speed footage at 30 frames/s for playback. Check that every exposure is preserved once, without synthetic frames, time ramps, dropped samples or a variable capture clock. If the original cadence is unknown, report counts only.

## Produce the pattern

On the experimental branch, use the existing 480 × 320 Wayland session as its owner. Install SDL2 development files, GLES development files and FFmpeg. The preview runs full screen and exits automatically. Escape stops it early.

```sh
make bench/preview
export XDG_RUNTIME_DIR=/run/user/$(id -u)
SDL_VIDEODRIVER=wayland WAYLAND_DISPLAY=wayland-0 ./bench/preview 800
```

For exclusive measurements on an idle DRM device use `./bench/flip optical 800 rg16` under the [direct KMS procedure](benchmarks.md#reproduce-the-workload). Save work first. A display manager restart can end a desktop session. Require exactly 800 full completions, zero partials, zero reported errors and 245,760,000 pixel bytes in that interval. The preview instead shares the display with the compositor and cannot establish those counts by itself.

## Capture and decode

1. Mount the camera perpendicular to the panel, fill the image with the illuminated rectangle and lock focus and exposure. Start near 1/1000 s if the light allows. Include both edges and the entire active area.
2. Record at least ten seconds of steady animation. Keep the original file. Analyze the central uninterrupted section without resampling, excluding the desktop and stationary endpoints.
3. Use an upright crop with the active screen at the edges. Pass `--crop W H X Y` in source pixels after rotation if needed. Confirm alignment visually before interpreting counts.

```sh
python3 bench/optical.py --self-test
python3 bench/optical.py capture.mp4 --bands5 --fps 240
```

The shader writes 32 cells per row, least significant bit on the left. Each 14-pixel band is centered at y = 10, 80, 160, 240 or 310. Bits 0–3 hold 0xB, bits 4–19 hold the sequence ID, bits 20–27 hold CRC-8 (polynomial 0x07, zero initial value, high byte first), and bits 28–31 hold 0x2. The CRC covers only the ID. Keep a single uninterrupted run within 65,535 frames. Legacy `flip gpu` uses two bands and the decoder without `--bands5`.

The decoder checks black/white confidence, sentinels, CRC and agreement across all five bands. It counts each matching ID once and reports uncertain samples, mixed rows, skipped or reversed IDs, reappearances and the longest run. At 240 samples/s, a 60 Hz image can appear in four consecutive samples. The estimator excludes the first ID and divides the remaining distinct count by the entire clip duration. This conservative boundary convention can undercount by one ID per clip. Do not round a near miss up to 60.

Rolling shutter, scanout and LCD response can cause mixed bands. Inspect the original frames, repeat with the camera rotated and compare against transport counters. Five matching strips do not prove all 153,600 pixels were correct or measure the panel's native scan clock. A full verification also needs inspection of the image between bands, calibrated timing, and preferably a documented scan or tearing-effect signal. A processed camera clip is analyzed below. No electrical trace is available.

## Validation so far

- Decoder unit tests reject black, white, single-bit corruption and mixed IDs. A deliberately misaligned crop rejected all 96 frames in a separate V3D readback test. The aligned lossless clip decoded all 96 IDs. This checks the software path only.
- In a [Wayland preview](../results/wayland-preview.txt), the renderer submitted 400 images. The whole desktop accumulated 400 full updates, one partial update and zero reported SPI errors. All five strips were visible. The desktop window includes startup and return to the compositor. No display FPS is inferred.

## Handheld recording of the 100 MHz path

The [camera run](../results/camera-host.txt) submitted 2,200 distinct markers to Wayland. Desktop counters increased by 2,200 full updates and one partial update with zero SPI errors. No partial update is included as a frame. There is no one-to-one mapping between those counters and the recording window.

The received H.264 file contains 4,817 frames at 478 × 850 over 161.947767 seconds of playback. Nominal playback is 30 Hz. The file has three timestamp steps above 50 ms, including a 1.238 s initial step. Capture timing and sample preservation after messaging-app processing could not be established. Source media and audio are excluded from the repository.

The [tracker](../bench/track.py) finds the panel in each portrait frame, fits all four edges, projects 160 cell centers and samples 3 × 3 luminance neighborhoods. It rejects values between 80 and 165, bad sentinels and failed CRCs. A–E run left to right in the portrait video with bit zero at the top. Missing readings are blank. There is no interpolation or repair from neighboring IDs.

- 759 distinct IDs from 196 through 958 appeared on at least one band. Four IDs in this span were unreadable on all bands.
- 654 IDs appeared on all five bands across different samples. First detections were separated by 2–7 camera samples. No exposure produced five valid matching bands. This cannot establish the number of complete displayed frames.
- 1,083 samples contained two different valid IDs. Every pair differed by one. Screen scanning, tearing, camera rolling shutter, exposure, LCD response and compression cannot be separated by this clip.
- Linear fits of ID against decoded frame index give 0.15819–0.15820 IDs per sample. **Only if** one sample corresponds to one original exposure at 240 samples/s, this implies about 37.97 ID increments/s. Missing IDs still influence the slope. This is neither a measured scan clock nor a count of intact images.

Inspect the [anonymous band readings](../results/optical-bands.csv) and [summary](../results/optical-summary.txt). The summary can be reproduced without the private clip using Python, NumPy and OpenCV. Extraction also requires FFprobe. Use the tracker only for a bright panel against a dark background and the orientation described above.

```sh
python3 bench/track.py results/optical-bands.csv
python3 bench/track.py new-readings.csv --video original.mp4
```

For another measurement, preserve an original constant-rate file and an independent time reference. Keep the screen in focus, shorten exposure and repeat with the camera physically rotated 180 degrees to separate sensor scan direction from the display. Do not treat mixed bands alone as proof of tearing.
