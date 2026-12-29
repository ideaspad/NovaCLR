"""Collect (--collect) in x64 Developer PowerShell or replay a service diagnostic.

python -B tests/semantics/metrics/diagnostic.py --collect NEW.json
python -B tests/semantics/metrics/diagnostic.py NEW.json

One rotation of six batches per process. No warmup removal or outlier filtering.
This is not a managed workload, a cross-runtime comparison or benchmark v1.
"""

import argparse
import datetime
import hashlib
import json
from pathlib import Path
import platform
import re
import statistics
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[3]
HERE = "tests/semantics/metrics"
SERVICES = ["gc/heap", "vm/semantics/instances", "vm/semantics/span", "vm/semantics/exceptions"]
SOURCES = [f"{HERE}/diagnostic.cpp"] + [f"src/{service}.cpp" for service in SERVICES]
INPUTS = SOURCES + [f"src/{service}.h" for service in SERVICES] + [f"{HERE}/diagnostic.py"]
OPTIONS = ["/EHsc", "/W4", "/WX", "/std:c++17", "/O2", "/DNDEBUG", "/utf-8"]
CASES = ["dedicated", "shared", "span", "unwind-0", "unwind-1024", "unwind-16"]
ROUNDS = 7
FORMAT = "novaclr-semantics-service-diagnostic-1"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check(condition, label):
    if not condition:
        raise ValueError(label)


def decode(line):
    case, *fields = line.split()
    values = list(map(int, fields))
    if case in ("dedicated", "shared"):
        names = ["first_ns", "steady_ns", "hits", "keys"]
    elif case == "span":
        names = ["read_ns", "sum", "live_arrays"]
    else:
        check(case == "unwind", "unknown service")
        case += "-" + str(values.pop(0))
        names = ["normal_ns", "throw_ns", "resumed", "caught", "finally_steps",
                 "writes", "allocated", "reclaimed"]
    return {"case": case, **dict(zip(names, values, strict=True))}


def collect():
    import winreg

    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE,
                        r"HARDWARE\DESCRIPTION\System\CentralProcessor\0") as key:
        cpu = winreg.QueryValueEx(key, "ProcessorNameString")[0].strip()
    sources = {name: digest(ROOT / name) for name in INPUTS}
    base = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT,
                                   text=True, timeout=60).strip()
    with tempfile.TemporaryDirectory(prefix="novaclr-semantics-") as temp:
        exe = Path(temp) / "metrics.exe"
        cmd = ["cl", *OPTIONS, f"/I{ROOT / 'src'}", *(str(ROOT / f) for f in SOURCES),
               "/Fe:metrics.exe"]
        build = subprocess.run(cmd, cwd=temp, timeout=180, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT)
        if build.returncode:
            raise RuntimeError(build.stdout.decode(errors="replace"))
        compiler = re.search(rb"19\.\d+\.\d+.*?x64|x64.*?19\.\d+\.\d+", build.stdout)
        check(compiler, "MSVC x64 required")
        runs = []
        for i in range(ROUNDS):
            result = subprocess.run([str(exe), str(i % len(CASES))], cwd=temp, timeout=90,
                                    stdout=subprocess.PIPE, text=True, check=True)
            runs.append([decode(line) for line in result.stdout.splitlines()])
        check(sources == {name: digest(ROOT / name) for name in INPUTS}, "source changed")
        return {
            "format": FORMAT, "utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
            "cpu": cpu, "os": platform.platform(), "base": base, "input_sha256": sources,
            "exe_sha256": digest(exe), "msvc_x64": re.search(rb"19\.\d+\.\d+",
                                                             compiler[0])[0].decode(),
            "options": OPTIONS, "clock": "steady_clock, elapsed ns", "runs": runs,
            "scope": [
                "Single-threaded native services, one batch per case per process, no warmup.",
                "Concurrent builds possible. Power and temperature uncontrolled.",
                "BM-302 subset: synthetic pre-resolved generic keys, first insert into empty table",
                "and 262144 repeat hits with two keys. No generic body or managed collections.",
                "Span: 262144 get_item + load_i32 reads of a preallocated GC i32[64].",
                "BM-303 subset: 65536 calls per period, synthetic small EH section,",
                "one timed write then Span access and checked leave or raise, including",
                "two finally actions, resume or catch, cleanup and per-call clock overhead.",
                "Each raise uses one fresh 8-byte GC payload. Explicit collections untimed.",
                "No managed exception constructors or handler IL. Native allocations unmeasured.",
            ],
        }


def report(data):
    check(data["format"] == FORMAT and len(data["runs"]) == ROUNDS, "format or rounds")
    check(set(data["input_sha256"]) == set(INPUTS) and data["options"] == OPTIONS, "build")
    for path, expected in data["input_sha256"].items():
        if digest(ROOT / path) != expected:
            print("Current input differs from archive:", path)
    samples = {}
    for i, run in enumerate(data["runs"]):
        k = i % len(CASES)
        check([row["case"] for row in run] == CASES[k:] + CASES[:k], "case order")
        for row in run:
            case = row["case"]
            check(all(type(v) is int and v >= 0 for key, v in row.items() if key != "case"),
                  "invalid sample")
            if case in ("dedicated", "shared"):
                check(row["keys"] == 2 and row["hits"] == 262144, "identity")
                values = {"first insert": row["first_ns"], "hit": row["steady_ns"] / 262144}
            elif case == "span":
                check(row["sum"] == 63 * 131072 and row["live_arrays"] == 1, "array")
                values = {"read": row["read_ns"] / 262144}
            else:
                period = int(case.split("-")[1])
                n = 65536 // period if period else 0
                check(row["caught"] == row["allocated"] == row["reclaimed"] == n, "throws")
                check(row["resumed"] == 65536 - n and row["writes"] == 65536
                      and row["finally_steps"] == 131072, "EH side effects")
                values = {"normal": row["normal_ns"] / (65536 - n)}
                if n:
                    values["raise"] = row["throw_ns"] / n
                else:
                    check(row["throw_ns"] == 0, "unexpected throw time")
            for action, value in values.items():
                check(value > 0, "empty interval")
                samples.setdefault((case, action), []).append(value)
    print("NovaCLR service diagnostics only:", data["utc"], data["cpu"])
    for (case, action), values in samples.items():
        print(f"{case} {action}: median {statistics.median(values):.2f} ns/op "
              f"(range {min(values):.2f}..{max(values):.2f})")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("record", type=Path)
    parser.add_argument("--collect", action="store_true")
    args = parser.parse_args()
    if args.collect:
        check(not args.record.exists(), "choose a new record path")
        record = collect()
        report(record)
        with args.record.open("x", encoding="utf-8", newline="\n") as stream:
            print(json.dumps(record, indent=2), file=stream)
    else:
        report(json.loads(args.record.read_text(encoding="utf-8")))
