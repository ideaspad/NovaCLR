"""python -B measure.py PREPARED_DIR NEW_RESULT_DIR

Run only after the DHE routing tests pass. Every group must pass the separate
instrumented run before starting untraced timing. Failures exit nonzero, with
completed processes and their raw output retained. This is not reference v1.
"""

import argparse
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import platform
import random
from statistics import median
import subprocess
from uuid import uuid4

from prepare import SCENARIOS, digest


MODES = ("ir", "aot", "mixed")


def expected(change):
    checksum = 0
    for n in range(1_000_000):
        method = n % 1000
        if method >= 100:
            method = 0
        checksum += (((n % 1024 + method + 2) * (5 if method == change else 3)) ^ 31)
    return checksum


def sample(folder, output, manifest, name, mode, config, iteration, checksum):
    binary = name if mode == "aot" else "base"
    exe = folder / config / (binary + ".exe")
    candidate = folder / name / "Rules.dll"
    if (digest(exe) != manifest[config][binary]["exe_sha256"]
            or digest(candidate) != manifest["variants"][name]["dll_sha256"]):
        raise ValueError("Build artifacts changed")
    change = SCENARIOS[name]
    result = subprocess.run([exe, folder / "base/Rules.dll", candidate, mode, str(change)],
                            cwd=folder, capture_output=True, text=True, timeout=240)
    key = f"{config}-{iteration}-{name}-{mode}"
    (output / (key + ".txt")).write_text(result.stdout + result.stderr, encoding="utf-8")
    result.check_returncode()
    setup, *batches, peak = [line.split() for line in result.stdout.splitlines()]
    if setup[0] != "setup" or peak[0] != "peak" or len(batches) != (1 if config == "count" else 16):
        raise ValueError("Incomplete process output")
    times = []
    for label, duration, actual, compiled, interpreted in batches:
        if label != "batch" or int(actual) != checksum or int(duration) <= 0:
            raise ValueError(f"Invalid batch in {key}")
        if config == "count":
            mixed = {"base": 0, "cold": 1000, "hot": 901000}
            ir = {"ir": 1_000_000, "aot": 0, "mixed": mixed[name]}[mode]
            if (int(compiled), int(interpreted)) != (1_000_000 - ir, ir):
                raise ValueError(f"Wrong backend in {key}")
        times.append(int(duration))
    return {"id": str(uuid4()), "scenario": name, "mode": mode, "round": iteration,
            "config": config, "load_ns": int(setup[1]), "setup_ns": int(setup[2]),
            "analysis_within_setup_ns": int(setup[3]), "slot_payload_bytes": int(setup[4]),
            "peak_working_set_bytes": int(peak[1]), "batch_ns": times,
            "median_ns": median(times[5:]) if config == "release" else None,
            "checksum": checksum, "observed_aot": int(compiled) if config == "count" else None,
            "observed_ir": int(interpreted) if config == "count" else None}


def stats(values):
    center = median(values)
    return {"values": values, "median": center,
            "relative_mad": median(abs(x - center) for x in values) / center}


def compare(records):
    report = {}
    for name in SCENARIOS:
        times = {mode: [r["median_ns"] for r in records if r["config"] == "release" and
                        r["mode"] == mode and r["scenario"] == name] for mode in MODES}
        row = {mode: stats(values) for mode, values in times.items()}
        for base in ("aot", "ir"):
            pairs = list(zip(times["mixed"], times[base], strict=True))
            row["mixed_over_" + base] = stats([x / y for x, y in pairs])
            row["mixed_minus_" + base + "_ns"] = [x - y for x, y in pairs]
        report[name] = row
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("prepared_dir", type=Path)
    parser.add_argument("new_result_dir", type=Path)
    args = parser.parse_args()
    output = args.new_result_dir.resolve()
    output.mkdir()
    folder = args.prepared_dir.resolve()
    manifest = json.loads((folder / "build.json").read_text(encoding="utf-8"))
    rng = random.Random(37)
    expected_sums = {name: expected(change) for name, change in SCENARIOS.items()}
    records = []
    result = {"run_id": str(uuid4()), "started_utc": datetime.now(timezone.utc).isoformat(),
              "cpu": platform.processor(), "logical_processors": os.cpu_count(),
              "os": platform.platform(), "seed": 37, "driver_sha256": digest(Path(__file__)),
              "manifest": manifest, "processes": records}
    for iteration in range(8):
        config = "count" if iteration == 0 else "release"
        order = [(name, mode) for name in SCENARIOS for mode in MODES]
        rng.shuffle(order)
        for name, mode in order:
            records.append(sample(folder, output, manifest, name, mode, config,
                                  iteration, expected_sums[name]))
        print("Completed", config, iteration, flush=True)
    result["paired_ns"] = compare(records)
    (output / "report.json").write_text(json.dumps(result, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
