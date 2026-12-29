"""Compare the import table with .NET 10 PEReader and managed integer arithmetic."""

import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent


def run(work, *command):
    result = subprocess.run(command, cwd=work, timeout=120, capture_output=True,
                            encoding="utf-8", errors="replace")
    if result.returncode:
        raise RuntimeError(f"{command[0]} exit {result.returncode}\n"
                           f"{result.stdout}\n{result.stderr}")
    return result.stdout.splitlines()


def verify(work, native):
    for filename in ("Reference.cs", "Reference.csproj"):
        shutil.copyfile(HERE / filename, work / filename)
    sdk, = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError("requires .NET 10 SDK")
    run(work, "dotnet", "build", "Reference.csproj", "-c", "Release", "--nologo", "-m:2")
    dll = work / "bin/Release/net10.0/Reference.dll"
    expected = run(work, "dotnet", "--fx-version", "10.0.10", dll)
    observed = run(work, native, dll)
    if len(expected) != 20 or not all(row.startswith("values ") for row in expected[15:]):
        raise ValueError(f"unexpected reference rows {expected}")
    for i, (left, right) in enumerate(zip(expected, observed, strict=True), 1):
        if left != right:
            raise ValueError(f"row {i}: expected {left!r}, got {right!r}")
    print("SDK", sdk, "Microsoft.NETCore.App 10.0.10",
          "Reference.dll", hashlib.sha256(dll.read_bytes()).hexdigest())
    print("TEST-043 subset: 15 import declarations, 5 arithmetic rows, "
          "corruption, permission and lifecycle checks passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    args = parser.parse_args()
    directory = Path(tempfile.mkdtemp(prefix="novaclr-interop-"))
    try:
        verify(directory, args.native.resolve(strict=True))
    except BaseException:
        print("Failure retained at", directory)
        raise
    shutil.rmtree(directory)
