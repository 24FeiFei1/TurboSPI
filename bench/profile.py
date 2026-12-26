#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Run a workload and report host and kernel counter deltas (whole machine)."""
import glob, json, subprocess, sys, time
from pathlib import Path

spi = Path("/sys/bus/spi/devices/spi0.0")
gpu = Path(glob.glob("/sys/class/drm/card[0-9]*/device/gpu_stats")[0])


def snapshot():
    data = dict(item.split("=") for item in (spi / "metrics").read_text().split())
    for name in [
        "errors",
        "timedout",
        "bytes_tx",
        "transfers",
        "transfer_bytes_histo_65536+",
    ]:
        data["spi_" + name] = (spi / "statistics" / name).read_text()
    for line in Path("/proc/interrupts").read_text().splitlines():
        if "dw_axi_dmac" in line or "1f00050000.spi" in line:
            data[line.split()[-1]] = sum(map(int, line.split()[1:5]))
    for line in gpu.read_text().splitlines()[1:]:
        queue, stamp, jobs, busy = line.split()
        data[queue + "_jobs"] = jobs
        data[queue + "_ns"] = busy
    cpu = list(map(int, Path("/proc/stat").read_text().splitlines()[0].split()[1:9]))
    data.update(ticks=sum(cpu), idle=cpu[3] + cpu[4])
    data["temp_mC"] = Path("/sys/class/thermal/thermal_zone0/temp").read_text()
    data["throttle"] = int(
        subprocess.check_output(["vcgencmd", "get_throttled"]).split(b"=")[1], 16
    )
    return {k: int(v) for k, v in data.items()}


if __name__ == "__main__":
    a = snapshot()
    start = time.monotonic()
    rc = subprocess.run(sys.argv[1:]).returncode
    duration = time.monotonic() - start
    b = snapshot()
    diff = {k: b[k] - v for k, v in a.items()}
    for k in ("effective_hz", "temp_mC", "throttle"):
        diff[k] = b[k]
    diff["elapsed"] = round(duration, 5)
    diff["system_cpu_pct"] = round(100 * (1 - diff["idle"] / max(1, diff["ticks"])), 3)
    diff["v3d_render_queue_pct"] = round(diff["render_ns"] * 1e-7 / duration, 3)
    print(json.dumps(dict(cmd=sys.argv[1:], rc=rc, **diff)), flush=True)
    sys.exit(rc or int(any(diff[k] for k in ["errors", "spi_errors", "spi_timedout"])))
