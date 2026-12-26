#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Generate self-contained SVGs from the recorded full-frame tests."""
from pathlib import Path
from xml.sax.saxutils import escape

root = Path(__file__).resolve().parents[1]
out = root / "assets/graphics"
out.mkdir(parents=True, exist_ok=True)
white, muted, purple, green = "#F8F6FF", "#BDB8D5", "#C4A7FF", "#5CE6A9"


def text(x, y, label, size=20, fill=white, bold=False, anchor="start", mono=False):
    font = "DejaVu Sans Mono,monospace" if mono else "DejaVu Sans,Arial,sans-serif"
    return f'<text x="{x}" y="{y}" fill="{fill}" font-family="{font}" font-size="{size}" font-weight="{700 if bold else 400}" text-anchor="{anchor}">{escape(str(label))}</text>'


def box(x, y, w, h, r, color, edge="none"):
    return f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="{color}" stroke="{edge}"/>'


def line(x, y, x2, y2, color="#36304D", w=1):
    return f'<path d="M{x} {y} L{x2} {y2}" stroke="{color}" stroke-width="{w}" fill="none"/>'


def save(name, h, title, desc, body):
    s = f"""<svg xmlns="http://www.w3.org/2000/svg" width="1120" height="{h}" viewBox="0 0 1120 {h}" role="img" aria-labelledby="title desc">
<title id="title">{escape(title)}</title><desc id="desc">{escape(desc)}</desc>
<defs>
<linearGradient id="bg" x1="0%" y1="0%" x2="100%" y2="85%"><stop stop-color="#211938"/><stop offset=".58" stop-color="#131124"/><stop offset="1" stop-color="#100E1C"/></linearGradient>
<linearGradient id="bar"><stop stop-color="#7944E8"/><stop offset=".55" stop-color="#A36BFA"/><stop offset="1" stop-color="#D3AEFF"/></linearGradient>
</defs>
{box(1,1,1118,h-2,24,'url(#bg)','#4A3A6A')}
{body}
</svg>
"""
    (out / (name + ".svg")).write_text(s)


def head(tag, title, units):
    return (
        text(44, 47, tag, 17, purple, True, mono=True)
        + text(44, 92, title, 32, white, True)
        + text(1074, 91, units, 18, muted, anchor="end", mono=True)
        + line(44, 119, 1076, 119)
    )


def chart(name, tag, title, units, rows, limit, goal, caption, note):
    h = 240 + len(rows) * 59
    s = head(tag, title, units)
    left, width = 315, 626
    ref = round(left + width * goal / limit, 2)
    s += text(ref, 151, caption, 17, green, True, "middle", True)
    for i, (name_, number, precision) in enumerate(rows):
        y = 186 + i * 59
        s += text(45, y + 7, name_, 21, white)
        s += box(left, y - 11, width, 22, 11, "#332B4A")
        s += box(left, y - 11, round(width * number / limit, 2), 22, 11, "url(#bar)")
        s += text(1074, y + 8, f"{number:.{precision}f}", 23, white, True, "end", True)
    s += line(ref, 160, ref, y + 24, green, 3)
    s += text(45, h - 29, note, 17, muted)
    save(
        name,
        h,
        title,
        caption + ". " + note + " " + ", ".join(f"{k} {v:.{p}f}" for k, v, p in rows),
        s,
    )


def rows(file, prefix):
    return [
        dict(t.split("=", 1) for t in line.split() if "=" in t)
        for line in (root / "results" / file).read_text().splitlines()
        if line.startswith(prefix)
    ]


