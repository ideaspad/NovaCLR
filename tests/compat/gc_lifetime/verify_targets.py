"""Differential tests for GCHandle.Target and DependentHandle mutation."""

import argparse
import hashlib
from pathlib import Path
import shutil
import tempfile

from verify import HERE, run


def verify_targets(work, native):
    for name in ("Reference.csproj", "HandleTargets.cs"):
        shutil.copyfile(HERE / name, work / name)
    sdk, = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError("requires .NET 10 SDK")
    run(work, "dotnet", "build", "Reference.csproj", "-c", "Release", "--nologo",
        "-m:1", "-p:DefineConstants=GC_TARGETS")
    dll = work / "bin/Release/net10.0/Reference.dll"
    expected = run(work, "dotnet", "--fx-version", "10.0.10", dll)
    actual = run(work, native)
    if len(expected) != 40 or len(actual) != 80:
        raise ValueError(f"expected 40 managed and 80 native rows, got {len(expected)} and {len(actual)}")
    # The heap reports a rejection via false. Check the reference exceptions
    # separately to avoid attributing managed exception dispatch to this API.
    rejected = 0
    for i, row in enumerate(expected):
        label = row.split()[0]
        if label in ("bad-pin", "freed", "disposed", "change-key", "restore-key"):
            error = "ArgumentException" if label == "bad-pin" else "InvalidOperationException"
            if row != f"{label} {error}":
                raise ValueError(f"unexpected managed rejection {row}")
            expected[i] = f"{label} rejected"
            rejected += 1
    if rejected != 8:
        raise ValueError(f"unexpected rejection count {rejected}")
    for mode, rows in (("full", actual[:40]), ("incremental", actual[40:])):
        for i, (left, right) in enumerate(zip(expected, rows, strict=True), 1):
            if left != right:
                raise ValueError(f"{mode} row {i}: expected {left!r}, got {right!r}")
    print("SDK", sdk, "Microsoft.NETCore.App 10.0.10",
          "HandleTargets SHA-256", hashlib.sha256(dll.read_bytes()).hexdigest())
    print("TEST-035 mutable handles: 32 observations + 8 rejection decisions per mode")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    args = parser.parse_args()
    directory = Path(tempfile.mkdtemp(prefix="novaclr-gc-targets-"))
    try:
        verify_targets(directory, args.native.resolve(strict=True))
    except BaseException:
        print("Failure retained at", directory)
        raise
    shutil.rmtree(directory)
