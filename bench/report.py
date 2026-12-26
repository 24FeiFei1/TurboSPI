#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Read either a live or a completed TurboSPI run without changing it."""
import json, sys
from pathlib import Path

results = Path(__file__).resolve().parents[1] / "results"
if len(sys.argv) > 1:
    p = Path(sys.argv[1])
else:
    p = max(results.glob("stress-*/progress.jsonl"), default=None)
    if not p:
        sys.exit("No endurance samples found.")
if p.is_dir():
    p = p / "progress.jsonl"
lines = p.read_text().splitlines(keepends=True)
events = [json.loads(l) for l in lines if l.endswith("\n")]
print(p.parent.name)
if not events:
    sys.exit("no complete samples")
base = None
for e in events:
    if e["event"] == "begin":
        base = e
        samples = [e]
    elif e["event"] == "sample":
        samples.append(e)
    if base is not None and (e["event"] in ("passed", "failed") or e is events[-1]):
        last = samples[-1]
        delta = lambda k: last[k] - base[k]
        elapsed = last.get("elapsed", 0)
        print(
            f"phase={base['phase']}s sampled={elapsed:.1f}s full_incl_setup={delta('full')} "
            f"mean_incl_setup={delta('full')/elapsed if elapsed else 0:.3f}/s "
            f"errors={delta('errors')} spi_errors={delta('spi_errors')} timeouts={delta('spi_timedout')} "
            f"peak={max(x['temp_mC'] for x in samples)/1000:.2f}C "
            f"throttle_masks={sorted(set(hex(x['throttle']) for x in samples))} "
            f"status={e['event'] if e['event'] in ('passed','failed') else 'unconfirmed'}"
        )
        base = None
print(
    "last_event", events[-1]["time"], events[-1]["event"], events[-1].get("reason", "")
)
for f in sorted(p.parent.glob("*s.txt")):
    for line in f.read_text().splitlines():
        if line.startswith("test="):
            print(f.name, line)
