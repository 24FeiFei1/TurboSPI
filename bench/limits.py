#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Controller arithmetic only. No register writes, no speed requests."""
import math
from pathlib import Path

parent = 200_000_000
pixels = 480 * 320
bits = pixels * 16
print("RP1 clk_sys assumption (Hz)", parent)
print("requested_MHz divisor inferred_MHz payload_only_max_fps")
for request in [20, 25, 34, 50, 100, 125, 148, 150, 180, 200]:
    div = 2 * math.ceil(parent / (request * 1e6 * 2))
    hz = parent / div
    print(f"{request:>13} {div:>7} {hz/1e6:>12.4f} {hz/bits:>20.4f}")
print("60/s: data only, repeated RAMWR, reset window (Mbit/s)")
print([(bits + overhead * 8) * 60 / 1e6 for overhead in (0, 2, 22)])
print("Minimum source Hz with /2, pixels only", bits * 60 * 2)
print("Max complete 480-pixel rows per 1/60 s, no overhead", int(100e6 / 60 / 16 / 480))
print("Using recorded average timings (not a test at another clock):")
s = (Path(__file__).resolve().parents[1] / "results" / "long-sample.txt").read_text()
r = dict(
    x.split("=")
    for x in next(line for line in s.splitlines() if line.startswith("test=")).split()
)
extra = float(r["flush_ms"]) / 1000 - bits / 100e6
print(
    f"If all other costs remain fixed at {extra*1e3:.4f}ms, data clock needed {bits/(1/60-extra)/1e6:.3f} MHz"
)
