"""Compare typed array pinning and lifetime against .NET 10 GCHandle."""

import argparse
import hashlib
from pathlib import Path
import shutil
import struct
import tempfile

from verify import HERE, run


def verify_primitive_pins(work, native, wasm=False):
    for name in ("Reference.csproj", "PrimitivePins.cs"):
        shutil.copyfile(HERE / name, work / name)
    sdk, = run(work, "dotnet", "--version")
    if not sdk.startswith("10."):
        raise RuntimeError("requires .NET 10 SDK")
    run(work, "dotnet", "build", "Reference.csproj", "-c", "Release", "--nologo",
        "-m:1", "-p:DefineConstants=GC_PRIMITIVE_PINS")
    dll = work / "bin/Release/net10.0/Reference.dll"
    expected = run(work, "dotnet", "--fx-version", "10.0.10", dll)
    actual = run(work, "node", native) if wasm else run(work, native)
    if len(expected) != 86 or len(actual) != 172:
        raise ValueError(f"expected 86 managed and 172 native rows, got {len(expected)} and {len(actual)}")
    if wasm:
        # Only the two nonempty native-width vectors change. Keep every GC,
        # aliasing and liveness observation from the real .NET run.
        for index, fmt, values in ((72, "<iii", (-(1 << 31), -1, (1 << 31) - 1)),
                                   (78, "<III", (0, 42, (1 << 32) - 1))):
            fields = expected[index].split()
            if len(fields) != 8 or fields[:2] != ["pin", str(index // 6)] or fields[2] not in ("12", "24"):
                raise ValueError("unexpected .NET native-width vector")
            fields[2] = "12"
            fields[7] = struct.pack(fmt, *values).hex().upper()
            expected[index] = " ".join(fields)
        print("Wasm32: IntPtr and UIntPtr payloads use the independent 32-bit layout")
    # The native API declines the allocation without constructing an exception.
    for i, length in enumerate((0, 3), start=84):
        if expected[i] != f"reject {length} ArgumentException value":
            raise ValueError(f"unexpected .NET rejection: {expected[i]}")
        expected[i] = f"reject {length} denied"
    for mode, rows in (("full", actual[:86]), ("incremental", actual[86:])):
        for i, (left, right) in enumerate(zip(expected, rows, strict=True), 1):
            if left != right:
                raise ValueError(f"{mode} row {i}: expected {left!r}, got {right!r}")
    print("SDK", sdk, "Microsoft.NETCore.App 10.0.10",
          "PrimitivePins SHA-256", hashlib.sha256(dll.read_bytes()).hexdigest())
    print("TEST-035 primitive pins: 14 element types, 84 observations + 2 rejections per mode")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument("--native", type=Path)
    target.add_argument("--wasm", type=Path)
    args = parser.parse_args()
    directory = Path(tempfile.mkdtemp(prefix="novaclr-primitive-pins-"))
    try:
        verify_primitive_pins(directory, (args.native or args.wasm).resolve(strict=True), bool(args.wasm))
    except BaseException:
        print("Failure retained at", directory)
        raise
    shutil.rmtree(directory)
