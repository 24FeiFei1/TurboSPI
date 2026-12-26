#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Direct DRM test. One process per timed phase. No desktop or other DRM master."""
import datetime, json, os, signal, subprocess, sys, time
from pathlib import Path
from profile import snapshot

root = Path(__file__).resolve().parents[1]
os.chdir(root)
if len(sys.argv) < 2:
    sys.exit("Provide test duration(s) in seconds")
phases = [int(x) for x in sys.argv[1:]]
assert phases and all(1 <= x <= 86400 for x in phases)
path = (
    root / "results" / ("stress-" + datetime.datetime.now().strftime("%Y%m%d-%H%M%S"))
)
path.mkdir()


def stop(*_):
    raise InterruptedError("stopped")


signal.signal(signal.SIGTERM, stop)
with (path / "progress.jsonl").open("x", buffering=1) as log:

    def record(**kw):
        obj = {"time": datetime.datetime.now().astimezone().isoformat(), **kw}
        print(json.dumps(obj), file=log)
        print(
            obj["time"],
            kw.get("event"),
            kw.get("phase"),
            kw.get("full", ""),
            flush=True,
        )

    try:
        for i, duration in enumerate(phases):
            base = snapshot()
            prev = base
            t = time.monotonic()
            record(event="begin", phase=duration, **base)
            with (path / f"{i}-{duration}s.txt").open("x") as out:
                proc = subprocess.Popen(
                    ["./bench/flip", "gpu", str(duration) + "s"],
                    stdout=out,
                    stderr=subprocess.STDOUT,
                )
                try:
                    while True:
                        try:
                            rc = proc.wait(timeout=10)
                        except subprocess.TimeoutExpired:
                            rc = None
                        cur = snapshot()
                        elapsed = time.monotonic() - t
                        record(
                            event="sample",
                            phase=duration,
                            elapsed=round(elapsed, 3),
                            **cur,
                        )
                        if (
                            cur["temp_mC"] >= 78000
                            or cur["throttle"] & 0xF
                            or any(
                                cur[x] != base[x]
                                for x in ("errors", "spi_errors", "spi_timedout")
                            )
                        ):
                            raise RuntimeError("thermal, power or transfer fault")
                        if rc is not None:
                            if (
                                rc != 0
                                or elapsed < duration
                                or cur["full"] <= base["full"]
                            ):
                                raise RuntimeError(
                                    f"benchmark rc={rc} elapsed={elapsed}"
                                )
                            break
                        if cur["full"] <= prev["full"] or elapsed > duration + 60:
                            raise RuntimeError("stalled")
                        prev = cur
                finally:
                    if proc.poll() is None:
                        proc.terminate()
                        try:
                            proc.wait(5)
                        except subprocess.TimeoutExpired:
                            proc.kill()
                            proc.wait()
            record(
                event="passed",
                phase=duration,
                full=cur["full"] - base["full"],
                elapsed=round(elapsed, 3),
            )
        record(event="complete", phase=phases)
    except BaseException as e:
        record(event="failed", phase=duration, reason=repr(e))
        raise
