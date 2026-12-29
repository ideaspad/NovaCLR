"""Differential BM-302 subset. Give --record NEW.json to retain three batches."""

import argparse
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
EXPECTED = [
    "31 -2 8 901 System.ArgumentOutOfRangeException System.ArgumentOutOfRangeException",
    "31 -2 8 901 System.Collections.Generic.KeyNotFoundException",
    "System.ArgumentException",
    "65 0 20013 55357 56832 66 System.IndexOutOfRangeException System.IndexOutOfRangeException",
    "-1782905263 -1594394126 1624558352",
]
FIELDS = ["bind_ns", "first_ns", "first_objects", "first_payload_bytes", "calls",
          "time_ns", "objects_per_call", "payload_bytes", "sum"]


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(work, *args):
    proc = subprocess.run(args, cwd=work, timeout=120, capture_output=True,
                          encoding="utf-8", errors="replace")
    if proc.returncode:
        raise RuntimeError(f"{args[0]} exited {proc.returncode}\n{proc.stdout}\n{proc.stderr}")
    return [line.rstrip() for line in proc.stdout.splitlines()]


def verify(work, native, record):
    for filename in ("Collections.cs", "Collections.csproj"):
        shutil.copyfile(HERE / filename, work / filename)
    sdk, = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise ValueError("requires .NET SDK 10")
    core = Path(shutil.which("dotnet")).parent / "shared/Microsoft.NETCore.App/10.0.10/System.Private.CoreLib.dll"
    run(work, "dotnet", "build", "-c", "Release", "--nologo")
    dll = work / "bin/Release/net10.0/Collections.dll"
    reference = run(work, "dotnet", "--fx-version", "10.0.10", dll)
    if reference != EXPECTED:
        raise ValueError(f"Unexpected .NET 10.0.10 reference: {reference}")
    print("SDK", sdk, "Collections.dll", sha(dll))
    results = []
    for batch in range(3 if record else 1):
        actual = run(work, native, dll, core)
        if actual[:5] != reference or len(actual) != 8:
            raise ValueError(f"NovaCLR mismatch: {actual}")
        group = {}
        for row, name, expected in zip(actual[5:], ("ListAt", "Lookup", "Scan"),
                                       (901, -2, -1594394126), strict=True):
            label, *tokens = row.split()
            values = dict(zip(FIELDS, map(int, tokens), strict=True))
            if label != name or values["calls"] != 4096 or values["sum"] != expected * 4096:
                raise ValueError(f"Workload mismatch: {row}")
            group[name] = values
            print(batch, name, "bind ns", values["bind_ns"], "first ns", values["first_ns"],
                  "steady ns/op", round(values["time_ns"] / 4096, 2),
                  "GC payload B/op", values["payload_bytes"] // 4096)
        results.append(group)
    print("Microsoft .NET and NovaCLR: five groups match")
    if record:
        root = HERE.parents[1]
        files = [*HERE.glob("*.cpp"), *HERE.glob("*.cs*"), HERE / "verify.py",
                 *sorted((root / "src/vm/collections").glob("*.*"))]
        evidence = {
            "scope": "BM-302 partial internal diagnostic. Windows x64 MSVC Release. No cross-VM timing.",
            "utc": datetime.now(timezone.utc).isoformat(), "platform": platform.platform(),
            "sdk": sdk, "runtime": "10.0.10", "module_sha256": sha(dll),
            "corelib_sha256": sha(core), "native_sha256": sha(native),
            "inputs": {f.relative_to(root).as_posix(): sha(f) for f in files},
            "reference_and_actual": reference, "batches": results,
        }
        with record.open("x", encoding="utf-8") as output:
            json.dump(evidence, output, ensure_ascii=False, indent=2)
            output.write("\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--record", type=Path)
    options = parser.parse_args()
    folder = Path(tempfile.mkdtemp(prefix="novaclr-collections-"))
    try:
        verify(folder, options.native.resolve(strict=True), options.record)
    except BaseException:
        print("Failed inputs retained at", folder)
        raise
    shutil.rmtree(folder)
