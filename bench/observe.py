#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Sample completed TurboSPI updates from a live Wayland session."""
import argparse
import csv
import math
import os
from pathlib import Path
import subprocess
import time

METRICS = Path("/sys/bus/spi/devices/spi0.0/metrics")
FIELDS = "elapsed_ns full partial bytes errors copy_ns pixel_ns total_ns".split()


def read(fd):
    raw = os.pread(fd, 1024, 0)
    stamp = time.monotonic_ns()
    fields = dict(item.split(b"=") for item in raw.split())
    return [stamp] + [int(fields[key.encode()]) for key in FIELDS[1:]]


def capture(filename, mode, n):
    env = dict(os.environ, SDL_VIDEODRIVER="wayland")
    with filename.open("x") as out, METRICS.open("rb") as metrics:
        writer = csv.writer(out, lineterminator="\n")
        writer.writerow(FIELDS)
        last = read(metrics.fileno())
        command = [str(Path(__file__).resolve().with_name("preview")), str(n), mode]
        with subprocess.Popen(command, env=env) as proc:
            deadline = time.monotonic() + 10 + n / 15
            try:
                while proc.poll() is None:
                    if time.monotonic() > deadline:
                        raise TimeoutError
                    current = read(metrics.fileno())
                    if current[1:5] != last[1:5]:
                        writer.writerow([a - b for a, b in zip(current, last)])
                        last = current
                    time.sleep(0.00025)
            finally:
                if proc.poll() is None:
                    proc.kill()
        if proc.returncode:
            raise SystemExit("preview failed")


def report(file):
    with file.open() as src:
        rows = [list(map(int, row)) for row in list(csv.reader(src))[1:]]
    print(
        file.name,
        "rows",
        len(rows),
        "full",
        sum(r[1] for r in rows),
        "partial",
        sum(r[2] for r in rows),
        "errors",
        sum(r[4] for r in rows),
    )
    # Discard window creation and teardown at fixed boundaries.
    data = rows[10:-10]
    if not data or any(r[1:5] != [1, 0, 307200, 0] for r in data):
        raise SystemExit("missing, partial or coalesced sample in steady interval")
    n = len(data)
    elapsed = sum(r[0] for r in data)
    print(
        f"steady={n} full_per_s={n*1e9/elapsed:.4f} payload_eff_pct={n*24576000/elapsed*100:.3f}"
    )
    for i in (0, 5, 6, 7):
        times = sorted(r[i] / 1e6 for r in data)
        print(
            FIELDS[i].replace("_ns", "_ms"),
            f"avg={sum(times)/n:.6f}",
            f"p99={times[math.ceil(.99*n)-1]:.6f}",
            f"p999={times[math.ceil(.999*n)-1]:.6f}",
            f"max={times[-1]:.6f}",
        )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("csv", type=Path)
    parser.add_argument("--capture", choices=["nearest", "bayer"])
    parser.add_argument("--frames", type=int, default=1400)
    args = parser.parse_args()
    if args.capture:
        capture(args.csv, args.capture, args.frames)
    report(args.csv)
