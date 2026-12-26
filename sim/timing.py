#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Estimate internal delays with the Debian nextpnr-gowin 0.7 backend."""
import csv
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

DEVICE = "GW1NZ-LV1QN48C6/I5"
SOURCE = Path(__file__).with_name("receiver.v").resolve()


def run(args, cwd):
    result = subprocess.run(args, cwd=cwd, text=True, capture_output=True)
    if result.returncode:
        sys.exit(result.stdout + result.stderr)
    return result.stderr


def measure(folder, bpp, width, freq):
    net = folder / "net.json"
    report = folder / "report.json"
    (folder / "receiver.v").write_bytes(SOURCE.read_bytes())
    run(["yosys", "-p", f"read_verilog receiver.v; chparam -set BPP {bpp} "
         f"-set WIDTH {width} receiver; synth_gowin -family gw1n -top receiver "
         "-nowidelut -noabc9 -json net.json"], folder)
    cells = json.loads(net.read_text())["modules"]["receiver"]["cells"]
    counts = [sum(c["type"].startswith(t) for c in cells.values())
              for t in ("DFF", "LUT", "ALU")]
    for seed in range(1, 6):
        log = run([os.environ.get("NEXTPNR", "nextpnr-gowin"), "--device", DEVICE,
                   "--json", net.name, "--freq", str(freq), "--seed", str(seed),
                   "--timing-allow-fail", "--report", report.name], folder)
        if "Device:GW1NZ-1 Package:QFN48 Speed:C6/I5" not in log:
            raise ValueError("Unexpected package or speed grade")
        stats = json.loads(report.read_text())
        clock, = stats["fmax"].values()
        paths = stats["critical_paths"]
        core, = [p["path"] for p in paths if p["from"] == p["to"]
                 and p["from"].startswith("posedge")]
        delay = sum(s["delay"] for s in core)
        route = sum(s["delay"] for s in core if s["type"] == "routing")
        setup = sum(s["delay"] for s in core if s["type"] == "setup")
        if abs(delay * clock["achieved"] - 1000) > 0.1 or clock["constraint"] != freq:
            raise ValueError("Unmatched critical path")
        io = [max(sum(s["delay"] for s in p["path"]) for p in paths
                  if p[side] == "<async>") for side in ("from", "to")]
        yield [bpp, width, freq, seed, *counts, stats["utilization"]["SLICE"]["used"],
               *(f"{v:.3f}" for v in (delay, route, setup, 1000 / freq - delay,
                                       clock["achieved"], *io)),
               int("Non clock source, skip" in log), core[-1]["to"]["cell"]]


if __name__ == "__main__":
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow("bpp group target_MHz seed ff lut alu slices core_ns route_ns "
                    "setup_ns model_slack_ns model_MHz async_in_ns async_out_ns "
                    "global_skipped endpoint".split())
    with tempfile.TemporaryDirectory() as scratch:
        for bits, group, mhz in [(16, 1, 160), (16, 2, 100), (18, 2, 100),
                                 (24, 2, 200), (24, 4, 100), (24, 3, 100)]:
            writer.writerows(measure(Path(scratch), bits, group, mhz))
            sys.stdout.flush()
