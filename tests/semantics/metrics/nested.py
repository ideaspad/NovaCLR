"""BM-303 diagnostics on the real .NET 10 Wrapper.Nested method.

Build c04_test in Release with NOVACLR_CORELIB_TESTS=ON, then run
python -B tests/semantics/metrics/nested.py NEW.json --exe PATH/TO/c04_test.exe
Replay without a compiler, .NET installation, DLL, or executable by omitting --exe.
"""

import argparse
import datetime
import hashlib
import json
from pathlib import Path
import platform
import statistics
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[3]
FORMAT = "novaclr-nested-bm303-diagnostic-1"
FIELDS = ("period", "normal_ns", "caught_ns", "catches", "finally_entries",
          "static_stores", "arrays", "reclaimed")
CALLS = 65536
ROUNDS = 3


def check(valid, label):
    if not valid:
        raise ValueError(label)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def collect(exe):
    import winreg

    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE,
                        r"HARDWARE\DESCRIPTION\System\CentralProcessor\0") as key:
        cpu = winreg.QueryValueEx(key, "ProcessorNameString")[0].strip()
    with tempfile.TemporaryDirectory(prefix="novaclr-nested-") as directory:
        work = Path(directory)

        def run(*args):
            return subprocess.check_output(args, cwd=work, timeout=180).decode("utf-8").strip()

        sdk = run("dotnet", "--version")
        check(sdk.startswith("10."), "SDK 10 required")
        run("dotnet", "build", ROOT / "tests/semantics/Wrapper.csproj", "-c", "Release",
            "--artifacts-path", work, "-p:NuGetAudit=false", "--nologo", "-v:q")
        dll = work / "bin/Wrapper/release/Wrapper.dll"
        reference = run("dotnet", "--fx-version", "10.0.10", dll).splitlines()
        check(reference[0] == "10.0.10" and reference[3:5] == ["0 12", "-1 123"],
              "unexpected Microsoft .NET Nested results")
        core = Path((work / "corelib.txt").read_text(encoding="utf-8"))
        exe_hash = digest(exe)
        runs = []
        for _ in range(ROUNDS):
            lines = run(exe, dll, core, "--metrics").splitlines()
            runs.append([dict(zip(FIELDS, map(int, row.split()), strict=True)) for row in lines])
        check(digest(exe) == exe_hash, "executable changed during measurement")
        return {
            "format": FORMAT, "utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
            "base": run("git", "-C", ROOT, "rev-parse", "HEAD"),
            "cpu": cpu, "os": platform.platform(), "sdk": sdk,
            "runtime": reference[0], "reference_value_trace": reference[3:5],
            "sha256": {"Wrapper.dll": digest(dll), "corelib": digest(core), "exe": exe_hash,
                       "c04_test.cpp": digest(ROOT / "tests/semantics/c04_test.cpp"),
                       "collector": digest(Path(__file__))},
            "scope": [
                "NovaCLR internal semantics::execute on Wrapper.Nested(int), no managed fallback.",
                "Three processes, periods 0,1024,16 in order. No warmup exclusion.",
                "Input length 2 except 0 on multiples of period; 65536 calls per period.",
                "steady_clock around each execute, including verification and plan construction.",
                "Checks, loading and explicit GC every 1024 calls outside timed region.",
                "One Trace reset per call, two finally stores, one additional store per catch.",
                "GC arrays and internal exception tags only, not full BCL exception objects.",
                "Uncontrolled background load and power. No comparative performance claim.",
            ],
            "runs": runs,
        }


def report(record):
    check(record["format"] == FORMAT and len(record["runs"]) == ROUNDS, "format or count")
    check(record["runtime"] == "10.0.10" and record["reference_value_trace"] == ["0 12", "-1 123"],
          "reference")
    for batch, period in enumerate((0, 1024, 16)):
        errors = CALLS // period if period else 0
        normal = []
        caught = []
        for run in record["runs"]:
            check(len(run) == 3, "batch count")
            row = run[batch]
            check(set(row) == set(FIELDS) and all(type(v) is int and v >= 0 for v in row.values()),
                  "invalid raw sample")
            check(row["period"] == period and row["catches"] == errors, "catch count")
            check(row["finally_entries"] == 2 * CALLS and row["static_stores"] == 3 * CALLS + errors,
                  "handler effects")
            check(row["arrays"] == CALLS and row["reclaimed"] == CALLS + errors, "heap")
            check(row["normal_ns"] > 0 and bool(row["caught_ns"]) == bool(errors), "time")
            normal.append(row["normal_ns"] / (CALLS - errors))
            if errors:
                caught.append(row["caught_ns"] / errors)
        error_time = f"{statistics.median(caught):.2f}" if caught else "n/a"
        print(f"Nested period={period} catches={errors} median ns/call "
              f"normal={statistics.median(normal):.2f} caught={error_time}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("record", type=Path)
    parser.add_argument("--exe", type=Path)
    args = parser.parse_args()
    if args.exe:
        check(not args.record.exists(), "choose a new archive path")
        data = collect(args.exe.resolve(strict=True))
        report(data)
        with args.record.open("x", encoding="utf-8", newline="\n") as stream:
            print(json.dumps(data, indent=2), file=stream)
    else:
        report(json.loads(args.record.read_text(encoding="utf-8")))
