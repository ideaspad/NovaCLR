"""Acquire or replay a diagnostic GC run. No production benchmark comparison."""

import argparse
import datetime
import hashlib
import json
from pathlib import Path
import platform
import random
import statistics
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[2]
INPUTS = ["src/gc/heap.h", "src/gc/heap.cpp",
          "tests/gc/diagnostic.cpp", "tests/gc/diagnostic.py"]
CASES = [(n, us) for n in (1024, 8192, 65536) for us in (0, 250, 500, 1000)]
CASES.extend((n, pattern) for n in (64, 4096) for pattern in (0, 1))
random.Random(37).shuffle(CASES)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check(valid, label):
    if not valid:
        raise ValueError(label)


def acquire(executable, output):
    import winreg

    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE,
                        r"HARDWARE\DESCRIPTION\System\CentralProcessor\0") as key:
        cpu = winreg.QueryValueEx(key, "ProcessorNameString")[0].strip()
    metadata = {
        "type": "NovaCLR GC Windows x64 direct kernel diagnostic",
        "utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
        "os": platform.platform(), "cpu": cpu, "python": platform.python_version(),
        "base": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT,
                                        timeout=15, text=True).strip(),
        "inputs": {path: digest(ROOT / path) for path in INPUTS},
        "exe_sha256": digest(executable), "seed": 37,
    }
    with output.open("x", encoding="utf-8") as stream:
        print(json.dumps(metadata), file=stream)
        for count, mode in CASES:
            result = subprocess.run([str(executable), str(count), str(mode)],
                                    check=True, capture_output=True, text=True, timeout=120)
            rows = [list(map(int, line.split())) for line in result.stdout.splitlines()]
            print(json.dumps([count, mode, rows], separators=(",", ":")), file=stream, flush=True)


def report(count, mode, rows):
    if count in (64, 4096):
        check(len(rows) == 16, "array sample count")
        check(all(ns > 0 and total == (count - 1) * (1 << 19) for ns, total in rows),
              "array checksum")
        ns = [row[0] for row in rows[5:]]
        print(f"array={count} permuted={mode} median={statistics.median(ns) / 2**20:.3f} ns/item")
        return
    check(len(rows) == 101, "graph sample count")
    cpu, peak, full, partial, fallback, reclaimed, frontier = rows[0]
    check(cpu >= 0 and peak > 0 and reclaimed == count * 25 and frontier == count, "heap stats")
    check((full, partial, fallback) == ((0, 100, 0) if mode else (100, 0, 0)), "path")
    requests = []
    slices = []
    publish = 0
    debt = 0
    for allocation, request, pending, *times in rows[1:]:
        check(all(t > 0 for t in times) and allocation > 0 and request >= max(1, sum(times)),
              "time interval")
        check(bool(times) == bool(mode) and len(times) <= count // 128, "slice count")
        check(0 <= pending < count and pending % 128 == 0 and bool(pending) == (len(times) > 1),
              "pending after first slice")
        publish += allocation
        requests.append(request)
        slices.extend(times)
        debt = max(debt, pending)
    excess = sum(t > mode * 1000 for t in slices)
    print(f"roots={count} us={mode} cpu_ms={cpu/1e6:.3f} peak_MiB={peak/2**20:.2f} "
          f"publish_Mobj_s={25*count*1000/publish:.3f} "
          f"request_p50_ms={sorted(requests)[49]/1e6:.3f} max_ms={max(requests)/1e6:.3f} "
          f"slice_max_ms={max(slices, default=0)/1e6:.3f} excess={excess}/{len(slices)} "
          f"pending_max={debt}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("record", type=Path)
    parser.add_argument("--exe", type=Path, help="Collect into a new file, otherwise replay.")
    args = parser.parse_args()
    if args.exe:
        acquire(args.exe.resolve(strict=True), args.record)
    lines = args.record.read_text(encoding="utf-8").splitlines()
    check(len(lines) == 1 + len(CASES), "missing or extra cases")
    header = json.loads(lines[0])
    check(header["seed"] == 37 and set(header["inputs"]) == set(INPUTS), "header")
    print(header["utc"], header["os"], header["cpu"])
    for path, sha in header["inputs"].items():
        if sha != digest(ROOT / path):
            print(f"Current bytes differ from recorded input {path}", file=sys.stderr)
    for (n, variant), line in zip(CASES, lines[1:], strict=True):
        count, mode, rows = json.loads(line)
        check((count, mode) == (n, variant), "case order")
        report(count, mode, rows)


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as error:
        print(error.stderr, file=sys.stderr)
        raise SystemExit(error.returncode) from error
