#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Read camera footage of flip's GPU counter. Requires ffmpeg and a tight,
upright, rectangular crop around the illuminated display. Never assumes that
SPI completion means a visible frame. This is a screening tool, not metrology."""
import argparse
import math
from pathlib import Path
import subprocess
import sys

W, H = 480, 320


ROWS = (10, 80, 160, 240, 310)


def marker(value):
    crc = 0
    for byte in value.to_bytes(2, "big"):
        crc ^= byte
        for _ in range(8):
            crc = ((crc << 1) ^ (7 if crc & 128 else 0)) & 255
    return 0x2000000B | (value << 4) | (crc << 20)


def decode(frame, bands5=False):
    width = 15 if bands5 else 20

    def row(y):
        value = 0
        for j in range(W // width):
            pos = y * W + j * width + width // 2
            avg = (
                sum(sum(frame[pos + s * W - 3 : pos + s * W + 4]) for s in range(-2, 3))
                / 35
            )
            if 80 < avg < 175:
                return None
            value |= (avg >= 175) << j
        if bands5:
            code = (value >> 4) & 65535
            return code if marker(code) == value else None
        return value

    return tuple(row(y) for y in (ROWS if bands5 else (8, 312)))


def analyze(samples):
    n = unclear = mixed = gaps = back = reappeared = longest = dwell = 0
    prev = last = None
    seen = set()
    for bands in samples:
        n += 1
        if None in bands:
            unclear += 1
        elif len(set(bands)) > 1:
            mixed += 1
        else:
            code = bands[0]
            if prev is not None and code != prev:
                if code < prev:
                    back += 1
                else:
                    gaps += code - prev - 1
                reappeared += code in seen
            dwell = dwell + 1 if last == code else 1
            longest = max(longest, dwell)
            seen.add(code)
            prev = last = code
            continue
        last = None
    return dict(
        camera_samples=n,
        unique_matching_ids=len(seen),
        mixed=mixed,
        unclear=unclear,
        gap_ids=gaps,
        backward=back,
        reappeared=reappeared,
        longest_run_samples=longest,
    )


def check():
    def make(code):
        return b"".join(bytes([255 * ((code >> i) & 1)]) * 20 for i in range(24)) * 16

    for code in [0, 1, 123456, 0xABCDEF, 0xFFFFFF]:
        frame = make(code) + bytes(288 * W) + make(code)
        assert decode(frame) == (code, code)
        assert decode(frame[: -16 * W] + make(code ^ 1)) == (code, code ^ 1)
    assert decode(bytes([125]) * (W * H)) == (None, None)

    def paint(value):
        row = b"".join(bytes([255 * (value >> j & 1)]) * 15 for j in range(32))
        data = bytearray(W * H)
        for y in ROWS:
            data[(y - 7) * W : (y + 7) * W] = row * 14
        return data

    for code in (0, 1, 257, 65535):
        assert decode(paint(marker(code)), True) == (code,) * 5
        for bit in range(32):
            assert decode(paint(marker(code) ^ (1 << bit)), True) == (None,) * 5
    assert decode(bytes(W * H), True) == (None,) * 5
    assert decode(bytes([255]) * (W * H), True) == (None,) * 5
    frame = paint(marker(4))
    frame[150 * W : 170 * W] = paint(marker(5))[150 * W : 170 * W]
    assert decode(frame, True) == (4, 4, 5, 4, 4)
    stats = analyze(
        [(1,) * 5] * 4 + [(3,) * 5, (1,) * 5, decode(frame, True), (None,) * 5]
    )
    assert stats == dict(
        camera_samples=8,
        unique_matching_ids=2,
        mixed=1,
        unclear=1,
        gap_ids=1,
        backward=1,
        reappeared=1,
        longest_run_samples=4,
    )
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
    p.add_argument(
        "--bands5", action="store_true", help="check five CRC bands from flip optical"
    )
    a = p.parse_args()
    if not math.isfinite(a.fps) or a.fps <= 0 or not a.video.is_file():
        p.error("invalid capture rate or file")
    vf = (
        "crop=" + ":".join(map(str, a.crop)) + "," if a.crop else ""
    ) + "scale=480:320,format=gray"
    cmd = [
        "ffmpeg",
        "-nostdin",
        "-xerror",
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

    def samples(stream):
        while data := stream.read(W * H):
            if len(data) != W * H:
                sys.exit("short camera frame")
            yield decode(data, a.bands5)

    with subprocess.Popen(cmd, stdout=subprocess.PIPE) as proc:
        stats = analyze(samples(proc.stdout))
    n = stats["camera_samples"]
    if proc.returncode or not n:
        sys.exit("decode failed")
    # Exclude the first visible ID, which may predate capture.
    rate = max(stats["unique_matching_ids"] - 1, 0) * a.fps / n
    print(" ".join(f"{key}={value}" for key, value in stats.items()))
    print(f"observed_new_ids_s={rate:.6f} assumed_capture_hz={a.fps:g}")
    print("Camera misses, alignment, rolling shutter and exposure can bias all counts.")
