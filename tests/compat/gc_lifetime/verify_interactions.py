"""Check generational finalization and weak handles independently of existing fixtures."""

import argparse
import hashlib
from pathlib import Path
import shutil
import tempfile

from verify import HERE, run


def verify_interactions(work, native):
    for name in ("Reference.csproj", "Interactions.cs"):
        shutil.copyfile(HERE / name, work / name)
    sdk, = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError("requires .NET 10 SDK")
    run(work, "dotnet", "build", "Reference.csproj", "-c", "Release", "--nologo",
        "-m:2", "-p:DefineConstants=GC_INTERACTIONS")
    dll = work / "bin/Release/net10.0/Reference.dll"
    expected = run(work, "dotnet", "--fx-version", "10.0.10", dll)
    if len(expected) != 42:
        raise ValueError(f"unexpected .NET response {expected}")
    for mode in ("interactions", "interactions-incremental"):
        actual = run(work, native, mode)
        for i, (left, right) in enumerate(zip(expected, actual, strict=True), 1):
            if left != right:
                raise ValueError(f"{mode} row {i}: expected {left!r}, got {right!r}")
    print("SDK", sdk, "Microsoft.NETCore.App 10.0.10",
          "Interactions SHA-256", hashlib.sha256(dll.read_bytes()).hexdigest())
    print("TEST-035 mixed generations: 42 rows matched in each mode, barrier checks passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    args = parser.parse_args()
    directory = Path(tempfile.mkdtemp(prefix="novaclr-gc-interactions-"))
    try:
        verify_interactions(directory, args.native.resolve(strict=True))
    except BaseException:
        print("Failure retained at", directory)
        raise
    shutil.rmtree(directory)
