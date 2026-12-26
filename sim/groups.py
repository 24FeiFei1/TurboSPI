#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Check captured RP1 instruction sequences and the proposed strobe schedule."""
import csv
import math
import random
from pathlib import Path

RESULTS = Path(__file__).resolve().parents[1] / "results"


def schedule(mode, ops):
    # One phase per opcode, with the clock held low on a stalled PULL.
    # The RP1 run only exercised the opcodes. Clock levels are a model.
    low = (0x80a0, 0, "tx")
    save = (0xa027, 0, "")
    reply = (0x4020, 0, "rx")
    if mode == "window565":
        plan = [low]
        for i in range(14):
            plan.extend([(0xa047 if i else 0xa027, 0, ""), (0x6061, 1, "")])
        plan.append(reply)
        edges = 14
    elif mode == "burst888":
        plan = [low, save] + [(0x6062, 1 - i % 2, "") for i in range(16)] + [reply]
        edges = 16
    elif mode == "gaptx888":
        plan = [low, (0x6020, 0, ""), low]
        plan += [(0x6064, 0, ""), (0xa042, 1, "")] * 7
        plan.extend([(0x6064, 0, ""), (0x0042, 1, ""), reply])
        edges = 8
    else:
        width = 3 if mode.startswith("three") else 4
        edges = 32 // width
        if "fast" in mode:
            plan = [low] + [(0x6020 + width, 0, ""), (0x4020 + width, 1, "")] * edges
            plan[-1] = (plan[-1][0], 1, "rx")
        else:
            plan = [low, save] + [(0x6060 + width, 0, ""), (0xa042, 1, "")] * edges
            plan.append(reply)
    assert [item[0] for item in plan] == ops
    return plan, edges


def check_clock(mode, ops):
    plan, count = schedule(mode, ops)
    rng = random.Random(1024)
    level = 0
    for _ in range(512):
        word = rng.getrandbits(32)
        samples = []
        osr = word
        data = None
        width = 3 if mode.startswith("three") else 2 if mode == "burst888" else 4
        mask = (1 << width) - 1
        for op, phase, wait in plan:
            # The first MOV in each window and the later MOVs read the
            # same bit positions. Use a hypothetical pad view of that bus.
            if mode == "window565" and op in (0xa027, 0xa047):
                data = (osr & 1) | ((osr >> 13) & 2)
            if op in (0x6061, 0x6062, 0x6063, 0x6064, 0x6023, 0x6024):
                if op != 0x6061:
                    data = osr & mask
                osr >>= op & 31
            cycles = 1 + (rng.randrange(256) if wait else 0)
            if wait == "tx":
                assert not phase
            for tick in range(cycles):
                if phase != level and (phase or mode == "burst888"):
                    assert tick == 0 and data is not None
                    samples.append(data)
                level = phase
        if mode == "window565":
            expected = [((word >> j) & 1) | (((word >> (j + 14)) & 1) << 1)
                        for j in range(14)]
        else:
            expected = [(word >> (width * j)) & mask for j in range(count)]
        assert samples == expected
    return count


def check_samples():
    modes = set()
    for tag in ("group", "sdr", "shift", "tx"):
        lines = (RESULTS / f"pio-{tag}.txt").read_text().splitlines()
        assert len(lines) % 6 == 0
        for i in range(0, len(lines), 6):
            row = dict(t.split("=", 1) for line in lines[i:i + 6]
                       for t in line.split() if "=" in t)
            name = row["mode"]
            assert name not in modes
            modes.add(name)
            with (RESULTS / f"{name}.csv").open() as f:
                data = [(int(k), float(t)) for k, t in csv.reader(f)]
            assert len(data) == int(row["blocks"]) == 1200
            assert all(n == j + 1 and 0 < t < 1000 for j, (n, t) in enumerate(data))
            times = sorted(t for _, t in data)
            assert times[-1] == float(row["max_ms"])
            for p, key in [(0.99, "p99_ms"), (0.999, "p999_ms")]:
                assert times[math.ceil(p * len(times)) - 1] == float(row[key])
            assert sum(t > 1000 / 60 for t in times) == int(row["over_16.667ms"])
            assert abs(sum(times) / 1000 - float(row["elapsed_s"])) < 0.00001
            assert row["GPIO"] == "none" and row["starved_words"] == "32"
            assert row["checked_frames"] == "4" and row["gpu_pack"] == "1"
            expected = "symbol_echo_pass" if "fast" in name else "word_echo_pass"
            assert row["verification"] == ("token_only" if name == "gaptx888" else expected)
            size = int(row["payload_bytes"])
            assert size == 480 * 320 * {"565": 16, "666": 18, "888": 24}[name[-3:]] // 8
            words = math.ceil(8 * size / int(row["group_bits"]))
            assert int(row["bytes_each"]) == 4 * (words + (name == "gaptx888"))
            rate = len(times) / float(row["elapsed_s"])
            assert abs(rate - float(row["blocks_s"])) < .00051
            assert abs(rate * size * 8e-6 - float(row["Mbit_s"])) < .00052
    return modes


if __name__ == "__main__":
    names = check_samples() - {"window666", "window888"}
    for line in (RESULTS / "group-ops.txt").read_text().splitlines():
        name, label, *words = line.split()
        names.remove(name)
        assert label == "ops"
        n = check_clock(name, [int(w, 16) for w in words])
        print(name, "modeled sampling edges per word", n)
    assert not names
    with (RESULTS / "timing.csv").open() as f:
        rows = list(csv.DictReader(f))
    expected = {(str(b), str(w), str(s)) for s in range(1, 6)
                for b, w in [(16, 1), (16, 2), (18, 2), (24, 2), (24, 3), (24, 4)]}
    for r in rows:
        expected.remove((r["bpp"], r["group"], r["seed"]))
        period = 1000 / float(r["target_MHz"])
        assert abs(period - float(r["core_ns"]) - float(r["model_slack_ns"])) < .001
    assert not expected
