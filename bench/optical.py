#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Read camera footage of flip's 24-bit counter. Requires ffmpeg and a tight,
upright, rectangular crop around the illuminated display. Never assumes that
SPI completion means a visible frame. This is a screening tool, not metrology."""
import argparse
from pathlib import Path
import subprocess
import sys

W, H = 480, 320


def decode(frame):
    def row(y):
        value = 0
        for j in range(24):
            pos = y * W + j * 20 + 10
            avg = (
                sum(sum(frame[pos + s * W - 3 : pos + s * W + 4]) for s in range(-2, 3))
                / 35
            )
            if 80 < avg < 175:
                return None
            value |= (avg >= 175) << j
        return value

    return row(8), row(312)


def check():
    def make(code):
        return b"".join(bytes([255 * ((code >> i) & 1)]) * 20 for i in range(24)) * 16

    for code in [0, 1, 123456, 0xABCDEF, 0xFFFFFF]:
        frame = make(code) + bytes(288 * W) + make(code)
        assert decode(frame) == (code, code)
        assert decode(frame[: -16 * W] + make(code ^ 1)) == (code, code ^ 1)
    assert decode(bytes([125]) * (W * H)) == (None, None)
    print("Decoder unit tests passed. No physical measurement.")


if __name__ == "__main__":
    if sys.argv[1:] == ["--self-test"]:
        check()
        sys.exit()
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("video", type=Path)
    p.add_argument(
        "--fps",
        type=float,
        required=True,
        help="actual constant capture fps before slow-motion playback",
    )
    p.add_argument("--crop", type=int, nargs=4, metavar=("W", "H", "X", "Y"))
    a = p.parse_args()
    if a.fps <= 0 or not a.video.is_file():
        p.error("invalid capture rate or file")
    vf = (
        "crop=" + ":".join(map(str, a.crop)) + "," if a.crop else ""
    ) + "scale=480:320,format=gray"
    cmd = [
        "ffmpeg",
        "-v",
        "error",
        "-i",
        str(a.video.resolve()),
        "-vf",
        vf,
        "-fps_mode",
        "passthrough",
        "-f",
        "rawvideo",
        "-",
    ]
    n = unclear = mixed = gaps = back = 0
    prev = None
    seen = set()
    with subprocess.Popen(cmd, stdout=subprocess.PIPE) as proc:
        while True:
            data = proc.stdout.read(W * H)
            if not data:
                break
            if len(data) != W * H:
                sys.exit("short camera frame")
            n += 1
            hi, lo = decode(data)
            if hi is None or lo is None:
                unclear += 1
            elif hi != lo:
                mixed += 1
            else:
                if prev is not None and hi != prev:
                    diff = (hi - prev) % 2**24
                    if diff > 2**23:
                        back += 1
                    else:
                        gaps += diff - 1
                seen.add(hi)
                prev = hi
    if proc.returncode or not n:
        sys.exit("decode failed")
    print(
        f"camera_samples={n} unique_matching_ids={len(seen)} mixed={mixed} unclear={unclear} "
        f"gap_ids={gaps} backward={back} observed_ids_s={len(seen)*a.fps/n:.3f}"
    )
    print("Camera misses, alignment, rolling shutter and exposure can bias all counts.")
