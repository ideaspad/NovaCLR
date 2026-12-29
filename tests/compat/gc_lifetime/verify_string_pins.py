"""Compare pinned UTF-16 storage, weak reachability and handle lifetimes."""

import argparse
import hashlib
from pathlib import Path
import shutil
import tempfile

from verify import HERE, run


def verify_string_pins(work, native, wasm=False):
    for name in ("Reference.csproj", "StringPins.cs"):
        shutil.copyfile(HERE / name, work / name)
    sdk, = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError("requires .NET 10 SDK")
    run(work, "dotnet", "build", "Reference.csproj", "-c", "Release", "--nologo",
        "-m:1", "-p:DefineConstants=GC_STRING_PINS")
    dll = work / "bin/Release/net10.0/Reference.dll"
    expected = run(work, "dotnet", "--fx-version", "10.0.10", dll)
    actual = run(work, "node", native) if wasm else run(work, native)
    if len(expected) != 28 or len(actual) != 56:
        raise ValueError(f"expected 28 managed and 56 native rows, got {len(expected)} and {len(actual)}")
    for mode, rows in (("full", actual[:28]), ("incremental", actual[28:])):
        for i, (left, right) in enumerate(zip(expected, rows, strict=True), 1):
            if left != right:
                raise ValueError(f"{mode} row {i}: expected {left!r}, got {right!r}")
    print("SDK", sdk, "Microsoft.NETCore.App 10.0.10",
          "StringPins SHA-256", hashlib.sha256(dll.read_bytes()).hexdigest())
    print("TEST-035 string pins: 7 UTF-16 cases, 28 observations per mode")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument("--native", type=Path)
    target.add_argument("--wasm", type=Path)
    args = parser.parse_args()
    directory = Path(tempfile.mkdtemp(prefix="novaclr-string-pins-"))
    try:
        verify_string_pins(directory, (args.native or args.wasm).resolve(strict=True), bool(args.wasm))
    except BaseException:
        print("Failure retained at", directory)
        raise
    shutil.rmtree(directory)
