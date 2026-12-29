"""Run real .NET 10 finalization and compare against the controlled native heap."""

import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent


def run(work, *command):
    process = subprocess.run(command, cwd=work, capture_output=True, timeout=120,
                             encoding="utf-8", errors="replace")
    if process.returncode:
        raise RuntimeError(f"{command[0]} exit {process.returncode}\n"
                           f"{process.stdout}\n{process.stderr}")
    return process.stdout.splitlines()


def verify(work, native):
    for filename in ("Reference.cs", "Generations.cs", "Reference.csproj"):
        shutil.copyfile(HERE / filename, work / filename)
    sdk, = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError("requires .NET 10 SDK")
    run(work, "dotnet", "build", "Reference.csproj", "-c", "Release", "--nologo")
    dll = work / "bin/Release/net10.0/Reference.dll"
    reference = run(work, "dotnet", "--fx-version", "10.0.10", dll)
    if len(reference) != 24 or reference[-4:] != ["pin 1", "free 0", "dependent 1 1", "dependent 0 0"]:
        raise ValueError(f"unexpected reference state: {reference}")
    observed = run(work, native)
    if len(observed) != 2 * len(reference):
        raise ValueError(f"expected two complete runs, received {len(observed)} rows")
    for name, rows in (("full", observed[:24]), ("incremental", observed[24:])):
        for i, (expected, actual) in enumerate(zip(reference, rows, strict=True), 1):
            if actual != expected:
                raise ValueError(f"{name} row {i}: expected {expected!r}, got {actual!r}")
    print("SDK", sdk, "Microsoft.NETCore.App 10.0.10",
          "Reference.dll", hashlib.sha256(dll.read_bytes()).hexdigest())
    print("TEST-035 GC full + incremental each match 24 lifetime observations")
    reference = run(work, "dotnet", "--fx-version", "10.0.10", dll, "generations")
    observed = run(work, native, "generations")
    if len(reference) != 19 or len(observed) != len(reference):
        raise ValueError(f"generation row counts {len(reference)}, {len(observed)}")
    # The heap rejects invalid arguments with false. Do not claim execution
    # of the CLR's managed exception machinery by the native test.
    for index, label, error in ((1, "null", "ArgumentNullException"),
                                (2, "negative", "ArgumentOutOfRangeException"),
                                (3, "count-negative", "ArgumentOutOfRangeException")):
        if reference[index] != f"{label} System.{error}":
            raise ValueError(f"unexpected .NET rejection: {reference[index]}")
        reference[index] = f"{label} accepted=0"
    for i, (expected, actual) in enumerate(zip(reference, observed, strict=True), 1):
        if actual != expected:
            raise ValueError(f"generations row {i}: expected {expected!r}, got {actual!r}")
    print("TEST-035 GC generations match 16 values + 3 rejection decisions")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    args = parser.parse_args()
    directory = Path(tempfile.mkdtemp(prefix="novaclr-gc-lifetime-"))
    try:
        verify(directory, args.native.resolve(strict=True))
    except BaseException:
        print("Failure retained at", directory)
        raise
    shutil.rmtree(directory)