base = rows("baseline.txt", "spidev")[-1]
gpu = rows("flip.txt", "test=gpu")
sample = rows("long-sample.txt", "test=gpu")[0]
assert (
    sample["n"] == sample["full"] == "1200"
    and sample["errors"] == "0"
    and sample["partial"] == "0"
)
assert int(sample["payload_bytes"]) == 1200 * 307200
trials = [
    ("spidev · 4 KiB", base),
    ("XR24 · serial", gpu[0]),
    ("XR24 · pipelined", gpu[1]),
    ("RG16 · pipelined", gpu[3]),
    ("RG16 · 1,200 frames", sample),
]
chart(
    "measured",
    "MEASURED   /   RP1 SPI0",
    "Full-frame throughput",
    "frames / s",
    [(k, float(v.get("updates_s", v.get("fps"))), 3) for k, v in trials],
    68,
    60,
    "60 FPS TARGET",
    "480 × 320 RGB565 at 100 MHz. Completed host transfers only. Workloads and run lengths differ.",
)
chart(
    "ceiling",
    "THEORETICAL   /   SINGLE DATA LINE",
    "SPI payload ceiling",
    "frames / s",
    [
        (f"{mhz} MHz", mhz * 1e6 / (480 * 320 * 16), 2)
        for mhz in [100, 125, 150, 160, 180]
    ],
    80,
    60,
    "60 FPS TARGET",
    "No command or idle time. Only the 100 MHz row corresponds to an attainable clock on this setup.",
)
chart(
    "interval",
    "MEASURED   /   HOST TIMING",
    "Mean transfer interval",
    "ms / frame",
    [
        (k, float(v["seconds"]) * 1000 / int(v.get("full", v.get("complete"))), 3)
        for k, v in trials
    ],
    30,
    1000 / 60,
    "16.67 ms BUDGET",
    "Lower is better. Elapsed time per completed frame includes host work. Optical latency is unknown.",
)
# The mean, quantiles and wire floor are distinct reference values.
chart(
    "timing",
    "MEASURED   /   1,200 FRAMES",
    "Time per full frame",
    "milliseconds",
    [
        ("Pixel transfer · mean", float(sample["pixel_ms"]), 3),
        ("Driver flush · mean", float(sample["flush_ms"]), 3),
        ("Host interval · P95", float(sample["p95_ms"]), 3),
        ("Host interval · P99", float(sample["p99_ms"]), 3),
    ],
    28,
    1000 / 60,
    "16.67 ms BUDGET",
    "Flush includes the pixel transfer. Host percentiles measure completion events. Do not add the rows.",
)


def arrow(x, y):
    return f'<path d="M{x} {y}h30m-8 -8 8 8-8 8" fill="none" stroke="#A784FB" stroke-width="3" stroke-linejoin="round"/>'


def node(x, y, w, title, sub, focus=False):
    return (
        box(
            x,
            y,
            w,
            92,
            13,
            "#352558" if focus else "#241E38",
            "#9764F8" if focus else "#534568",
        )
        + text(x + w / 2, y + 38, title, 21, white, True, "middle")
        + text(x + w / 2, y + 67, sub, 16, purple if focus else muted, False, "middle")
    )


s = head("DATA PATH   /   480 × 320", "Direct rendering to SPI", "RGB565")
for i, (label, detail) in enumerate(
    [
        ("V3D GPU", "GBM + EGL"),
        ("DRM / KMS", "Atomic commit"),
        ("TurboSPI", "Staging copy"),
        ("RP1 DMA", "SPI0 · 16 bits"),
        ("LCD module", "CE0 · D/C · reset"),
    ]
):
    x = 40 + i * 218
    s += node(x, 156, 168, label, detail, i == 2)
    if i < 4:
        s += arrow(x + 178, 201)
s += text(
    43,
    294,
    "One 307,200-byte pixel transfer per full frame. Completion is counted at the SPI controller.",
    19,
    muted,
)
save(
    "pipeline",
    334,
    "Direct rendering to SPI",
    "V3D renders to GBM. DRM passes the framebuffer to TurboSPI. RP1 DMA feeds SPI0 and the display.",
    s,
)
s = head("ARCHITECTURE   /   INPUT TO OUTPUT", "Two ways to feed an SPI display", "")
for j, (label, a, b, c) in enumerate(
    [
        (
            "fbcp-ili9341",
            ("DispmanX", "Display snapshot"),
            ("Userspace", "Diff and schedule"),
            ("BCM SPI", "DMA or polling"),
        ),
        (
            "TurboSPI",
            ("DRM plane", "Atomic commit"),
            ("Kernel driver", "RGB565 staging"),
            ("RP1 SPI0", "Linux SPI and DMA"),
        ),
    ]
):
    y = 151 + j * 119
    s += text(45, y + 53, label, 21, purple if j else white, True)
    for i, v in enumerate([a, b, c]):
        x = 246 + i * 292
        s += node(x, y, 244, *v, j == 1)
        if i < 2:
            s += arrow(x + 253, y + 46)
s += text(
    45,
    413,
    "The fbcp-ili9341 path is a source comparison. It was not benchmarked on Raspberry Pi 5.",
    18,
    muted,
)
save(
    "architecture",
    450,
    "Capture and direct KMS architectures",
    "fbcp-ili9341 uses a display snapshot. TurboSPI takes a DRM plane directly.",
    s,
)
