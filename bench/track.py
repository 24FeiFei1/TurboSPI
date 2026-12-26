#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Track a bright rectangular panel against a dark background. Bit zero at the top."""
import argparse
import csv
from collections import Counter
import json
from pathlib import Path
import subprocess

import cv2 as cv
import numpy as np

from optical import ROWS, analyze, marker


def track(frame):
    mask = cv.inRange(frame, (0, 0, 0), (145, 145, 145))
    contours = cv.findContours(255 - mask, cv.RETR_EXTERNAL, cv.CHAIN_APPROX_NONE)[0]
    if not contours:
        return None
    contour = max(contours, key=cv.contourArea)
    if cv.contourArea(contour) < 0.06 * mask.size:
        return None
    hull = cv.convexHull(contour)
    polygon = cv.approxPolyDP(hull, 0.022 * cv.arcLength(hull, True), True)
    if len(polygon) != 4:
        return None
    # Portrait footage. Bit zero at the top. The five rows are symmetric.
    pts = polygon.reshape(4, 2)
    pts = np.roll(pts, -pts.sum(axis=1).argmin(), axis=0)
    if cv.contourArea(pts, oriented=True) < 0:
        pts = pts[[0, 3, 2, 1]]
    # Fit the long edges. A dark corner can move a hull vertex inward.
    lines = []
    for i in range(4):
        a, b = pts[i], pts[(i + 1) % 4]
        axis = (b - a) / np.linalg.norm(b - a)
        points = contour[:, 0, :]
        along = (points - a) @ axis
        offset = (points - a) @ np.array([-axis[1], axis[0]])
        edge = points[
            (along > 15) & (along < np.linalg.norm(b - a) - 15) & (abs(offset) < 12)
        ]
        if len(edge) < 45:
            return None
        dx, dy, x, y = cv.fitLine(edge, cv.DIST_HUBER, 0, 0.02, 0.02).flatten()
        lines.append([dy, -dx, dx * y - dy * x])
    corners = np.cross(np.roll(lines, 1, axis=0), lines)
    if np.any(abs(corners[:, 2]) < 0.5):
        return None
    pts = corners[:, :2] / corners[:, 2, None]
    src = np.float32([[0, 0], [320, 0], [320, 480], [0, 480]])
    matrix = cv.getPerspectiveTransform(src, np.float32(pts))
    xx, yy = np.meshgrid(ROWS, np.arange(32) * 15 + 7.5)
    grid = np.stack([xx, yy], -1).astype("float32")
    xy = cv.perspectiveTransform(grid, matrix)
    gray = cv.cvtColor(frame, cv.COLOR_BGR2GRAY)
    gray = cv.blur(gray, (3, 3))
    values = cv.remap(gray, xy, None, cv.INTER_LINEAR)
    return tuple(read_band(row) for row in values.T)


def read_band(values):
    if ((values > 80) & (values < 165)).any():
        return None
    word = int.from_bytes(
        np.packbits(values >= 165, bitorder="little").tobytes(), "little"
    )
    code = word >> 4 & 65535
    return code if marker(code) == word else None


def extract(path, out):
    meta = json.loads(
        subprocess.check_output(
            [
                "ffprobe",
                "-v",
                "error",
                "-select_streams",
                "v:0",
                "-show_entries",
                "packet=pts_time",
                "-of",
                "json",
                str(path),
            ]
        )
    )
    pts = sorted(round(float(p["pts_time"]) * 1e6) for p in meta["packets"])
    cap = cv.VideoCapture(str(path))
    if not cap.isOpened():
        raise ValueError("video unavailable")
    csvout = csv.writer(out, lineterminator="\n")
    csvout.writerow(["pts_us", "A", "B", "C", "D", "E"])
    for stamp in pts:
        valid, frame = cap.read()
        if not valid:
            raise ValueError("fewer decoded frames than timestamps")
        csvout.writerow([stamp, *(track(frame) or [None] * 5)])
    if cap.read()[0]:
        raise ValueError("excess frames")
    cap.release()


def report(file):
    with file.open() as data:
        rows = list(csv.reader(data))[1:]
    pts = np.array([int(row[0]) for row in rows])
    bands = [tuple(int(i) if i else None for i in row[1:]) for row in rows]
    if not bands or any(len(row) != 5 for row in bands):
        raise ValueError("expected five bands")
    print("samples", len(bands))
    print("complete_matches", analyze(bands)["unique_matching_ids"])
    for k in range(1, 6):
        ids = sorted(
            set(v for b in bands for v in b if v is not None and b.count(v) >= k)
        )
        print("same_sample_support", k, "unique", len(ids), "range", ids[:1], ids[-1:])
    diffs = Counter(max(s) - min(s) for b in bands if len(s := set(b) - {None}) > 1)
    print("mixed_id_delta_counts", sorted(diffs.items()))
    print(
        "pts_gaps_index_us",
        [(i + 1, int(dt)) for i, dt in enumerate(np.diff(pts)) if dt > 50000],
    )
    first = []
    for j in range(5):
        pairs = [(i, b[j]) for i, b in enumerate(bands) if b[j] is not None]
        seen = {}
        for i, value in pairs:
            seen.setdefault(value, i)
        first.append(seen)
        if len(pairs) < 2:
            continue
        slope = np.polyfit(*zip(*pairs), deg=1)[0]
        backwards = sum(y[1] < x[1] for x, y in zip(pairs, pairs[1:]))
        print(
            "band",
            "ABCDE"[j],
            "valid",
            len(pairs),
            "distinct",
            len(seen),
            "reversals",
            backwards,
            f"id_per_sample={slope:.8f} conditional_at_240={240*slope:.4f}",
        )
    common = set.intersection(*map(set, first))
    distances = Counter(
        max(s[c] for s in first) - min(s[c] for s in first) for c in common
    )
    print(
        "observed_on_all_bands",
        len(common),
        "first_occurrence_span_samples",
        sorted(distances.items()),
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("csv", type=Path)
    p.add_argument("--video", type=Path)
    args = p.parse_args()
    cv.setNumThreads(1)
    if args.video:
        with args.csv.open("x") as out:
            extract(args.video.resolve(), out)
    report(args.csv)
